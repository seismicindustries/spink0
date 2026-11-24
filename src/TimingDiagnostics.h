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
/// A lost pulse leaves two pulse starts more than one period apart, whichever level the
/// output holds in between: a pulse start missed leaves it at the idle level, two pulses
/// merged leave it at the pulse level. The report tells the two ways a buffer can jump
/// apart: in host time (the host time filter) and in beats at the same host time (the Link
/// timeline).
///
/// Engine feeds it from the audio thread; main() takes a report once a minute. Only 32-bit
/// atomics cross threads, which are lock-free on the Zero's ARMv6.
class TimingDiagnostics
{
public:
  /// Buffers kept before a lost pulse: 16 buffers are 370 ms at 11025 Hz, longer than the
  /// two pulse periods between the jump and the next pulse start, for 16ths above 81 BPM.
  static constexpr std::size_t k_history{16};

  struct Report
  {
    std::uint32_t lostPulses;          ///< pulses missing between two pulse starts
    std::int32_t longestPulsePeriodUs; ///< longest time from one pulse start to the next
    std::int32_t largestHostStepUs; ///< largest |host time step − buffer duration|
    std::int32_t largestBeatStepUs; ///< largest |beat step as time − host time step|
    std::int32_t largestOffsetJumpUs; ///< largest jump of Link's offset smoothed (Engine adds it)
    bool hasHistory;                ///< the steps below end at the first lost pulse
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

  /// When a pulse of the clock output starts, @p sinceLastUs after the one before.
  void pulseStarted(double sinceLastUs, double periodUs)
  {
    raise(m_longestPulsePeriod, clamp(sinceLastUs));
    if (sinceLastUs <= 1.5 * periodUs)
    {
      return;
    }
    m_lostPulses.fetch_add(
      static_cast<std::uint32_t>(std::lround(sinceLastUs / periodUs) - 1), std::memory_order_relaxed);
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
    report.lostPulses = m_lostPulses.exchange(0, std::memory_order_relaxed);
    report.longestPulsePeriodUs = m_longestPulsePeriod.exchange(0, std::memory_order_relaxed);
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
  std::atomic<std::uint32_t> m_lostPulses{0};
  std::atomic<std::int32_t> m_longestPulsePeriod{0};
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
