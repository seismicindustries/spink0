/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <ableton/Link.hpp>
#include <atomic>
#include <cstdint>
#include <mutex>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

class Engine
{
public:
  using Latency = std::chrono::microseconds;
  using AudioBuffer = std::vector<double>;

  //! Counters filled by the audio thread, read (lock-free) by the monitoring loop in main().
  struct Diagnostics
  {
    std::uint32_t underruns;
    std::uint32_t beatJumps;
    std::int32_t lastBeatJumpUs;
  };

  Engine(ableton::Link& link);
  //! Start / stop requests, applied by the audio thread to the Link session state (shared with
  //! the other peers when start/stop sync is enabled).
  void startPlaying();
  void stopPlaying();
  //! Any thread: the play state as last applied by the audio thread (local or from a peer).
  bool isPlaying() const;

  std::size_t bufferSize() const;
  void setBufferSize(std::size_t size);

  double sampleRate() const;
  void setSampleRate(double sampleRate);

  double beatTime() const;
  double tempo() const;
  void setTempo(double tempo);
  double quantum() const;
  void setQuantum(double quantum);
  double clockMultiplier() const;
  void setClockMultiplier(double);

  const Latency& outputLatency() const;
  void setOutputLatency(Latency /*latency_*/);

  //! User offsets against the Link timeline (any thread). Positive: the output comes later,
  //! negative: earlier (to make up for a receiver that reacts late).
  std::chrono::microseconds analogOffset() const;
  void setAnalogOffset(std::chrono::microseconds /*offset_*/);
  std::chrono::microseconds midiOffset() const;
  void setMidiOffset(std::chrono::microseconds /*offset_*/);

  const AudioBuffer& bufferClock() const;
  const AudioBuffer& bufferReset() const;

  //! Audio thread only. numSamples must not exceed bufferSize().
  void process(const std::chrono::microseconds hostTime, std::size_t numSamples);

  //! Audio thread only: the audio backend reported an output underrun.
  void noteUnderrun();

  //! Any thread.
  Diagnostics diagnostics() const;

  //! Any thread. Incremented by the audio thread each time it applies a start (ours or a peer's),
  //! i.e. when beat 0 (the start of the clock outputs) has been placed on the timeline.
  std::uint32_t startGeneration() const;

private:
  struct Data
  {
    double requestedTempo;
    bool requestStart;
    bool requestStop;
    double quantum;
    double clockMultiplier;
  };

  Data pullEngineData();
  void renderMetronomeIntoBuffer(ableton::Link::SessionState sessionState,
    double quantum,
    double clockMultiplier,
    std::chrono::microseconds beginHostTime,
    std::size_t numSamples);

  ableton::Link& m_link;
  double m_sampleRate;
  Latency m_outputLatency;
  std::vector<double> m_bufferClock;
  std::vector<double> m_bufferReset;
  Data m_engineDataShared;
  Data m_engineDataLockFree;
  std::chrono::microseconds m_timeAtLastClick;
  std::chrono::microseconds m_timeAtLastReset;
  double m_phase;
  mutable std::mutex m_engineDataGuard;

  // timeline continuity check (audio thread only)
  double m_samplesProcessed;
  bool m_hasExpectedBeat;
  double m_expectedBeat;
  double m_expectedBeatQuantum;

  std::atomic<std::uint32_t> m_underruns;
  std::atomic<std::uint32_t> m_beatJumps;
  std::atomic<std::int32_t> m_lastBeatJumpUs;
  std::atomic<std::uint32_t> m_startGeneration;
  std::atomic_bool m_isPlaying;

  std::atomic<std::int64_t> m_analogOffsetUs{0};
  std::atomic<std::int64_t> m_midiOffsetUs{0};
  std::chrono::microseconds m_renderedAnalogOffset{0}; // audio thread only
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
