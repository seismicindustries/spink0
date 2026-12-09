/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "Pink.h"

#include <algorithm>
#include <cmath>

#include "Settings.h"

// -------------------------------------------------------------------------------------------------

namespace
{

// -------------------------------------------------------------------------------------------------

static sl::pi::Pink::ClockMultipliers k_clockMultipliers{{1 / 64., "1/64"},
  {1 / 32., "1/32"},
  {1 / 16., "1/16"},
  {1 / 8., "1/8"},
  {1 / 4., "1/4"},
  {1 / 3., "1/3"},
  {1 / 2., "1/2"},
  {1., "1"},
  {2., "2"},
  {3., "3"},
  {4., "4"},
  {5., "5"},
  {6., "6"},
  {7., "7"},
  {8., "8"},
  {9., "9"},
  {10., "10"},
  {11., "11"},
  {12., "12"},
  {13., "13"},
  {14., "14"},
  {15., "15"},
  {16., "16"},
  {24., "24"},
  {32., "32"},
  {48., "48"},
  {64., "64"},
  {128., "128"}};

// -------------------------------------------------------------------------------------------------

const std::size_t kListenerIdLength{16};
const std::string kEmptyString = "";

// -------------------------------------------------------------------------------------------------

std::string randomId(std::size_t length_)
{
  static const char characters[] = "0123456789"
                                   "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                   "abcdefghijklmnopqrstuvwxyz";

  std::string id;

  for (std::size_t i = 0; i < length_; ++i)
  {
    id += characters[rand() % (sizeof(characters) - 1)];
  }

  return id;
}

// -------------------------------------------------------------------------------------------------

} // namespace

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

Pink::Pink(const Settings& settings_)
  : m_defaultClockMultiplier(0)
  , m_currentClockMultiplier(0)
  , m_startStopSync(settings_.startStopSync)
  , m_userTempo(settings_.tempo)
  , m_link(settings_.tempo)
  , m_audio(m_link)
  , m_midiOut(m_link, m_audio.engine())
{
  for (unsigned i = 0; i < k_clockMultipliers.size(); ++i)
  {
    if (k_clockMultipliers[i].value == 1.)
    {
      m_defaultClockMultiplier = i;
    }
  }
  m_currentClockMultiplier = m_defaultClockMultiplier;
  for (unsigned i = 0; i < k_clockMultipliers.size(); ++i)
  {
    if (k_clockMultipliers[i].label == settings_.clockMultiplier)
    {
      m_currentClockMultiplier = i;
    }
  }

  using namespace std::placeholders;

  // The tempo callback only reports remote changes to the UIs. It used to call setTempo(), which
  // re-committed every remote tempo change as our own and echoed it back into the session.
  m_link.setTempoCallback(std::bind(&Pink::onLinkTempoChanged, this, _1));

  m_link.setNumPeersCallback(std::bind(&Pink::onLinkNumPeersChanged, this, _1));

  // Start/stop sync: the run button starts and stops the whole session, and other peers (e.g.
  // Live's play button) start and stop spink. The callback reports both.
  m_link.setStartStopCallback(std::bind(&Pink::onLinkStartStopChanged, this, _1));
  m_link.enableStartStopSync(m_startStopSync);

  m_link.enable(true);

  // No setTempo() here: m_link was constructed with the saved tempo as the initial tempo already,
  // and re-requesting it would push it onto a session we are just joining.
  setLoopLength(settings_.loopLength);

  m_audio.engine().setClockMultiplier(k_clockMultipliers[m_currentClockMultiplier].value);

  setAnalogOffsetMs(settings_.analogOffsetMs);
  setMidiOffsetMs(settings_.midiOffsetMs);

  std::lock_guard<std::mutex> lock(m_mtxSettings);
  m_settingsChanged = false; // nothing new to save yet
}

// -------------------------------------------------------------------------------------------------

bool Pink::isEnabled() const
{
  return m_link.isEnabled();
}

// -------------------------------------------------------------------------------------------------

void Pink::setEnabled(bool enabled_)
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  m_link.enable(enabled_);

  const bool enabled = m_link.isEnabled();
  bool stopped = false;
  if (!enabled && m_audio.engine().isPlaying())
  {
    m_audio.engine().stopPlaying();
    stopped = true;
  }

  notifyListeners([&](Listener& l) { l.statusChanged(enabled); });
  if (stopped)
  {
    notifyRunStatus(false);
  }
}

// -------------------------------------------------------------------------------------------------

void Pink::togglePlay()
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  if (!m_link.isEnabled())
  {
    return;
  }
  
  bool playing = m_audio.engine().isPlaying();
  if (playing)
  {
    m_audio.engine().stopPlaying();
  }
  else
  {
    m_audio.engine().startPlaying();
  }

  notifyRunStatus(!playing);
}

// -------------------------------------------------------------------------------------------------

bool Pink::isPlaying() const
{
  return m_audio.engine().isPlaying();
}

// -------------------------------------------------------------------------------------------------

double Pink::tempo() const
{
  return m_audio.engine().tempo();
}

// -------------------------------------------------------------------------------------------------

void Pink::setTempo(double tempo_)
{
  m_audio.engine().setTempo(tempo_);
  m_userTempo = tempo_;
  markSettingsChanged();
  notifyListeners([&](Listener& l) { l.tempoChanged(tempo_); });
}

// -------------------------------------------------------------------------------------------------

void Pink::onLinkTempoChanged(double tempo_)
{
  notifyListeners([&](Listener& l) { l.tempoChanged(tempo_); });
}

// -------------------------------------------------------------------------------------------------

void Pink::onLinkNumPeersChanged(std::size_t numPeers_)
{
  notifyListeners([&](Listener& l) { l.numPeersChanged(numPeers_); });
}

// -------------------------------------------------------------------------------------------------

void Pink::onLinkStartStopChanged(bool isPlaying_)
{
  notifyRunStatus(isPlaying_);
}

// -------------------------------------------------------------------------------------------------

void Pink::notifyRunStatus(bool playing_)
{
  std::lock_guard<std::mutex> lock(m_mtxRunStatus);
  const int playing = playing_ ? 1 : 0;
  if (playing == m_notifiedPlaying)
  {
    return;
  }
  m_notifiedPlaying = playing;
  notifyListeners([&](Listener& l) { l.runStatusChanged(playing_); });
}

// -------------------------------------------------------------------------------------------------

void Pink::notifyListeners(const std::function<void(Listener&)>& fn_)
{
  // Listeners are called from several threads (Link, GPIO interrupts, web socket). They must not
  // call addListener()/removeListener() from inside a callback.
  std::lock_guard<std::mutex> lock(m_mtxListeners);
  for (const auto& l : m_listeners)
  {
    if (l.second != nullptr)
    {
      fn_(*l.second);
    }
  }
}

// -------------------------------------------------------------------------------------------------

double Pink::loopLength() const
{
  return m_audio.engine().quantum();
}

// -------------------------------------------------------------------------------------------------

void Pink::setLoopLength(double length_)
{
  m_audio.engine().setQuantum(length_);
  markSettingsChanged();
  notifyListeners([&](Listener& l) { l.loopLengthChanged(length_); });
}

// -------------------------------------------------------------------------------------------------

std::size_t Pink::numClockMultipliers() const
{
  return k_clockMultipliers.size();
}

// -------------------------------------------------------------------------------------------------

std::size_t Pink::clockMultiplierIndex() const
{
  return m_currentClockMultiplier;
}

// -------------------------------------------------------------------------------------------------

const std::string& Pink::clockMultiplierLabel() const
{
  return k_clockMultipliers[m_currentClockMultiplier].label;
}

// -------------------------------------------------------------------------------------------------

const std::string& Pink::clockMultiplierLabel(std::size_t index_) const
{
  if (index_ < k_clockMultipliers.size())
  {
    return k_clockMultipliers[index_].label;
  }
  return kEmptyString;
}

// -------------------------------------------------------------------------------------------------

void Pink::setClockMultiplierIndex(std::size_t index_)
{
  if (index_ < k_clockMultipliers.size())
  {
    m_currentClockMultiplier = static_cast<unsigned>(index_);
    m_audio.engine().setClockMultiplier(k_clockMultipliers[index_].value);
    markSettingsChanged();
    const auto& label = k_clockMultipliers[index_].label;
    notifyListeners([&](Listener& l) { l.clockMultiplierChanged(label); });
  }
}

// -------------------------------------------------------------------------------------------------

std::size_t Pink::numPeers() const
{
  return m_link.numPeers();
}

// -------------------------------------------------------------------------------------------------

namespace
{
double clampOffsetMs(double offsetMs_)
{
  const auto steps = std::round(offsetMs_ / Pink::kOffsetStepMs);
  return std::max(-Pink::kMaxOffsetMs, std::min(Pink::kMaxOffsetMs, steps * Pink::kOffsetStepMs));
}

std::chrono::microseconds toMicros(double ms_)
{
  return std::chrono::microseconds(std::llround(ms_ * 1000.));
}
} // namespace

double Pink::analogOffsetMs() const
{
  return m_audio.engine().analogOffset().count() / 1000.;
}

void Pink::setAnalogOffsetMs(double offsetMs_)
{
  m_audio.engine().setAnalogOffset(toMicros(clampOffsetMs(offsetMs_)));
  markSettingsChanged();
}

double Pink::midiOffsetMs() const
{
  return m_audio.engine().midiOffset().count() / 1000.;
}

void Pink::setMidiOffsetMs(double offsetMs_)
{
  m_audio.engine().setMidiOffset(toMicros(clampOffsetMs(offsetMs_)));
  markSettingsChanged();
}

namespace
{
//! Writes this long after the last change, so turning the encoder does not write on every step.
const auto kSettingsSaveDelay = std::chrono::seconds(2);
} // namespace

void Pink::markSettingsChanged()
{
  std::lock_guard<std::mutex> lock(m_mtxSettings);
  m_settingsChanged = true;
  m_settingsChangedAt = std::chrono::steady_clock::now();
}

bool Pink::saveSettings()
{
  // Held while reading and writing: a change made meanwhile marks the settings changed again
  // (after this) and is saved next time; two saves never write the file at once.
  std::lock_guard<std::mutex> lock(m_mtxSettings);
  m_settingsChanged = false;

  Settings settings;
  settings.tempo = m_userTempo;
  settings.loopLength = loopLength();
  settings.clockMultiplier = clockMultiplierLabel();
  settings.analogOffsetMs = analogOffsetMs();
  settings.midiOffsetMs = midiOffsetMs();
  settings.startStopSync = m_startStopSync;
  return settings.save();
}

bool Pink::saveSettingsIfChanged(bool waitForIdle_)
{
  {
    std::lock_guard<std::mutex> lock(m_mtxSettings);
    if (!m_settingsChanged
        || (waitForIdle_
            && std::chrono::steady_clock::now() - m_settingsChangedAt < kSettingsSaveDelay))
    {
      return true;
    }
  }
  return saveSettings();
}

// -------------------------------------------------------------------------------------------------

Engine::Diagnostics Pink::diagnostics() const
{
  return m_audio.engine().diagnostics();
}

// -------------------------------------------------------------------------------------------------

Pink::Listener::Listener() : m_id(randomId(kListenerIdLength))
{
}

// -------------------------------------------------------------------------------------------------

void Pink::addListener(const Listener::Id id_, Listener* l_)
{
  std::lock_guard<std::mutex> lock(m_mtxListeners);
  m_listeners[id_] = l_;
}

// -------------------------------------------------------------------------------------------------

void Pink::removeListener(const Listener::Id id_)
{
  std::lock_guard<std::mutex> lock(m_mtxListeners);
  m_listeners.erase(id_);
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
