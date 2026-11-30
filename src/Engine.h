/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include "OffsetFilter.h"
#include "TimingDiagnostics.h"

#include <ableton/Link.hpp>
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

  Engine(ableton::Link& link);
  void startPlaying();
  void stopPlaying();
  bool isPlaying() const;

  /// With Link's start/stop sync, the session's play state decides instead of startPlaying()
  /// and stopPlaying(): a sample plays when the session plays at its time, and after a start
  /// the outputs open at the first loop start at or after the session's start time, the first
  /// pulse with its reset. Main thread; the audio thread takes it with its next buffer.
  void setStartStopSync(bool enabled);

  /// The time a start requested at @p now should take, with start/stop sync: ahead of the
  /// samples the audio thread renders next, so that the start's beat 0 is not missed.
  std::chrono::microseconds syncStartTime(std::chrono::microseconds now) const;

  /// The latency set on the latency page: each sample renders the beat of its output time
  /// plus this latency, so that a larger latency moves the pulses earlier. It makes up for
  /// the path after the DAC, which the stream's output latency does not hold. Main thread;
  /// the audio thread takes it with its next buffer.
  void setCalibrationLatency(std::chrono::microseconds latency);

  /// @name Output hold
  ///
  /// While held, both outputs stay at their idle level; the pulse and loop counts go on.
  /// Released, the outputs open at the next loop start, so that the first pulse out comes
  /// with its reset. Main thread; the audio thread takes it with its next buffer.
  /// @{
  void holdOutputs();
  void releaseOutputs();
  /// @}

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

  const AudioBuffer& bufferClock() const;
  const AudioBuffer& bufferReset() const;

  void process(const std::chrono::microseconds hostTime, std::size_t numSamples);

  /// Timing of the rendered clock since the previous call; see TimingDiagnostics.
  TimingDiagnostics::Report takeTimingReport()
  {
    auto report = m_timing.take();
    report.largestOffsetJumpUs = m_offsetFilter.takeLargestJumpUs();
    return report;
  }

private:
  struct Data
  {
    double requestedTempo;
    bool resetBeatTime;
    bool isPlaying;
    double quantum;
    bool holdOutputs;
    bool startStopSync;
    std::chrono::microseconds calibrationLatency;
  };

  Data pullEngineData();
  void renderMetronomeIntoBuffer(ableton::Link::SessionState sessionState,
    double quantum,
    std::chrono::microseconds beginHostTime,
    std::size_t numSamples);

  /// @name Pulse and loop starts
  ///
  /// A pulse starts where the pulse index of the beat (whole pulse periods since beat 0)
  /// passes the index of the last pulse started; the same for the loop index and the reset.
  /// The index of the last start is kept across buffers, so that a start between two
  /// buffers is kept when the second buffer's host time comes late. The host time filter
  /// jitters by about ±130 µs a buffer, more than one sample.
  /// @{

  /// No start yet: the first sample takes the index of the sample before it.
  static constexpr std::int64_t k_noStart = INT64_MIN;

  /// Whether @p index starts a pulse after @p last, which it updates. An index one below
  /// the last is jitter of a buffer's host time; further below, the timeline moved back.
  static bool starts(std::int64_t index, std::int64_t& last);

  std::int64_t m_lastPulse{k_noStart};
  std::int64_t m_lastLoop{k_noStart};

  /// The pulse period and loop length, in beats, that the indices above count in. A new
  /// clock rate or loop length changes the scale of the index, and the count starts again.
  double m_lastPulseWrapFactor{0.};
  double m_lastQuantum{0.};
  /// @}

  ableton::Link& m_link;
  double m_sampleRate;
  Latency m_outputLatency;
  std::vector<double> m_bufferClock;
  std::vector<double> m_bufferReset;
  Data m_engineDataShared;
  Data m_engineDataLockFree;
  std::chrono::microseconds m_timeAtLastClick;
  std::chrono::microseconds m_timeAtLastReset;
  /// A pulse ends once and stays ended until the next start: a buffer whose host time comes
  /// early would otherwise move back inside the pulse just ended for a sample or two.
  bool m_inClockPulse{false};
  bool m_inResetPulse{false};
  bool m_holdOutputs{false}; ///< the hold, as the current buffer took it
  bool m_outputsOpen{true};  ///< false from a hold until the next loop start after its release

  /// @name Start/stop sync, audio thread only
  ///
  /// Samples before m_playFrom or from m_playUntil on stay silent, as when stopped.
  /// @{
  bool m_startStopSync{false};  ///< the setting, as the current buffer took it
  bool m_sessionPlaying{false}; ///< the session's play state, as the last buffer saw it
  std::chrono::microseconds m_playFrom{std::chrono::microseconds::min()};
  std::chrono::microseconds m_playUntil{std::chrono::microseconds::max()};
  /// @}
  mutable std::mutex m_engineDataGuard;
  double m_clockMultiplier;

  TimingDiagnostics m_timing;
  std::size_t m_samplesSincePulseStart{0}; ///< 0 until the first pulse start since playing
  double m_periodAtPulseStartUs{0.};       ///< the pulse period when the last pulse started
  bool m_clockHigh{true};                  ///< the clock output of the last sample

  /// @name Smoothing of Link's offset jumps (see OffsetFilter)
  /// @{
  OffsetFilter m_offsetFilter;
  std::chrono::microseconds m_shift{0}; ///< added to host times when rendering
  /// @}
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
