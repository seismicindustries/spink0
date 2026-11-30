/// @file
/// Host tests for ModeSwitch with stand-in helpers: shell scripts that log their argument and
/// exit with a given status, as `spink-net` does.

#include <catch.hpp>

#include "ModeSwitch.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include <unistd.h>

using sl::pi::ModeSwitch;
using Mode = sl::pi::ModeSwitch::Mode;
using Result = sl::pi::ModeSwitch::Result;
namespace fs = std::filesystem;

namespace
{

/// A directory with a stand-in helper that appends its arguments to `calls` and exits with
/// @p status_ after @p seconds_.
struct Helper
{
  explicit Helper(int status_, const char* seconds_ = "0")
    : dir(fs::temp_directory_path() / ("modeswitch-" + std::to_string(getpid()) + "-"
                                       + std::to_string(++s_count)))
  {
    fs::create_directories(dir);
    std::ofstream(path()) << "#!/bin/sh\nsleep " << seconds_ << "\necho \"$@\" >> '"
                          << (dir / "calls").string() << "'\nexit " << status_ << "\n";
    fs::permissions(path(), fs::perms::owner_all);
  }

  ~Helper()
  {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }

  std::string path() const
  {
    return (dir / "spink-net").string();
  }

  std::string calls() const
  {
    std::ifstream file(dir / "calls");
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  }

  fs::path dir;
  static inline int s_count = 0;
};

/// The result of the switch, polled as the display thread polls it, for at most 5 s.
Result waitForResult(ModeSwitch& switch_)
{
  for (int i = 0; i < 500; i++)
  {
    const auto result = switch_.take();
    if (result != Result::running)
    {
      return result;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return Result::running;
}

} // namespace

TEST_CASE("A switch passes its mode to the helper and succeeds with exit status 0",
  "[ModeSwitch]")
{
  const Mode modes[] = {Mode::accessPoint, Mode::knownNetworks};
  const char* arguments[] = {"ap\n", "known\n"};
  for (int i = 0; i < 2; i++)
  {
    Helper helper(0);
    ModeSwitch modeSwitch(helper.path());
    REQUIRE(modeSwitch.request(modes[i]));
    CHECK(waitForResult(modeSwitch) == Result::succeeded);
    CHECK(helper.calls() == arguments[i]);
  }
}

TEST_CASE("A helper that exits with another status fails the switch", "[ModeSwitch]")
{
  Helper helper(1);
  ModeSwitch modeSwitch(helper.path());
  REQUIRE(modeSwitch.request(Mode::knownNetworks));
  CHECK(waitForResult(modeSwitch) == Result::failed);
}

TEST_CASE("A helper that cannot be started fails the switch", "[ModeSwitch]")
{
  ModeSwitch modeSwitch("/nonexistent/spink-net");
  REQUIRE(modeSwitch.request(Mode::accessPoint));
  CHECK(waitForResult(modeSwitch) == Result::failed);
}

TEST_CASE("Without a request there is no result", "[ModeSwitch]")
{
  Helper helper(0);
  ModeSwitch modeSwitch(helper.path());
  CHECK(modeSwitch.take() == Result::none);
}

TEST_CASE("The result is taken once", "[ModeSwitch]")
{
  Helper helper(0);
  ModeSwitch modeSwitch(helper.path());
  REQUIRE(modeSwitch.request(Mode::knownNetworks));
  REQUIRE(waitForResult(modeSwitch) == Result::succeeded);
  CHECK(modeSwitch.take() == Result::none);
}

TEST_CASE("A request while a switch runs is refused, and the helper runs once", "[ModeSwitch]")
{
  Helper helper(0, "0.3");
  ModeSwitch modeSwitch(helper.path());
  REQUIRE(modeSwitch.request(Mode::accessPoint));
  CHECK(modeSwitch.take() == Result::running);
  CHECK_FALSE(modeSwitch.request(Mode::knownNetworks));
  CHECK(waitForResult(modeSwitch) == Result::succeeded);
  CHECK(helper.calls() == "ap\n");
}

TEST_CASE("A new request is taken once the result of the last one is taken", "[ModeSwitch]")
{
  Helper helper(0);
  ModeSwitch modeSwitch(helper.path());
  REQUIRE(modeSwitch.request(Mode::accessPoint));
  REQUIRE(waitForResult(modeSwitch) == Result::succeeded);
  REQUIRE(modeSwitch.request(Mode::knownNetworks));
  CHECK(waitForResult(modeSwitch) == Result::succeeded);
  CHECK(helper.calls() == "ap\nknown\n");
}
