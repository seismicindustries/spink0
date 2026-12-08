/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#include "Settings.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

// -------------------------------------------------------------------------------------------------

namespace
{

const char* kDefaultPath = "/var/lib/spink/settings.conf";
const char* kKeyAnalogOffset = "analog_offset_ms";
const char* kKeyMidiOffset = "midi_offset_ms";

bool parseNumber(const std::string& text_, double& value_)
{
  try
  {
    std::size_t used = 0;
    const double value = std::stod(text_, &used);
    if (used != text_.size())
    {
      return false;
    }
    value_ = value;
    return true;
  }
  catch (...)
  {
    return false;
  }
}

} // namespace

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

std::string Settings::path()
{
  const char* path = std::getenv("PINK_SETTINGS_FILE");
  return path != nullptr ? path : kDefaultPath;
}

// -------------------------------------------------------------------------------------------------

Settings Settings::load()
{
  Settings settings;
  std::ifstream file(path());
  std::string line;
  while (std::getline(file, line))
  {
    const auto equals = line.find('=');
    if (line.empty() || line[0] == '#' || equals == std::string::npos)
    {
      continue;
    }
    const auto key = line.substr(0, equals);
    const auto value = line.substr(equals + 1);
    if (key == kKeyAnalogOffset)
    {
      parseNumber(value, settings.analogOffsetMs);
    }
    else if (key == kKeyMidiOffset)
    {
      parseNumber(value, settings.midiOffsetMs);
    }
  }
  return settings;
}

// -------------------------------------------------------------------------------------------------

bool Settings::save() const
{
  std::ostringstream text;
  text << "# pinkd settings, written by pinkd (front panel settings menu)\n"
       << kKeyAnalogOffset << "=" << analogOffsetMs << "\n"
       << kKeyMidiOffset << "=" << midiOffsetMs << "\n";

  const std::string target = path();
  const std::string tmpPath = target + ".tmp";
  {
    std::ofstream file(tmpPath, std::ios::trunc);
    if (!file)
    {
      return false;
    }
    file << text.str();
    file.flush();
    if (!file)
    {
      return false;
    }
  }
  return std::rename(tmpPath.c_str(), target.c_str()) == 0;
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
