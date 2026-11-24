/// @file
/// Host tests for DropoutCounter, driven as the audio callback drives it: one call per
/// buffer of 256 frames at 11025 Hz, with a 46.4 ms limit (two buffers).

#include <catch.hpp>

#include "DropoutCounter.h"

#include <chrono>

namespace
{

using std::chrono::microseconds;

const microseconds kBuffer{23220};
const microseconds kLimit{46440};

} // namespace

TEST_CASE("Regular callbacks count nothing", "[DropoutCounter]")
{
  sl::pi::DropoutCounter counter(kLimit);
  for (int i = 0; i < 100; ++i)
  {
    counter.callback(microseconds(1000000) + i * kBuffer, false);
  }
  const auto report = counter.take();
  CHECK(report.underflows == 0);
  CHECK(report.late == 0);
  CHECK(report.longestGap == kBuffer);
}

TEST_CASE("A gap longer than the limit counts as late, once", "[DropoutCounter]")
{
  sl::pi::DropoutCounter counter(kLimit);
  auto t = microseconds(1000000);
  counter.callback(t, false);
  t += kBuffer;
  counter.callback(t, false);
  t += microseconds(170000);
  counter.callback(t, false);
  t += kBuffer;
  counter.callback(t, false);

  const auto report = counter.take();
  CHECK(report.late == 1);
  CHECK(report.longestGap == microseconds(170000));
}

TEST_CASE("Underflow flags are counted", "[DropoutCounter]")
{
  sl::pi::DropoutCounter counter(kLimit);
  counter.callback(microseconds(1000000), true);
  counter.callback(microseconds(1000000) + kBuffer, false);
  counter.callback(microseconds(1000000) + 2 * kBuffer, true);
  CHECK(counter.take().underflows == 2);
}

TEST_CASE("take() starts the next count from zero", "[DropoutCounter]")
{
  sl::pi::DropoutCounter counter(kLimit);
  counter.callback(microseconds(1000000), true);
  counter.callback(microseconds(1100000), false);
  REQUIRE(counter.take().late == 1);

  counter.callback(microseconds(1100000) + kBuffer, false);
  const auto report = counter.take();
  CHECK(report.underflows == 0);
  CHECK(report.late == 0);
  CHECK(report.longestGap == kBuffer);
}

TEST_CASE("The first callback has no gap", "[DropoutCounter]")
{
  sl::pi::DropoutCounter counter(kLimit);
  counter.callback(microseconds(5000000), false);
  const auto report = counter.take();
  CHECK(report.late == 0);
  CHECK(report.longestGap == microseconds(0));
}
