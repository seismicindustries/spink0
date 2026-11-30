#include "ModeSwitch.h"

#include "RunHelper.h"

// -------------------------------------------------------------------------------------------------

namespace
{

const char* argument(sl::pi::ModeSwitch::Mode mode_)
{
  using Mode = sl::pi::ModeSwitch::Mode;
  switch (mode_)
  {
    case Mode::accessPoint:
      return "ap";
    case Mode::knownNetworks:
    default:
      return "known";
  }
}

} // namespace

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

ModeSwitch::ModeSwitch(std::string helper_) : m_helper(std::move(helper_))
{
  m_thread = std::thread(&ModeSwitch::work, this);
}

// -------------------------------------------------------------------------------------------------

ModeSwitch::~ModeSwitch()
{
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_running = false;
  }
  m_wake.notify_one();
  m_thread.join();
}

// -------------------------------------------------------------------------------------------------

bool ModeSwitch::request(Mode mode_)
{
  Result idle = Result::none;
  if (!m_result.compare_exchange_strong(idle, Result::running))
  {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_mode = mode_;
    m_requested = true;
  }
  m_wake.notify_one();
  return true;
}

// -------------------------------------------------------------------------------------------------

ModeSwitch::Result ModeSwitch::take()
{
  Result result = m_result.load();
  if (result == Result::succeeded || result == Result::failed)
  {
    m_result.compare_exchange_strong(result, Result::none);
  }
  return result;
}

// -------------------------------------------------------------------------------------------------

void ModeSwitch::work()
{
  std::unique_lock<std::mutex> lock(m_mutex);
  while (true)
  {
    m_wake.wait(lock, [this] { return m_requested || !m_running; });
    if (!m_running)
    {
      return;
    }
    m_requested = false;
    const Mode mode = m_mode;
    lock.unlock();
    m_result = run(mode) ? Result::succeeded : Result::failed;
    lock.lock();
  }
}

// -------------------------------------------------------------------------------------------------

bool ModeSwitch::run(Mode mode_) const
{
  return runHelper(m_helper, {argument(mode_)});
}

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
