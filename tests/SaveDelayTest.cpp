/// @file
/// Host tests for SaveDelay, driven as Pink and pinkd's main loop drive it: changes from the
/// encoder, a check on every pass of the main loop, the save, and the exit.

#include <catch.hpp>

#include "SaveDelay.h"

#include <chrono>

using sl::pi::SaveDelay;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

namespace
{

const Clock::time_point kT0{std::chrono::seconds(1000)};

} // namespace

TEST_CASE("Without a change no save is due", "[SaveDelay]")
{
  SaveDelay delay;
  CHECK_FALSE(delay.pending());
  CHECK_FALSE(delay.due(kT0));
}

TEST_CASE("A change is due the delay after it, not before", "[SaveDelay]")
{
  SaveDelay delay;
  delay.changed(kT0);
  CHECK(delay.pending());
  CHECK_FALSE(delay.due(kT0));
  CHECK_FALSE(delay.due(kT0 + SaveDelay::k_delay - milliseconds(1)));
  CHECK(delay.due(kT0 + SaveDelay::k_delay));
}

TEST_CASE("Each change starts the delay again, so a turn through many detents saves once",
  "[SaveDelay]")
{
  SaveDelay delay;
  for (int detent = 0; detent < 40; ++detent)
  {
    delay.changed(kT0 + milliseconds(100 * detent));
    CHECK_FALSE(delay.due(kT0 + milliseconds(100 * detent + 50)));
  }
  const auto last = kT0 + milliseconds(3900);
  CHECK_FALSE(delay.due(last + SaveDelay::k_delay - milliseconds(1)));
  CHECK(delay.due(last + SaveDelay::k_delay));
}

TEST_CASE("Once saved, nothing is due until the next change", "[SaveDelay]")
{
  SaveDelay delay;
  delay.changed(kT0);
  delay.saved();
  CHECK_FALSE(delay.pending());
  CHECK_FALSE(delay.due(kT0 + SaveDelay::k_delay));
  delay.changed(kT0 + SaveDelay::k_delay);
  CHECK(delay.pending());
}
