/// @file
/// The WiFi mode switch started on the peers page: `spink-net` run on a thread of its own.

#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Runs the helper (`spink-net ap`, `known` or `open`) with posix_spawn on a worker thread and
/// waits for it, so that neither the display thread nor the audio thread waits on
/// NetworkManager. A switch takes up to about 30 s. The helper's exit status 0 means the mode
/// was reached; its messages go to pinkd's own output, the journal.
class ModeSwitch
{
public:
  enum class Mode
  {
    accessPoint,
    knownNetworks,
  };

  enum class Result
  {
    none,
    running,
    succeeded,
    failed,
  };

  explicit ModeSwitch(std::string helper_);
  ~ModeSwitch();
  ModeSwitch(const ModeSwitch&) = delete;
  ModeSwitch& operator=(const ModeSwitch&) = delete;

  /// Starts the switch to @p mode_; false while a switch runs or its result is not taken yet.
  /// Any thread.
  bool request(Mode mode_);

  /// running while a switch runs; its result once it has ended, then none. Any thread.
  Result take();

private:
  void work();

  /// The helper's exit status 0; false also when it could not be started.
  bool run(Mode mode_) const;

  const std::string m_helper;
  std::atomic<Result> m_result{Result::none};

  std::mutex m_mutex;
  std::condition_variable m_wake;
  bool m_requested{false}; ///< under m_mutex
  Mode m_mode{Mode::knownNetworks}; ///< under m_mutex
  bool m_running{true}; ///< under m_mutex
  std::thread m_thread;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
