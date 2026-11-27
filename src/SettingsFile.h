/// @file
/// The module's settings, kept in a file across power cycles.

#pragma once

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include <fcntl.h>
#include <unistd.h>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Keeps the settings set on the module in the file `settings` in a directory that survives a
/// power cycle: the one systemd creates for `StateDirectory=` under /var/lib. One line per
/// setting, `name=value`. A missing, unreadable or damaged file gives the defaults.
class SettingsFile
{
public:
  struct Settings
  {
    bool startStopSync{false}; ///< Link's start/stop sync: `Sync` on the transport page
  };

  /// An empty directory turns the file off: load() gives the defaults and save() does nothing.
  explicit SettingsFile(const std::string& directory_)
    : m_directory(directory_)
  {
  }

  /// The directory systemd passes in STATE_DIRECTORY; none outside systemd.
  static SettingsFile fromEnvironment()
  {
    const char* directory = std::getenv("STATE_DIRECTORY");
    return SettingsFile(directory == nullptr ? std::string() : std::string(directory));
  }

  /// The settings in the file; each setting the file does not hold in a readable line keeps
  /// its default.
  Settings load() const
  {
    Settings settings;
    if (m_directory.empty())
    {
      return settings;
    }
    std::ifstream file(path());
    std::string line;
    while (std::getline(file, line))
    {
      if (line == "startStopSync=0" || line == "startStopSync=1")
      {
        settings.startStopSync = line.back() == '1';
      }
    }
    return settings;
  }

  /// Writes @p settings_ to a temporary file, syncs it to the card and renames it over the
  /// file, so that a power-off at any moment leaves either the old or the new file. Called
  /// only when a setting changes. False when any step failed; the old file then stays.
  bool save(const Settings& settings_) const
  {
    if (m_directory.empty())
    {
      return false;
    }
    const std::string content = std::string("startStopSync=")
                                + (settings_.startStopSync ? "1" : "0") + "\n";
    const std::string temporary = path() + ".new";
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
    {
      return false;
    }
    const bool written = ::write(fd, content.data(), content.size())
                           == static_cast<ssize_t>(content.size())
                         && ::fsync(fd) == 0;
    ::close(fd);
    if (!written || std::rename(temporary.c_str(), path().c_str()) != 0)
    {
      std::remove(temporary.c_str());
      return false;
    }
    const int directory = ::open(m_directory.c_str(), O_RDONLY);
    if (directory >= 0)
    {
      ::fsync(directory); // the rename itself on the card
      ::close(directory);
    }
    return true;
  }

private:
  std::string path() const
  {
    return m_directory + "/settings";
  }

  std::string m_directory;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
