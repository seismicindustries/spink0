/// @file
/// Host tests for the clock and reset pulses that Engine renders into its audio buffers.
///
/// A Link instance that is never enabled keeps the session local, so beat 0 lands on the
/// first sample after startPlaying(). Buffers are rendered at the device's sample rate and
/// buffer size; host times advance by exactly one buffer per call.

#define CATCH_CONFIG_MAIN
#include <catch.hpp>

#include "Engine.h"

#include <ableton/Link.hpp>

#include <chrono>
#include <cmath>
#include <vector>

namespace
{

/// @name Rendering setup, as in Audio.cpp
/// @{
const double kSampleRate = 11025.;
const std::size_t kBufferSize = 256;
const double kTempo = 120.;
const double kQuantum = 4.;
const double kSamplesPerBeat = kSampleRate * 60. / kTempo;
/// @}

/// Clock and reset channels of consecutive buffers, joined into one signal each.
struct Rendering
{
  std::vector<double> clock;
  std::vector<double> reset;
};

/// Renders @p numBeats beats, starting at @p startSample samples after @p t0.
Rendering render(sl::pi::Engine& engine,
  std::chrono::microseconds t0,
  std::size_t startSample,
  double numBeats)
{
  using namespace std::chrono;

  Rendering out;
  const auto numSamples = static_cast<std::size_t>(std::ceil(numBeats * kSamplesPerBeat));
  for (std::size_t done = 0; done < numSamples; done += kBufferSize)
  {
    const auto offset = 1e6 * static_cast<double>(startSample + done) / kSampleRate;
    engine.process(t0 + microseconds(llround(offset)), kBufferSize);
    out.clock.insert(out.clock.end(), engine.bufferClock().begin(), engine.bufferClock().end());
    out.reset.insert(out.reset.end(), engine.bufferReset().begin(), engine.bufferReset().end());
  }
  return out;
}

/// Sample indices where a pulse starts: the signal goes to -1 from any other value.
std::vector<std::size_t> pulseStarts(const std::vector<double>& signal)
{
  std::vector<std::size_t> starts;
  for (std::size_t i = 0; i < signal.size(); ++i)
  {
    if (signal[i] < 0. && (i == 0 || signal[i - 1] >= 0.))
    {
      starts.push_back(i);
    }
  }
  return starts;
}

/// Number of pulse starts before @p beat.
std::size_t countBefore(const std::vector<std::size_t>& starts, double beat)
{
  std::size_t n = 0;
  for (const auto s : starts)
  {
    n += static_cast<double>(s) < beat * kSamplesPerBeat ? 1 : 0;
  }
  return n;
}

/// An Engine set up like the device's, playing from beat 0 at @p t0.
struct PlayingEngine
{
  explicit PlayingEngine(double clockMultiplier) : link(kTempo), engine(link)
  {
    engine.setSampleRate(kSampleRate);
    engine.setBufferSize(kBufferSize);
    engine.setQuantum(kQuantum);
    engine.setClockMultiplier(clockMultiplier);
    engine.startPlaying();
  }

  ableton::Link link;
  sl::pi::Engine engine;
  std::chrono::microseconds t0{link.clock().micros()};
};

} // namespace

TEST_CASE("Clock pulses per beat are four times the clock multiplier", "[Engine]")
{
  const double numBeats = 8.;
  for (const double multiplier : {1. / 4., 1., 4., 128.})
  {
    INFO("clock multiplier " << multiplier);
    PlayingEngine p(multiplier);
    const auto rendering = render(p.engine, p.t0, 0, numBeats + 1.);
    const auto starts = pulseStarts(rendering.clock);

    // Count up to half a pulse period before the last beat, clear of rounding at the edge.
    const double halfPeriod = 0.5 / (4. * multiplier);
    REQUIRE(!starts.empty());
    CHECK(starts.front() == 0);
    CHECK(countBefore(starts, numBeats - halfPeriod) == std::lround(4. * multiplier * numBeats));
  }
}

TEST_CASE("Reset pulses once per loop, the first at beat 0", "[Engine]")
{
  PlayingEngine p(1.);
  const auto rendering = render(p.engine, p.t0, 0, 3. * kQuantum);
  const auto starts = pulseStarts(rendering.reset);

  REQUIRE(starts.size() >= 3);
  CHECK(starts[0] == 0);
  for (std::size_t loop = 1; loop < 3; ++loop)
  {
    INFO("loop " << loop);
    CHECK(std::abs(static_cast<double>(starts[loop]) - loop * kQuantum * kSamplesPerBeat) <= 1.);
  }
  CHECK(countBefore(starts, 3. * kQuantum - 0.5) == 3);
}

TEST_CASE("No pulses after stopPlaying", "[Engine]")
{
  PlayingEngine p(4.);
  const auto beforeStop = render(p.engine, p.t0, 0, 1.);
  REQUIRE(!pulseStarts(beforeStop.clock).empty());

  p.engine.stopPlaying();
  const auto afterStop = render(p.engine, p.t0, beforeStop.clock.size(), 2.);
  CHECK(pulseStarts(afterStop.clock).empty());
  CHECK(pulseStarts(afterStop.reset).empty());
}
