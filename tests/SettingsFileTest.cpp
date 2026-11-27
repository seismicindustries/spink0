/// @file
/// Host tests for SettingsFile: one instance saves as the transport page does, a second one on
/// the same directory loads as pinkd does after a power cycle.

#include <catch.hpp>

#include "SettingsFile.h"
#include "TemporaryDirectory.h"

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
