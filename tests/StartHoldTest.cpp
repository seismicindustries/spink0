/// @file
/// Host tests for StartHold, driven as pinkd's main loop drives it: one call every 10 ms
/// with the time since the stream start, the time since the last underflow, and the peers.

#include <catch.hpp>

#include "StartHold.h"

#include <chrono>
#include <functional>
#include <vector>

namespace
{

using std::chrono::microseconds;
using std::chrono::milliseconds;

/// What the main loop reads at a time after the stream start.
struct State
{
  microseconds sinceUnderflow;
  std::size_t peers;
};

/// Calls the hold every 10 ms from the stream start on, for @p untilMs; returns the times
/// (ms after the stream start) at which it released the outputs.
std::vector<long> run(sl::pi::StartHold& hold, long untilMs, const std::function<State(long)>& at)
{
  std::vector<long> releases;
  for (long t = 0; t <= untilMs; t += 10)
  {
    const auto s = at(t);
    if (hold.release(milliseconds(t), s.sinceUnderflow, s.peers))
    {
      releases.push_back(t);
    }
  }
  return releases;
}

} // namespace

TEST_CASE("Alone, the outputs open once the peer wait and the settling time have passed",
  "[StartHold]")
{
  sl::pi::StartHold hold;
  const auto releases = run(hold, 60000, [](long t) { return State{milliseconds(t), 0}; });
  REQUIRE(releases.size() == 1);
  CHECK(releases[0] == 30000);
}

TEST_CASE("A peer found late, within the settling time, opens the outputs with it", "[StartHold]")
{
  sl::pi::StartHold hold;
  const auto releases = run(hold, 60000, [](long t) {
    return State{milliseconds(t), t >= 6050 ? std::size_t{1} : std::size_t{0}};
  });
  REQUIRE(releases.size() == 1);
  CHECK(releases[0] == 30000);
}

TEST_CASE("With a peer, the outputs open once the stream has settled", "[StartHold]")
{
  sl::pi::StartHold hold;
  const auto releases = run(hold, 60000, [](long t) {
    return State{milliseconds(t), t >= 1000 ? std::size_t{1} : std::size_t{0}};
  });
  REQUIRE(releases.size() == 1);
  CHECK(releases[0] == 30000);
}

TEST_CASE("An underflow starts the settling time again", "[StartHold]")
{
  sl::pi::StartHold hold;
  const auto releases = run(hold, 60000, [](long t) {
    return State{milliseconds(t < 2500 ? t : t - 2500), 1};
  });
  REQUIRE(releases.size() == 1);
  CHECK(releases[0] == 32500);
}

TEST_CASE("Repeated underflows hold the outputs no longer than the limit", "[StartHold]")
{
  sl::pi::StartHold hold;
  const auto releases =
    run(hold, 60000, [](long t) { return State{milliseconds(t % 1000), 1}; });
  REQUIRE(releases.size() == 1);
  CHECK(releases[0] == 45000);
}

TEST_CASE("A new stream start holds the outputs again", "[StartHold]")
{
  sl::pi::StartHold hold;
  run(hold, 40000, [](long t) { return State{milliseconds(t), 0}; });
  const auto releases = run(hold, 40000, [](long t) { return State{milliseconds(t), 0}; });
  REQUIRE(releases.size() == 1);
  CHECK(releases[0] == 30000);
}
