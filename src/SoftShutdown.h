/// @file
/// The soft shutdown on the peers page: a turn of the encoder shows OFF, and a push of run
/// while OFF shows requests the power-off.

#pragma once

#include <chrono>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Whether the peers page shows OFF, or the power-off has been requested, instead of the peer
/// count. Display thread only.
class SoftShutdown
{
public:
  /// OFF goes back to the peer count after this long without a press of run.
  static constexpr std::chrono::microseconds k_timeout{5000000};

  /// A turn of the encoder on the peers page, either way: shows OFF, or the peer count again.
  void turn(std::chrono::microseconds now_)
  {
    m_offShown = !m_offShown && !m_requested;
    m_shownAt = now_;
  }

  /// The page changed: the peers page shows the peer count when it comes back.
  void leavePage()
  {
    m_offShown = false;
  }

  /// Every pass of the display thread; true when OFF has just timed out.
  bool update(std::chrono::microseconds now_)
  {
    if (!m_offShown || now_ - m_shownAt < k_timeout)
    {
      return false;
    }
    m_offShown = false;
    return true;
  }

  /// True while the peers page shows OFF.
  bool offShown() const
  {
    return m_offShown;
  }

  /// A push of run on the peers page: true when it requests the power-off. From then on the
  /// request stays, and turns, page changes and further pushes leave it.
  bool push()
  {
    if (!m_offShown)
    {
      return false;
    }
    m_offShown = false;
    m_requested = true;
    return true;
  }

  /// True once a push has requested the power-off.
  bool requested() const
  {
    return m_requested;
  }

private:
  bool m_requested{false};
  bool m_offShown{false};
  std::chrono::microseconds m_shownAt{0};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
