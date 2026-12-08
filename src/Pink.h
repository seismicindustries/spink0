/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <ableton/Link.hpp>

#include "Audio.h"
#include "MidiOut.h"
#include "Settings.h"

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

  //! Starts with the saved settings (tempo, loop length, clock multiplier, offsets, start/stop
  //! sync). An unknown clock multiplier label falls back to "1".
  explicit Pink(const Settings& /*settings_*/);

  bool isEnabled() const;
  void setEnabled(bool /*enabled_*/);

  void togglePlay();
  bool isPlaying() const;

  double tempo() const;
  //! Request a new session tempo (user action). Do not call this from Link's tempo callback.
  void setTempo(double /*tempo_*/);

  double loopLength() const;
  void setLoopLength(double /*loopLength_*/);

  std::size_t numClockMultipliers() const;
  std::size_t clockMultiplierIndex() const;
  const std::string& clockMultiplierLabel() const;
  const std::string& clockMultiplierLabel(std::size_t /*index_*/) const;
  void setClockMultiplierIndex(std::size_t /*index_*/);

  std::size_t numPeers() const;

  //! Offsets of the analog outputs (clock + reset) and of MIDI out against the Link timeline, in
  //! ms: positive = later, negative = earlier. Clamped to +-kMaxOffsetMs, in kOffsetStepMs steps.
  static constexpr double kMaxOffsetMs{99.};
  static constexpr double kOffsetStepMs{0.5};
  double analogOffsetMs() const;
  void setAnalogOffsetMs(double /*offsetMs_*/);
  double midiOffsetMs() const;
  void setMidiOffsetMs(double /*offsetMs_*/);

  //! Writes the settings to disk now. Returns false if that failed.
  bool saveSettings();

  //! Writes the settings if something changed and nothing else has changed for a while (so
  //! turning the encoder does not write on every step). waitForIdle_ false: right away (on exit).
  //! Returns false if writing failed.
  bool saveSettingsIfChanged(bool waitForIdle_ = true);

  //! Monitoring only (see Engine::Diagnostics).
  Engine::Diagnostics diagnostics() const;

  //! Audio device and stream parameters, for the log.
  const std::string& audioDescription() const
  {
    return m_audio.description();
  }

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
  // Link callbacks, invoked on a Link-managed thread.
  void onLinkTempoChanged(double tempo_);
  void onLinkNumPeersChanged(std::size_t numPeers_);
  void onLinkStartStopChanged(bool isPlaying_);

  //! Tells the listeners about a new run state, once (our own start/stop is reported right away
  //! and again by Link's start/stop callback).
  void notifyRunStatus(bool playing_);

  void markSettingsChanged();

  void notifyListeners(const std::function<void(Listener&)>& fn_);

  unsigned m_defaultClockMultiplier;
  std::atomic<unsigned> m_currentClockMultiplier;

  std::mutex m_mtxRunning;
  std::mutex m_mtxListeners;
  std::mutex m_mtxRunStatus;
  int m_notifiedPlaying{-1}; // -1: not reported yet

  // Settings (guarded by m_mtxSettings)
  std::mutex m_mtxSettings;
  bool m_startStopSync;
  bool m_settingsChanged{false};
  std::chrono::steady_clock::time_point m_settingsChangedAt{};
  std::atomic<double> m_userTempo; // last tempo set on the module (saved, not the session's)

  ableton::Link m_link;
  Audio m_audio;
  MidiOut m_midiOut; // after m_audio: needs its engine, and is destroyed before it

  Listeners m_listeners;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
