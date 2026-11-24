/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Timing of the rendered clock, buffer by buffer, for finding lost pulses on the device.
///
/// A lost pulse shows at the jack as one low lasting about 1.5 pulse periods: two pulses
/// merged. One buffer rendered with a host time far ahead of the next produces exactly that:
/// Engine stores the early pulse start, and the time since it stays negative, which counts
/// as inside the pulse, until the real one. The report tells the two ways a buffer can jump
/// apart: in host time (the host time filter) and in beats at the same host time (the Link
/// timeline).
///
/// Engine feeds it from the audio thread; main() takes a report once a minute. Only 32-bit
/// atomics cross threads, which are lock-free on the Zero's ARMv6.
class TimingDiagnostics
{
public:
  /// Buffers kept before a long low: 16 buffers are 370 ms at 11025 Hz, longer than the
  /// 1.5 pulse periods between the jump and the end of the low, for 16ths above 61 BPM.
  static constexpr std::size_t k_history{16};

  struct Report
  {
    std::uint32_t longLows;         ///< lows of the clock output longer than 1.25 periods
    std::int32_t longestLowUs;      ///< longest of them
    std::int32_t largestHostStepUs; ///< largest |host time step − buffer duration|
    std::int32_t largestBeatStepUs; ///< largest |beat step as time − host time step|
    bool hasHistory;                ///< the steps below end at the first long low
    std::array<std::int32_t, k_history> hostStepsUs; ///< oldest first
    std::array<std::int32_t, k_history> beatStepsUs; ///< oldest first
  };

  /// @name Audio thread
  /// @{

  /// Once per buffer, with the buffer's host time and the beat there.
  void buffer(std::int64_t hostTimeUs, double beat, double tempo, double bufferUs)
  {
    if (m_hasPrevious && tempo > 0.)
    {
      const double hostStep = static_cast<double>(hostTimeUs - m_previousHostUs);
      const auto hostError = clamp(hostStep - bufferUs);
      const auto beatError = clamp((beat - m_previousBeat) * 60e6 / tempo - hostStep);
      m_hostSteps[m_next] = hostError;
      m_beatSteps[m_next] = beatError;
      m_next = (m_next + 1) % k_history;
      raise(m_largestHostStep, std::abs(hostError));
      raise(m_largestBeatStep, std::abs(beatError));
    }
    m_previousHostUs = hostTimeUs;
    m_previousBeat = beat;
    m_hasPrevious = true;
  }

  /// When a low of the clock output ends.
  void lowEnded(double lengthUs, double periodUs)
  {
    if (lengthUs <= 1.25 * periodUs)
    {
      return;
    }
    m_longLows.fetch_add(1, std::memory_order_relaxed);
    raise(m_longestLow, clamp(lengthUs));
    if (!m_historyReady.load(std::memory_order_acquire))
    {
      for (std::size_t i = 0; i < k_history; ++i)
      {
        const auto from = (m_next + i) % k_history;
        m_hostHistory[i].store(m_hostSteps[from], std::memory_order_relaxed);
        m_beatHistory[i].store(m_beatSteps[from], std::memory_order_relaxed);
      }
      m_historyReady.store(true, std::memory_order_release);
    }
  }

  /// @}

  /// Main thread: the report since the previous call.
  Report take()
  {
    Report report{};
    report.longLows = m_longLows.exchange(0, std::memory_order_relaxed);
    report.longestLowUs = m_longestLow.exchange(0, std::memory_order_relaxed);
    report.largestHostStepUs = m_largestHostStep.exchange(0, std::memory_order_relaxed);
    report.largestBeatStepUs = m_largestBeatStep.exchange(0, std::memory_order_relaxed);
    report.hasHistory = m_historyReady.load(std::memory_order_acquire);
    if (report.hasHistory)
    {
      for (std::size_t i = 0; i < k_history; ++i)
      {
        report.hostStepsUs[i] = m_hostHistory[i].load(std::memory_order_relaxed);
        report.beatStepsUs[i] = m_beatHistory[i].load(std::memory_order_relaxed);
      }
      m_historyReady.store(false, std::memory_order_release);
    }
    return report;
  }

private:
  static std::int32_t clamp(double us)
  {
    const double limit = 2e9;
    return static_cast<std::int32_t>(std::lround(us > limit ? limit : us < -limit ? -limit : us));
  }

  static void raise(std::atomic<std::int32_t>& value, std::int32_t candidate)
  {
    auto current = value.load(std::memory_order_relaxed);
    while (candidate > current
           && !value.compare_exchange_weak(current, candidate, std::memory_order_relaxed))
    {
    }
  }

  /// @name Audio thread only
  /// @{
  std::int64_t m_previousHostUs{0};
  double m_previousBeat{0.};
  bool m_hasPrevious{false};
  std::array<std::int32_t, k_history> m_hostSteps{};
  std::array<std::int32_t, k_history> m_beatSteps{};
  std::size_t m_next{0}; ///< oldest entry, overwritten next
  /// @}

  /// @name Shared with main()
  /// @{
  std::atomic<std::uint32_t> m_longLows{0};
  std::atomic<std::int32_t> m_longestLow{0};
  std::atomic<std::int32_t> m_largestHostStep{0};
  std::atomic<std::int32_t> m_largestBeatStep{0};
  std::atomic<bool> m_historyReady{false};
  std::array<std::atomic<std::int32_t>, k_history> m_hostHistory{};
  std::array<std::atomic<std::int32_t>, k_history> m_beatHistory{};
  /// @}
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
