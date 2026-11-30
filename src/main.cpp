/*
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      #############################################################
shaduzlabs.com #####*/

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <tuple>

#ifdef __linux__

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <syslog.h>
#include <unistd.h>

#include <cstddef>

#endif // __linux__

#include "Audio.h"
#include "AudioWatchdog.h"
#include "Pink.h"
#include "RunHelper.h"

#include "ui/UserInterfaceNone.h"
#ifdef UI_USE_WEBSOCKET
#include "ui/UserInterfaceWebSocket.h"
#endif
#ifdef UI_USE_RASPBERRY_PI_ZERO
#include "ui/UserInterfacePiZero.h"
#endif

#define DAEMON_NAME "pinkd"

//--------------------------------------------------------------------------------------------------

namespace
{

/// Set by SIGTERM and SIGINT. The main loop ends on it; pinkd then switches the module's
/// LEDs and display off and ends with std::_Exit, without running destructors. Link's
/// threads call back into Pink and its listeners until Link itself is destroyed, which
/// happens last, so a regular teardown would let them reach members already destroyed.
volatile std::sig_atomic_t g_stopRequested = 0;

extern "C" void requestStop(int /*sig*/)
{
  g_stopRequested = 1;
}

} // namespace

//--------------------------------------------------------------------------------------------------

#ifdef __linux__

int pidFilehandle;

#endif // __linux__

//--------------------------------------------------------------------------------------------------

#ifdef __linux__

void signalHandler(int sig)
{
  switch (sig)
  {
    case SIGHUP:
      syslog(LOG_WARNING, "Received SIGHUP signal.");
      break;
    default:
      syslog(LOG_WARNING, "Unhandled signal %s", strsignal(sig));
      break;
  }
}

#endif // __linux__

//--------------------------------------------------------------------------------------------------

static void daemonize(const char* runDir_, const char* pidFile_)
{
#ifndef __linux__
  std::ignore = runDir_;
  std::ignore = pidFile_;
#else
  /* Our process ID and Session ID */
  pid_t pid, sid;
  int i;
  char str[10];
  struct sigaction newSigAction;
  sigset_t newSigSet;

  /* Check if parent process id is set */
  if (getppid() == 1)
  {
    /* PPID exists, therefore we are already a daemon */
    return;
  }

  sigemptyset(&newSigSet);
  sigaddset(&newSigSet, SIGCHLD);           /* ignore child - i.e. we don't need to wait for it */
  sigaddset(&newSigSet, SIGTSTP);           /* ignore Tty stop signals */
  sigaddset(&newSigSet, SIGTTOU);           /* ignore Tty background writes */
  sigaddset(&newSigSet, SIGTTIN);           /* ignore Tty background reads */
  sigprocmask(SIG_BLOCK, &newSigSet, NULL); /* Block the above specified signals */

  /* Set up a signal handler */
  newSigAction.sa_handler = signalHandler;
  sigemptyset(&newSigAction.sa_mask);
  newSigAction.sa_flags = 0;

  /* Signals to handle */
  sigaction(SIGHUP, &newSigAction, NULL);  /* catch hangup signal */

  /* Fork off the parent process */
  pid = fork();
  if (pid < 0)
  {
    exit(EXIT_FAILURE);
  }
  /* If we got a good PID, then we can exit the parent process. */
  if (pid > 0)
  {
    exit(EXIT_SUCCESS);
  }

  /* Change the file mode mask */
  umask(027);

  /* Create a new SID for the child process */
  sid = setsid();
  if (sid < 0)
  {
    /* Log the failure */
    syslog(LOG_ERR, "ERROR: Failed to create a new session");
    exit(EXIT_FAILURE);
  }

  /* Close out the open file descriptors */
  for (int fd = sysconf(_SC_OPEN_MAX); fd > 0; fd--)
  {
    close(fd);
  }

  /* Route I/O connections */

  /* Open STDIN */
  i = open("/dev/null", O_RDWR);

  /* STDOUT */
  dup(i);

  /* STDERR */
  dup(i);

  if ((chdir(runDir_)) < 0)
  {
    syslog(LOG_ERR, "ERROR: Failed to change the working directory to %s", runDir_);
    exit(EXIT_FAILURE);
  }

  /* Ensure only one copy */
  pidFilehandle = open(pidFile_, O_RDWR | O_CREAT, 0600);

  if (pidFilehandle == -1)
  {
    /* Couldn't open lock file */
    syslog(LOG_INFO, "Could not open PID lock file %s, exiting", pidFile_);
    exit(EXIT_FAILURE);
  }

  /* Try to lock file */
  if (lockf(pidFilehandle, F_TLOCK, 0) == -1)
  {
    /* Couldn't get lock on lock file */
    syslog(LOG_INFO, "Could not lock PID lock file %s, exiting", pidFile_);
    exit(EXIT_FAILURE);
  }

  /* Get and format PID */
  sprintf(str, "%d\n", getpid());

  /* write pid to lockfile */
  write(pidFilehandle, str, strlen(str));
#endif
}

//--------------------------------------------------------------------------------------------------

class ScopedLog
{
public:
  ScopedLog()
  {
#ifdef __linux__
    setlogmask(LOG_UPTO(LOG_INFO));
    openlog(DAEMON_NAME, LOG_CONS | LOG_PERROR, LOG_USER);
#endif // __linux__
  }
  ~ScopedLog()
  {
#ifdef __linux__
    closelog();
#endif // __linux__
  }

  void info(const char* message_)
  {
#ifdef __linux__
    syslog(LOG_INFO, message_);
#else
    std::cout << DAEMON_NAME << ": " << message_ << std::endl;
#endif
  }

  void exception(const std::exception& e_)
  {
#ifdef __linux__
    syslog(LOG_ERR, "ERROR: An exception occurred  (%s)", e_.what());
#else
    std::cerr << "An exception occurred: " << e_.what() << std::endl;
#endif
  }
};

//--------------------------------------------------------------------------------------------------

using namespace sl;
using namespace sl::pi;

/// Logs the audio dropouts of the last minute, if there were any.
void logDropouts(ScopedLog& log_, const DropoutCounter::Report& report_)
{
  if (report_.underflows == 0 && report_.late == 0)
  {
    return;
  }
  const std::string message = "audio dropouts in the last minute: "
                              + std::to_string(report_.underflows) + " underflows, "
                              + std::to_string(report_.late) + " late callbacks, longest gap "
                              + std::to_string(report_.longestGap.count() / 1000) + " ms";
  log_.info(message.c_str());
}

/// Logs the display thread's passes of the last minute: those later than twice the refresh
/// period, and the longest gap between two passes.
void logDisplayPasses(ScopedLog& log_, const DropoutCounter::Report& report_)
{
  const std::string message = "display passes in the last minute: "
                              + std::to_string(report_.late) + " late, longest gap "
                              + std::to_string(report_.longestGap.count()) + " us";
  log_.info(message.c_str());
}

/// Writes the saved settings through the read-only root's overlay with spink-persist, so that
/// they stay after a power cycle; without the helper installed (the Mac) nothing. Main loop:
/// the helper remounts the real root and syncs.
void persistSettings(ScopedLog& log_, const std::string& directory_)
{
  static const char* const kPersist = "/usr/local/bin/spink-persist";
  if (directory_.empty() || access(kPersist, X_OK) != 0)
  {
    return;
  }
  if (!runHelper(kPersist, {directory_}))
  {
    log_.info("settings not written through to the read-only root (spink-persist failed)");
  }
}

/// Saves the settings when their save is due, or with @p atExit_ whatever change is pending;
/// logs the values saved and writes them through the read-only root's overlay.
void saveSettings(ScopedLog& log_, Pink& pink_, const bool atExit_)
{
  if (const auto saved = pink_.saveChangedSettings(atExit_))
  {
    char message[64];
    std::snprintf(message, sizeof(message), "settings saved: %s, latency %.1f ms",
      saved->startStopSync ? "Sync" : "FrEE",
      static_cast<double>(saved->latency.count()) / 1000.);
    log_.info(message);
    persistSettings(log_, pink_.settingsDirectory());
  }
}

/// Logs one second of the first minute after a stream start: the dropouts, the steps of the
/// clock's timing (see TimingDiagnostics), how the output time settles (see
/// StartDiagnostics), and Link's peers.
void logStart(ScopedLog& log_,
  std::chrono::microseconds sinceStart_,
  const DropoutCounter::Report& dropouts_,
  const TimingDiagnostics::Report& timing_,
  const StartDiagnostics::Report& start_,
  std::size_t peers_)
{
  std::string message = "stream start +" + std::to_string(sinceStart_.count() / 1000) + " ms: "
                        + std::to_string(dropouts_.underflows) + " underflows, "
                        + std::to_string(dropouts_.late) + " late callbacks, longest gap "
                        + std::to_string(dropouts_.longestGap.count() / 1000)
                        + " ms; host time step "
                        + std::to_string(timing_.largestHostStepUs) + " us, beat step "
                        + std::to_string(timing_.largestBeatStepUs) + " us, offset jump smoothed "
                        + std::to_string(timing_.largestOffsetJumpUs) + " us, "
                        + std::to_string(timing_.lostPulses) + " lost pulses; filter error "
                        + std::to_string(start_.largestFilterErrorUs) + " us; ";
  if (start_.dacBuffers > 0)
  {
    message += "DAC delay minus output latency " + std::to_string(start_.dacDifferenceMinUs)
               + " to " + std::to_string(start_.dacDifferenceMaxUs) + " us; ";
  }
  message += std::to_string(peers_) + " peers";
  log_.info(message.c_str());
}

/// Logs the clock timing of the last minute (see TimingDiagnostics): the largest steps
/// between buffers, the lost pulses, and the steps of the buffers before the first of them.
void logTiming(ScopedLog& log_, const TimingDiagnostics::Report& report_)
{
  std::string message = "clock timing in the last minute: largest host time step "
                        + std::to_string(report_.largestHostStepUs)
                        + " us, largest beat step " + std::to_string(report_.largestBeatStepUs)
                        + " us, largest Link offset jump smoothed "
                        + std::to_string(report_.largestOffsetJumpUs) + " us, "
                        + std::to_string(report_.lostPulses) + " lost pulses";
  if (report_.lostPulses > 0)
  {
    message += ", longest pulse period "
               + std::to_string(report_.longestPulsePeriodUs / 1000) + " ms";
  }
  log_.info(message.c_str());
  if (!report_.hasHistory)
  {
    return;
  }
  std::string host = "before the first lost pulse, host time steps (us, oldest first):";
  std::string beat = "before the first lost pulse, beat steps (us, oldest first):";
  for (std::size_t i = 0; i < TimingDiagnostics::k_history; ++i)
  {
    host += " " + std::to_string(report_.hostStepsUs[i]);
    beat += " " + std::to_string(report_.beatStepsUs[i]);
  }
  log_.info(host.c_str());
  log_.info(beat.c_str());
}

/// Sends a state line to systemd's notification socket (the sd_notify protocol) when pinkd
/// runs under systemd; does nothing otherwise. A path starting with '@' names an abstract
/// socket.
void notifySystemd(const char* state_)
{
#ifdef __linux__
  const char* path = std::getenv("NOTIFY_SOCKET");
  if (path == nullptr || (path[0] != '/' && path[0] != '@'))
  {
    return;
  }
  sockaddr_un address{};
  const std::size_t length = std::strlen(path);
  if (length >= sizeof(address.sun_path))
  {
    return;
  }
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, path, length);
  if (address.sun_path[0] == '@')
  {
    address.sun_path[0] = '\0';
  }
  const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
  {
    return;
  }
  sendto(fd,
    state_,
    std::strlen(state_),
    MSG_NOSIGNAL,
    reinterpret_cast<const sockaddr*>(&address),
    static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + length));
  close(fd);
#else
  std::ignore = state_;
#endif
}

/// Reopens the audio stream when the watchdog says it has stopped. A failure is logged only
/// on the first attempt, so a stream that stays stopped does not fill the log every second.
void watchAudio(ScopedLog& log_, Pink& pink_, AudioWatchdog::Action action_)
{
  using Action = AudioWatchdog::Action;
  if (action_ == Action::recovered)
  {
    log_.info("audio stream running again");
  }
  if (action_ != Action::reopen && action_ != Action::retry)
  {
    return;
  }
  if (action_ == Action::reopen)
  {
    log_.info("audio stream stopped, no callback for 2 s; reopening it");
  }
  try
  {
    pink_.restartAudio();
  }
  catch (const std::exception& e)
  {
    if (action_ == Action::reopen)
    {
      log_.exception(e);
    }
  }
}

int main(int argc_, char* argv_[])
{
  ScopedLog log;

  log.info("daemon starting");
  if (argc_ != 2 || std::string(argv_[1]) != "no-daemon")
  {
    daemonize("/tmp/", "/var/run/pinkd.pid");
  }
  std::signal(SIGTERM, requestStop);
  std::signal(SIGINT, requestStop);

  try
  {
    std::shared_ptr<Pink> pink(new Pink(120., 4., 1.0));

#ifdef UI_USE_WEBSOCKET
    UserInterfaceWebSocket webSocket(pink);
#endif
#ifdef UI_USE_RASPBERRY_PI_ZERO
    UserInterfacePiZero zero(pink);
#endif
#if !defined(UI_USE_RASPBERRY_PI_ZERO) && !defined(UI_USE_WEBSOCKET)
    UserInterfaceNone zero(pink);
#endif

    log.info("daemon running");
    if (pink->isPlaying())
    {
      log.info("playing, as before the restart");
    }

    AudioWatchdog watchdog;
    auto nextCheck = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    auto nextReport = std::chrono::steady_clock::now() + std::chrono::minutes(1);
    auto nextStartReport = std::chrono::steady_clock::now();
    bool wasPlaying = pink->isPlaying();
    while (g_stopRequested == 0)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      const auto now = std::chrono::steady_clock::now();
      if (pink->updateOutputHold())
      {
        const int realtimeError = pink->audioRealtimeError();
        const std::string message = "outputs released "
                                    + std::to_string(pink->sinceAudioStart().count() / 1000)
                                    + " ms after the stream start, "
                                    + std::to_string(pink->numPeers()) + " peers, audio thread "
                                    + (realtimeError == 0 ? std::string("at SCHED_FIFO")
                                                          : "at normal priority ("
                                                              + std::string(strerror(realtimeError))
                                                              + ")");
        log.info(message.c_str());
      }
      saveSettings(log, *pink, false);
      const bool playing = pink->isPlaying();
      if (playing != wasPlaying)
      {
        wasPlaying = playing;
        const std::string message = std::string(playing ? "playing" : "stopped")
                                    + (pink->startStopSync() ? ", with the session (Sync)"
                                                             : " (FrEE)");
        log.info(message.c_str());
      }
#ifdef UI_USE_RASPBERRY_PI_ZERO
      if (zero.takePowerOffRequest())
      {
        log.info("power-off requested on the module");
        if (!pink->powerOff())
        {
          log.info("the power-off failed (systemctl poweroff)");
          zero.powerOffFailed();
        }
      }
#endif
      if (now >= nextCheck)
      {
        nextCheck = now + std::chrono::seconds(1); // after a stall, one check, not a burst
        watchAudio(log, *pink, watchdog.check(pink->audioCallbacks()));
        if (watchdog.running())
        {
          notifySystemd("WATCHDOG=1"); // without it, systemd restarts pinkd (WatchdogSec=)
        }
      }
      // The first minute after a stream start is logged once a second.
      if (now >= nextStartReport && pink->sinceAudioStart() < std::chrono::minutes(1))
      {
        nextStartReport = now + std::chrono::seconds(1);
        nextReport = now + std::chrono::minutes(1);
        logStart(log, pink->sinceAudioStart(), pink->takeAudioDropouts(),
          pink->takeTimingReport(), pink->takeStartDiagnostics(), pink->numPeers());
        // The display count starts with the minute report, which covers one minute.
#ifdef UI_USE_RASPBERRY_PI_ZERO
        zero.takeDisplayPasses();
#endif
      }
      else if (now >= nextReport)
      {
        nextReport += std::chrono::minutes(1);
        logDropouts(log, pink->takeAudioDropouts());
        logTiming(log, pink->takeTimingReport());
#ifdef UI_USE_RASPBERRY_PI_ZERO
        logDisplayPasses(log, zero.takeDisplayPasses());
#endif
      }
    }

    saveSettings(log, *pink, true); // a change of the last 2 s, before the switch-off
#ifdef UI_USE_RASPBERRY_PI_ZERO
    zero.switchOff();
#endif
    log.info("daemon terminated");
    std::_Exit(EXIT_SUCCESS); // no destructors, see g_stopRequested
  }
  catch (const std::exception& e)
  {
    log.exception(e);
    log.info("daemon terminated");
    return EXIT_FAILURE; // so that systemd restarts it (Restart=on-failure)
  }
}

//--------------------------------------------------------------------------------------------------
