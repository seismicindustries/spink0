/// @file
/// Host tests for TurnSpeed, driven as the display thread drives it: one call per detent with
/// its direction and the time it was read.

#include <catch.hpp>

#include "TurnSpeed.h"

#include <chrono>

using std::chrono::microseconds;
using sl::pi::TurnSpeed;
using Speed = sl::pi::TurnSpeed::Speed;

TEST_CASE("The first detent is discrete", "[TurnSpeed]")
{
  TurnSpeed speed;
  CHECK(speed.detent(true, microseconds(1000)) == Speed::discrete);
}

TEST_CASE("Detents over 50 ms apart are discrete, 20 to 50 ms fluent, under 20 ms fast",
  "[TurnSpeed]")
{
  const struct
  {
    long long gapUs;
    Speed speed;
  } cases[] = {
    {200000, Speed::discrete},
    {50001, Speed::discrete},
    {50000, Speed::fluent},
    {35000, Speed::fluent},
    {20000, Speed::fluent},
    {19999, Speed::fast},
    {5000, Speed::fast},
  };
  for (const auto& c : cases)
  {
    INFO("gap " << c.gapUs << " us");
    TurnSpeed speed;
    speed.detent(true, microseconds(1000000));
    CHECK(speed.detent(true, microseconds(1000000 + c.gapUs)) == c.speed);
  }
}

TEST_CASE("A change of direction is discrete", "[TurnSpeed]")
{
  TurnSpeed speed;
  microseconds now(1000000);
  speed.detent(true, now);
  for (int i = 0; i < 5; i++)
  {
    now += microseconds(10000);
    REQUIRE(speed.detent(true, now) == Speed::fast);
  }
  now += microseconds(10000);
  CHECK(speed.detent(false, now) == Speed::discrete);
  now += microseconds(10000);
  CHECK(speed.detent(false, now) == Speed::fast);
}

TEST_CASE("A pause after a spin is discrete again", "[TurnSpeed]")
{
  TurnSpeed speed;
  microseconds now(1000000);
  for (int i = 0; i < 5; i++)
  {
    now += microseconds(10000);
    speed.detent(false, now);
  }
  now += microseconds(500000);
  CHECK(speed.detent(false, now) == Speed::discrete);
}

TEST_CASE("The steps per detent: 0.1, 1 and 5 BPM; 0.1, 1 and 5 ms", "[TurnSpeed]")
{
  CHECK(sl::pi::tempoStep(Speed::discrete) == Approx(0.1));
  CHECK(sl::pi::tempoStep(Speed::fluent) == Approx(1.));
  CHECK(sl::pi::tempoStep(Speed::fast) == Approx(5.));
  CHECK(sl::pi::latencyStep(Speed::discrete) == microseconds(100));
  CHECK(sl::pi::latencyStep(Speed::fluent) == microseconds(1000));
  CHECK(sl::pi::latencyStep(Speed::fast) == microseconds(5000));
}
