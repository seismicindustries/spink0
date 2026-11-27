/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include "DacTimeFilter.h"
#include "DropoutCounter.h"
#include "Engine.h"
#include "StartDiagnostics.h"

#include <atomic>
#include <cstdint>

#include <ableton/platforms/Config.hpp>

#include <portaudio.h>
// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

class Audio
{
public:
  Audio(ableton::Link& link);
  ~Audio();
  Engine& engine()
  {
    return m_engine;
  }

  /// Dropouts since the previous call.
  DropoutCounter::Report takeDropouts()
  {
    return m_dropouts.take();
  }

  /// Output time against the clock and the DAC time since the previous call.
  StartDiagnostics::Report takeStartDiagnostics()
  {
    return m_startDiagnostics.take();
  }

  /// Time since the stream was last started. Main thread, as start() and restart().
  std::chrono::microseconds sinceStreamStart() const
  {
    return m_clock.micros() - m_streamStart;
  }

  /// Time since the last callback PortAudio flagged with an underflow, or since the first
  /// callback when there was none.
  std::chrono::microseconds sinceUnderflow() const;

  /// Result of moving the stream's callback thread to SCHED_FIFO: 0, an errno value, or -1
  /// before the stream's first callback.
  int realtimeError() const
  {
    return m_realtimeError.load(std::memory_order_relaxed);
  }

  /// Number of audio callbacks so far; wraps.
  std::uint32_t callbackCount() const
  {
    return m_callbacks.load(std::memory_order_relaxed);
  }

  /// Closes the stream, whatever state PortAudio left it in, and opens and starts a new one.
  /// The DAC time filter starts over, because the sample count no longer runs with the
  /// host clock across the gap. Throws when the new stream cannot be opened or started.
  void restart();

private:
  static int audioCallbackPA(const void* inputBuffer,
    void* outputBuffer,
    unsigned long inNumFrames,
    const PaStreamCallbackTimeInfo* timeInfo,
    PaStreamCallbackFlags statusFlags,
    void* userData);

  void initialize();
  void openStream();
  void closeStream();
  void start();

  DacTimeFilter m_dacTimeFilter;
  ableton::link::platform::Clock m_clock;

  Engine m_engine;
  double m_sampleTime;
  DropoutCounter m_dropouts;
  StartDiagnostics m_startDiagnostics;
  std::chrono::microseconds m_streamStart{0};
  std::atomic<std::uint32_t> m_callbacks{0};
  std::atomic<std::uint32_t> m_callbacksAtUnderflow{0}; ///< m_callbacks at the last underflow
  bool m_realtime{false}; ///< the stream's callback thread has asked for SCHED_FIFO
  std::atomic<int> m_realtimeError{-1};

  PaStream* m_stream{nullptr};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
