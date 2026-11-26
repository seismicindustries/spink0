/// @file
/// The time at which each audio buffer reaches the DAC, smoothed over the last buffers.

#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace sl
{
namespace pi
{

/// A straight line through the last k_points (frames handed over, DAC time) pairs, one per
/// audio buffer; returns the line's DAC time for the newest buffer.
///
/// The DAC time is the clock read in the audio callback plus PortAudio's delay to the DAC
/// (`outputBufferDacTime - currentTime`). On the module the callbacks come in bursts: their
/// times scatter by 2.9–3.0 ms RMS around a straight line, while the DAC times scatter by
/// 0.23–0.47 ms, since the delay takes up most of a burst (traces of 10 starts, 2026-11-25).
/// Link's HostTimeFilter, fed with the callback times, was 0.1–1.4 ms off for about 20 s
/// after a stream start; a line through the DAC times of the first 3 s lay within 0.15–0.74
/// ms of the steady one in 9 of 10 starts.
///
/// After an underflow the frames handed over since play later than the line says: reset()
/// starts the line again from the next point. Audio thread only.
class DacTimeFilter
{
public:
  static constexpr std::size_t k_points = 512;

  /// Adds the buffer that starts after @p frames frames, with DAC time @p dacTimeUs (µs on
  /// the clock), and returns the line's DAC time for it.
  std::chrono::microseconds outputTime(double frames, std::int64_t dacTimeUs)
  {
    if (m_count == 0)
    {
      m_originY = dacTimeUs;
    }
    m_x[m_next] = frames;
    m_y[m_next] = static_cast<double>(dacTimeUs - m_originY);
    m_next = (m_next + 1) % k_points;
    m_count = m_count < k_points ? m_count + 1 : k_points;

    double mx = 0.;
    double my = 0.;
    for (std::size_t i = 0; i < m_count; ++i)
    {
      mx += m_x[i];
      my += m_y[i];
    }
    mx /= static_cast<double>(m_count);
    my /= static_cast<double>(m_count);
    double sxy = 0.;
    double sxx = 0.;
    for (std::size_t i = 0; i < m_count; ++i)
    {
      sxy += (m_x[i] - mx) * (m_y[i] - my);
      sxx += (m_x[i] - mx) * (m_x[i] - mx);
    }
    const double slope = sxx > 0. ? sxy / sxx : 0.;
    return std::chrono::microseconds(
      m_originY + std::llround(my + slope * (frames - mx)));
  }

  /// The next point starts a new line.
  void reset()
  {
    m_count = 0;
    m_next = 0;
  }

private:
  std::array<double, k_points> m_x{};
  std::array<double, k_points> m_y{};
  std::size_t m_count{0};
  std::size_t m_next{0};
  std::int64_t m_originY{0};
};

} // namespace pi
} // namespace sl
