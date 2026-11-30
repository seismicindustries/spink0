/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "Pink.h"

#include <cstdlib>
#include <iostream>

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

  for (int i = 0; i < length_; ++i)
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

Pink::Pink(double tempo_, double length_, double clockMultiplier_)
  : m_link(tempo_)
  , m_audio(m_link)
  , m_playState(PlayStateFile::fromEnvironment())
  , m_settingsFile(SettingsFile::fromEnvironment())
  , m_settings(m_settingsFile.load())
{
  for (unsigned i = 0; i < k_clockMultipliers.size(); ++i)
  {
    if (k_clockMultipliers[i].value == 1.)
    {
      m_defaultClockMultiplier = i;
    }
  }
  m_currentClockMultiplier = m_defaultClockMultiplier;

  if (clockMultiplier_ > 0.)
  {
    for (unsigned i = 0; i < k_clockMultipliers.size(); ++i)
    {
      if (k_clockMultipliers[i].value == clockMultiplier_)
      {
        m_currentClockMultiplier = i;
      }
    }
  }
  using namespace std::placeholders;

  m_link.setTempoCallback(std::bind(&Pink::tempoChanged, this, _1));

  m_link.setNumPeersCallback(std::bind(&Pink::setNumPeers, this, _1));

  m_link.setStartStopCallback(std::bind(&Pink::startStopChanged, this, _1));
  m_link.enableStartStopSync(m_settings.startStopSync);
  m_audio.engine().setStartStopSync(m_settings.startStopSync);
  m_audio.engine().setCalibrationLatency(m_settings.latency);

  m_link.enable(true);

  setTempo(tempo_);
  setLoopLength(length_);

  m_audio.engine().setClockMultiplier(k_clockMultipliers[m_currentClockMultiplier].value);

  // With start/stop sync the session's play state decides, after the hold.
  if (!m_settings.startStopSync && m_playState.load())
  {
    m_audio.engine().startPlaying();
  }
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

  for (const auto& l : m_listeners)
  {
    auto listener = l.second;
    if (listener == nullptr)
    {
      continue;
    }

    listener->statusChanged(m_link.isEnabled());
    if (!m_link.isEnabled() && m_audio.engine().isPlaying())
    {
      m_audio.engine().stopPlaying();
      m_playState.save(false);
      listener->runStatusChanged(m_audio.engine().isPlaying());
    }
  }
}

// -------------------------------------------------------------------------------------------------

bool Pink::powerOff()
{
#ifdef __linux__
  return std::system("systemctl --no-block poweroff") == 0;
#else
  return false;
#endif
}

// -------------------------------------------------------------------------------------------------

void Pink::togglePlay()
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  if (!m_link.isEnabled())
  {
    return;
  }
  if (m_settings.startStopSync)
  {
    // The listeners hear of it through Link's start/stop callback.
    auto session = m_link.captureAppSessionState();
    session.setIsPlayingAndRequestBeatAtTime(!session.isPlaying(),
      m_audio.engine().syncStartTime(m_link.clock().micros()),
      0.,
      m_audio.engine().quantum());
    m_link.commitAppSessionState(session);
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
  m_playState.save(!playing);

  for (const auto& l : m_listeners)
  {
    auto listener = l.second;
    if (listener == nullptr)
    {
      continue;
    }
    listener->runStatusChanged(!playing);
  }
}

// -------------------------------------------------------------------------------------------------

bool Pink::isPlaying()
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  return m_settings.startStopSync ? m_link.captureAppSessionState().isPlaying()
                                  : m_audio.engine().isPlaying();
}

// -------------------------------------------------------------------------------------------------

bool Pink::startStopSync()
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  return m_settings.startStopSync;
}

// -------------------------------------------------------------------------------------------------

void Pink::setStartStopSync(bool enabled_)
{
  bool playing = false;
  {
    std::lock_guard<std::mutex> lock(m_mtxRunning);
    if (enabled_ == m_settings.startStopSync)
    {
      return;
    }
    m_settings.startStopSync = enabled_;
    m_saveDelay.changed(SaveDelay::Clock::now());
    m_audio.engine().stopPlaying(); // the module's own play state
    m_playState.save(false);
    m_link.enableStartStopSync(enabled_);
    m_audio.engine().setStartStopSync(enabled_);
    playing = enabled_ && m_link.captureAppSessionState().isPlaying();
  }
  notifyRunStatus(playing);
}

// -------------------------------------------------------------------------------------------------

std::chrono::microseconds Pink::latency()
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  return m_settings.latency;
}

// -------------------------------------------------------------------------------------------------

void Pink::setLatency(std::chrono::microseconds latency_)
{
  std::lock_guard<std::mutex> lock(m_mtxRunning);
  const auto latency = SettingsFile::limitLatency(latency_);
  if (latency == m_settings.latency)
  {
    return;
  }
  m_settings.latency = latency;
  m_saveDelay.changed(SaveDelay::Clock::now());
  m_audio.engine().setCalibrationLatency(latency);
}

// -------------------------------------------------------------------------------------------------

std::optional<SettingsFile::Settings> Pink::saveChangedSettings(const bool atExit_)
{
  SettingsFile::Settings settings;
  {
    std::lock_guard<std::mutex> lock(m_mtxRunning);
    const bool due =
      atExit_ ? m_saveDelay.pending() : m_saveDelay.due(SaveDelay::Clock::now());
    if (!due)
    {
      return std::nullopt;
    }
    m_saveDelay.saved();
    settings = m_settings;
  }
  if (!m_settingsFile.save(settings))
  {
    std::cerr << "pinkd: the settings were not saved; trying again" << std::endl;
    std::lock_guard<std::mutex> lock(m_mtxRunning);
    m_saveDelay.changed(SaveDelay::Clock::now()); // a failed write is tried again
    return std::nullopt;
  }
  return settings;
}

// -------------------------------------------------------------------------------------------------

void Pink::startStopChanged(bool playing_)
{
  if (startStopSync())
  {
    notifyRunStatus(playing_);
  }
}

// -------------------------------------------------------------------------------------------------

void Pink::notifyRunStatus(bool playing_)
{
  for (const auto& l : m_listeners)
  {
    if (l.second != nullptr)
    {
      l.second->runStatusChanged(playing_);
    }
  }
}

// -------------------------------------------------------------------------------------------------

DropoutCounter::Report Pink::takeAudioDropouts()
{
  return m_audio.takeDropouts();
}

// -------------------------------------------------------------------------------------------------

std::uint32_t Pink::audioCallbacks() const
{
  return m_audio.callbackCount();
}

// -------------------------------------------------------------------------------------------------

void Pink::restartAudio()
{
  m_audio.restart();
}

// -------------------------------------------------------------------------------------------------

StartDiagnostics::Report Pink::takeStartDiagnostics()
{
  return m_audio.takeStartDiagnostics();
}

// -------------------------------------------------------------------------------------------------

bool Pink::updateOutputHold()
{
  if (!m_startHold.release(
        m_audio.sinceStreamStart(), m_audio.sinceUnderflow(), m_link.numPeers()))
  {
    return false;
  }
  m_audio.engine().releaseOutputs();
  return true;
}

// -------------------------------------------------------------------------------------------------

std::chrono::microseconds Pink::sinceAudioStart() const
{
  return m_audio.sinceStreamStart();
}

// -------------------------------------------------------------------------------------------------

int Pink::audioRealtimeError() const
{
  return m_audio.realtimeError();
}

// -------------------------------------------------------------------------------------------------

TimingDiagnostics::Report Pink::takeTimingReport()
{
  return m_audio.engine().takeTimingReport();
}

// -------------------------------------------------------------------------------------------------

double Pink::tempo()
{
  return m_audio.engine().tempo();
}

// -------------------------------------------------------------------------------------------------

void Pink::setTempo(double tempo_)
{
  m_audio.engine().setTempo(tempo_);
  tempoChanged(tempo_);
}

// -------------------------------------------------------------------------------------------------

void Pink::tempoChanged(double tempo_)
{
  for (const auto& l : m_listeners)
  {
    auto listener = l.second;
    if (listener == nullptr)
    {
      continue;
    }
    listener->tempoChanged(tempo_);
  }
}

// -------------------------------------------------------------------------------------------------

void Pink::setNumPeers(std::size_t numPeers_)
{
  for (const auto& l : m_listeners)
  {
    auto listener = l.second;
    if (listener == nullptr)
    {
      continue;
    }
    listener->numPeersChanged(numPeers_);
  }
}

// -------------------------------------------------------------------------------------------------

double Pink::loopLength()
{
  return m_audio.engine().quantum();
}

// -------------------------------------------------------------------------------------------------

void Pink::setLoopLength(double length_)
{
  m_audio.engine().setQuantum(length_);

  for (const auto& l : m_listeners)
  {
    auto listener = l.second;
    if (listener == nullptr)
    {
      continue;
    }
    listener->loopLengthChanged(length_);
  }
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
    m_currentClockMultiplier = index_;
    m_audio.engine().setClockMultiplier(k_clockMultipliers[m_currentClockMultiplier].value);
    for (const auto& l : m_listeners)
    {
      auto listener = l.second;
      if (listener == nullptr)
      {
        continue;
      }
      listener->clockMultiplierChanged(k_clockMultipliers[m_currentClockMultiplier].label);
    }
  }
}

// -------------------------------------------------------------------------------------------------

std::size_t Pink::numPeers() const
{
  return m_link.numPeers();
}

// -------------------------------------------------------------------------------------------------

Pink::Listener::Listener() : m_id(randomId(kListenerIdLength))
{
}

// -------------------------------------------------------------------------------------------------

void Pink::addListener(const Listener::Id id_, Listener* l_)
{
  m_listeners[id_] = l_;
}

// -------------------------------------------------------------------------------------------------

void Pink::removeListener(const Listener::Id id_)
{
  m_listeners.erase(id_);
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
