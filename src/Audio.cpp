/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "Audio.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <stdexcept>

#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#endif

// -------------------------------------------------------------------------------------------------

namespace
{
#if __APPLE__
const double k_sampleRate{44100.};
#else
const double k_sampleRate{11025.};
#endif
const std::size_t k_bufferSize{256};

/// A callback later than two buffers after the previous one counts as late.
const std::chrono::microseconds k_lateCallback{
  llround(2. * 1e6 * static_cast<double>(k_bufferSize) / k_sampleRate)};

/// SCHED_FIFO priority of the audio callback thread. pinkd's other threads, and a login or
/// journalctl beside pinkd, run at normal priority and could otherwise hold a buffer back past
/// the 70 ms the ALSA buffer holds. 70 is above the kernel's interrupt threads (SCHED_FIFO 50).
const int k_audioPriority{70};

/// Moves the calling thread to SCHED_FIFO at k_audioPriority; returns 0 or an errno value.
int raiseToRealtime()
{
#ifdef __linux__
  sched_param param{};
  param.sched_priority = k_audioPriority;
  return pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
#else
  return ENOTSUP;
#endif
}
}
// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

Audio::Audio(ableton::Link& link)
  : m_engine(link)
  , m_sampleTime(0.)
  , m_dropouts(k_lateCallback)
{
  m_engine.setSampleRate(k_sampleRate);
  m_engine.setBufferSize(k_bufferSize);
  initialize();
  start();

  int numDevices = Pa_GetDeviceCount();

  if (numDevices < 0)
  {
    throw std::runtime_error("ERROR: Pa_CountDevices returned " + std::to_string(numDevices));
  }
}

// -------------------------------------------------------------------------------------------------

Audio::~Audio()
{
  closeStream();
  Pa_Terminate();
}

// -------------------------------------------------------------------------------------------------

// -------------------------------------------------------------------------------------------------

int Audio::audioCallbackPA(const void* /*inputBuffer*/,
  void* outputBuffer,
  unsigned long inNumFrames,
  const PaStreamCallbackTimeInfo* timeInfo,
  PaStreamCallbackFlags statusFlags,
  void* userData)
{
  using namespace std::chrono;
  float* buffer = static_cast<float*>(outputBuffer);
  Audio& platform = *static_cast<Audio*>(userData);
  Engine& engine = platform.m_engine;

  if (!platform.m_realtime) // each stream calls back on a thread of its own
  {
    platform.m_realtime = true;
    platform.m_realtimeError.store(raiseToRealtime(), std::memory_order_relaxed);
  }
  platform.m_callbacks.fetch_add(1, std::memory_order_relaxed);
  const auto now = platform.m_clock.micros();
  const bool underflow = (statusFlags & paOutputUnderflow) != 0;
  platform.m_dropouts.callback(now, underflow);
  if (underflow)
  {
    platform.m_callbacksAtUnderflow.store(
      platform.m_callbacks.load(std::memory_order_relaxed), std::memory_order_relaxed);
    platform.m_dacTimeFilter.reset(); // the frames since play later than the line says
  }

  // PortAudio gives the DAC time on its own clock; its delay counts from this callback.
  const bool hasDacTime = timeInfo != nullptr && timeInfo->currentTime > 0.;
  const auto dacDelay = hasDacTime
    ? microseconds(llround(1e6 * (timeInfo->outputBufferDacTime - timeInfo->currentTime)))
    : engine.outputLatency();
  const auto dacTime = now + dacDelay;
  const auto bufferBeginAtOutput =
    platform.m_dacTimeFilter.outputTime(platform.m_sampleTime, dacTime.count());
  platform.m_sampleTime += inNumFrames;

  platform.m_startDiagnostics.buffer(
    static_cast<std::int32_t>((bufferBeginAtOutput - dacTime).count()),
    hasDacTime ? static_cast<std::int32_t>((dacDelay - engine.outputLatency()).count())
               : StartDiagnostics::k_noDacTime);

  engine.process(bufferBeginAtOutput, inNumFrames);

  const auto& bufferReset = engine.bufferReset();
  const auto& bufferClock = engine.bufferClock();
  for (unsigned long i = 0; i < inNumFrames; ++i)
  {
    buffer[i * 2] = bufferReset[i];
    buffer[i * 2 + 1] = bufferClock[i];
  }

  return paContinue;
}

// -------------------------------------------------------------------------------------------------

void Audio::initialize()
{
  PaError result = Pa_Initialize();
  if (result)
  {
    throw std::runtime_error("Could not initialize Audio Engine (" + std::to_string(result) + ")");
  };

  openStream();
}

// -------------------------------------------------------------------------------------------------

void Audio::openStream()
{
  m_realtime = false; // no callback runs while no stream is open
  m_realtimeError.store(-1, std::memory_order_relaxed);
  PaStreamParameters outputParameters;
  outputParameters.device = Pa_GetDefaultOutputDevice();
  if (outputParameters.device == paNoDevice)
  {
    throw std::runtime_error("Could not get audio device");
  }

  outputParameters.channelCount = 2;
  outputParameters.sampleFormat = paFloat32;
  outputParameters.suggestedLatency
    = Pa_GetDeviceInfo(outputParameters.device)->defaultHighOutputLatency;
  outputParameters.hostApiSpecificStreamInfo = NULL;
  m_engine.setOutputLatency(
    std::chrono::microseconds(llround(outputParameters.suggestedLatency * 1.0e6)));
  const PaError result = Pa_OpenStream(&m_stream,
    NULL,
    &outputParameters,
    m_engine.sampleRate(),
    m_engine.bufferSize(),
    paClipOff,
    &audioCallbackPA,
    this);

  if (result)
  {
    throw std::runtime_error("Could not open stream.");
  }

  if (!m_stream)
  {
    throw std::runtime_error("No valid audio stream.");
  }
}

// -------------------------------------------------------------------------------------------------

/// Abort, not stop: a stop waits for the queued buffers to play, which never happens when
/// the device has stalled. Both calls fail when PortAudio has stopped the stream itself;
/// the stream is closed either way, so their errors are ignored.
void Audio::closeStream()
{
  if (m_stream != nullptr)
  {
    Pa_AbortStream(m_stream);
    Pa_CloseStream(m_stream);
    m_stream = nullptr;
  }
}

// -------------------------------------------------------------------------------------------------

void Audio::restart()
{
  closeStream();
  m_dacTimeFilter.reset();
  m_sampleTime = 0.;
  openStream();
  start();
}

// -------------------------------------------------------------------------------------------------

std::chrono::microseconds Audio::sinceUnderflow() const
{
  const auto callbacks = m_callbacks.load(std::memory_order_relaxed)
                         - m_callbacksAtUnderflow.load(std::memory_order_relaxed);
  const double bufferUs = 1e6 * static_cast<double>(k_bufferSize) / k_sampleRate;
  return std::chrono::microseconds(llround(static_cast<double>(callbacks) * bufferUs));
}

// -------------------------------------------------------------------------------------------------

/// Every stream start holds the outputs; Pink releases them once the start has settled
/// (see StartHold).
void Audio::start()
{
  m_engine.holdOutputs();
  m_streamStart = m_clock.micros();
  PaError result = Pa_StartStream(m_stream);
  if (result)
  {
    throw std::runtime_error("Could not start Audio Stream. (" + std::to_string(result) + ")");
  }
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
