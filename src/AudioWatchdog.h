/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <cstdint>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Tells from the audio callback count whether the audio stream has stopped.
///
/// PortAudio restarts the ALSA stream after an xrun; when that restart fails
/// (`alsa_snd_pcm_start`), the PCM stays in SETUP, no callback arrives any more and the
/// outputs stay silent while pinkd runs on. The caller checks once a second and reopens the
/// stream when told to.
///
/// The stream counts as stopped after two checks in a row without a callback. One such
/// check alone can follow a stall of the calling thread, when the callback thread has not
/// run yet either.
class AudioWatchdog
{
public:
  /// What the caller does after a check.
  enum class Action
  {
    none,      ///< callbacks arrive, or one check without a callback
    reopen,    ///< the stream has stopped: reopen it
    retry,     ///< the stream is still stopped after a reopen: reopen it again
    recovered, ///< callbacks arrive again after a stop
  };

  /// Called once a second with the number of callbacks so far.
  Action check(std::uint32_t callbacks_)
  {
    if (!m_checked)
    {
      m_checked = true;
      m_callbacks = callbacks_;
      return Action::none;
    }

    if (callbacks_ != m_callbacks)
    {
      m_callbacks = callbacks_;
      const bool wasStopped = m_checksWithout >= k_stoppedAfter;
      m_checksWithout = 0;
      return wasStopped ? Action::recovered : Action::none;
    }

    if (m_checksWithout <= k_stoppedAfter)
    {
      ++m_checksWithout;
    }
    if (m_checksWithout < k_stoppedAfter)
    {
      return Action::none;
    }
    return m_checksWithout == k_stoppedAfter ? Action::reopen : Action::retry;
  }

  /// True when callbacks arrived between the last two checks.
  bool running() const
  {
    return m_checked && m_checksWithout == 0;
  }

private:
  static constexpr unsigned k_stoppedAfter{2};

  std::uint32_t m_callbacks{0};
  unsigned m_checksWithout{0}; ///< checks in a row without a callback, up to k_stoppedAfter + 1
  bool m_checked{false};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
