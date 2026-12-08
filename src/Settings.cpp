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
const char* kKeyTempo = "tempo";
const char* kKeyLoopLength = "loop_length";
const char* kKeyClockMultiplier = "clock_multiplier";
const char* kKeyAnalogOffset = "analog_offset_ms";
const char* kKeyMidiOffset = "midi_offset_ms";
const char* kKeyStartStopSync = "start_stop_sync";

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
    double number = 0.;
    if (key == kKeyTempo)
    {
      if (parseNumber(value, number) && number >= 20. && number <= 999.)
      {
        settings.tempo = number;
      }
    }
    else if (key == kKeyLoopLength)
    {
      if (parseNumber(value, number) && number > 0. && number <= 999.)
      {
        settings.loopLength = number;
      }
    }
    else if (key == kKeyClockMultiplier)
    {
      settings.clockMultiplier = value; // checked against the known labels by Pink
    }
    else if (key == kKeyStartStopSync)
    {
      if (parseNumber(value, number))
      {
        settings.startStopSync = number != 0.;
      }
    }
    else if (key == kKeyAnalogOffset)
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
  text.precision(10);
  text << "# pinkd settings, written by pinkd. Edit only while pinkd is stopped.\n"
       << kKeyTempo << "=" << tempo << "\n"
       << kKeyLoopLength << "=" << loopLength << "\n"
       << kKeyClockMultiplier << "=" << clockMultiplier << "\n"
       << kKeyAnalogOffset << "=" << analogOffsetMs << "\n"
       << kKeyMidiOffset << "=" << midiOffsetMs << "\n"
       << kKeyStartStopSync << "=" << (startStopSync ? 1 : 0) << "\n";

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
