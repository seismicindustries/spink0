/// @file
/// The module's settings, kept in a file across power cycles.

#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
  /// The latency of a module without a latency line: the path after the DAC (VideoCore, PWM,
  /// the analog stage), which the Pi does not report. Measured against Live 12.4 with an
  /// Audient iD44, the recording tracks' monitoring and Keep Latency off: 17.2 ms against Live's
  /// output looped back into the interface, 16.4 ms against Live's resampled audio. Interfaces
  /// that report their own latency differently move it by a few ms (Roland VT-4: 23.1 ms).
  static constexpr std::chrono::microseconds k_defaultLatency{17000};

  /// The latency page's range, either way.
  static constexpr std::chrono::microseconds k_latencyLimit{99900};

  /// @p latency_ held within the latency page's range.
  static std::chrono::microseconds limitLatency(std::chrono::microseconds latency_)
  {
    return std::clamp(latency_, -k_latencyLimit, k_latencyLimit);
  }

  struct Settings
  {
    bool startStopSync{false}; ///< Link's start/stop sync: `Sync` on the transport page
    std::chrono::microseconds latency{k_defaultLatency}; ///< the latency page; larger is earlier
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

  /// The directory of the file; empty when the file is off.
  const std::string& directory() const
  {
    return m_directory;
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
      else if (line.rfind(k_latencyKey, 0) == 0)
      {
        readLatency(line.substr(std::strlen(k_latencyKey)), settings.latency);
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
                                + (settings_.startStopSync ? "1" : "0") + "\n" + k_latencyKey
                                + std::to_string(settings_.latency.count()) + "\n";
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
  static constexpr const char* k_latencyKey = "latencyUs=";

  /// Sets @p latency_ from @p value_ (whole µs) when it is a number within the latency page's
  /// range; leaves it otherwise.
  static void readLatency(const std::string& value_, std::chrono::microseconds& latency_)
  {
    if (value_.empty() || value_.size() > 7)
    {
      return;
    }
    char* end = nullptr;
    const long value = std::strtol(value_.c_str(), &end, 10);
    if (*end != '\0' || std::labs(value) > k_latencyLimit.count())
    {
      return;
    }
    latency_ = std::chrono::microseconds(value);
  }

  std::string path() const
  {
    return m_directory + "/settings";
  }

  std::string m_directory;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
