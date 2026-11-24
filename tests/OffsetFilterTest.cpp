/// @file
/// Host tests for OffsetFilter, fed as Engine feeds it: one call per buffer of 256 frames at
/// 11025 Hz, with the beat a timeline at 120 BPM gives at the buffer's host time. A jump of
/// the timeline stands in for Link applying a new session clock offset.

#include <catch.hpp>

#include "OffsetFilter.h"

#include <chrono>
#include <cmath>
#include <cstdlib>

namespace
{

using std::chrono::microseconds;

const double kBufferUs = 1e6 * 256. / 11025.;
const double kTempo = 120.;
const double kTimeConstantUs = 90e6;
const double kPassAtOnceUs = 20000.;

/// A timeline at a fixed tempo; jump() moves its beats by a time, as a new offset does.
struct Timeline
{
  double tempo{kTempo};
  double originUs{0.}; ///< host time of beat 0

  double beatAt(double hostUs) const
  {
    return (hostUs - originUs) * tempo / 60e6;
  }
  /// The beats come @p us earlier: the beat at a given host time grows.
  void jump(double us)
  {
    originUs -= us;
  }
};

/// Feeds buffers from @p hostUs on, returning the last shift in µs.
double feed(sl::pi::OffsetFilter& f, const Timeline& t, double& hostUs, int buffers)
{
  double shift = 0.;
  for (int i = 0; i < buffers; ++i)
  {
    const auto host = microseconds(std::llround(hostUs));
    shift = static_cast<double>(
      f.buffer(host, t.beatAt(static_cast<double>(host.count())), t.tempo).count());
    hostUs += kBufferUs;
  }
  return shift;
}

int buffersIn(double us)
{
  return static_cast<int>(std::lround(us / kBufferUs));
}

} // namespace

TEST_CASE("A steady timeline gives no shift", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  for (int i = 0; i < 1000; ++i)
  {
    CHECK(feed(f, t, host, 1) == 0.);
  }
}

TEST_CASE("A jump is taken back at once and let in over the time constant", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  feed(f, t, host, 100);

  t.jump(2000.);
  CHECK(std::abs(feed(f, t, host, 1) + 2000.) <= 1.);
  CHECK(std::abs(feed(f, t, host, buffersIn(kTimeConstantUs) - 1) + 2000. * std::exp(-1.)) <= 2.);
  CHECK(std::abs(feed(f, t, host, buffersIn(4. * kTimeConstantUs))) <= 15.);
}

TEST_CASE("The rendered beat continues across a jump", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  const Timeline before = t;
  double host = 1e9;
  feed(f, t, host, 100);

  t.jump(-1500.);
  const double shift = feed(f, t, host, 1);
  const double hostOfThatBuffer = host - kBufferUs;
  const double rendered = t.beatAt(hostOfThatBuffer + shift);
  CHECK(std::abs((rendered - before.beatAt(hostOfThatBuffer)) * 60e6 / kTempo) <= 1.);
}

TEST_CASE("The shift changes by at most its size over the time constant per buffer",
  "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  feed(f, t, host, 10);
  t.jump(3000.);
  double last = feed(f, t, host, 1);
  for (int i = 0; i < 2000; ++i)
  {
    const double shift = feed(f, t, host, 1);
    CHECK(std::abs(shift - last) <= 3000. * kBufferUs / kTimeConstantUs + 1.);
    last = shift;
  }
}

TEST_CASE("A jump over the limit passes at once", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  feed(f, t, host, 10);
  t.jump(30000.);
  CHECK(feed(f, t, host, 1) == 0.);
}

TEST_CASE("A tempo change passes at once and ends a shift", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  feed(f, t, host, 10);
  t.jump(2000.);
  REQUIRE(feed(f, t, host, 1) != 0.);

  // Link keeps the beat at the change: the origin moves so that the beat stays.
  const double beatNow = t.beatAt(host);
  t.tempo = 121.;
  t.originUs = host - beatNow * 60e6 / t.tempo;
  CHECK(feed(f, t, host, 1) == 0.);
  CHECK(feed(f, t, host, 100) == 0.);
}

TEST_CASE("reset takes the timeline as it is", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  feed(f, t, host, 10);
  t.jump(2000.);
  REQUIRE(feed(f, t, host, 1) != 0.);
  f.reset();
  CHECK(feed(f, t, host, 1) == 0.);
  CHECK(feed(f, t, host, 100) == 0.);
}

TEST_CASE("The largest jump taken in is reported once", "[OffsetFilter]")
{
  sl::pi::OffsetFilter f(kTimeConstantUs, kPassAtOnceUs);
  Timeline t;
  double host = 1e9;
  feed(f, t, host, 10);
  t.jump(-1200.);
  feed(f, t, host, 10);
  t.jump(800.);
  feed(f, t, host, 10);
  CHECK(std::abs(f.takeLargestJumpUs() + 1200) <= 1); // signed: the beats came later
  CHECK(f.takeLargestJumpUs() == 0);
}
