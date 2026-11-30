/// @file
/// Host tests for runHelper() with stand-in helpers: shell scripts that log their arguments and
/// exit with a given status.

#include <catch.hpp>

#include "RunHelper.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <unistd.h>

namespace fs = std::filesystem;

namespace
{

/// A stand-in helper in a directory of its own: appends its arguments to `calls` and exits with
/// @p status_.
struct Script
{
  explicit Script(int status_)
    : dir(fs::temp_directory_path()
          / ("runhelper-" + std::to_string(getpid()) + "-" + std::to_string(++s_count)))
  {
    fs::create_directories(dir);
    std::ofstream(path()) << "#!/bin/sh\necho \"$@\" >> '" << (dir / "calls").string()
                          << "'\nexit " << status_ << "\n";
    fs::permissions(path(), fs::perms::owner_all);
  }

  ~Script()
  {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }

  std::string path() const
  {
    return (dir / "helper").string();
  }

  std::string calls() const
  {
    std::ifstream file(dir / "calls");
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  }

  fs::path dir;
  static inline int s_count = 0;
};

} // namespace

TEST_CASE("A helper that exits with 0 succeeds and gets its arguments", "[RunHelper]")
{
  Script script(0);
  CHECK(sl::pi::runHelper(script.path(), {"/var/lib/pinkd", "two words"}));
  CHECK(script.calls() == "/var/lib/pinkd two words\n");
}

TEST_CASE("A helper that exits with another status fails", "[RunHelper]")
{
  Script script(3);
  CHECK_FALSE(sl::pi::runHelper(script.path(), {}));
  CHECK(script.calls() == "\n");
}

TEST_CASE("A helper that cannot be started fails", "[RunHelper]")
{
  CHECK_FALSE(sl::pi::runHelper("/nonexistent/helper", {"x"}));
}
