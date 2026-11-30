/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

#include "Debouncer.h"
#include "DropoutCounter.h"
#include "GpioLines.h"
#include "QuadratureDecoder.h"
#include "SoftShutdown.h"
#include "TurnSpeed.h"
#include "UserInterface.h"

// -------------------------------------------------------------------------------------------------

namespace sl
{
namespace pi
{

// -------------------------------------------------------------------------------------------------

class UserInterfacePiZero : public UserInterface
{
public:
  enum class Led
  {
    tempo,
    length,
    ppqn,
    running,
  };

  enum class DisplayState
  {
    tempo,
    length,
    latency,
    ppqn,
    transport,
    peers,
  };

  UserInterfacePiZero(std::shared_ptr<Pink> /*pink_*/);
  ~UserInterfacePiZero() override;

  /// True once after a push of run has requested the power-off (see SoftShutdown); pinkd's
  /// main loop then asks systemd, so that the display thread goes on showing `---`.
  bool takePowerOffRequest()
  {
    return m_powerOffRequested.exchange(false);
  }

  /// The display thread's passes since the previous call: `late` counts the passes later
  /// than twice the refresh period. Any thread.
  DropoutCounter::Report takeDisplayPasses()
  {
    return m_displayPasses.take();
  }

  /// Stops the display thread and switches the LEDs and the display off. The pins keep
  /// their levels after the process ends, so pinkd calls this before it exits.
  void switchOff();

  void statusChanged(bool /*enabled_*/) override
  {
  }

  void tempoChanged(double /*t_*/) override;
  void loopLengthChanged(double /*t_*/) override;

  void numPeersChanged(std::size_t /*n_*/) override;
  void runStatusChanged(bool /*playing_*/) override;

  void clockMultiplierChanged(const std::string& /*cm_*/) override;

private:
  void display(int /*value_*/);
  void display(double /*value_*/);
  void display(const std::string& /*value_*/);

  void registerCallbacks();

  void hardwareIO();
  void updateUI();
  void setLed(Led /*led_*/, bool /*state_*/);

  /// Polls the encoder and the buttons; called by the display thread on every pass.
  void readInputs();

  GpioLines m_gpio; ///< display thread only, and before it starts and after it ends

  std::atomic_bool m_updateUI{true};
  std::atomic_bool m_powerOffRequested{false};
  std::atomic_bool m_running{true};

  /// @name Inputs, display thread only
  /// @{
  Debouncer m_runButton;
  Debouncer m_encoderButton;
  QuadratureDecoder m_encoder;
  TurnSpeed m_turnSpeed;
  TurnSpeed::Speed m_lastTurnSpeed{TurnSpeed::Speed::discrete}; ///< the detent being handled
  SoftShutdown m_softShutdown;
  /// @}

  bool m_pwmOn{false}; ///< GPIO18/13 carry the PWM; display thread only
  /// The blink of the LED on the latency or transport page; display thread only.
  bool m_blinkOn{false};
  std::chrono::microseconds m_blinkAt{0};
  DropoutCounter m_displayPasses;

  std::thread m_threadDisplay;
  std::mutex m_mtxDisplay;
  std::string m_displayString;
  bool m_displayShowDot{false};

  DisplayState m_displayState;

  std::atomic_bool m_engineRunning{false};
  std::size_t m_numPeers{0};
  double m_engineTempo{0.};
  double m_engineLoopLength{0.};
  std::string m_engineClockMultiplier;
};

// -------------------------------------------------------------------------------------------------

} // namespace pi
} // namespace sl
