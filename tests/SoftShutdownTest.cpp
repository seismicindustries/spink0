/// @file
/// Host tests for SoftShutdown, driven as the display thread drives it: turns of the encoder on
/// the peers page, page changes, and one update per pass.

#include <catch.hpp>

#include "SoftShutdown.h"

#include <chrono>

using std::chrono::microseconds;
using sl::pi::SoftShutdown;

TEST_CASE("The peers page starts with the peer count", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  CHECK_FALSE(shutdown.offShown());
}

TEST_CASE("A turn shows OFF, the next turn the peer count again", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  shutdown.turn(microseconds(1000));
  CHECK(shutdown.offShown());
  shutdown.turn(microseconds(2000));
  CHECK_FALSE(shutdown.offShown());
}

TEST_CASE("OFF goes back to the peer count after the timeout", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  const microseconds turned(1000000);
  shutdown.turn(turned);
  CHECK_FALSE(shutdown.update(turned + SoftShutdown::k_timeout - microseconds(1)));
  CHECK(shutdown.offShown());
  CHECK(shutdown.update(turned + SoftShutdown::k_timeout));
  CHECK_FALSE(shutdown.offShown());
  CHECK_FALSE(shutdown.update(turned + 2 * SoftShutdown::k_timeout)); // timed out once
}

TEST_CASE("Leaving the page brings back the peer count", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  shutdown.turn(microseconds(1000));
  shutdown.leavePage();
  CHECK_FALSE(shutdown.offShown());
  CHECK_FALSE(shutdown.update(microseconds(1000) + SoftShutdown::k_timeout));
}

TEST_CASE("A turn after the timeout shows OFF for a full timeout again", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  shutdown.turn(microseconds(0));
  CHECK(shutdown.update(SoftShutdown::k_timeout));
  const microseconds again = SoftShutdown::k_timeout + microseconds(3000000);
  shutdown.turn(again);
  CHECK(shutdown.offShown());
  CHECK_FALSE(shutdown.update(again + SoftShutdown::k_timeout - microseconds(1)));
  CHECK(shutdown.offShown());
}

TEST_CASE("A push while OFF shows requests the power-off", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  shutdown.turn(microseconds(1000));
  CHECK(shutdown.push());
  CHECK(shutdown.requested());
  CHECK_FALSE(shutdown.offShown());
}

TEST_CASE("A push while the peer count shows requests nothing", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  CHECK_FALSE(shutdown.push());
  CHECK_FALSE(shutdown.requested());
}

TEST_CASE("A request stays: no timeout, turns and page changes leave it", "[SoftShutdown]")
{
  SoftShutdown shutdown;
  shutdown.turn(microseconds(0));
  REQUIRE(shutdown.push());
  CHECK_FALSE(shutdown.update(2 * SoftShutdown::k_timeout));
  shutdown.turn(3 * SoftShutdown::k_timeout);
  shutdown.leavePage();
  CHECK(shutdown.requested());
  CHECK_FALSE(shutdown.offShown());
  CHECK_FALSE(shutdown.push()); // requested once
}
