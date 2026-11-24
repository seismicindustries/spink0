/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Keeps the play state in a file, so that pinkd plays on after systemd restarts it.
///
/// The directory is the one systemd creates for `RuntimeDirectory=` under /run, which lives
/// in RAM: it survives a restart of pinkd (`RuntimeDirectoryPreserve=restart`) and is empty
/// after power-on, so the module starts stopped. The file exists while the module plays.
class PlayStateFile
{
public:
  /// An empty directory turns the file off: load() returns false and save() does nothing.
  explicit PlayStateFile(const std::string& directory_)
    : m_path(directory_.empty() ? std::string() : directory_ + "/playing")
  {
  }

  /// The directory systemd passes in RUNTIME_DIRECTORY; none outside systemd.
  static PlayStateFile fromEnvironment()
  {
    const char* directory = std::getenv("RUNTIME_DIRECTORY");
    return PlayStateFile(directory == nullptr ? std::string() : std::string(directory));
  }

  /// True when the module played when the file was last saved.
  bool load() const
  {
    return !m_path.empty() && std::ifstream(m_path).good();
  }

  void save(bool playing_) const
  {
    if (m_path.empty())
    {
      return;
    }
    if (playing_)
    {
      std::ofstream(m_path).flush();
    }
    else
    {
      std::remove(m_path.c_str());
    }
  }

private:
  std::string m_path;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
