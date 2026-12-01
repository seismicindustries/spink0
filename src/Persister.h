/// @file
/// Runs a slow job on a thread of its own.

#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// Runs a job on its own thread each time it is requested. pinkd's main loop requests it after
/// a settings save: spink-persist remounts the real root and syncs, which takes seconds, and
/// the main loop must keep telling systemd's watchdog that pinkd lives. Requests that come
/// while the job runs give one more run, which sees all changes made before it starts.
class Persister
{
public:
  using Job = std::function<void()>;

  explicit Persister(Job job_)
    : m_job(std::move(job_))
    , m_thread([this] { run(); })
  {
  }

  ~Persister()
  {
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_stop = true;
    }
    m_cv.notify_all();
    m_thread.join();
  }

  Persister(const Persister&) = delete;
  Persister& operator=(const Persister&) = delete;

  /// Asks for a run and returns at once.
  void request()
  {
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_requested = true;
    }
    m_cv.notify_all();
  }

  /// Waits until no run is requested and none is in progress.
  void finish()
  {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_cv.wait(lock, [this] { return !m_requested && !m_running; });
  }

private:
  void run()
  {
    std::unique_lock<std::mutex> lock(m_mutex);
    while (true)
    {
      m_cv.wait(lock, [this] { return m_requested || m_stop; });
      if (!m_requested)
      {
        return; // stopped, nothing pending
      }
      m_requested = false;
      m_running = true;
      lock.unlock();
      m_job();
      lock.lock();
      m_running = false;
      m_cv.notify_all();
    }
  }

  Job m_job;
  std::mutex m_mutex;
  std::condition_variable m_cv;
  bool m_requested{false};
  bool m_running{false};
  bool m_stop{false};
  std::thread m_thread; // last: starts after the members it uses
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
