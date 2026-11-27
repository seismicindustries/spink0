/// @file
/// The GPIO lines of the module's display, LEDs, buttons and encoder.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

/// GPIO lines 0–31 by BCM number, through the GPIO registers that /dev/gpiomem maps into the
/// process (BCM2835 ARM Peripherals, chapter 6). set() and get() are register writes and
/// reads, without a call into the kernel: the display thread runs them 2000 times a second.
/// pinkd is the only writer of the function select registers while it runs. Without
/// /dev/gpiomem (the Mac build) the lines do nothing and read high. Not thread-safe: one
/// thread at a time.
class GpioLines
{
public:
  /// Sets @p outputs_ low and makes them outputs, and makes @p inputs_ inputs with the SoC's
  /// pull-ups. Throws std::runtime_error when /dev/gpiomem cannot be mapped or a line is
  /// above 31.
  GpioLines(const std::vector<unsigned>& outputs_, const std::vector<unsigned>& inputs_);

  /// Unmaps the registers; the outputs keep their levels.
  ~GpioLines();

  GpioLines(const GpioLines&) = delete;
  GpioLines& operator=(const GpioLines&) = delete;

  /// Sets line @p line_ high or low.
  void set(unsigned line_, bool high_);

  /// Sets the first @p count_ lines of @p lines_ to @p high_, with one write to the set
  /// register and one to the clear register.
  void set(const unsigned* lines_, const bool* high_, std::size_t count_);

  /// Reads the first @p count_ lines of @p lines_ into @p high_, with one register read.
  void get(const unsigned* lines_, bool* high_, std::size_t count_);

  /// Gives line @p line_ to the SoC's alternate function @p function_ (0–5), as GPIO18 and
  /// GPIO13 go to the PWM.
  void setAlternateFunction(unsigned line_, unsigned function_);

private:
  void setFunctionSelect(unsigned line_, std::uint32_t code_);

  volatile std::uint32_t* m_registers{nullptr};
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
