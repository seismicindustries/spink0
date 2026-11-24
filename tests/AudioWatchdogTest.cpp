/// @file
/// Host tests for AudioWatchdog, driven as main() drives it: one check a second with the
/// callback count, about 43 callbacks a second at 11025 Hz and 256 frames.

#include <catch.hpp>

#include "AudioWatchdog.h"

#include <cstdint>

namespace
{

using sl::pi::AudioWatchdog;
using Action = AudioWatchdog::Action;

const std::uint32_t kPerSecond{43};

} // namespace

TEST_CASE("The first check and a running stream ask for nothing", "[AudioWatchdog]")
{
  AudioWatchdog watchdog;
  CHECK_FALSE(watchdog.running());
  std::uint32_t callbacks = 0;
  for (int second = 0; second < 5; ++second)
  {
    CHECK(watchdog.check(callbacks) == Action::none);
    callbacks += kPerSecond;
  }
  CHECK(watchdog.running());
}

TEST_CASE("A stopped stream is reopened, retried, and reported when it runs again",
  "[AudioWatchdog]")
{
  AudioWatchdog watchdog;
  CHECK(watchdog.check(0) == Action::none);
  CHECK(watchdog.check(kPerSecond) == Action::none);

  CHECK(watchdog.check(kPerSecond) == Action::none);
  CHECK_FALSE(watchdog.running());
  CHECK(watchdog.check(kPerSecond) == Action::reopen);
  CHECK(watchdog.check(kPerSecond) == Action::retry);
  CHECK(watchdog.check(kPerSecond) == Action::retry);

  CHECK(watchdog.check(kPerSecond + 10) == Action::recovered);
  CHECK(watchdog.running());
  CHECK(watchdog.check(2 * kPerSecond + 10) == Action::none);
}

TEST_CASE("One check without a callback is not a stop", "[AudioWatchdog]")
{
  AudioWatchdog watchdog;
  CHECK(watchdog.check(0) == Action::none);
  CHECK(watchdog.check(0) == Action::none);
  CHECK(watchdog.check(kPerSecond) == Action::none);
  CHECK(watchdog.check(kPerSecond) == Action::none);
  CHECK(watchdog.check(2 * kPerSecond) == Action::none);
  CHECK(watchdog.running());
}

TEST_CASE("A single callback in a second counts as running", "[AudioWatchdog]")
{
  AudioWatchdog watchdog;
  CHECK(watchdog.check(100) == Action::none);
  CHECK(watchdog.check(101) == Action::none);
  CHECK(watchdog.running());
}

TEST_CASE("The callback count may wrap", "[AudioWatchdog]")
{
  AudioWatchdog watchdog;
  CHECK(watchdog.check(UINT32_MAX - 10) == Action::none);
  CHECK(watchdog.check(UINT32_MAX - 10 + kPerSecond) == Action::none);
  CHECK(watchdog.check(UINT32_MAX - 10 + kPerSecond) == Action::none);
  CHECK(watchdog.check(UINT32_MAX - 10 + kPerSecond) == Action::reopen);
}
