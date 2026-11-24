/// @file
/// Audio dropouts, counted in the audio callback and read by another thread.

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace sl
{
namespace pi
{

/// Counts output underflows and late audio callbacks.
///
/// The audio callback calls callback() once per buffer; another thread calls take() to
/// read the counts since its last call. Both sides use 32-bit atomics only, which are
/// lock-free on the Pi Zero's ARMv6, so the callback never blocks.
class DropoutCounter
{
public:
  /// Counts since the previous take().
  struct Report
  {
    std::uint32_t underflows; ///< callbacks that PortAudio flagged with an output underflow
    std::uint32_t late;       ///< gaps between callbacks longer than the limit
    std::chrono::microseconds longestGap; ///< longest gap between callbacks, late or not
  };

  /// A gap between two callbacks longer than @p limit counts as late.
  explicit DropoutCounter(std::chrono::microseconds limit) : m_limit(limit)
  {
  }

  /// @name Audio callback side
  /// @{

  /// One call per buffer, with the host time at the call.
  void callback(std::chrono::microseconds now, bool underflow)
  {
    if (underflow)
    {
      m_underflows.fetch_add(1, std::memory_order_relaxed);
    }
    if (m_hasLast)
    {
      const auto gap = static_cast<std::uint32_t>((now - m_last).count());
      if (gap > m_limit.count())
      {
        m_late.fetch_add(1, std::memory_order_relaxed);
      }
      auto longest = m_longestGap.load(std::memory_order_relaxed);
      while (gap > longest
             && !m_longestGap.compare_exchange_weak(longest, gap, std::memory_order_relaxed))
      {
      }
    }
    m_last = now;
    m_hasLast = true;
  }

  /// @}
  /// @name Reading side
  /// @{

  /// The counts since the previous call, which are then zero again.
  Report take()
  {
    return {m_underflows.exchange(0, std::memory_order_relaxed),
      m_late.exchange(0, std::memory_order_relaxed),
      std::chrono::microseconds(m_longestGap.exchange(0, std::memory_order_relaxed))};
  }

  /// @}

private:
  const std::chrono::microseconds m_limit;

  /// @name Audio callback thread only
  /// @{
  std::chrono::microseconds m_last{0};
  bool m_hasLast{false};
  /// @}

  std::atomic<std::uint32_t> m_underflows{0};
  std::atomic<std::uint32_t> m_late{0};
  std::atomic<std::uint32_t> m_longestGap{0}; ///< µs
};

} // namespace pi
} // namespace sl
