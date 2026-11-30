/// @file
/// Host tests for PeersPage, driven as the display thread drives it: turns of the encoder on the
/// peers page, pushes of run, page changes, one update per pass, and the end of a mode switch.

#include <catch.hpp>

#include "PeersPage.h"

#include <chrono>

using std::chrono::microseconds;
using sl::pi::PeersPage;
using Entry = sl::pi::PeersPage::Entry;

namespace
{

/// A page turned clockwise @p turns_ times from the peer count, the last turn at @p now_.
PeersPage turnedTo(int turns_, microseconds now_ = microseconds(1000))
{
  PeersPage page;
  for (int i = 0; i < turns_; i++)
  {
    page.turn(true, now_);
  }
  return page;
}

} // namespace

TEST_CASE("The peers page starts with the peer count", "[PeersPage]")
{
  PeersPage page;
  CHECK(page.shown() == Entry::peers);
  CHECK_FALSE(page.switching());
  CHECK_FALSE(page.requested());
}

TEST_CASE("Clockwise turns step through OFF, AP and nEt back to the peer count",
  "[PeersPage]")
{
  PeersPage page;
  const Entry expected[] = {
    Entry::off, Entry::accessPoint, Entry::knownNetworks, Entry::peers};
  for (const auto entry : expected)
  {
    page.turn(true, microseconds(1000));
    CHECK(page.shown() == entry);
  }
}

TEST_CASE("Counter-clockwise turns step the other way", "[PeersPage]")
{
  PeersPage page;
  const Entry expected[] = {
    Entry::knownNetworks, Entry::accessPoint, Entry::off, Entry::peers};
  for (const auto entry : expected)
  {
    page.turn(false, microseconds(1000));
    CHECK(page.shown() == entry);
  }
}

TEST_CASE("An entry goes back to the peer count after the timeout", "[PeersPage]")
{
  const microseconds turned(1000000);
  auto page = turnedTo(2, turned);
  CHECK_FALSE(page.update(turned + PeersPage::k_timeout - microseconds(1)));
  CHECK(page.shown() == Entry::accessPoint);
  CHECK(page.update(turned + PeersPage::k_timeout));
  CHECK(page.shown() == Entry::peers);
  CHECK_FALSE(page.update(turned + 2 * PeersPage::k_timeout)); // timed out once
}

TEST_CASE("Each turn starts the timeout again", "[PeersPage]")
{
  PeersPage page;
  page.turn(true, microseconds(0));
  const microseconds again = PeersPage::k_timeout - microseconds(1000);
  page.turn(true, again);
  CHECK_FALSE(page.update(again + PeersPage::k_timeout - microseconds(1)));
  CHECK(page.shown() == Entry::accessPoint);
}

TEST_CASE("Leaving the page brings back the peer count", "[PeersPage]")
{
  auto page = turnedTo(1);
  page.leavePage();
  CHECK(page.shown() == Entry::peers);
  CHECK_FALSE(page.update(microseconds(1000) + PeersPage::k_timeout));
}

TEST_CASE("A turn after the timeout shows the first entry for a full timeout again",
  "[PeersPage]")
{
  PeersPage page;
  page.turn(true, microseconds(0));
  CHECK(page.update(PeersPage::k_timeout));
  const microseconds again = PeersPage::k_timeout + microseconds(3000000);
  page.turn(true, again);
  CHECK(page.shown() == Entry::off);
  CHECK_FALSE(page.update(again + PeersPage::k_timeout - microseconds(1)));
  CHECK(page.shown() == Entry::off);
}

TEST_CASE("A push while OFF shows requests the power-off", "[PeersPage]")
{
  auto page = turnedTo(1);
  CHECK(page.push() == Entry::off);
  CHECK(page.requested());
  CHECK(page.shown() == Entry::peers);
}

TEST_CASE("A push while the peer count shows applies nothing", "[PeersPage]")
{
  PeersPage page;
  CHECK(page.push() == Entry::peers);
  CHECK_FALSE(page.requested());
  CHECK_FALSE(page.switching());
}

TEST_CASE("A power-off request stays: no timeout, turns and page changes leave it",
  "[PeersPage]")
{
  auto page = turnedTo(1, microseconds(0));
  REQUIRE(page.push() == Entry::off);
  CHECK_FALSE(page.update(2 * PeersPage::k_timeout));
  page.turn(true, 3 * PeersPage::k_timeout);
  page.leavePage();
  CHECK(page.requested());
  CHECK(page.shown() == Entry::peers);
  CHECK(page.push() == Entry::peers); // requested once
}

TEST_CASE("A push while a mode shows starts the switch to it", "[PeersPage]")
{
  const int turns[] = {2, 3};
  const Entry modes[] = {Entry::accessPoint, Entry::knownNetworks};
  for (int i = 0; i < 2; i++)
  {
    auto page = turnedTo(turns[i]);
    CHECK(page.push() == modes[i]);
    CHECK(page.switching());
    CHECK(page.shown() == modes[i]);
    CHECK_FALSE(page.requested());
  }
}

TEST_CASE("While a switch runs, the mode stays shown: no timeout, turns and pushes leave it",
  "[PeersPage]")
{
  auto page = turnedTo(3, microseconds(0));
  REQUIRE(page.push() == Entry::knownNetworks);
  CHECK_FALSE(page.update(2 * PeersPage::k_timeout));
  page.turn(true, 2 * PeersPage::k_timeout);
  page.turn(false, 2 * PeersPage::k_timeout);
  page.turn(false, 2 * PeersPage::k_timeout);
  CHECK(page.push() == Entry::peers);
  CHECK(page.switching());
  CHECK(page.shown() == Entry::knownNetworks);
}

TEST_CASE("A switch runs on when the page is left, and shows again when it comes back",
  "[PeersPage]")
{
  auto page = turnedTo(2);
  REQUIRE(page.push() == Entry::accessPoint);
  page.leavePage();
  CHECK(page.switching());
  CHECK(page.shown() == Entry::accessPoint);
}

TEST_CASE("A switch that ends well brings back the peer count", "[PeersPage]")
{
  auto page = turnedTo(2);
  REQUIRE(page.push() == Entry::accessPoint);
  page.switchEnded(true, microseconds(20000000));
  CHECK_FALSE(page.switching());
  CHECK(page.shown() == Entry::peers);
}

TEST_CASE("A failed switch shows Err for the timeout, then the peer count", "[PeersPage]")
{
  auto page = turnedTo(3);
  REQUIRE(page.push() == Entry::knownNetworks);
  const microseconds ended(30000000);
  page.switchEnded(false, ended);
  CHECK_FALSE(page.switching());
  CHECK(page.shown() == Entry::error);
  CHECK_FALSE(page.update(ended + PeersPage::k_timeout - microseconds(1)));
  CHECK(page.shown() == Entry::error);
  CHECK(page.update(ended + PeersPage::k_timeout));
  CHECK(page.shown() == Entry::peers);
}

TEST_CASE("Err gives way to a turn and to the next page", "[PeersPage]")
{
  auto page = turnedTo(3);
  REQUIRE(page.push() == Entry::knownNetworks);
  page.switchEnded(false, microseconds(30000000));
  page.turn(true, microseconds(31000000));
  CHECK(page.shown() == Entry::off);

  auto left = turnedTo(3);
  REQUIRE(left.push() == Entry::knownNetworks);
  left.switchEnded(false, microseconds(30000000));
  left.leavePage();
  CHECK(left.shown() == Entry::peers);
}

TEST_CASE("The end of a switch that was never started changes nothing", "[PeersPage]")
{
  auto page = turnedTo(1);
  page.switchEnded(false, microseconds(2000));
  CHECK(page.shown() == Entry::off);
  CHECK_FALSE(page.switching());
}

TEST_CASE("Run is ignored while a switch runs, and again once it has ended well", "[PeersPage]")
{
  auto page = turnedTo(3);
  CHECK_FALSE(page.runIgnored());
  REQUIRE(page.push() == Entry::knownNetworks);
  CHECK(page.runIgnored());
  page.switchEnded(true, microseconds(30000000));
  CHECK_FALSE(page.runIgnored());
}

TEST_CASE("Run is ignored while Err shows, and not after its timeout", "[PeersPage]")
{
  auto page = turnedTo(3);
  REQUIRE(page.push() == Entry::knownNetworks);
  const microseconds ended(30000000);
  page.switchEnded(false, ended);
  CHECK(page.runIgnored());
  page.update(ended + PeersPage::k_timeout);
  CHECK_FALSE(page.runIgnored());
}

TEST_CASE("Run is not ignored with the peer count or an entry shown", "[PeersPage]")
{
  PeersPage page;
  CHECK_FALSE(page.runIgnored());
  page.turn(true, microseconds(1000));
  CHECK(page.shown() == Entry::off);
  CHECK_FALSE(page.runIgnored());
}

TEST_CASE("A power-off that failed gives the page back: the peer count, run and turns work",
  "[PeersPage]")
{
  auto page = turnedTo(1);
  REQUIRE(page.push() == Entry::off);
  REQUIRE(page.requested());
  page.requestFailed();
  CHECK_FALSE(page.requested());
  CHECK(page.shown() == Entry::peers);
  CHECK_FALSE(page.runIgnored());
  page.turn(true, microseconds(2000));
  CHECK(page.shown() == Entry::off);
}

TEST_CASE("A failed request that was never made changes nothing", "[PeersPage]")
{
  auto page = turnedTo(2);
  page.requestFailed();
  CHECK(page.shown() == Entry::accessPoint);
  CHECK_FALSE(page.requested());
}
