/// @file
/// When the outputs may open after a stream start.

#pragma once

#include <chrono>
#include <cstddef>

namespace sl
{
namespace pi
{

/// Decides when the outputs, held at a stream start (see Engine::holdOutputs), are released.
///
/// The outputs stay held until the stream has run for k_settle since its start and since its
/// last underflow, and until Link has found a peer or k_peerWait has passed without one; at
/// most for k_holdMax. Measured through the loopback on 2026-11-24, 20 starts each:
/// - with Live in the session, Link found it 1.02–1.04 s after the stream start (once
///   2.04 s), and the join moved the beat by up to 996 ms within the next second; until then
///   pinkd plays on its own timeline. On the real card (2026-11-25, 21 starts) Link found Live
///   after 1–3 s in 20 starts and after 6.05 s once.
/// - an underflow starts DacTimeFilter's line again; the card's path after an underflow is
///   not measured, so the settling time starts again too.
/// - at the jack, the card's output came 0.5–2 ms late after each stream start and stepped
///   back 2–30 s later, with every setting tried (audio_pwm_mode 514 and 1, 3 and 9 ALSA
///   periods; takes K, L and M, 2026-11-25); pinkd's output times were steady from the first
///   second, so the step lies below ALSA. k_settle waits past it.
/// k_peerWait covers every join measured; k_holdMax bounds the wait when underflows keep
/// restarting it.
///
/// The main loop calls release() every few ms; a stream start shows as a time since the
/// stream start lower than at the previous call.
class StartHold
{
public:
  static constexpr std::chrono::milliseconds k_settle{30000};
  static constexpr std::chrono::milliseconds k_peerWait{7000};
  static constexpr std::chrono::milliseconds k_holdMax{45000};

  /// Whether the outputs are to be released now: true once per stream start.
  bool release(std::chrono::microseconds sinceStreamStart,
    std::chrono::microseconds sinceUnderflow,
    std::size_t peers)
  {
    if (sinceStreamStart < m_lastSinceStreamStart)
    {
      m_released = false;
    }
    m_lastSinceStreamStart = sinceStreamStart;
    if (m_released)
    {
      return false;
    }
    const bool settled = sinceStreamStart >= k_settle && sinceUnderflow >= k_settle;
    const bool joined = peers > 0 || sinceStreamStart >= k_peerWait;
    m_released = (settled && joined) || sinceStreamStart >= k_holdMax;
    return m_released;
  }

private:
  std::chrono::microseconds m_lastSinceStreamStart{0};
  bool m_released{false};
};

} // namespace pi
} // namespace sl
