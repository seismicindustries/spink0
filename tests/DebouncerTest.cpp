/// @file
/// Host tests for Debouncer, driven as the display thread drives it: one sample per pass,
/// about every 500 µs, with a release settle of 20 ms. The patterns follow the bounce
/// measured on the module's buttons (2026-11-20): presses close cleanly, releases bounce
/// for up to 1 ms, and once a release reopened for 45 ms.

#include <catch.hpp>

#include "Debouncer.h"

#include <chrono>
#include <vector>

namespace
{

using std::chrono::microseconds;

const microseconds kPass{500};
const microseconds kReleaseSettle{20000};

/// Feeds @p closed one level per pass from @p t, advancing @p t; returns the passes that
/// reported a press, counted from 0.
std::vector<unsigned> feed(sl::pi::Debouncer& d, microseconds& t, const std::vector<bool>& closed)
{
  std::vector<unsigned> presses;
  for (unsigned i = 0; i < closed.size(); ++i)
  {
    if (d.sample(closed[i], t))
    {
      presses.push_back(i);
    }
    t += kPass;
  }
  return presses;
}

std::vector<bool> steady(bool closed, unsigned passes)
{
  return std::vector<bool>(passes, closed);
}

} // namespace

TEST_CASE("A press counts on the first closed sample", "[Debouncer]")
{
  sl::pi::Debouncer d(kReleaseSettle);
  microseconds t{1000000};
  CHECK(feed(d, t, steady(false, 100)).empty());
  CHECK(feed(d, t, steady(true, 100)) == std::vector<unsigned>{0});
  CHECK(d.pressed());
}

TEST_CASE("Bounce on the press gives one press", "[Debouncer]")
{
  sl::pi::Debouncer d(kReleaseSettle);
  microseconds t{1000000};
  feed(d, t, steady(false, 100));
  CHECK(feed(d, t, {true, false, true, false, false, true, true, true}) == std::vector<unsigned>{0});
}

TEST_CASE("Bounce on the release gives no second press", "[Debouncer]")
{
  sl::pi::Debouncer d(kReleaseSettle);
  microseconds t{1000000};
  feed(d, t, steady(false, 100));
  feed(d, t, steady(true, 200));
  CHECK(feed(d, t, {false, true, false, true, true, false, true, false}).empty());
  CHECK(feed(d, t, steady(false, 39)).empty());
  CHECK(d.pressed());
  CHECK(feed(d, t, steady(false, 2)).empty());
  CHECK_FALSE(d.pressed());
}

TEST_CASE("A release that closes again for 45 ms is one press", "[Debouncer]")
{
  sl::pi::Debouncer d(kReleaseSettle);
  microseconds t{1000000};
  feed(d, t, steady(false, 100));
  CHECK(feed(d, t, steady(true, 260)) == std::vector<unsigned>{0});
  CHECK(feed(d, t, {false, true, false}).empty());
  CHECK(feed(d, t, steady(true, 90)).empty());
  CHECK(feed(d, t, steady(false, 100)).empty());
  CHECK_FALSE(d.pressed());
}

TEST_CASE("A second press after a settled release counts again", "[Debouncer]")
{
  sl::pi::Debouncer d(kReleaseSettle);
  microseconds t{1000000};
  feed(d, t, steady(false, 100));
  CHECK(feed(d, t, steady(true, 100)) == std::vector<unsigned>{0});
  CHECK(feed(d, t, steady(false, 100)).empty());
  CHECK(feed(d, t, steady(true, 100)) == std::vector<unsigned>{0});
}

TEST_CASE("A button held at start counts no press until released", "[Debouncer]")
{
  sl::pi::Debouncer d(kReleaseSettle);
  microseconds t{1000000};
  CHECK(feed(d, t, steady(true, 100)).empty());
  CHECK(feed(d, t, steady(false, 100)).empty());
  CHECK(feed(d, t, steady(true, 100)) == std::vector<unsigned>{0});
}
