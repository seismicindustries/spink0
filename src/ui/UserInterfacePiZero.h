/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #####*/

#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "Debouncer.h"
#include "QuadratureDecoder.h"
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
    ppqn,
    peers,
  };

  UserInterfacePiZero(std::shared_ptr<Pink> /*pink_*/);
  ~UserInterfacePiZero() override;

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

  std::atomic_bool m_updateUI{true};
  std::atomic_bool m_running{true};

  /// @name Inputs, display thread only
  /// @{
  Debouncer m_runButton;
  Debouncer m_encoderButton;
  QuadratureDecoder m_encoder;
  /// @}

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
