/// @file
/// A fresh, empty directory for one host test, removed at its end.

#pragma once

#include <chrono>
#include <filesystem>
#include <string>

namespace sl
{
namespace pi
{
namespace test
{

/// A fresh, empty directory under the system's temporary directory, named after @p prefix_ and
/// the clock; removed with everything in it when the object goes.
class TemporaryDirectory
{
public:
  explicit TemporaryDirectory(const std::string& prefix_)
    : m_path(std::filesystem::temp_directory_path()
             / (prefix_
                + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
  {
    std::filesystem::create_directories(m_path);
  }

  ~TemporaryDirectory()
  {
    std::filesystem::remove_all(m_path);
  }

  std::string path() const
  {
    return m_path.string();
  }

private:
  std::filesystem::path m_path;
};

} // namespace test
} // namespace pi
} // namespace sl
