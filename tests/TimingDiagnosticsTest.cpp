/// @file
/// Host tests for TimingDiagnostics, fed by Engine as the audio callback drives it: one
/// process() call per buffer of 256 frames at 11025 Hz, 16ths at 108 BPM.

#include <catch.hpp>

#include "Engine.h"

#include <ableton/Link.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

namespace
{

using std::chrono::microseconds;

const double kSampleRate = 11025.;
const std::size_t kBufferSize = 256;
const double kBufferUs = 1e6 * kBufferSize / kSampleRate;
const double kPeriodUs = 138889.; ///< pulse period of 16ths at 108 BPM

/// Renders @p numBuffers buffers; buffer @p jumped gets a host time @p jumpUs too late.
sl::pi::TimingDiagnostics::Report render(std::size_t numBuffers,
  std::size_t jumped,
  double jumpUs)
{
  ableton::Link link(108.);
  sl::pi::Engine engine(link);
  engine.setSampleRate(kSampleRate);
  engine.setBufferSize(kBufferSize);
  engine.setQuantum(4.);
  engine.setClockMultiplier(1.);
  engine.startPlaying();
  const auto t0 = link.clock().micros();
  for (std::size_t k = 0; k < numBuffers; ++k)
  {
    const double offset = kBufferUs * static_cast<double>(k) + (k == jumped ? jumpUs : 0.);
    engine.process(t0 + microseconds(std::llround(offset)), kBufferSize);
  }
  return engine.takeTimingReport();
}

} // namespace

TEST_CASE("Regular buffers report no lost pulse and steps within rounding",
  "[TimingDiagnostics]")
{
  const auto report = render(200, 1000, 0.);
  CHECK(report.lostPulses == 0);
  CHECK_FALSE(report.hasHistory);
  CHECK(report.largestHostStepUs <= 1);
  CHECK(report.largestBeatStepUs <= 1);
}

TEST_CASE("A buffer 110 ms ahead merges two pulses, and the history shows the host time jump",
  "[TimingDiagnostics]")
{
  // Buffer 43 starts at phase 0.19 of a pulse period, inside the low half.
  const auto report = render(120, 43, 110000.);
  CHECK(report.lostPulses == 1);
  CHECK(report.longestPulsePeriodUs > 1.5 * kPeriodUs);
  CHECK(report.largestHostStepUs >= 109999);
  REQUIRE(report.hasHistory);

  const auto& host = report.hostStepsUs;
  CHECK(std::count_if(host.begin(), host.end(), [](int v) { return v >= 109999; }) == 1);
  CHECK(std::count_if(host.begin(), host.end(), [](int v) { return v <= -109999; }) == 1);
  CHECK(report.largestBeatStepUs <= 1);
}

TEST_CASE("Pulse starts two periods apart are one lost pulse, three periods two",
  "[TimingDiagnostics]")
{
  sl::pi::TimingDiagnostics diagnostics;
  diagnostics.pulseStarted(kPeriodUs + 90., kPeriodUs);
  CHECK(diagnostics.take().lostPulses == 0);

  diagnostics.pulseStarted(2. * kPeriodUs, kPeriodUs);
  diagnostics.pulseStarted(3. * kPeriodUs + 90., kPeriodUs);
  const auto report = diagnostics.take();
  CHECK(report.lostPulses == 3);
  CHECK(std::abs(report.longestPulsePeriodUs - (3. * kPeriodUs + 90.)) <= 1.);
}

TEST_CASE("The report starts over after each take", "[TimingDiagnostics]")
{
  sl::pi::TimingDiagnostics diagnostics;
  diagnostics.buffer(0, 0., 108., kBufferUs);
  diagnostics.buffer(23220, 0.0418, 108., kBufferUs);
  diagnostics.pulseStarted(2. * kPeriodUs, kPeriodUs);
  const auto first = diagnostics.take();
  CHECK(first.lostPulses == 1);
  CHECK(first.hasHistory);

  const auto second = diagnostics.take();
  CHECK(second.lostPulses == 0);
  CHECK(second.longestPulsePeriodUs == 0);
  CHECK_FALSE(second.hasHistory);
}
