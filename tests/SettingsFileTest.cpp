/// @file
/// Host tests for SettingsFile: one instance saves as the transport page does, a second one on
/// the same directory loads as pinkd does after a power cycle.

#include <catch.hpp>

#include "SettingsFile.h"
#include "TemporaryDirectory.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{

using sl::pi::SettingsFile;

class TemporaryDirectory : public sl::pi::test::TemporaryDirectory
{
public:
  TemporaryDirectory() : sl::pi::test::TemporaryDirectory("pink-settings-")
  {
  }
};

void writeFile(const TemporaryDirectory& directory_, const std::string& content_)
{
  std::ofstream(directory_.path() + "/settings") << content_;
}

} // namespace

TEST_CASE("A fresh module loads FrEE", "[SettingsFile]")
{
  TemporaryDirectory directory;
  CHECK_FALSE(SettingsFile(directory.path()).load().startStopSync);
}

TEST_CASE("A saved setting loads after a power cycle", "[SettingsFile]")
{
  TemporaryDirectory directory;
  SettingsFile(directory.path()).save({true});
  CHECK(SettingsFile(directory.path()).load().startStopSync);

  SettingsFile(directory.path()).save({false});
  CHECK_FALSE(SettingsFile(directory.path()).load().startStopSync);
}

TEST_CASE("A save leaves only the settings file behind", "[SettingsFile]")
{
  TemporaryDirectory directory;
  SettingsFile(directory.path()).save({true});
  int files = 0;
  for (const auto& entry : std::filesystem::directory_iterator(directory.path()))
  {
    ++files;
    CHECK(entry.path().filename() == "settings");
  }
  CHECK(files == 1);
}

TEST_CASE("Without a directory the settings are not kept", "[SettingsFile]")
{
  SettingsFile file{std::string()};
  file.save({true});
  CHECK_FALSE(file.load().startStopSync);
}

TEST_CASE("A damaged file gives the defaults for what it cannot read", "[SettingsFile]")
{
  TemporaryDirectory directory;
  writeFile(directory, "startStopSync=yes\n");
  CHECK_FALSE(SettingsFile(directory.path()).load().startStopSync);

  writeFile(directory, "\x01\x02garbage\nstartStopSync=1"); // no newline at the end
  CHECK(SettingsFile(directory.path()).load().startStopSync);

  writeFile(directory, "somethingElse=1\n");
  CHECK_FALSE(SettingsFile(directory.path()).load().startStopSync);
}

TEST_CASE("A fresh module loads the latency measured on the module", "[SettingsFile]")
{
  TemporaryDirectory directory;
  CHECK(SettingsFile(directory.path()).load().latency == std::chrono::microseconds(17000));
}

TEST_CASE("A saved latency loads after a power cycle", "[SettingsFile]")
{
  TemporaryDirectory directory;
  SettingsFile(directory.path()).save({true, std::chrono::microseconds(12300)});
  const auto settings = SettingsFile(directory.path()).load();
  CHECK(settings.startStopSync);
  CHECK(settings.latency == std::chrono::microseconds(12300));

  SettingsFile(directory.path()).save({false, std::chrono::microseconds(-4500)});
  CHECK(SettingsFile(directory.path()).load().latency == std::chrono::microseconds(-4500));
}

TEST_CASE("A file without a latency line keeps the measured latency", "[SettingsFile]")
{
  TemporaryDirectory directory;
  writeFile(directory, "startStopSync=1\n");
  const auto settings = SettingsFile(directory.path()).load();
  CHECK(settings.startStopSync);
  CHECK(settings.latency == std::chrono::microseconds(17000));
}

TEST_CASE("A latency outside the page's range or unreadable gives the default", "[SettingsFile]")
{
  TemporaryDirectory directory;
  const auto loaded = [&](const std::string& line_) {
    writeFile(directory, line_ + "\n");
    return SettingsFile(directory.path()).load().latency.count();
  };
  CHECK(loaded("latencyUs=99900") == 99900);
  CHECK(loaded("latencyUs=-99900") == -99900);
  CHECK(loaded("latencyUs=99901") == 17000);
  CHECK(loaded("latencyUs=-100000") == 17000);
  CHECK(loaded("latencyUs=12x") == 17000);
  CHECK(loaded("latencyUs=") == 17000);
  CHECK(loaded("latencyUs=99999999999999999999") == 17000);
}

TEST_CASE("A latency beyond the page's range is held at its end", "[SettingsFile]")
{
  using std::chrono::microseconds;
  CHECK(SettingsFile::limitLatency(microseconds(23200)) == microseconds(23200));
  CHECK(SettingsFile::limitLatency(microseconds(100000)) == microseconds(99900));
  CHECK(SettingsFile::limitLatency(microseconds(-100000)) == microseconds(-99900));
}
