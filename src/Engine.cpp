/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "Engine.h"

#include <algorithm>
#include <cmath>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

using namespace ableton;

namespace
{
/// A jump of Link's offset is let in over 90 s, about three of its 30 s measurements.
const double k_offsetTimeConstantUs = 90e6;
/// A larger jump is no measurement error (a session joined or reset) and passes at once.
const double k_offsetPassAtOnceUs = 20e3;
} // namespace

// -------------------------------------------------------------------------------------------------

Engine::Engine(Link& link)
  : m_link(link)
  , m_sampleRate(44100.)
  , m_outputLatency{}
  , m_engineDataShared({0., false, false, 4., false, false, std::chrono::microseconds{0}})
  , m_engineDataLockFree(m_engineDataShared)
  , m_timeAtLastClick{}
  , m_timeAtLastReset{}
  , m_clockMultiplier(1.0)
  , m_offsetFilter(k_offsetTimeConstantUs, k_offsetPassAtOnceUs)
{
}

// -------------------------------------------------------------------------------------------------

void Engine::startPlaying()
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.resetBeatTime = true;
  m_engineDataShared.isPlaying = true;
}

// -------------------------------------------------------------------------------------------------

void Engine::stopPlaying()
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.isPlaying = false;
}

// -------------------------------------------------------------------------------------------------

bool Engine::isPlaying() const
{
  return m_engineDataShared.isPlaying;
}

// -------------------------------------------------------------------------------------------------

void Engine::holdOutputs()
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.holdOutputs = true;
}

// -------------------------------------------------------------------------------------------------

void Engine::releaseOutputs()
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.holdOutputs = false;
}

// -------------------------------------------------------------------------------------------------

double Engine::beatTime() const
{
  const auto timeline = m_link.captureAppSessionState();
  return timeline.beatAtTime(m_link.clock().micros(), m_engineDataShared.quantum);
}

// -------------------------------------------------------------------------------------------------

std::size_t Engine::bufferSize() const
{
  return m_bufferClock.size();
}

// -------------------------------------------------------------------------------------------------

void Engine::setBufferSize(std::size_t size)
{
  m_bufferClock = std::vector<double>(size, 1.);
  m_bufferReset = std::vector<double>(size, 1.);
}

// -------------------------------------------------------------------------------------------------

double Engine::sampleRate() const
{
  return m_sampleRate;
}

// -------------------------------------------------------------------------------------------------

void Engine::setSampleRate(double sampleRate)
{
  m_sampleRate = sampleRate;
}

// -------------------------------------------------------------------------------------------------

double Engine::tempo() const
{
  return m_link.captureAppSessionState().tempo();
}

// -------------------------------------------------------------------------------------------------

void Engine::setTempo(double tempo)
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.requestedTempo = tempo;
}

// -------------------------------------------------------------------------------------------------

double Engine::quantum() const
{
  return m_engineDataShared.quantum;
}

// -------------------------------------------------------------------------------------------------

void Engine::setQuantum(double quantum)
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.quantum = quantum;
}

// -------------------------------------------------------------------------------------------------

double Engine::clockMultiplier() const
{
  return m_clockMultiplier;
}

// -------------------------------------------------------------------------------------------------

void Engine::setClockMultiplier(double cr_)
{
  m_clockMultiplier = cr_;
}

// -------------------------------------------------------------------------------------------------

std::chrono::microseconds Engine::syncStartTime(std::chrono::microseconds now) const
{
  // Two buffers: the buffer being rendered at the push, and the callback's own jitter.
  const double buffersUs = 2e6 * static_cast<double>(m_bufferClock.size()) / m_sampleRate;
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  return now + m_outputLatency + m_engineDataShared.calibrationLatency
         + std::chrono::microseconds(llround(buffersUs));
}

// -------------------------------------------------------------------------------------------------

void Engine::setStartStopSync(bool enabled)
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.startStopSync = enabled;
}

// -------------------------------------------------------------------------------------------------

void Engine::setCalibrationLatency(std::chrono::microseconds latency)
{
  std::lock_guard<std::mutex> lock(m_engineDataGuard);
  m_engineDataShared.calibrationLatency = latency;
}

// -------------------------------------------------------------------------------------------------

const Engine::Latency& Engine::outputLatency() const
{
  return m_outputLatency;
}

// -------------------------------------------------------------------------------------------------

void Engine::setOutputLatency(Latency latency_)
{
  m_outputLatency = latency_;
}

// -------------------------------------------------------------------------------------------------

const Engine::AudioBuffer& Engine::bufferClock() const
{
  return m_bufferClock;
}

// -------------------------------------------------------------------------------------------------

const Engine::AudioBuffer& Engine::bufferReset() const
{
  return m_bufferReset;
}

// -------------------------------------------------------------------------------------------------

void Engine::process(const std::chrono::microseconds hostTime, const std::size_t numSamples)
{
  const auto engineData = pullEngineData();

  // The app session state lags behind audio commits until Link's io thread runs.
  auto timeline = m_link.captureAudioSessionState();

  // Clear the buffer
  std::fill(m_bufferClock.begin(), m_bufferClock.end(), 0.);
  std::fill(m_bufferReset.begin(), m_bufferReset.end(), 0.);

  if (engineData.resetBeatTime)
  {
    // Beat 0 on this buffer's first sample, which renders its time plus the latency.
    timeline.requestBeatAtTime(0, hostTime + engineData.calibrationLatency, engineData.quantum);
  }

  if (engineData.requestedTempo > 0)
  {
    // Set the newly requested tempo from the beginning of this buffer
    timeline.setTempo(engineData.requestedTempo, hostTime);
  }

  // Timeline modifications are complete, commit the results
  m_link.commitAudioSessionState(timeline);

  if (engineData.resetBeatTime)
  {
    m_offsetFilter.reset();
  }
  const auto beat = timeline.beatAtTime(hostTime, engineData.quantum);
  const auto shift =
    m_offsetFilter.buffer(hostTime, beat, timeline.tempo()) + engineData.calibrationLatency;
  // The pulse timers count in the shifted time too, so that a pulse keeps its length.
  m_timeAtLastClick += shift - m_shift;
  m_timeAtLastReset += shift - m_shift;
  m_shift = shift;
  const auto renderTime = hostTime + shift;

  m_timing.buffer(hostTime.count(),
    timeline.beatAtTime(renderTime, engineData.quantum),
    timeline.tempo(),
    1e6 * static_cast<double>(numSamples) / m_sampleRate);

  if (engineData.resetBeatTime)
  {
    m_lastPulse = m_lastLoop = k_noStart;
  }
  m_holdOutputs = engineData.holdOutputs;
  if (m_holdOutputs)
  {
    m_outputsOpen = false;
  }
  bool playing = engineData.isPlaying;
  if (engineData.startStopSync != m_startStopSync)
  {
    m_startStopSync = engineData.startStopSync;
    m_sessionPlaying = false;
    m_playFrom = std::chrono::microseconds::min();
    m_playUntil = m_startStopSync ? std::chrono::microseconds::min()
                                  : std::chrono::microseconds::max();
  }
  if (m_startStopSync)
  {
    // A start closes the outputs until a loop start, as the hold does.
    if (timeline.isPlaying() != m_sessionPlaying)
    {
      m_sessionPlaying = timeline.isPlaying();
      (m_sessionPlaying ? m_playFrom : m_playUntil) = timeline.timeForIsPlaying();
      if (m_sessionPlaying)
      {
        m_playUntil = std::chrono::microseconds::max();
        m_outputsOpen = false;
      }
    }
    playing = m_sessionPlaying || renderTime < m_playUntil;
  }
  if (playing)
  {
    // As long as the engine is playing, generate metronome clicks in
    // the buffer at the appropriate beats.
    renderMetronomeIntoBuffer(timeline, engineData.quantum, renderTime, numSamples);
  }
  else
  {
    m_samplesSincePulseStart = 0; // the pause before playing again loses no pulse
    m_clockHigh = true;
    m_lastPulse = m_lastLoop = k_noStart;
  }
}

// -------------------------------------------------------------------------------------------------

Engine::Data Engine::pullEngineData()
{
  auto engineData = Data{};
  if (m_engineDataGuard.try_lock())
  {
    engineData.requestedTempo = m_engineDataShared.requestedTempo;
    m_engineDataShared.requestedTempo = 0;
    engineData.resetBeatTime = m_engineDataShared.resetBeatTime;
    m_engineDataShared.resetBeatTime = false;

    m_engineDataLockFree.isPlaying = m_engineDataShared.isPlaying;
    m_engineDataLockFree.quantum = m_engineDataShared.quantum;
    m_engineDataLockFree.holdOutputs = m_engineDataShared.holdOutputs;
    m_engineDataLockFree.startStopSync = m_engineDataShared.startStopSync;
    m_engineDataLockFree.calibrationLatency = m_engineDataShared.calibrationLatency;

    m_engineDataGuard.unlock();
  }
  engineData.isPlaying = m_engineDataLockFree.isPlaying;
  engineData.quantum = m_engineDataLockFree.quantum;
  engineData.holdOutputs = m_engineDataLockFree.holdOutputs;
  engineData.startStopSync = m_engineDataLockFree.startStopSync;
  engineData.calibrationLatency = m_engineDataLockFree.calibrationLatency;

  return engineData;
}

// -------------------------------------------------------------------------------------------------

void Engine::renderMetronomeIntoBuffer(const Link::SessionState timeline,
  const double quantum,
  const std::chrono::microseconds beginHostTime,
  const std::size_t numSamples)
{
  using namespace std::chrono;

  // 1 ms click pulse duration, 20ms reset pulse duration
  static const auto resetDuration = duration<double>{0.02};

  // The number of microseconds that elapse between samples
  const auto microsPerSample = 1e6 / m_sampleRate;

  double pulseWrapFactor = 1.0 / (4.0 * m_clockMultiplier);

  // Whole pulse periods and whole loops at time t; pulses keep the session's phase.
  const auto pulseIndex = [&](microseconds t) {
    return static_cast<std::int64_t>(
      std::floor(timeline.beatAtTime(t, pulseWrapFactor) / pulseWrapFactor));
  };
  const auto loopIndex = [&](microseconds t) {
    return static_cast<std::int64_t>(std::floor(timeline.beatAtTime(t, quantum) / quantum));
  };
  if (pulseWrapFactor != m_lastPulseWrapFactor)
  {
    m_lastPulse = k_noStart;
    m_lastPulseWrapFactor = pulseWrapFactor;
  }
  if (quantum != m_lastQuantum)
  {
    m_lastLoop = k_noStart;
    m_lastQuantum = quantum;
  }

  for (std::size_t i = 0; i < numSamples; ++i)
  {
    double clockAmplitude = 1.;
    double resetAmplitude = 1.;

    // Compute the host time for this sample.
    const auto hostTime = beginHostTime + microseconds(llround(i * microsPerSample));
    if (hostTime < m_playFrom || hostTime >= m_playUntil)
    {
      m_bufferClock[i] = m_bufferReset[i] = 0.; // silent, as when stopped
      m_lastPulse = m_lastLoop = k_noStart;
      m_inClockPulse = m_inResetPulse = false;
      m_samplesSincePulseStart = 0;
      m_clockHigh = true;
      continue;
    }

    // Only emit clock pulses for positive beat magnitudes. Negative beat
    // magnitudes are count-in beats.
    if (timeline.beatAtTime(hostTime, quantum) >= 0.)
    {
      auto clickDuration = duration<double>{(30.0 / timeline.tempo()) * pulseWrapFactor};

      const auto sampleBefore = hostTime - microseconds(llround(microsPerSample));
      if (m_lastPulse == k_noStart)
      {
        m_lastPulse = pulseIndex(sampleBefore);
      }
      if (m_lastLoop == k_noStart)
      {
        m_lastLoop = loopIndex(sampleBefore);
      }
      if (starts(pulseIndex(hostTime), m_lastPulse))
      {
        m_timeAtLastClick = hostTime;
        m_inClockPulse = true;
      }
      if (starts(loopIndex(hostTime), m_lastLoop))
      {
        m_timeAtLastReset = hostTime;
        m_inResetPulse = true;
        m_outputsOpen = m_outputsOpen || !m_holdOutputs;
      }

      const auto secondsAfterClick = duration_cast<duration<double>>(hostTime - m_timeAtLastClick);
      const auto secondsAfterReset = duration_cast<duration<double>>(hostTime - m_timeAtLastReset);
      m_inClockPulse = m_inClockPulse && secondsAfterClick < clickDuration;
      m_inResetPulse = m_inResetPulse && secondsAfterReset < resetDuration;

      if (m_inClockPulse && m_outputsOpen)
      {
        clockAmplitude = -1.;
      }
      if (m_inResetPulse && m_outputsOpen)
      {
        resetAmplitude = -1.;
      }
    }
    else
    {
      m_lastPulse = m_lastLoop = k_noStart; // beat 0 starts a pulse and a loop
      m_samplesSincePulseStart = 0;         // the count-in loses no pulse
    }

    m_bufferClock[i] = clockAmplitude;
    m_bufferReset[i] = resetAmplitude;

    if (!m_outputsOpen)
    {
      m_samplesSincePulseStart = 0; // the hold loses no pulse
    }
    const bool pulseStart = clockAmplitude < 0. && m_clockHigh;
    m_clockHigh = clockAmplitude >= 0.;
    if (pulseStart)
    {
      const double periodUs = 2e6 * (30.0 / timeline.tempo()) * pulseWrapFactor;
      if (m_samplesSincePulseStart > 0)
      {
        // Across a change of clock rate or tempo the gap may last up to the longer period.
        m_timing.pulseStarted(static_cast<double>(m_samplesSincePulseStart) * microsPerSample,
          std::max(periodUs, m_periodAtPulseStartUs));
      }
      m_samplesSincePulseStart = 0;
      m_periodAtPulseStartUs = periodUs;
    }
    if (pulseStart || m_samplesSincePulseStart > 0)
    {
      ++m_samplesSincePulseStart;
    }
  }
}

// -------------------------------------------------------------------------------------------------

bool Engine::starts(const std::int64_t index, std::int64_t& last)
{
  if (index > last)
  {
    last = index;
    return true;
  }
  if (index < last - 1)
  {
    last = index;
  }
  return false;
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
