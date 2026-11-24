/// @file
/// Host tests for QuadratureDecoder, fed with the encoder's A and B levels once per
/// display pass. The module's encoder has a detent at A0B0 and at A1B1; clockwise runs
/// A1B1, A0B1, A0B0, A1B0, A1B1.

#include <catch.hpp>

#include "QuadratureDecoder.h"

#include <utility>
#include <vector>

namespace
{

using Levels = std::vector<std::pair<bool, bool>>;

/// Feeds the (A, B) levels and returns the steps in order.
std::vector<int> feed(sl::pi::QuadratureDecoder& q, const Levels& levels)
{
  std::vector<int> steps;
  for (const auto& l : levels)
  {
    const int s = q.sample(l.first, l.second);
    if (s != 0)
    {
      steps.push_back(s);
    }
  }
  return steps;
}

} // namespace

TEST_CASE("Each detent clockwise gives one step", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  // clang-format off
  CHECK(feed(q, {
    //A	B
    {1,	1},
    {0,	1},
    {0,	0},
    {1,	0},
    {1,	1}}) == std::vector<int>{1, 1});
  // clang-format on
}

TEST_CASE("Each detent counter-clockwise gives one step back", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  // clang-format off
  CHECK(feed(q, {
    //A	B
    {1,	1},
    {1,	0},
    {0,	0},
    {0,	1},
    {1,	1}}) == std::vector<int>{-1, -1});
  // clang-format on
}

TEST_CASE("Bounce at a detent gives no step", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  CHECK(feed(q, {{1, 1}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {1, 1}}).empty());
}

TEST_CASE("Bounce on the way and on arrival gives one step", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  CHECK(feed(q, {{1, 1}, {0, 1}, {1, 1}, {0, 1}, {0, 0}, {0, 1}, {0, 0}, {0, 0}})
        == std::vector<int>{1});
}

TEST_CASE("Half a detent and back gives no step", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  CHECK(feed(q, {{0, 0}, {1, 0}, {0, 0}}).empty());
}

TEST_CASE("A skipped detent during a spin still gives its step", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  // A0B0 is skipped between A0B1 and A1B0.
  CHECK(feed(q, {{1, 1}, {0, 1}, {1, 0}, {1, 1}}) == std::vector<int>{1, 1});
}

TEST_CASE("A jump from detent to detent counts in the last direction", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  // A1B0 is skipped between A0B0 and A1B1.
  CHECK(feed(q, {{1, 1}, {0, 1}, {0, 0}, {1, 1}}) == std::vector<int>{1, 1});
  // The same counter-clockwise: A0B1 is skipped between A0B0 and A1B1.
  sl::pi::QuadratureDecoder back;
  CHECK(feed(back, {{1, 1}, {1, 0}, {0, 0}, {1, 1}}) == std::vector<int>{-1, -1});
}

TEST_CASE("A jump before any turn counts nothing", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  CHECK(feed(q, {{1, 1}, {0, 0}, {0, 0}}).empty());
}

TEST_CASE("The first sample gives no step", "[QuadratureDecoder]")
{
  sl::pi::QuadratureDecoder q;
  CHECK(q.sample(false, false) == 0);
}
