/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include "DropoutCounter.h"
#include "Engine.h"

#include <atomic>
#include <cstdint>

#include <ableton/platforms/Config.hpp>
#include <ableton/link/HostTimeFilter.hpp>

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

  /// Number of audio callbacks so far; wraps.
  std::uint32_t callbackCount() const
  {
    return m_callbacks.load(std::memory_order_relaxed);
  }

  /// Closes the stream, whatever state PortAudio left it in, and opens and starts a new one.
  /// The host time filter starts over, because the sample count no longer runs with the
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

  ableton::link::HostTimeFilter<ableton::link::platform::Clock> m_hostTimeFilter;
  ableton::link::platform::Clock m_clock;

  Engine m_engine;
  double m_sampleTime;
  DropoutCounter m_dropouts;
  std::atomic<std::uint32_t> m_callbacks{0};

  PaStream* m_stream{nullptr};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
