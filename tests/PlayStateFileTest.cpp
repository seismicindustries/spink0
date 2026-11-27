/// @file
/// Host tests for PlayStateFile: one instance saves as the run button does, a second one on
/// the same directory loads as a restarted pinkd does.

#include <catch.hpp>

#include "PlayStateFile.h"
#include "TemporaryDirectory.h"

namespace
{

using sl::pi::PlayStateFile;

/// A fresh, empty directory for one test, removed at the end.
class TemporaryDirectory : public sl::pi::test::TemporaryDirectory
{
public:
  TemporaryDirectory() : sl::pi::test::TemporaryDirectory("pink-play-state-")
  {
  }
};

} // namespace

TEST_CASE("An empty directory, as after power-on, loads as stopped", "[PlayStateFile]")
{
  TemporaryDirectory directory;
  CHECK_FALSE(PlayStateFile(directory.path()).load());
}

TEST_CASE("A restarted pinkd loads the state saved before", "[PlayStateFile]")
{
  TemporaryDirectory directory;
  PlayStateFile(directory.path()).save(true);
  CHECK(PlayStateFile(directory.path()).load());

  PlayStateFile(directory.path()).save(false);
  CHECK_FALSE(PlayStateFile(directory.path()).load());
}

TEST_CASE("Without a directory the state is not kept", "[PlayStateFile]")
{
  PlayStateFile none("");
  none.save(true);
  CHECK_FALSE(none.load());
}
