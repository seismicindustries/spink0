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
  double tempo{120.};               //!< set on the module (a Link session's tempo wins)
  double loopLength{4.};            //!< beats
  std::string clockMultiplier{"1"}; //!< label, e.g. "1/4", "24"
  double analogOffsetMs{0.};
  double midiOffsetMs{0.};
  bool startStopSync{true}; //!< share start/stop with the Link session (file only)

  static std::string path();

  //! Missing file or unknown keys: defaults. Never throws.
  static Settings load();

  //! Written atomically (temp file + rename). Returns false if the file could not be written.
  bool save() const;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
