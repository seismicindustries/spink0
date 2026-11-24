/// @file
/// The rotary encoder's two contacts, read by polling, turned into steps.

#pragma once

namespace sl
{
namespace pi
{

/// Turns polled A and B levels of the encoder into one step per detent.
///
/// The module's encoder has a detent at A0B0 and at A1B1; clockwise runs A1B1, A0B1, A0B0,
/// A1B0, A1B1. Each change to a neighbouring state counts one quarter in its direction;
/// a step is reported on arrival at a detent when at least two quarters in one direction
/// have been counted since the previous detent. Contact bounce, which the module's encoder
/// shows for up to 20 ms, moves back and forth between neighbours and cancels out.
///
/// A change of both levels between two samples means a state was skipped, for example
/// when the polling thread stalled during a fast turn. It counts as two quarters in the
/// direction of the last quarter, through the skipped state; before the first quarter it
/// counts nothing.
class QuadratureDecoder
{
public:
  /// One call per poll with the levels read; +1 for a step clockwise, -1 counter-clockwise,
  /// 0 otherwise.
  int sample(bool a, bool b)
  {
    const int state = (a ? 2 : 0) | (b ? 1 : 0);
    if (m_state < 0)
    {
      m_state = state;
      return 0;
    }
    const int turn = (position(state) - position(m_state) + 4) % 4;
    if (turn == 1 || turn == 3)
    {
      m_direction = turn == 1 ? 1 : -1;
      return enter(state, m_direction);
    }
    if (turn == 2 && m_direction != 0)
    {
      const int skipped = stateAt((position(m_state) + m_direction + 4) % 4);
      const int first = enter(skipped, m_direction);
      return first + enter(state, m_direction);
    }
    m_state = state;
    return 0;
  }

private:
  /// Moves to @p state by one quarter in @p direction; the step reported if it is a detent.
  int enter(int state, int direction)
  {
    m_state = state;
    m_quarters += direction;
    if (state != 0b00 && state != 0b11)
    {
      return 0;
    }
    const int step = m_quarters >= 2 ? 1 : m_quarters <= -2 ? -1 : 0;
    m_quarters = 0;
    return step;
  }

  /// @name Clockwise order A1B1, A0B1, A0B0, A1B0
  /// @{

  static int position(int state)
  {
    // clang-format off
    static const int k_position[4] = {
      //state	position
      /*A0B0*/	2,
      /*A0B1*/	1,
      /*A1B0*/	3,
      /*A1B1*/	0};
    // clang-format on
    return k_position[state];
  }

  static int stateAt(int position)
  {
    // clang-format off
    static const int k_state[4] = {
      //position	state
      /*0*/	0b11,
      /*1*/	0b01,
      /*2*/	0b00,
      /*3*/	0b10};
    // clang-format on
    return k_state[position];
  }

  /// @}

  int m_state{-1};    ///< -1 before the first sample
  int m_quarters{0};  ///< since the last detent, signed
  int m_direction{0}; ///< of the last quarter: 1 clockwise, -1 counter-clockwise, 0 none yet
};

} // namespace pi
} // namespace sl
