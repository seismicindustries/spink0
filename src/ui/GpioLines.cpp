/// @file
/// GpioLines on /dev/gpiomem, and without it for the Mac build.

#include "ui/GpioLines.h"

#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef __arm__
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

#ifdef __arm__

// -------------------------------------------------------------------------------------------------

namespace
{

/// Word offsets of the GPIO registers in the page /dev/gpiomem maps (BCM2835 ARM Peripherals,
/// table 6-1).
//	register	word	bus address
enum Register : std::size_t
{
	k_gpfsel0	= 0,	// 0x7E200000, 10 lines each, 3 bits per line
	k_gpset0	= 7,	// 0x7E20001C
	k_gpclr0	= 10,	// 0x7E200028
	k_gplev0	= 13,	// 0x7E200034
	k_gppud		= 37,	// 0x7E200094
	k_gppudclk0	= 38,	// 0x7E200098
};

/// Function select codes (table 6-2).
//	function	code
enum FunctionSelect : std::uint32_t
{
	k_input		= 0b000,
	k_output	= 0b001,
};

/// The codes of alternate functions 0–5, in that order (table 6-2).
const std::uint32_t k_alternateCodes[] = {0b100, 0b101, 0b110, 0b111, 0b011, 0b010};

const std::uint32_t k_pullUp{2}; ///< GPPUD: pull-up

/// The pull-up sequence needs 150 cycles between its steps; 10 µs are far more.
const std::chrono::microseconds k_pullSettle{10};

const std::size_t k_pageSize{4096};

[[noreturn]] void fail(const std::string& what_)
{
  throw std::runtime_error("GPIO: " + what_ + ": " + std::strerror(errno));
}

std::uint32_t bit(unsigned line_)
{
  if (line_ > 31)
  {
    throw std::runtime_error("GPIO: line " + std::to_string(line_) + " is not in bank 0");
  }
  return std::uint32_t{1} << line_;
}

} // namespace

// -------------------------------------------------------------------------------------------------

GpioLines::GpioLines(const std::vector<unsigned>& outputs_, const std::vector<unsigned>& inputs_)
{
  const int fd = ::open("/dev/gpiomem", O_RDWR | O_SYNC);
  if (fd < 0)
  {
    fail("cannot open /dev/gpiomem");
  }
  void* page = ::mmap(nullptr, k_pageSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  ::close(fd); // the mapping stays
  if (page == MAP_FAILED)
  {
    fail("cannot map /dev/gpiomem");
  }
  m_registers = static_cast<volatile std::uint32_t*>(page);

  std::uint32_t outputs = 0;
  for (const auto line : outputs_)
  {
    outputs |= bit(line);
  }
  std::uint32_t inputs = 0;
  for (const auto line : inputs_)
  {
    inputs |= bit(line);
  }
  m_registers[k_gpclr0] = outputs; // low before they drive
  for (const auto line : outputs_)
  {
    setFunctionSelect(line, k_output);
  }
  for (const auto line : inputs_)
  {
    setFunctionSelect(line, k_input);
  }

  m_registers[k_gppud] = k_pullUp;
  std::this_thread::sleep_for(k_pullSettle);
  m_registers[k_gppudclk0] = inputs;
  std::this_thread::sleep_for(k_pullSettle);
  m_registers[k_gppud] = 0;
  m_registers[k_gppudclk0] = 0;
}

// -------------------------------------------------------------------------------------------------

GpioLines::~GpioLines()
{
  ::munmap(const_cast<std::uint32_t*>(m_registers), k_pageSize);
}

// -------------------------------------------------------------------------------------------------

void GpioLines::set(unsigned line_, bool high_)
{
  m_registers[high_ ? k_gpset0 : k_gpclr0] = std::uint32_t{1} << line_;
}

// -------------------------------------------------------------------------------------------------

void GpioLines::set(const unsigned* lines_, const bool* high_, std::size_t count_)
{
  std::uint32_t high = 0;
  std::uint32_t low = 0;
  for (std::size_t i = 0; i < count_; ++i)
  {
    (high_[i] ? high : low) |= std::uint32_t{1} << lines_[i];
  }
  m_registers[k_gpclr0] = low;
  m_registers[k_gpset0] = high;
}

// -------------------------------------------------------------------------------------------------

void GpioLines::get(const unsigned* lines_, bool* high_, std::size_t count_)
{
  const std::uint32_t levels = m_registers[k_gplev0];
  for (std::size_t i = 0; i < count_; ++i)
  {
    high_[i] = (levels >> lines_[i]) & 1u;
  }
}

// -------------------------------------------------------------------------------------------------

void GpioLines::setAlternateFunction(unsigned line_, unsigned function_)
{
  setFunctionSelect(line_, k_alternateCodes[function_ % 6]);
}

// -------------------------------------------------------------------------------------------------

void GpioLines::setFunctionSelect(unsigned line_, std::uint32_t code_)
{
  volatile std::uint32_t& select = m_registers[k_gpfsel0 + line_ / 10];
  const unsigned shift = (line_ % 10) * 3;
  select = (select & ~(std::uint32_t{0b111} << shift)) | (code_ << shift);
}

// -------------------------------------------------------------------------------------------------

#else

// -------------------------------------------------------------------------------------------------

GpioLines::GpioLines(const std::vector<unsigned>& /*outputs_*/,
  const std::vector<unsigned>& /*inputs_*/)
{
}

GpioLines::~GpioLines() = default;

void GpioLines::set(unsigned /*line_*/, bool /*high_*/)
{
}

void GpioLines::set(const unsigned* /*lines_*/, const bool* /*high_*/, std::size_t /*count_*/)
{
}

void GpioLines::get(const unsigned* /*lines_*/, bool* high_, std::size_t count_)
{
  for (std::size_t i = 0; i < count_; ++i)
  {
    high_[i] = true; // inputs open
  }
}

void GpioLines::setAlternateFunction(unsigned /*line_*/, unsigned /*function_*/)
{
}

void GpioLines::setFunctionSelect(unsigned /*line_*/, std::uint32_t /*code_*/)
{
}

// -------------------------------------------------------------------------------------------------

#endif

} // namespace pi
} // namespace sl
