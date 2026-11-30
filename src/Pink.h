/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <memory>
#include <mutex>
#include <optional>

#include <ableton/Link.hpp>

#include "Audio.h"
#include "PlayStateFile.h"
#include "SaveDelay.h"
#include "SettingsFile.h"
#include "StartHold.h"

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

class Pink
{
public:
  struct ClockMultiplier
  {
    ClockMultiplier(double v, std::string l) : value(v), label(std::move(l))
    {
    }

    double value;
    std::string label;
  };

  using ClockMultipliers = std::vector<ClockMultiplier>;

  Pink(double /*tempo_*/, double /*length_*/, double /*clockMultiplier_*/);

  bool isEnabled() const;
  void setEnabled(bool /*enabled_*/);

  /// Starts or stops the outputs; with start/stop sync, the whole Link session.
  void togglePlay();
  /// The module's play state; with start/stop sync, the session's.
  bool isPlaying();

  /// Link's start/stop sync (`Sync` on the transport page), kept in the settings file.
  /// Switched on, the module takes the session's play state; switched off, it stops, and
  /// run starts it on its own again.
  bool startStopSync();
  void setStartStopSync(bool /*enabled_*/);

  /// The latency set on the latency page, kept in the settings file and held within the
  /// page's range; see Engine::setCalibrationLatency.
  std::chrono::microseconds latency();
  void setLatency(std::chrono::microseconds /*latency_*/);

  /// Writes the settings file SaveDelay::k_delay after the last change, or with @p atExit_ at
  /// once when a change is pending. Main loop: the write syncs to the SD card, which would
  /// stall the display thread that changes the settings. Returns the settings written;
  /// nothing when none was due or the write failed.
  std::optional<SettingsFile::Settings> saveChangedSettings(bool atExit_ = false);

  /// The settings file's directory; empty outside systemd.
  const std::string& settingsDirectory() const
  {
    return m_settingsFile.directory();
  }

  /// Asks systemd to power the Pi off, without waiting; systemd then stops pinkd. False when
  /// the request failed. Only on Linux: elsewhere it does nothing and returns false.
  bool powerOff();

  double tempo();
  void setTempo(double /*tempo_*/);

  double loopLength();
  void setLoopLength(double /*loopLength_*/);

  std::size_t numClockMultipliers() const;
  std::size_t clockMultiplierIndex() const;
  const std::string& clockMultiplierLabel() const;
  const std::string& clockMultiplierLabel(std::size_t /*index_*/) const;
  void setClockMultiplierIndex(std::size_t /*index_*/);

  std::size_t numPeers() const;

  /// Audio dropouts since the previous call.
  DropoutCounter::Report takeAudioDropouts();

  /// See Audio::callbackCount().
  std::uint32_t audioCallbacks() const;

  /// See Audio::restart(). The play state is kept.
  void restartAudio();

  /// See StartDiagnostics.
  StartDiagnostics::Report takeStartDiagnostics();

  /// Releases the outputs held at a stream start once the start has settled (see
  /// StartHold). Main loop, every few ms; true when it released them.
  bool updateOutputHold();

  /// Time since the audio stream was last started.
  std::chrono::microseconds sinceAudioStart() const;

  /// See Audio::realtimeError().
  int audioRealtimeError() const;

  /// See Engine::takeTimingReport().
  TimingDiagnostics::Report takeTimingReport();

  class Listener
  {
  public:
    using Id = std::string;

    Listener();
    virtual ~Listener() = default;
    const Id& pinkListenerId() const
    {
      return m_id;
    }
    virtual void statusChanged(bool /*enabled_*/) = 0;
    virtual void tempoChanged(double /*t_*/) = 0;
    virtual void loopLengthChanged(double /*l_*/) = 0;
    virtual void numPeersChanged(std::size_t /*n_*/) = 0;
    virtual void runStatusChanged(bool /*playing_*/) = 0;
    virtual void clockMultiplierChanged(const std::string& /*cm_*/) = 0;

  private:
    Id m_id;
  };

  using Listeners = std::map<Listener::Id, Listener*>;

  void addListener(const Listener::Id /*id_*/, Listener* /*l_*/);
  void removeListener(const Listener::Id /*id_*/);

private:
  /// Tells the listeners the session's tempo. Link's tempo callback calls it: the tempo
  /// is the session's already, so it does not go to the Engine again.
  void tempoChanged(double tempo_);
  void setNumPeers(std::size_t numPeers_);
  /// Tells the listeners the session's play state; Link's start/stop callback calls it.
  void startStopChanged(bool playing_);
  void notifyRunStatus(bool playing_);

  unsigned m_defaultClockMultiplier;
  unsigned m_currentClockMultiplier;

  std::mutex m_mtxRunning;

  ableton::Link m_link;
  Audio m_audio;
  PlayStateFile m_playState;
  SettingsFile m_settingsFile;
  SettingsFile::Settings m_settings; ///< under m_mtxRunning
  SaveDelay m_saveDelay;             ///< under m_mtxRunning
  StartHold m_startHold;

  Listeners m_listeners;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
