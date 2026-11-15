/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include "Engine.h"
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

private:
  static int audioCallbackPA(const void* inputBuffer,
    void* outputBuffer,
    unsigned long inNumFrames,
    const PaStreamCallbackTimeInfo* timeInfo,
    PaStreamCallbackFlags statusFlags,
    void* userData);

  void initialize();
  void uninitialize();
  void start();
  void stop();

  ableton::link::HostTimeFilter<ableton::link::platform::Clock> m_hostTimeFilter;

  Engine m_engine;
  double m_sampleTime;

  PaStream* m_stream;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
