/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "ui/UserInterfacePiZero.h"

#include <chrono>
#include <cmath>
#include <sstream>

#ifdef __arm__
#include <wiringPi.h>
#else
#include <iostream>
#endif

// -------------------------------------------------------------------------------------------------

namespace
{
const unsigned kPinLedLength{9};   // BCM 3
const unsigned kPinLedTempo{28};   // BCM 20(wPI28) instead of 14 (wPI15) - raffi-luki
const unsigned kPinLedPPQN{8};     // BCM 2
const unsigned kPinLedRunning{11}; // BCM 7

const unsigned kPinEncoderA{24};   // BCM 19
const unsigned kPinEncoderB{27};   // BCM 16
const unsigned kPinBtnEncoder{22}; // BCM 6
const unsigned kPinBtnRun{21};     // BCM 5

const unsigned kDisplayRefreshPeriodUs{500};

/// A button must stay open this long before its next press counts; the module's buttons
/// bounce for up to 1 ms on release (measured 2026-11-20).
const std::chrono::microseconds kButtonReleaseSettle{20000};
unsigned kDisplayNumSegments{8};
unsigned kDisplayNumDigits{4};

const unsigned kPinDisplaySegments[] = {10 /*BCM8*/,
  6 /*BCM25*/,
  12 /*BCM10*/,
  0 /*BCM17*/,
  13 /*BCM9*/,
  4 /*BCM23*/,
  7 /*BCM4*/,
  2 /*BCM27*/};
const unsigned kPinDisplayDigits[] = {14 /*BCM11*/, 5 /*BCM24*/, 3 /*BCM22*/, 16 /*BCM15*/};

const unsigned kPinPWM1{1};  // BCM 18
const unsigned kPinPWM2{23}; // BCM 13

const uint8_t kDisplayFontData[] = {
#include "Font7Seg.h"
};

// -------------------------------------------------------------------------------------------------

#ifndef __arm__

#define LOW 0
#define HIGH 1
#define INPUT 0
#define OUTPUT 1
#define PUD_OFF 0
#define PUD_DOWN 1
#define PUD_UP 2

void wiringPiSetup()
{
  std::cout << "wirintPiSetup()" << std::endl;
}

// -------------------------------------------------------------------------------------------------

void digitalWrite(int pin_, int value_)
{
  std::cout << "Pin #" << pin_ << " set to " << (value_ > 0 ? "HIGH" : "LOW") << std::endl;
}

// -------------------------------------------------------------------------------------------------

void pinMode(int pin_, int mode_)
{
  std::cout << "Pin #" << pin_ << " configured as " << (mode_ > 0 ? "OUTPUT" : "INPUT")
            << std::endl;
}

// -------------------------------------------------------------------------------------------------

void pinModeAlt(int pin_, int alt_)
{
  std::cout << "Pin #" << pin_ << " configured as alt function " << alt_ << std::endl;
}

// -------------------------------------------------------------------------------------------------

void pullUpDnControl(int pin_, int cfg_)
{
  if (cfg_ > 0)
  {
    std::cout << "Pin #" << pin_ << " pull-" << (cfg_ == PUD_UP ? "up" : "down") << " enabled"
              << std::endl;
  }
}

// -------------------------------------------------------------------------------------------------

int digitalRead(int /*pin_*/)
{
  return 1; // inputs open; the display thread reads them on every pass
}

// -------------------------------------------------------------------------------------------------

#endif

inline void writeToDisplay(unsigned digit_, char c_, bool dot_)
{
  for (unsigned i = 0; i < kDisplayNumDigits; i++)
  {
// raffimod - low und high vertauschen
//  digitalWrite(kPinDisplayDigits[i], (i == digit_ ? LOW : HIGH));
    digitalWrite(kPinDisplayDigits[i], (i == digit_ ? HIGH : LOW));
  }

  uint8_t charNum = static_cast<uint8_t>(c_);
  if ((charNum != 32 && charNum < 45) || charNum > 90)
  {
    return;
  }

  if (charNum == 32)
  {
    for (unsigned i = 0; i < kDisplayNumSegments; i++)
    {
// raffimod - von LOW auf HIGH umgestellt wegen bubbledisplay replacement ACSA02
//    digitalWrite(kPinDisplaySegments[i], LOW);
      digitalWrite(kPinDisplaySegments[i], HIGH);
    }
  }
  else
  {
    auto charData = kDisplayFontData[charNum - 45] | (dot_ ? 0b10000000 : 0);
    for (unsigned i = 0; i < kDisplayNumSegments; i++)
    {
// raffimod - von LOW auf HIGH umgestellt wegen bubbledisplay replacement ACSA02
//    digitalWrite(kPinDisplaySegments[i], ((charData & (1 << i)) > 0) ? HIGH : LOW);
      digitalWrite(kPinDisplaySegments[i], ((charData & (1 << i)) > 0) ? LOW : HIGH);
    }
  }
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
  , m_runButton(kButtonReleaseSettle)
  , m_encoderButton(kButtonReleaseSettle)
  , m_displayState(DisplayState::tempo)
{
  wiringPiSetup();

  // setup leds
  pinMode(kPinLedTempo, OUTPUT);
  pinMode(kPinLedLength, OUTPUT);
  pinMode(kPinLedPPQN, OUTPUT);
  pinMode(kPinLedRunning, OUTPUT);

  // setup encoder
  pinMode(kPinEncoderA, INPUT);
  pinMode(kPinEncoderB, INPUT);
  pinMode(kPinBtnEncoder, INPUT);
  pullUpDnControl(kPinEncoderA, PUD_UP);
  pullUpDnControl(kPinEncoderB, PUD_UP);
  pullUpDnControl(kPinBtnEncoder, PUD_UP);

  // setup "run" button
  pullUpDnControl(kPinBtnRun, PUD_UP);
  pinMode(kPinBtnRun, INPUT);

  // setup display
  for (unsigned i = 0; i < kDisplayNumSegments; i++)
  {
    pinMode(kPinDisplaySegments[i], OUTPUT);
  }
  for (unsigned i = 0; i < kDisplayNumDigits; i++)
  {
    pinMode(kPinDisplayDigits[i], OUTPUT);
  }

  // setup pwm pins (clock & reset)
  pinModeAlt(kPinPWM1, 2); // ALT5
  pinModeAlt(kPinPWM2, 4); // ALT0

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
  writeToDisplay(kDisplayNumDigits, ' ', false); // no digit selected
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
        auto tempo = m_pink->tempo();
        float step = 0.25 * (clockwise_ ? 1. : -1.);
        tempo += step;
        m_pink->setTempo(tempo);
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
      default:
        break;
    }

  });

  onRunButtonPressed([this]() { m_pink->togglePlay(); });

  onEncoderButtonPressed([this]() {

    if (m_displayState == DisplayState::tempo)
    {
      m_displayState = DisplayState::length;
    }
    else if (m_displayState == DisplayState::length)
    {
      m_displayState = DisplayState::ppqn;
    }
    else if (m_displayState == DisplayState::ppqn)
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
    readInputs();
    if (m_updateUI.exchange(false))
    {
      updateUI();
    }
    std::string displayString;
    bool showDot = false;
    {
      std::lock_guard<std::mutex> lock(m_mtxDisplay);
      displayString = m_displayString;
      showDot = m_displayShowDot;
    }

    const char digit = currentDigit < displayString.size() ? displayString[currentDigit] : ' ';
    writeToDisplay(currentDigit, digit, showDot && currentDigit == 2);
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
    case DisplayState::ppqn:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, false);
      setLed(Led::ppqn, true);

      display(m_engineClockMultiplier);
      break;
    }
    case DisplayState::peers:
    {
      setLed(Led::tempo, false);
      setLed(Led::length, false);
      setLed(Led::ppqn, false);
      std::stringstream ss;
      ss << m_numPeers << "P";
      display(ss.str());
      break;
    }
    default:
      break;
  }
}

// -------------------------------------------------------------------------------------------------

void UserInterfacePiZero::setLed(Led led_, bool state_)
{
  int value = state_ ? HIGH : LOW;
  switch (led_)
  {
    case Led::tempo:
    {
      digitalWrite(kPinLedTempo, value);
      break;
    }
    case Led::length:
    {
      digitalWrite(kPinLedLength, value);
      break;
    }
    case Led::ppqn:
    {
      digitalWrite(kPinLedPPQN, value);
      break;
    }
    case Led::running:
    {
      digitalWrite(kPinLedRunning, value);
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
  using namespace std::chrono;
  const auto now = duration_cast<microseconds>(steady_clock::now().time_since_epoch());

  // The buttons close to ground; the pull-ups hold them high when open.
  if (m_runButton.sample(digitalRead(kPinBtnRun) == LOW, now))
  {
    runButtonPressed();
  }
  if (m_encoderButton.sample(digitalRead(kPinBtnEncoder) == LOW, now))
  {
    encoderButtonPressed();
  }

  const int step
    = m_encoder.sample(digitalRead(kPinEncoderA) == HIGH, digitalRead(kPinEncoderB) == HIGH);
  if (step != 0)
  {
    encoderChanged(step > 0, m_encoderButton.pressed());
  }
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
