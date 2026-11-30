/// @file
/// The speed of the encoder's turns, and the tempo and latency steps it gives.

#pragma once

#include <chrono>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Each detent's speed, from the time since the detent before it: discrete detents, turned
/// one by one; fluent detents, turned steadily; fast detents. The first detent and a change
/// of direction count as discrete. The bounds come from turning the module's encoder by hand:
/// a slow turn stays discrete, a steady one fluent. Display thread only.
class TurnSpeed
{
public:
  enum class Speed
  {
    discrete,
    fluent,
    fast,
  };

  /// A detent after a longer gap is discrete.
  static constexpr std::chrono::microseconds k_discreteAfter{50000};
  /// A detent after a shorter gap is fast.
  static constexpr std::chrono::microseconds k_fastBelow{20000};

  /// One detent, read at @p now_; its speed.
  Speed detent(bool clockwise_, std::chrono::microseconds now_)
  {
    const bool first = !m_turned || clockwise_ != m_clockwise;
    const auto gap = now_ - m_lastDetent;
    m_turned = true;
    m_clockwise = clockwise_;
    m_lastDetent = now_;
    if (first || gap > k_discreteAfter)
    {
      return Speed::discrete;
    }
    return gap < k_fastBelow ? Speed::fast : Speed::fluent;
  }

private:
  bool m_turned{false};
  bool m_clockwise{true};
  std::chrono::microseconds m_lastDetent{0};
};

// -------------------------------------------------------------------------------------------------

/// The steps of one detent on the tempo and the latency page, by its speed.
struct TurnStep
{
  TurnSpeed::Speed speed;
  double tempoBpm;
  long long latencyUs;
};

// clang-format off
constexpr TurnStep k_turnSteps[] = {
  //speed			tempo (BPM)	latency (µs)
  {TurnSpeed::Speed::discrete,	0.1,		100},
  {TurnSpeed::Speed::fluent,	1.,		1000},
  {TurnSpeed::Speed::fast,	5.,		5000},
};
// clang-format on

inline const TurnStep& turnStep(TurnSpeed::Speed speed_)
{
  for (const auto& step : k_turnSteps)
  {
    if (step.speed == speed_)
    {
      return step;
    }
  }
  return k_turnSteps[0];
}

inline double tempoStep(TurnSpeed::Speed speed_)
{
  return turnStep(speed_).tempoBpm;
}

inline std::chrono::microseconds latencyStep(TurnSpeed::Speed speed_)
{
  return std::chrono::microseconds(turnStep(speed_).latencyUs);
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
