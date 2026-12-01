/// @file
/// Host tests for Persister, driven as pinkd's main loop drives it: a request after a save, the
/// job on the worker thread, a wait for it at the exit.

#include <catch.hpp>

#include "Persister.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

using sl::pi::Persister;

namespace
{

/// A job that blocks until released, and counts its runs and the threads that ran it.
struct BlockingJob
{
  std::mutex mutex;
  std::condition_variable cv;
  bool released{true};
  bool inside{false};
  std::atomic<int> runs{0};
  std::thread::id ranOn{};

  void operator()()
  {
    std::unique_lock<std::mutex> lock(mutex);
    inside = true;
    ranOn = std::this_thread::get_id();
    cv.notify_all();
    cv.wait(lock, [this] { return released; });
    inside = false;
    ++runs;
  }

  void hold()
  {
    std::lock_guard<std::mutex> lock(mutex);
    released = false;
  }

  void release()
  {
    {
      std::lock_guard<std::mutex> lock(mutex);
      released = true;
    }
    cv.notify_all();
  }

  void waitInside()
  {
    std::unique_lock<std::mutex> lock(mutex);
    cv.wait(lock, [this] { return inside; });
  }
};

} // namespace

TEST_CASE("A request runs the job on another thread", "[Persister]")
{
  BlockingJob job;
  Persister persister([&job] { job(); });
  persister.request();
  persister.finish();
  CHECK(job.runs == 1);
  CHECK(job.ranOn != std::this_thread::get_id());
}

TEST_CASE("A request returns while the job is still running", "[Persister]")
{
  BlockingJob job;
  job.hold();
  Persister persister([&job] { job(); });
  persister.request(); // would block here if the job ran on the calling thread
  job.waitInside();
  CHECK(job.runs == 0);
  job.release();
  persister.finish();
  CHECK(job.runs == 1);
}

TEST_CASE("Requests during a run give one more run, not one each", "[Persister]")
{
  BlockingJob job;
  job.hold();
  Persister persister([&job] { job(); });
  persister.request();
  job.waitInside();
  persister.request();
  persister.request();
  persister.request();
  job.release();
  persister.finish();
  CHECK(job.runs == 2);
}

TEST_CASE("finish waits for the run in progress", "[Persister]")
{
  BlockingJob job;
  job.hold();
  Persister persister([&job] { job(); });
  persister.request();
  job.waitInside();
  std::thread releaser([&job] {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    job.release();
  });
  persister.finish();
  CHECK(job.runs == 1);
  releaser.join();
}

TEST_CASE("finish without a request returns at once", "[Persister]")
{
  BlockingJob job;
  Persister persister([&job] { job(); });
  persister.finish();
  CHECK(job.runs == 0);
}
