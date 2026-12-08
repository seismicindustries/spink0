/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <string>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

//! Settings kept across restarts, as "key=value" lines. Default path /var/lib/spink/settings.conf
//! (systemd StateDirectory of pinkd.service), $PINK_SETTINGS_FILE overrides it.
struct Settings
{
  double analogOffsetMs{0.};
  double midiOffsetMs{0.};

  static std::string path();

  //! Missing file or unknown keys: defaults. Never throws.
  static Settings load();

  //! Written atomically (temp file + rename). Returns false if the file could not be written.
  bool save() const;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
