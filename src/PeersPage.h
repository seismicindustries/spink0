/// @file
/// The peers page: the peer count, and, by turns of the encoder, OFF and the WiFi modes, which a
/// push of run applies.

#pragma once

#include <chrono>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// What the peers page shows instead of the peer count, the power-off request and the mode
/// switch it started. Display thread only.
class PeersPage
{
public:
  /// The entries in the order of clockwise turns, from the peer count on; error shows after a
  /// failed switch only.
  enum class Entry
  {
    peers,
    off,
    accessPoint,
    knownNetworks,
    error,
  };

  /// An entry goes back to the peer count after this long without a turn or a push, and an
  /// error after this long from the end of the switch.
  static constexpr std::chrono::microseconds k_timeout{5000000};

  /// A turn of the encoder on the peers page: the next entry clockwise, or the one before.
  /// Ignored once the power-off is requested and while a switch runs.
  void turn(bool clockwise_, std::chrono::microseconds now_)
  {
    if (m_requested || m_switching)
    {
      return;
    }
    const int index = m_shown == Entry::error ? 0 : static_cast<int>(m_shown);
    m_shown = static_cast<Entry>((index + (clockwise_ ? 1 : k_entries - 1)) % k_entries);
    m_shownAt = now_;
  }

  /// The page changed: the peers page shows the peer count when it comes back, or the mode
  /// of a switch still running.
  void leavePage()
  {
    if (!m_switching)
    {
      m_shown = Entry::peers;
    }
  }

  /// Every pass of the display thread; true when an entry or an error has just timed out.
  bool update(std::chrono::microseconds now_)
  {
    if (m_shown == Entry::peers || m_switching || now_ - m_shownAt < k_timeout)
    {
      return false;
    }
    m_shown = Entry::peers;
    return true;
  }

  Entry shown() const
  {
    return m_shown;
  }

  /// A push of run on the peers page; returns the entry it applies, the peer count for none.
  /// OFF requests the power-off, which stays from then on; a mode starts the switch to it,
  /// which shows until switchEnded().
  Entry push()
  {
    if (m_requested || m_switching)
    {
      return Entry::peers;
    }
    const Entry pushed = m_shown;
    switch (pushed)
    {
      case Entry::off:
        m_requested = true;
        m_shown = Entry::peers;
        return pushed;
      case Entry::accessPoint:
      case Entry::knownNetworks:
        m_switching = true;
        return pushed;
      default:
        return Entry::peers;
    }
  }

  /// The switch started by push() has ended: the peer count, or the error for k_timeout.
  void switchEnded(bool succeeded_, std::chrono::microseconds now_)
  {
    if (!m_switching)
    {
      return;
    }
    m_switching = false;
    m_shown = succeeded_ ? Entry::peers : Entry::error;
    m_shownAt = now_;
  }

  /// True from a push of a mode until switchEnded().
  bool switching() const
  {
    return m_switching;
  }

  /// True once a push has requested the power-off.
  bool requested() const
  {
    return m_requested;
  }

  /// The power-off that a push of OFF requested could not be made: the page shows the peer
  /// count again and takes turns and pushes.
  void requestFailed()
  {
    if (m_requested)
    {
      m_requested = false;
      m_shown = Entry::peers;
    }
  }

  /// True while a push of run on the peers page starts and stops nothing: while a switch runs
  /// and while Err shows, so that a second push meant for the switch leaves the outputs alone.
  bool runIgnored() const
  {
    return m_switching || m_shown == Entry::error;
  }

private:
  /// The entries a turn steps through, error excluded.
  static constexpr int k_entries = static_cast<int>(Entry::error);

  Entry m_shown{Entry::peers};
  bool m_requested{false};
  bool m_switching{false};
  std::chrono::microseconds m_shownAt{0};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
