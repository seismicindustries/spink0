/// @file
/// A push button read by polling, with its contact bounce removed.

#pragma once

#include <chrono>

namespace sl
{
namespace pi
{

/// Turns a polled button level into presses.
///
/// A press counts on the first closed sample after the button has been open for the
/// release settle; it needs no minimum time closed. Measured on the module (2026-11-20),
/// the buttons close cleanly and bounce for up to 1 ms on release, and one release closed
/// again for 45 ms: requiring the button to stay open for the settle before the next press
/// keeps both from counting twice. A button closed at the first sample counts no press
/// until it has been released.
class Debouncer
{
public:
  explicit Debouncer(std::chrono::microseconds releaseSettle) : m_releaseSettle(releaseSettle)
  {
  }

  /// One call per poll with the level read (@p closed) and the time of the read; true on a
  /// press.
  bool sample(bool closed, std::chrono::microseconds now)
  {
    if (!m_sampled)
    {
      m_sampled = true;
      m_pressed = closed;
      m_openSince = now;
      return false;
    }
    if (closed)
    {
      m_open = false;
      if (!m_pressed)
      {
        m_pressed = true;
        return true;
      }
      return false;
    }
    if (!m_open)
    {
      m_open = true;
      m_openSince = now;
    }
    if (m_pressed && now - m_openSince >= m_releaseSettle)
    {
      m_pressed = false;
    }
    return false;
  }

  /// True from a press until the button has stayed open for the release settle.
  bool pressed() const
  {
    return m_pressed;
  }

private:
  const std::chrono::microseconds m_releaseSettle;
  bool m_sampled{false};
  bool m_pressed{false};
  bool m_open{false};
  std::chrono::microseconds m_openSince{0};
};

} // namespace pi
} // namespace sl
