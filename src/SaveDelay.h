/// @file
/// When a changed setting is saved.

#pragma once

#include <chrono>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// A save of the settings comes k_delay after the last change, so that a turn of the encoder
/// through many detents saves once. Each save writes and syncs the file, and with the
/// read-only root on, spink-persist remounts the real root for it; both run on pinkd's main
/// loop, which also tells systemd's watchdog that pinkd lives. A change still pending at the
/// exit is saved then (pending()).
class SaveDelay
{
public:
  using Clock = std::chrono::steady_clock;

  static constexpr std::chrono::milliseconds k_delay{2000};

  /// A setting changed at @p now_.
  void changed(Clock::time_point now_)
  {
    m_pending = true;
    m_changedAt = now_;
  }

  /// True from k_delay after the last change until saved().
  bool due(Clock::time_point now_) const
  {
    return m_pending && now_ - m_changedAt >= k_delay;
  }

  /// True from a change until saved().
  bool pending() const
  {
    return m_pending;
  }

  void saved()
  {
    m_pending = false;
  }

private:
  bool m_pending{false};
  Clock::time_point m_changedAt{};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
