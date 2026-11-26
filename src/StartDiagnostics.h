/// @file
/// How the output time of each buffer settles after a stream start, measured in the audio
/// callback and read by another thread.

#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace sl
{
namespace pi
{

/// Measures, per buffer, two differences around the time at which the buffer reaches the DAC:
/// - the filter error: the output time DacTimeFilter gives the buffer, minus the buffer's own
///   DAC time (the clock read in the callback plus PortAudio's delay to the DAC);
/// - the DAC difference: PortAudio's delay to the DAC (`outputBufferDacTime - currentTime`)
///   minus the output latency the stream reports.
///
/// The audio callback calls buffer() once per buffer; another thread calls take() to read
/// the values since its last call. Both sides use 32-bit atomics only, which are lock-free
/// on the Pi Zero's ARMv6, so the callback never blocks.
class StartDiagnostics
{
public:
  /// A buffer for which PortAudio gave no DAC time.
  static constexpr std::int32_t k_noDacTime = std::numeric_limits<std::int32_t>::min();

  /// Values since the previous take().
  struct Report
  {
    std::int32_t largestFilterErrorUs; ///< the filter error largest in size, signed
    std::uint32_t dacBuffers;          ///< buffers with a DAC time
    std::int32_t dacDifferenceMinUs;   ///< the DAC difference, lowest
    std::int32_t dacDifferenceMaxUs;   ///< the DAC difference, highest
  };

  /// @name Audio thread
  /// @{

  /// Once per buffer: the filter error, and the DAC difference (or
  /// k_noDacTime), both in µs.
  void buffer(std::int32_t filterErrorUs, std::int32_t dacDifferenceUs)
  {
    auto largest = m_largestFilterError.load(std::memory_order_relaxed);
    while (std::abs(filterErrorUs) > std::abs(largest)
           && !m_largestFilterError.compare_exchange_weak(
             largest, filterErrorUs, std::memory_order_relaxed))
    {
    }
    if (dacDifferenceUs == k_noDacTime)
    {
      return;
    }
    m_dacBuffers.fetch_add(1, std::memory_order_relaxed);
    auto low = m_dacMin.load(std::memory_order_relaxed);
    while (dacDifferenceUs < low
           && !m_dacMin.compare_exchange_weak(low, dacDifferenceUs, std::memory_order_relaxed))
    {
    }
    auto high = m_dacMax.load(std::memory_order_relaxed);
    while (dacDifferenceUs > high
           && !m_dacMax.compare_exchange_weak(high, dacDifferenceUs, std::memory_order_relaxed))
    {
    }
  }

  /// @}

  /// Another thread: the values since the previous call.
  Report take()
  {
    Report report{};
    report.largestFilterErrorUs = m_largestFilterError.exchange(0, std::memory_order_relaxed);
    report.dacBuffers = m_dacBuffers.exchange(0, std::memory_order_relaxed);
    report.dacDifferenceMinUs = m_dacMin.exchange(k_empty_min, std::memory_order_relaxed);
    report.dacDifferenceMaxUs = m_dacMax.exchange(k_empty_max, std::memory_order_relaxed);
    return report;
  }

private:
  static constexpr std::int32_t k_empty_min = std::numeric_limits<std::int32_t>::max();
  static constexpr std::int32_t k_empty_max = std::numeric_limits<std::int32_t>::min() + 1;

  std::atomic<std::int32_t> m_largestFilterError{0};
  std::atomic<std::uint32_t> m_dacBuffers{0};
  std::atomic<std::int32_t> m_dacMin{k_empty_min};
  std::atomic<std::int32_t> m_dacMax{k_empty_max};
};

} // namespace pi
} // namespace sl
