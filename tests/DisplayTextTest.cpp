/// @file
/// Host tests for the display text: four characters, the dot lit on the third, so that the
/// fourth holds the tenth.

#include <catch.hpp>

#include "DisplayText.h"

#include <chrono>

using sl::pi::latencyText;
using std::chrono::microseconds;

TEST_CASE("The latency page shows tenths of a millisecond", "[DisplayText]")
{
  CHECK(latencyText(microseconds(23200)) == " 232");
  CHECK(latencyText(microseconds(99900)) == " 999");
  CHECK(latencyText(microseconds(23150)) == " 232"); // to the nearest tenth
}

TEST_CASE("The latency page shows a zero before the dot", "[DisplayText]")
{
  CHECK(latencyText(microseconds(0)) == "  00");
  CHECK(latencyText(microseconds(500)) == "  05");
}

TEST_CASE("The latency page shows the sign of a negative latency", "[DisplayText]")
{
  CHECK(latencyText(microseconds(-5200)) == " -52");
  CHECK(latencyText(microseconds(-500)) == " -05");
  CHECK(latencyText(microseconds(-99900)) == "-999");
}
