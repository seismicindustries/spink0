/// @file
/// Lets a new session clock offset from Link into the output gradually.

#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace sl
{
namespace pi
{

/// Smooths the jumps of the session timeline that Link's offset measurements cause.
///
/// Link measures the offset to the session's clock about every 30 s and applies each result
/// at once; each measurement is off by 1–3 ms, so the beat at a given host time jumps
/// (measured on the module, 2026-11-18/19). Once per buffer the filter compares the beat
/// the timeline gives with the beat the previous buffer and the tempo predict. A
/// difference at an unchanged tempo is a jump: the filter takes it back at once as a shift
/// of the host time the buffer is rendered at, and lets the shift decay with the time
/// constant. A jump of 3 ms then changes the clock's rate by at most 3 ms over the time
/// constant (33 ppm at 90 s). Jumps over the pass-at-once limit (a session joined or
/// reset), tempo changes and reset() take the timeline as it is.
///
/// buffer() and reset() run on the audio thread; takeLargestJumpUs() on another.
class OffsetFilter
{
public:
  OffsetFilter(double timeConstantUs, double passAtOnceUs)
    : m_timeConstantUs(timeConstantUs), m_passAtOnceUs(passAtOnceUs)
  {
  }

  /// @name Audio thread
  /// @{

  /// Once per buffer: its host time, and the beat and tempo the timeline gives there.
  /// Returns the shift to add to the buffer's host times when rendering it.
  std::chrono::microseconds buffer(std::chrono::microseconds hostTime, double beat, double tempo)
  {
    const auto hostUs = static_cast<double>(hostTime.count());
    if (!m_hasLast || m_reset || tempo != m_lastTempo)
    {
      m_shiftUs = 0.;
      m_reset = false;
    }
    else
    {
      const double elapsedUs = hostUs - m_lastHostUs;
      const double expected = m_lastBeat + elapsedUs * tempo / 60e6;
      const double jumpUs = (beat - expected) * 60e6 / tempo;
      m_shiftUs *= std::exp(-elapsedUs / m_timeConstantUs);
      if (std::abs(jumpUs) > m_passAtOnceUs)
      {
        m_shiftUs = 0.;
      }
      else
      {
        m_shiftUs -= jumpUs;
        recordJump(jumpUs);
      }
    }
    m_hasLast = true;
    m_lastHostUs = hostUs;
    m_lastBeat = beat;
    m_lastTempo = tempo;
    return std::chrono::microseconds(std::llround(m_shiftUs));
  }

  /// The next buffer takes the timeline as it is (play start).
  void reset()
  {
    m_reset = true;
  }

  /// @}
  /// @name Reading side
  /// @{

  /// The largest jump taken in since the previous call, µs, signed.
  std::int32_t takeLargestJumpUs()
  {
    return m_largestJumpUs.exchange(0, std::memory_order_relaxed);
  }

  /// @}

private:
  void recordJump(double jumpUs)
  {
    const auto jump = static_cast<std::int32_t>(std::lround(jumpUs));
    auto largest = m_largestJumpUs.load(std::memory_order_relaxed);
    while (std::abs(jump) > std::abs(largest)
           && !m_largestJumpUs.compare_exchange_weak(largest, jump, std::memory_order_relaxed))
    {
    }
  }

  const double m_timeConstantUs;
  const double m_passAtOnceUs;

  /// @name Audio thread only
  /// @{
  bool m_hasLast{false};
  bool m_reset{false};
  double m_lastHostUs{0.};
  double m_lastBeat{0.};
  double m_lastTempo{0.};
  double m_shiftUs{0.};
  /// @}

  std::atomic<std::int32_t> m_largestJumpUs{0};
};

} // namespace pi
} // namespace sl
