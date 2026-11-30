/// @file
/// The display's text for a value: four characters, one per digit. The display lights the dot
/// on the third digit, so a value with one decimal leaves the dot out of its text.

#pragma once

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// The latency page's text: the latency in tenths of a millisecond, at least one digit before
/// the dot, the sign in front (`23.2` is " 232", `-0.5` is " -05").
inline std::string latencyText(std::chrono::microseconds latency_)
{
  const long tenths = std::lround(static_cast<double>(latency_.count()) / 100.);
  std::string digits = std::to_string(std::labs(tenths));
  if (digits.size() < 2)
  {
    digits.insert(0, 1, '0');
  }
  if (tenths < 0)
  {
    digits.insert(0, 1, '-');
  }
  return std::string(digits.size() < 4 ? 4 - digits.size() : 0, ' ') + digits;
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
