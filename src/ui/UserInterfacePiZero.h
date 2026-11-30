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
#include "ModeSwitch.h"
#include "PeersPage.h"
#include "QuadratureDecoder.h"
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

  /// True once after a push of run has requested the power-off (see PeersPage); pinkd's
  /// main loop then asks systemd, so that the display thread goes on showing `---`.
  bool takePowerOffRequest()
  {
    return m_powerOffRequested.exchange(false);
  }

  /// The power-off that takePowerOffRequest() reported could not be made: the display thread
  /// gives the peers page back (see PeersPage::requestFailed). Any thread.
  void powerOffFailed()
  {
    m_powerOffFailed.store(true);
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

  /// @name The peers page's WiFi modes, display thread only
  /// @{
  /// Starts the switch to @p mode_ that a push of run applied on the peers page.
  void startModeSwitch(ModeSwitch::Mode mode_);
  /// Reads the mode the module is in from spink-net's mode file, for the dot on its label.
  void readNetworkMode();
  /// Shows the label of @p entry_, with the dot when the module is in that mode, and blank
  /// in the dark half of the blink while its switch runs.
  void displayMode(PeersPage::Entry entry_);
  /// @}

  GpioLines m_gpio; ///< display thread only, and before it starts and after it ends

  std::atomic_bool m_updateUI{true};
  std::atomic_bool m_powerOffRequested{false};
  std::atomic_bool m_powerOffFailed{false};
  std::atomic_bool m_running{true};

  /// @name Inputs, display thread only
  /// @{
  Debouncer m_runButton;
  Debouncer m_encoderButton;
  QuadratureDecoder m_encoder;
  TurnSpeed m_turnSpeed;
  TurnSpeed::Speed m_lastTurnSpeed{TurnSpeed::Speed::discrete}; ///< the detent being handled
  PeersPage m_peersPage;
  /// @}

  ModeSwitch m_modeSwitch;
  /// The mode the module is in, as the last read of spink-net's mode file found it; the peers
  /// page's entry for it, or PeersPage::Entry::peers for none. Display thread only.
  PeersPage::Entry m_networkMode{PeersPage::Entry::peers};

  bool m_pwmOn{false}; ///< GPIO18/13 carry the PWM; display thread only
  /// The blink of the LED on the latency or transport page, and of the label while a mode
  /// switch runs; display thread only.
  bool m_blinkOn{false};
  std::chrono::microseconds m_blinkAt{0};
  DropoutCounter m_displayPasses;

  std::thread m_threadDisplay;
  std::mutex m_mtxDisplay;
  std::string m_displayString;
  bool m_displayShowDot{false};
  unsigned m_displayDotDigit{2}; ///< the digit whose dot m_displayShowDot lights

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
