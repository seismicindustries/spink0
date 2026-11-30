/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "ui/UserInterfacePiZero.h"

#include "DisplayText.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

// -------------------------------------------------------------------------------------------------

namespace
{
const unsigned kDisplayRefreshPeriodUs{500};

/// A pass of the display thread later than this after the previous one counts as late: twice
/// the refresh period.
const std::chrono::microseconds kDisplayLatePass{1000};

/// A button must stay open this long before its next press counts; the module's buttons
/// bounce for up to 1 ms on release (measured 2026-11-20).
const std::chrono::microseconds kButtonReleaseSettle{20000};
const unsigned kDisplayNumSegments{8};
const unsigned kDisplayNumDigits{4};

/// GPIO18/13 boot as outputs, high: the jacks idle. They go to the PWM once the DAC plays
/// pinkd's own samples: the ALSA buffer holds 3 periods, so after twice that many callbacks.
const std::uint32_t kCallbacksBeforePwm{6};

/// @name The module's pins, by BCM number
/// @{
const unsigned kPinLedLength{3};
const unsigned kPinLedTempo{20}; // BCM 20 instead of 14 - raffi-luki
const unsigned kPinLedPPQN{2};
const unsigned kPinLedRunning{7};

const unsigned kPinEncoderA{19};
const unsigned kPinEncoderB{16};
const unsigned kPinBtnEncoder{6};
const unsigned kPinBtnRun{5};

const unsigned kPinDisplaySegments[] = {8, 25, 10, 17, 9, 23, 4, 27};
const unsigned kPinDisplayDigits[] = {11, 24, 22, 15};

/// The clock and reset outputs: PWM0 on alternate function 5, PWM1 on alternate function 0.
const unsigned kPinPwmClock{18};
const unsigned kPinPwmReset{13};

/// The buttons and the encoder, in the order readInputs() takes them.
const unsigned kInputs[] = {kPinBtnRun, kPinBtnEncoder, kPinEncoderA, kPinEncoderB};
/// @}

/// The steady clock, as Debouncer and PeersPage count time.
std::chrono::microseconds steadyNow()
{
  using namespace std::chrono;
  return duration_cast<microseconds>(steady_clock::now().time_since_epoch());
}

/// The LEDs, the display's segments and its digits.
std::vector<unsigned> outputLines()
{
  std::vector<unsigned> lines{kPinLedLength, kPinLedTempo, kPinLedPPQN, kPinLedRunning};
  lines.insert(lines.end(), std::begin(kPinDisplaySegments), std::end(kPinDisplaySegments));
  lines.insert(lines.end(), std::begin(kPinDisplayDigits), std::end(kPinDisplayDigits));
  return lines;
}

/// The transport page's small c and y, in the font's bit order (0b DP G F E D C B A): the
/// font's C equals its F, and its Y is not the usual y.
const uint8_t kSmallC{0b01011000}; // G E D
const uint8_t kSmallY{0b01101110}; // G F D C B

/// An LED blinks at 2 Hz while its second page shows: the length LED on the latency page,
/// the ppqn LED on the transport page.
const std::chrono::microseconds kLedBlink{250000};

/// spink-net switches the WiFi modes; NetworkManager's dispatcher script 90-spink-net keeps
/// the mode the module is in (ap, known, open or none) in the mode file.
const char* const kModeSwitchHelper = "/usr/local/bin/spink-net";
const char* const kNetworkModeFile = "/run/spink-net/mode";

/// A mode's label shows the dot on its last digit while the module is in that mode.
const unsigned kModeDotDigit{3};

const uint8_t kDisplayFontData[] = {
#include "Font7Seg.h"
};

// -------------------------------------------------------------------------------------------------

/// Selects digit @p digit_ (none when it is kDisplayNumDigits or more) and shows @p c_ on it,
/// with one call into the kernel for all of the display's lines.
inline void writeToDisplay(sl::pi::GpioLines& gpio_, unsigned digit_, char c_, bool dot_)
{
  unsigned lines[kDisplayNumDigits + kDisplayNumSegments];
  bool high[kDisplayNumDigits + kDisplayNumSegments];
  std::size_t count = 0;
  for (unsigned i = 0; i < kDisplayNumDigits; i++)
  {
// raffimod - low und high vertauschen
//  digitalWrite(kPinDisplayDigits[i], (i == digit_ ? LOW : HIGH));
    lines[count] = kPinDisplayDigits[i];
    high[count++] = i == digit_;
  }

  // Small letters: c and y have glyphs of their own, the others take the capital's.
  const bool smallC = c_ == 'c';
  const bool smallY = c_ == 'y';
  if (c_ >= 'a' && c_ <= 'z')
  {
    c_ = static_cast<char>(c_ - 'a' + 'A');
  }
  uint8_t charNum = static_cast<uint8_t>(c_);
  if ((charNum != 32 && charNum < 45) || charNum > 90)
  {
    gpio_.set(lines, high, count);
    return;
  }

  if (charNum == 32)
  {
    for (unsigned i = 0; i < kDisplayNumSegments; i++)
    {
// raffimod - von LOW auf HIGH umgestellt wegen bubbledisplay replacement ACSA02
//    digitalWrite(kPinDisplaySegments[i], LOW);
      lines[count] = kPinDisplaySegments[i];
      high[count++] = true;
    }
  }
  else
  {
    const uint8_t glyph = smallC ? kSmallC : smallY ? kSmallY : kDisplayFontData[charNum - 45];
    auto charData = glyph | (dot_ ? 0b10000000 : 0);
    for (unsigned i = 0; i < kDisplayNumSegments; i++)
    {
// raffimod - von LOW auf HIGH umgestellt wegen bubbledisplay replacement ACSA02
//    digitalWrite(kPinDisplaySegments[i], ((charData & (1 << i)) > 0) ? HIGH : LOW);
      lines[count] = kPinDisplaySegments[i];
      high[count++] = (charData & (1 << i)) == 0;
    }
  }
  gpio_.set(lines, high, count);
}

// -------------------------------------------------------------------------------------------------
}

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

UserInterfacePiZero::UserInterfacePiZero(std::shared_ptr<Pink> pink_)
  : UserInterface(pink_)
  , m_gpio(outputLines(), std::vector<unsigned>(std::begin(kInputs), std::end(kInputs)))
  , m_runButton(kButtonReleaseSettle)
  , m_encoderButton(kButtonReleaseSettle)
  , m_modeSwitch(kModeSwitchHelper)
  , m_displayPasses(kDisplayLatePass)
  , m_displayState(DisplayState::tempo)
{

  m_engineTempo = m_pink->tempo();
  m_engineLoopLength = m_pink->loopLength();
  m_engineClockMultiplier = m_pink->clockMultiplierLabel();
  m_engineRunning = m_pink->isPlaying();

  registerCallbacks();

  // Started last: the thread uses the display members and the pins set up above.
  m_threadDisplay = std::thread(&UserInterfacePiZero::hardwareIO, this);
}

// -------------------------------------------------------------------------------------------------

UserInterfacePiZero::~UserInterfacePiZero()
{
  switchOff();
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::switchOff()
{
  m_running.store(false);
  if (m_threadDisplay.joinable())
  {
    m_threadDisplay.join();
  }
  for (const auto led : {Led::tempo, Led::length, Led::ppqn, Led::running})
  {
    setLed(led, false);
  }
  writeToDisplay(m_gpio, kDisplayNumDigits, ' ', false); // no digit selected
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::tempoChanged(double t_)
{
  m_engineTempo = t_;
  m_updateUI.store(true);
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::loopLengthChanged(double l_)
{
  m_engineLoopLength = l_;
  m_updateUI.store(true);
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::numPeersChanged(std::size_t n_)
{
  m_numPeers = n_;
  m_updateUI.store(true);
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::runStatusChanged(bool playing_)
{
  m_engineRunning = playing_;
  m_updateUI.store(true);
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::clockMultiplierChanged(const std::string& cm_)
{
  m_engineClockMultiplier = cm_;
  m_updateUI.store(true);
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::display(int value_)
{
  std::string strValue = std::to_string(static_cast<int>(value_));
  std::string strFill = "";
  bool showDot = false;
  if (strValue.length() < 4)
  {
    strFill = std::string(4 - strValue.length(), ' ');
  }
  else if (strValue.length() > 4)
  {
    strValue = "-HI-";
  }

  {
    std::lock_guard<std::mutex> lock(m_mtxDisplay);
    m_displayString = strFill + strValue;
    m_displayShowDot = showDot;
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::display(double value_)
{
  double integral;
  double fractional = modf(value_, &integral);
  std::string strValue = std::to_string(static_cast<int>(integral));
  std::string strFill = "";
  bool showDot = false;
  if (strValue.length() < 4)
  {
    auto uFractional = lround(fractional * 10);
    if (uFractional > 9)
    {
      uFractional = 0;
      strValue = std::to_string(static_cast<int>(integral + 1));
    }
    std::string strFractional = std::to_string(uFractional);
    unsigned length = strValue.length() + strFractional.length();
    unsigned leftFills = length > 4 ? 0 : 4 - length;
    strFill = std::string(leftFills, ' ');
    strValue.append(strFractional);
    showDot = true;
  }
  else if (strValue.length() > 4)
  {
    strValue = "-HI-";
  }

  {
    std::lock_guard<std::mutex> lock(m_mtxDisplay);
    m_displayString = strFill + strValue;
    m_displayShowDot = showDot;
    m_displayDotDigit = 2;
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::display(const std::string& value_)
{
  std::string strValue(value_);
  std::string strFill = "";
  if (strValue.length() < 4)
  {
    auto length = strValue.length();
    auto leftFills = length > 4 ? 0 : 4 - length;
    strFill = std::string(leftFills, ' ');
  }
  else
  {
    strValue = strValue.substr(0, 4);
  }
  {
    std::lock_guard<std::mutex> lock(m_mtxDisplay);
    m_displayString = strFill + strValue;
    m_displayShowDot = false;
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::registerCallbacks()
{
  onEncoderChanged([this](bool clockwise_, bool buttonPressed_) {


    switch (m_displayState)
    {
      case DisplayState::tempo:
      {
        const double step = tempoStep(m_lastTurnSpeed);
        m_pink->setTempo(m_pink->tempo() + (clockwise_ ? step : -step));
        break;
      }

      case DisplayState::length:
      {
        float step = 0.25 * (clockwise_ ? 1. : -1.);
        auto loopLength = m_pink->loopLength() + step;
        if (loopLength > 0.)
        {
          m_pink->setLoopLength(loopLength);
        }
        break;
      }
      case DisplayState::latency:
      {
        const auto step = latencyStep(m_lastTurnSpeed);
        m_pink->setLatency(m_pink->latency() + (clockwise_ ? step : -step));
        m_updateUI.store(true);
        break;
      }
      case DisplayState::ppqn:
      {
        auto currentMultiplier = m_pink->clockMultiplierIndex();
        auto numMultipliers = m_pink->numClockMultipliers();
        if (clockwise_)
        {
          if ((currentMultiplier + 1) < numMultipliers)
          {
            m_pink->setClockMultiplierIndex(++currentMultiplier);
          }
        }
        else
        {
          if (currentMultiplier >= 1)
          {
            m_pink->setClockMultiplierIndex(--currentMultiplier);
          }
        }
        break;
      }
      case DisplayState::transport:
      {
        m_pink->setStartStopSync(!m_pink->startStopSync());
        m_updateUI.store(true);
        break;
      }
      case DisplayState::peers:
      {
        readNetworkMode();
        m_peersPage.turn(clockwise_, steadyNow());
        m_updateUI.store(true);
        break;
      }
      default:
        break;
    }

  });

  onRunButtonPressed([this]() {
    if (m_displayState == DisplayState::peers)
    {
      if (m_peersPage.runIgnored())
      {
        return;
      }
      using Entry = PeersPage::Entry;
      switch (m_peersPage.push())
      {
        case Entry::off:
          m_powerOffRequested.store(true); // pinkd's main loop asks systemd
          m_updateUI.store(true);
          return;
        case Entry::accessPoint:
          startModeSwitch(ModeSwitch::Mode::accessPoint);
          return;
        case Entry::knownNetworks:
          startModeSwitch(ModeSwitch::Mode::knownNetworks);
          return;
        default:
          break; // the peer count: run starts or stops, as on every page
      }
    }
    if (!m_peersPage.requested())
    {
      m_pink->togglePlay();
    }
  });

  onEncoderButtonPressed([this]() {

    m_peersPage.leavePage();
    if (m_displayState == DisplayState::tempo)
    {
      m_displayState = DisplayState::length;
    }
    else if (m_displayState == DisplayState::length)
    {
      m_displayState = DisplayState::latency;
    }
    else if (m_displayState == DisplayState::latency)
    {
      m_displayState = DisplayState::ppqn;
    }
    else if (m_displayState == DisplayState::ppqn)
    {
      m_displayState = DisplayState::transport;
    }
    else if (m_displayState == DisplayState::transport)
    {
      m_displayState = DisplayState::peers;
    }
    else if (m_displayState == DisplayState::peers)
    {
      m_displayState = DisplayState::tempo;
    }
    m_updateUI.store(true);

  });
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::hardwareIO()
{
  unsigned currentDigit = 0;

  while (m_running)
  {
    m_displayPasses.callback(steadyNow(), false);
    if (!m_pwmOn && m_pink->audioCallbacks() >= kCallbacksBeforePwm)
    {
      m_gpio.setAlternateFunction(kPinPwmClock, 5);
      m_gpio.setAlternateFunction(kPinPwmReset, 0);
      m_pwmOn = true;
    }
    readInputs();
    const bool modeBlinking = m_displayState == DisplayState::peers && m_peersPage.switching();
    const bool blinking = modeBlinking || m_displayState == DisplayState::latency
                          || m_displayState == DisplayState::transport;
    if (blinking && steadyNow() - m_blinkAt >= kLedBlink)
    {
      m_blinkAt = steadyNow();
      m_blinkOn = !m_blinkOn;
      if (modeBlinking)
      {
        m_updateUI.store(true);
      }
      else
      {
        setLed(m_displayState == DisplayState::latency ? Led::length : Led::ppqn, m_blinkOn);
      }
    }
    if (m_peersPage.update(steadyNow()))
    {
      m_updateUI.store(true);
    }
    if (m_powerOffFailed.exchange(false))
    {
      m_peersPage.requestFailed();
      m_updateUI.store(true);
    }
    const auto switched = m_modeSwitch.take();
    if (switched == ModeSwitch::Result::succeeded || switched == ModeSwitch::Result::failed)
    {
      m_peersPage.switchEnded(switched == ModeSwitch::Result::succeeded, steadyNow());
      readNetworkMode();
      m_updateUI.store(true);
    }
    if (m_updateUI.exchange(false))
    {
      updateUI();
    }
    std::string displayString;
    bool showDot = false;
    unsigned dotDigit = 0;
    {
      std::lock_guard<std::mutex> lock(m_mtxDisplay);
      displayString = m_displayString;
      showDot = m_displayShowDot;
      dotDigit = m_displayDotDigit;
    }

    const char digit = currentDigit < displayString.size() ? displayString[currentDigit] : ' ';
    writeToDisplay(m_gpio, currentDigit, digit, showDot && currentDigit == dotDigit);
    currentDigit = (currentDigit + 1) % kDisplayNumDigits;


    std::this_thread::sleep_for(std::chrono::microseconds(kDisplayRefreshPeriodUs));
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::updateUI()
{
  setLed(Led::running, m_engineRunning);

  switch (m_displayState)
  {
    case DisplayState::tempo:
    {
      setLed(Led::tempo, true);
      setLed(Led::length, false);
      setLed(Led::ppqn, false);
      display(m_engineTempo);
      break;
    }
    case DisplayState::length:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, true);
      setLed(Led::ppqn, false);
      display(m_engineLoopLength);
      break;
    }
    case DisplayState::latency:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, m_blinkOn);
      setLed(Led::ppqn, false);
      std::lock_guard<std::mutex> lock(m_mtxDisplay);
      m_displayString = sl::pi::latencyText(m_pink->latency());
      m_displayShowDot = true;
      m_displayDotDigit = 2;
      break;
    }
    case DisplayState::ppqn:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, false);
      setLed(Led::ppqn, true);

      display(m_engineClockMultiplier);
      break;
    }
    case DisplayState::transport:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, false);
      setLed(Led::ppqn, m_blinkOn);
      display(std::string(m_pink->startStopSync() ? "Sync" : "FrEE"));
      break;
    }
    case DisplayState::peers:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, false);
      setLed(Led::ppqn, false);
      using Entry = PeersPage::Entry;
      const Entry shown = m_peersPage.shown();
      if (m_peersPage.requested())
      {
        display(std::string("---"));
      }
      else if (shown == Entry::off)
      {
        display(std::string("OFF"));
      }
      else if (shown == Entry::error)
      {
        display(std::string("Err"));
      }
      else if (shown != Entry::peers)
      {
        displayMode(shown);
      }
      else
      {
        std::stringstream ss;
        ss << m_numPeers << "P";
        display(ss.str());
      }
      break;
    }
    default:
      break;
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::startModeSwitch(ModeSwitch::Mode mode_)
{
  if (!m_modeSwitch.request(mode_))
  {
    m_peersPage.switchEnded(false, steadyNow());
  }
  m_blinkAt = steadyNow();
  m_blinkOn = true;
  m_updateUI.store(true);
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::readNetworkMode()
{
  using Entry = PeersPage::Entry;
  std::ifstream file(kNetworkModeFile);
  std::string mode;
  file >> mode;
  m_networkMode = mode == "ap"                        ? Entry::accessPoint
                  : mode == "known" || mode == "open" ? Entry::knownNetworks
                                                      : Entry::peers;
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::displayMode(PeersPage::Entry entry_)
{
  using Entry = PeersPage::Entry;
  if (m_peersPage.switching() && !m_blinkOn)
  {
    display(std::string());
    return;
  }
  display(std::string(entry_ == Entry::accessPoint ? "AP" : "nEt"));
  std::lock_guard<std::mutex> lock(m_mtxDisplay);
  m_displayShowDot = entry_ == m_networkMode;
  m_displayDotDigit = kModeDotDigit;
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::setLed(Led led_, bool state_)
{
  switch (led_)
  {
    case Led::tempo:
    {
      m_gpio.set(kPinLedTempo, state_);
      break;
    }
    case Led::length:
    {
      m_gpio.set(kPinLedLength, state_);
      break;
    }
    case Led::ppqn:
    {
      m_gpio.set(kPinLedPPQN, state_);
      break;
    }
    case Led::running:
    {
      m_gpio.set(kPinLedRunning, state_);
      break;
    }
    default:
    {
      break;
    }
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::readInputs()
{
  const auto now = steadyNow();

  bool high[std::size(kInputs)];
  m_gpio.get(kInputs, high, std::size(kInputs));

  // The buttons close to ground; the pull-ups hold them high when open.
  if (m_runButton.sample(!high[0], now))
  {
    runButtonPressed();
  }
  if (m_encoderButton.sample(!high[1], now))
  {
    encoderButtonPressed();
  }

  const int step = m_encoder.sample(high[2], high[3]);
  if (step != 0)
  {
    m_lastTurnSpeed = m_turnSpeed.detent(step > 0, now);
    encoderChanged(step > 0, m_encoderButton.pressed());
  }
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
