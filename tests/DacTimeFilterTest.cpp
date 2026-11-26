/// @file
/// Host tests for DacTimeFilter, driven as the audio callback drives it: one point per buffer
/// of 256 frames at 11025 Hz, the DAC time in µs since boot.

#include <catch.hpp>

#include "DacTimeFilter.h"

#include <cmath>
#include <cstdint>
#include <random>

namespace
{

const double kFramesPerUs = 11025e-6;
const std::int64_t kBoot = 123456789012; // µs: the clock counts from boot, not from 0

/// The DAC time of frame @p frames on a line with the audio clock @p ppm fast.
double line(double frames, double ppm = 0.)
{
  return static_cast<double>(kBoot) + frames / kFramesPerUs * (1. - 1e-6 * ppm);
}

} // namespace

TEST_CASE("Points on a straight line come out on it", "[DacTimeFilter]")
{
  sl::pi::DacTimeFilter filter;
  for (int i = 0; i < 2000; ++i)
  {
    const double frames = 256. * i;
    const auto out = filter.outputTime(frames, std::llround(line(frames, 10.)));
    INFO("buffer " << i);
    CHECK(std::abs(static_cast<double>(out.count()) - line(frames, 10.)) <= 1.);
  }
}

TEST_CASE("Scattered DAC times come out close to their line within a few seconds",
  "[DacTimeFilter]")
{
  // 400 µs RMS: the scatter of PortAudio's DAC times measured on the module.
  std::mt19937 random(7);
  std::normal_distribution<double> scatter(0., 400.);
  sl::pi::DacTimeFilter filter;
  double worstAfter3s = 0.;
  double worstAfter12s = 0.;
  for (int i = 0; i < 1300; ++i)
  {
    const double frames = 256. * i;
    const auto out = filter.outputTime(frames, std::llround(line(frames) + scatter(random)));
    const double error = std::abs(static_cast<double>(out.count()) - line(frames));
    if (i >= 130)
    {
      worstAfter3s = std::max(worstAfter3s, error);
    }
    if (i >= 512)
    {
      worstAfter12s = std::max(worstAfter12s, error);
    }
  }
  CHECK(worstAfter3s < 250.);
  CHECK(worstAfter12s < 120.);
}

TEST_CASE("After a reset the filter follows the new line at once", "[DacTimeFilter]")
{
  sl::pi::DacTimeFilter filter;
  for (int i = 0; i < 600; ++i)
  {
    filter.outputTime(256. * i, std::llround(line(256. * i)));
  }
  // An underflow: the frames handed over since play 65 ms later than before.
  filter.reset();
  for (int i = 600; i < 610; ++i)
  {
    const double frames = 256. * i;
    const auto out = filter.outputTime(frames, std::llround(line(frames) + 65000.));
    INFO("buffer " << i);
    CHECK(std::abs(static_cast<double>(out.count()) - (line(frames) + 65000.)) <= 1.);
  }
}

TEST_CASE("Points older than the window drop out", "[DacTimeFilter]")
{
  sl::pi::DacTimeFilter filter;
  for (int i = 0; i < 600; ++i)
  {
    filter.outputTime(256. * i, std::llround(line(256. * i)));
  }
  // Without a reset, a step of 2 ms has passed through completely once the window holds
  // only points after it.
  double out = 0.;
  const int end = 600 + static_cast<int>(sl::pi::DacTimeFilter::k_points);
  for (int i = 600; i < end; ++i)
  {
    out = static_cast<double>(filter.outputTime(256. * i, std::llround(line(256. * i) + 2000.)).count());
  }
  CHECK(std::abs(out - (line(256. * (end - 1)) + 2000.)) <= 1.);
}
