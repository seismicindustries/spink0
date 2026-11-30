/// @file
/// Runs a helper program and waits for it: spink-net for the WiFi modes, spink-persist for the
/// read-only root.

#pragma once

#include <string>
#include <vector>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Starts @p program_ with @p arguments_ through posix_spawn and waits for it; true when it
/// exits with 0. The helper starts with no signal blocked and SIGPIPE and SIGCHLD at their
/// defaults, whatever pinkd set for itself (daemonize() blocks SIGCHLD, for one); its output
/// goes to pinkd's, the journal. Never from the audio or the display thread: a helper can take
/// seconds.
bool runHelper(const std::string& program_, const std::vector<std::string>& arguments_);

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
