/// @file
/// Host tests for the clock and reset pulses that Engine renders into its audio buffers.
///
/// A Link instance that is never enabled keeps the session local, so beat 0 lands on the
/// first sample after startPlaying(). Buffers are rendered at the device's sample rate and
/// buffer size; host times advance by exactly one buffer per call.

#include <catch.hpp>

#include "Engine.h"

#include <ableton/Link.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <random>
#include <vector>

namespace
{

/// @name Rendering setup, as in Audio.cpp
/// @{
const double kSampleRate = 11025.;
const std::size_t kBufferSize = 256;
const double kTempo = 120.;
const double kQuantum = 4.;
const double kSamplesPerBeat = kSampleRate * 60. / kTempo;
/// @}

/// Clock and reset channels of consecutive buffers, joined into one signal each.
struct Rendering
{
  std::vector<double> clock;
  std::vector<double> reset;
};

/// Error of a buffer's host time in µs, by the buffer's index counted from @p t0.
using HostTimeError = std::function<long long(std::size_t)>;

/// Renders @p numBeats beats, starting at @p startSample samples after @p t0. Each buffer's
/// host time is off by @p errorUs, as the host time filter's jitter puts it on the device.
Rendering render(sl::pi::Engine& engine,
  std::chrono::microseconds t0,
  std::size_t startSample,
  double numBeats,
  const HostTimeError& errorUs = {})
{
  using namespace std::chrono;

  Rendering out;
  const auto numSamples = static_cast<std::size_t>(std::ceil(numBeats * kSamplesPerBeat));
  for (std::size_t done = 0; done < numSamples; done += kBufferSize)
  {
    const auto offset = 1e6 * static_cast<double>(startSample + done) / kSampleRate;
    const auto error = errorUs ? errorUs((startSample + done) / kBufferSize) : 0;
    engine.process(t0 + microseconds(llround(offset) + error), kBufferSize);
    out.clock.insert(out.clock.end(), engine.bufferClock().begin(), engine.bufferClock().end());
    out.reset.insert(out.reset.end(), engine.bufferReset().begin(), engine.bufferReset().end());
  }
  return out;
}

/// Sample indices where a pulse starts: the signal goes to -1 from any other value.
std::vector<std::size_t> pulseStarts(const std::vector<double>& signal)
{
  std::vector<std::size_t> starts;
  for (std::size_t i = 0; i < signal.size(); ++i)
  {
    if (signal[i] < 0. && (i == 0 || signal[i - 1] >= 0.))
    {
      starts.push_back(i);
    }
  }
  return starts;
}

/// Number of pulse starts before @p beat.
std::size_t countBefore(const std::vector<std::size_t>& starts, double beat)
{
  std::size_t n = 0;
  for (const auto s : starts)
  {
    n += static_cast<double>(s) < beat * kSamplesPerBeat ? 1 : 0;
  }
  return n;
}

/// An Engine set up like the device's, playing from beat 0 at @p t0.
struct PlayingEngine
{
  explicit PlayingEngine(double clockMultiplier) : link(kTempo), engine(link)
  {
    engine.setSampleRate(kSampleRate);
    engine.setBufferSize(kBufferSize);
    engine.setQuantum(kQuantum);
    engine.setClockMultiplier(clockMultiplier);
    engine.startPlaying();
  }

  ableton::Link link;
  sl::pi::Engine engine;
  std::chrono::microseconds t0{link.clock().micros()};
};

} // namespace

TEST_CASE("Clock pulses per beat are four times the clock multiplier", "[Engine]")
{
  const double numBeats = 8.;
  for (const double multiplier : {1. / 4., 1., 4., 128.})
  {
    INFO("clock multiplier " << multiplier);
    PlayingEngine p(multiplier);
    const auto rendering = render(p.engine, p.t0, 0, numBeats + 1.);
    const auto starts = pulseStarts(rendering.clock);

    // Count up to half a pulse period before the last beat, clear of rounding at the edge.
    const double halfPeriod = 0.5 / (4. * multiplier);
    REQUIRE(!starts.empty());
    CHECK(starts.front() == 0);
    CHECK(countBefore(starts, numBeats - halfPeriod) == std::lround(4. * multiplier * numBeats));
  }
}

TEST_CASE("Reset pulses once per loop, the first at beat 0", "[Engine]")
{
  PlayingEngine p(1.);
  const auto rendering = render(p.engine, p.t0, 0, 3. * kQuantum);
  const auto starts = pulseStarts(rendering.reset);

  REQUIRE(starts.size() >= 3);
  CHECK(starts[0] == 0);
  for (std::size_t loop = 1; loop < 3; ++loop)
  {
    INFO("loop " << loop);
    CHECK(std::abs(static_cast<double>(starts[loop]) - loop * kQuantum * kSamplesPerBeat) <= 1.);
  }
  CHECK(countBefore(starts, 3. * kQuantum - 0.5) == 3);
}

TEST_CASE("A jump of the session clock offset moves the pulses over the time constant",
  "[Engine]")
{
  using namespace std::chrono;

  // At 4 ppqn a pulse period is a quarter beat; pulse k starts on sample k * period.
  const double period = kSamplesPerBeat / 4.;
  const double jumpUs = 2000.; // the beats come 2 ms (about 22 samples) earlier
  PlayingEngine p(1.);
  std::size_t done = render(p.engine, p.t0, 0, 8.).clock.size();

  // Link applies a new session clock offset, as it does after each remeasurement.
  auto s = p.link.captureAudioSessionState();
  const auto at = p.t0 + microseconds(llround(1e6 * static_cast<double>(done) / kSampleRate));
  s.forceBeatAtTime(s.beatAtTime(at, kQuantum) + jumpUs * kTempo / 60e6, at, kQuantum);
  p.link.commitAudioSessionState(s);

  /// Offsets of the pulse starts of @p r from the old grid, in samples.
  auto offsets = [&](const Rendering& r, std::size_t first) {
    std::vector<double> d;
    for (const auto start : pulseStarts(r.clock))
    {
      if (start > 0)
      {
        const double pos = static_cast<double>(first + start);
        d.push_back(pos - std::round(pos / period) * period);
      }
    }
    return d;
  };

  const auto justAfter = render(p.engine, p.t0, done, 4.);
  for (const double d : offsets(justAfter, done))
  {
    CHECK(d >= -1.);
    CHECK(d <= 2.);
  }
  for (std::size_t i = 1; i < justAfter.clock.size(); ++i)
  {
    if (justAfter.clock[i] >= 0. && justAfter.clock[i - 1] < 0.)
    {
      std::size_t low = 0;
      while (low < i && justAfter.clock[i - 1 - low] < 0.)
      {
        ++low;
      }
      if (low < i)
      {
        CHECK(std::abs(static_cast<double>(low) - period / 2.) <= 1.5);
      }
    }
  }
  done += justAfter.clock.size();

  // After one time constant (90 s, 180 beats) the pulses have moved 63% of the jump.
  const double samplesJump = jumpUs * kSampleRate / 1e6;
  while (static_cast<double>(done) < 90. * kSampleRate - 8. * kSamplesPerBeat)
  {
    done += render(p.engine, p.t0, done, 8.).clock.size();
  }
  const auto later = render(p.engine, p.t0, done, 4.);
  for (const double d : offsets(later, done))
  {
    CHECK(std::abs(d + (1. - std::exp(-1.)) * samplesJump) <= 2.5);
  }
}

TEST_CASE("A buffer with a late host time keeps a pulse that starts just before it", "[Engine]")
{
  // Pulse k starts k * 125 ms after beat 0. Find a buffer whose first sample comes 50-85 µs
  // after a pulse start; with its host time 50 µs late, the start lies after the previous
  // buffer's last sample and more than one sample before this buffer's first.
  const double pulseUs = 60e6 / kTempo / 4.;
  const double bufferUs = 1e6 * static_cast<double>(kBufferSize) / kSampleRate;
  std::size_t lateBuffer = 0;
  double lateStart = 0.;
  for (std::size_t k = 1; lateBuffer == 0; ++k)
  {
    const double start = static_cast<double>(k) * pulseUs;
    const auto b = static_cast<std::size_t>(std::ceil(start / bufferUs));
    const double after = static_cast<double>(llround(static_cast<double>(b) * bufferUs)) - start;
    if (after > 50. && after < 85.)
    {
      lateBuffer = b;
      lateStart = start;
    }
  }

  PlayingEngine p(1.);
  const double numBeats = (lateStart + 1e6) * kTempo / 60e6;
  const auto rendering = render(p.engine, p.t0, 0, numBeats,
    [&](std::size_t buffer) { return buffer == lateBuffer ? 50 : 0; });
  const auto starts = pulseStarts(rendering.clock);

  const double period = kSamplesPerBeat / 4.;
  REQUIRE(starts.size() >= 2);
  for (std::size_t i = 1; i < starts.size(); ++i)
  {
    INFO("pulse start at sample " << starts[i]);
    CHECK(static_cast<double>(starts[i] - starts[i - 1]) <= period + 2.);
  }
}

TEST_CASE("A buffer with an early host time adds no reset", "[Engine]")
{
  // Buffer 100 lies 0.32 s into the second loop, clear of the loop starts.
  PlayingEngine p(1.);
  const auto rendering = render(p.engine, p.t0, 0, 3. * kQuantum,
    [](std::size_t buffer) { return buffer == 100 ? -100 : 0; });
  const auto starts = pulseStarts(rendering.reset);

  REQUIRE(countBefore(starts, 3. * kQuantum - 0.5) == 3);
  for (std::size_t loop = 0; loop < 3; ++loop)
  {
    INFO("loop " << loop);
    CHECK(std::abs(static_cast<double>(starts[loop]) - loop * kQuantum * kSamplesPerBeat) <= 1.);
  }
}

TEST_CASE("A buffer with an early host time right after a reset pulse adds no reset", "[Engine]")
{
  // The reset of loop 1 starts at 2 s (sample 22050) and ends 20 ms later, before sample
  // 22271. Buffer 87 starts at sample 22272, 20.136 ms after the reset; 140 µs early, its
  // first sample comes 19.996 ms after it.
  PlayingEngine p(1.);
  const auto rendering = render(p.engine, p.t0, 0, 3. * kQuantum,
    [](std::size_t buffer) { return buffer == 87 ? -140 : 0; });
  const auto starts = pulseStarts(rendering.reset);

  REQUIRE(countBefore(starts, 3. * kQuantum - 0.5) == 3);
  for (std::size_t loop = 0; loop < 3; ++loop)
  {
    INFO("loop " << loop);
    CHECK(std::abs(static_cast<double>(starts[loop]) - loop * kQuantum * kSamplesPerBeat) <= 1.);
  }
}

TEST_CASE("Host time jitter of every buffer moves no pulse and adds or drops none", "[Engine]")
{
  // ±130 µs: the largest host time steps pinkd logs on the device. Drawn from mt19937's
  // output itself, the same on every platform (the distributions are not).
  std::mt19937 random(1);
  std::vector<long long> errors(static_cast<std::size_t>(60. * kSampleRate) / kBufferSize + 1);
  for (auto& e : errors)
  {
    e = static_cast<long long>(random() % 261) - 130;
  }
  errors[0] = 0; // beat 0 lands on the first buffer's host time

  PlayingEngine p(1.);
  const double numBeats = 120.;
  const auto rendering = render(p.engine, p.t0, 0, numBeats,
    [&](std::size_t buffer) { return errors.at(buffer); });

  // A pulse moves by at most three samples: 130 µs of jitter (1.4 samples) and rounding.
  const double period = kSamplesPerBeat / 4.;
  const double loop = kQuantum * kSamplesPerBeat;
  const auto clock = pulseStarts(rendering.clock);
  CHECK(countBefore(clock, numBeats - 0.125) == 4 * 120);
  for (std::size_t i = 0; i < clock.size(); ++i)
  {
    INFO("pulse " << i);
    CHECK(std::abs(static_cast<double>(clock[i]) - static_cast<double>(i) * period) <= 3.);
  }
  const auto reset = pulseStarts(rendering.reset);
  CHECK(countBefore(reset, numBeats - 0.5) == 30);
  for (std::size_t i = 0; i < reset.size(); ++i)
  {
    INFO("reset " << i);
    CHECK(std::abs(static_cast<double>(reset[i]) - static_cast<double>(i) * loop) <= 3.);
  }
}

TEST_CASE("No pulses after stopPlaying", "[Engine]")
{
  PlayingEngine p(4.);
  const auto beforeStop = render(p.engine, p.t0, 0, 1.);
  REQUIRE(!pulseStarts(beforeStop.clock).empty());

  p.engine.stopPlaying();
  const auto afterStop = render(p.engine, p.t0, beforeStop.clock.size(), 2.);
  CHECK(pulseStarts(afterStop.clock).empty());
  CHECK(pulseStarts(afterStop.reset).empty());
}

TEST_CASE("A clock rate raised while playing starts no pulse off the new grid", "[Engine]")
{
  // Beat 8.17 lies in the idle half of a 4 ppqn period, between two pulses at 8 ppqn.
  PlayingEngine p(1.);
  auto r = render(p.engine, p.t0, 0, 8.15);
  const std::size_t done = r.clock.size();
  p.engine.setClockMultiplier(2.);
  const auto after = render(p.engine, p.t0, done, 2.);
  r.clock.insert(r.clock.end(), after.clock.begin(), after.clock.end());

  const double period = kSamplesPerBeat / 8.;
  std::size_t checked = 0;
  for (const auto start : pulseStarts(r.clock))
  {
    if (start >= done)
    {
      const double pos = static_cast<double>(start);
      INFO("pulse start at sample " << start);
      CHECK(std::abs(pos - std::round(pos / period) * period) <= 1.);
      ++checked;
    }
  }
  CHECK(checked == 16); // beats 8.25 to 10.125
}

namespace
{
/// A loop length set while playing, at the end of @p beats.
struct LoopChange
{
  double quantum;
  double beats;
};
} // namespace

TEST_CASE("A loop length changed while playing keeps the resets on the new loop grid",
  "[Engine]")
{
  using namespace std::chrono;

  // Shorter: at beat 12.54 the loop index rises from 3 to 4. Longer: at beat 8.03 it falls
  // from 2 to 1, and the next loop starts at beat 8.5.
  for (const auto change : {LoopChange{3., 12.5}, LoopChange{4.25, 8.}})
  {
    INFO("loop length " << change.quantum << " after beat " << change.beats);
    PlayingEngine p(1.);
    auto r = render(p.engine, p.t0, 0, change.beats);
    const std::size_t done = r.reset.size();
    p.engine.setQuantum(change.quantum);
    const auto after = render(p.engine, p.t0, done, 3. * change.quantum);
    r.reset.insert(r.reset.end(), after.reset.begin(), after.reset.end());

    // The loop starts after the change, as the timeline places them.
    const auto s = p.link.captureAudioSessionState();
    const auto timeOf = [&](double sample) {
      return p.t0 + microseconds(llround(1e6 * sample / kSampleRate));
    };
    const auto sampleOf = [&](microseconds t) {
      return static_cast<double>((t - p.t0).count()) * kSampleRate / 1e6;
    };
    std::vector<double> expected;
    const double q = change.quantum;
    for (double k = std::floor(s.beatAtTime(timeOf(static_cast<double>(done)), q) / q) + 1.;;
         k += 1.)
    {
      const double at = sampleOf(s.timeAtBeat(k * q, q));
      if (at >= static_cast<double>(r.reset.size()))
      {
        break;
      }
      expected.push_back(at);
    }

    std::vector<std::size_t> starts;
    for (const auto start : pulseStarts(r.reset))
    {
      if (start >= done)
      {
        starts.push_back(start);
      }
    }
    CHECK(starts.size() == expected.size());
    for (std::size_t i = 0; i < std::min(starts.size(), expected.size()); ++i)
    {
      INFO("reset " << i << " at sample " << starts[i] << ", due at " << expected[i]);
      CHECK(std::abs(static_cast<double>(starts[i]) - expected[i]) <= 1.);
    }
  }
}

TEST_CASE("A clock rate or tempo raised late in a pulse period logs no lost pulse", "[Engine]")
{
  // At beat 8.22 the last pulse at 4 ppqn started at beat 8.0; the next pulse is due at
  // beat 8.25, more than 1.5 periods of the new rate after it.
  for (const bool tempo : {false, true})
  {
    INFO((tempo ? "tempo 120 to 240 BPM" : "4 to 16 ppqn"));
    PlayingEngine p(1.);
    const std::size_t done = render(p.engine, p.t0, 0, 8.2).clock.size();
    p.engine.takeTimingReport();
    if (tempo)
    {
      p.engine.setTempo(2. * kTempo);
    }
    else
    {
      p.engine.setClockMultiplier(4.);
    }
    render(p.engine, p.t0, done, 2.);
    CHECK(p.engine.takeTimingReport().lostPulses == 0);
  }
}

TEST_CASE("A tempo request equal to the current tempo keeps an offset jump smoothed", "[Engine]")
{
  using namespace std::chrono;

  const double period = kSamplesPerBeat / 4.;
  PlayingEngine p(1.);
  std::size_t done = render(p.engine, p.t0, 0, 8.).clock.size();

  // Link applies a new session clock offset: the beats come 2 ms (about 22 samples) earlier.
  auto s = p.link.captureAudioSessionState();
  const auto at = p.t0 + microseconds(llround(1e6 * static_cast<double>(done) / kSampleRate));
  s.forceBeatAtTime(s.beatAtTime(at, kQuantum) + 2000. * kTempo / 60e6, at, kQuantum);
  p.link.commitAudioSessionState(s);
  done += render(p.engine, p.t0, done, 4.).clock.size();

  p.engine.setTempo(kTempo);
  const auto after = render(p.engine, p.t0, done, 4.);
  for (const auto start : pulseStarts(after.clock))
  {
    if (start > 0)
    {
      const double pos = static_cast<double>(done + start);
      INFO("pulse start at sample " << pos);
      CHECK(std::abs(pos - std::round(pos / period) * period) <= 2.);
    }
  }
}

TEST_CASE("Held outputs stay idle, and released they open at the next loop start", "[Engine]")
{
  PlayingEngine p(1.);
  p.engine.holdOutputs();
  auto r = render(p.engine, p.t0, 0, 1.5);
  const std::size_t held = r.clock.size();
  CHECK(std::all_of(r.clock.begin(), r.clock.end(), [](double v) { return v == 1.; }));
  CHECK(std::all_of(r.reset.begin(), r.reset.end(), [](double v) { return v == 1.; }));

  p.engine.releaseOutputs();
  const auto after = render(p.engine, p.t0, held, 2. * kQuantum);
  r.clock.insert(r.clock.end(), after.clock.begin(), after.clock.end());
  r.reset.insert(r.reset.end(), after.reset.begin(), after.reset.end());

  // The first pulse out is loop 1's first, at beat 4, with its reset.
  const auto clock = pulseStarts(r.clock);
  const auto reset = pulseStarts(r.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  CHECK(std::abs(static_cast<double>(clock[0]) - kQuantum * kSamplesPerBeat) <= 1.);
  CHECK(reset[0] == clock[0]);
  CHECK(countBefore(clock, 2. * kQuantum - 0.125) == 16);
}

TEST_CASE("Outputs held while playing resume at the next loop start, no pulse counted lost",
  "[Engine]")
{
  PlayingEngine p(1.);
  auto r = render(p.engine, p.t0, 0, 5.);
  p.engine.holdOutputs();
  const auto heldPart = render(p.engine, p.t0, r.clock.size(), 2.);
  const std::size_t released = r.clock.size() + heldPart.clock.size();
  CHECK(pulseStarts(heldPart.clock).empty());
  p.engine.takeTimingReport();

  p.engine.releaseOutputs();
  const auto after = render(p.engine, p.t0, released, kQuantum);
  const auto clock = pulseStarts(after.clock);
  const auto reset = pulseStarts(after.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  // Loop 2 starts at beat 8.
  CHECK(std::abs(static_cast<double>(released + clock[0]) - 2. * kQuantum * kSamplesPerBeat)
        <= 1.);
  CHECK(reset[0] == clock[0]);
  CHECK(p.engine.takeTimingReport().lostPulses == 0);
}

namespace
{

/// An Engine set up like the device's with Link's start/stop sync, beat 0 at @p t0 and the
/// session stopped; the tests start and stop the session as a peer's commit does.
struct SyncedEngine
{
  SyncedEngine() : link(kTempo), engine(link)
  {
    engine.setSampleRate(kSampleRate);
    engine.setBufferSize(kBufferSize);
    engine.setQuantum(kQuantum);
    engine.setClockMultiplier(1.);
    engine.setStartStopSync(true);
    auto state = link.captureAppSessionState();
    state.requestBeatAtTime(0., t0, kQuantum);
    state.setIsPlaying(false, t0);
    link.commitAppSessionState(state);
    lastCommit = link.clock().micros();
  }

  /// The session starts or stops at @p beat. Link keeps a commit's start/stop state only
  /// when the commit is stamped later than the one before, to the microsecond
  /// (selectPreferredStartStopState), so the commit waits for the clock to move on.
  void setPlaying(bool playing, double beat)
  {
    while (link.clock().micros() <= lastCommit)
    {
    }
    auto state = link.captureAppSessionState();
    state.setIsPlaying(playing, state.timeAtBeat(beat, kQuantum));
    link.commitAppSessionState(state);
    lastCommit = link.clock().micros();
  }

  ableton::Link link;
  sl::pi::Engine engine;
  std::chrono::microseconds t0{link.clock().micros()};
  std::chrono::microseconds lastCommit{0}; ///< the clock just after the last commit
};

} // namespace

TEST_CASE("With sync, a session start inside a loop opens at the next loop start", "[Engine]")
{
  SyncedEngine s;
  s.setPlaying(true, 5.5);
  const auto r = render(s.engine, s.t0, 0, 3. * kQuantum);
  const auto clock = pulseStarts(r.clock);
  const auto reset = pulseStarts(r.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  CHECK(std::abs(static_cast<double>(clock[0]) - 2. * kQuantum * kSamplesPerBeat) <= 1.);
  CHECK(reset[0] == clock[0]);
  CHECK(countBefore(clock, 3. * kQuantum - 0.125) == 16);
}

TEST_CASE("With sync, a session start on a loop start opens at once", "[Engine]")
{
  SyncedEngine s;
  s.setPlaying(true, kQuantum);
  const auto r = render(s.engine, s.t0, 0, 2. * kQuantum);
  const auto clock = pulseStarts(r.clock);
  const auto reset = pulseStarts(r.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  CHECK(std::abs(static_cast<double>(clock[0]) - kQuantum * kSamplesPerBeat) <= 1.);
  CHECK(reset[0] == clock[0]);
}

TEST_CASE("With sync, no pulse starts after the session stops", "[Engine]")
{
  SyncedEngine s;
  s.setPlaying(true, 0.);
  auto r = render(s.engine, s.t0, 0, 5.);
  s.setPlaying(false, 6.3);
  const auto after = render(s.engine, s.t0, r.clock.size(), 3.);
  r.clock.insert(r.clock.end(), after.clock.begin(), after.clock.end());
  const auto clock = pulseStarts(r.clock);
  REQUIRE(!clock.empty());
  CHECK(countBefore(clock, 6.3) == 26); // beats 0, 0.25, ... 6.25
  CHECK(clock.size() == 26);
  const auto stop = static_cast<std::size_t>(std::ceil(6.3 * kSamplesPerBeat)) + 1;
  CHECK(std::all_of(r.clock.begin() + stop, r.clock.end(), [](double v) { return v >= 0.; }));
}

TEST_CASE("Without sync, the session's play state leaves the Engine alone", "[Engine]")
{
  SyncedEngine s;
  s.engine.setStartStopSync(false);
  s.setPlaying(true, 0.);
  const auto r = render(s.engine, s.t0, 0, 2. * kQuantum);
  CHECK(pulseStarts(r.clock).empty());
  CHECK(pulseStarts(r.reset).empty());
}

TEST_CASE("With sync, the run button's start opens on its own beat 0", "[Engine]")
{
  SyncedEngine s;
  const std::chrono::microseconds latency{70000}; // the ALSA buffer, as on the device
  s.engine.setOutputLatency(latency);
  const auto r = render(s.engine, s.t0, 0, 2.5); // stopped
  // Pink::togglePlay with sync, pushed just before the next buffer: the samples rendered next
  // reach the output one latency after the push, and beat 0 goes to the time the Engine gives.
  const auto nextOutput = s.t0 + std::chrono::microseconds(
                                   llround(1e6 * static_cast<double>(r.clock.size()) / kSampleRate));
  const auto now = nextOutput - latency;
  const auto start = s.engine.syncStartTime(now);
  auto state = s.link.captureAppSessionState();
  state.setIsPlayingAndRequestBeatAtTime(true, start, 0., kQuantum);
  s.link.commitAppSessionState(state);
  const auto after = render(s.engine, s.t0, r.clock.size(), 2. * kQuantum);
  const auto clock = pulseStarts(after.clock);
  const auto reset = pulseStarts(after.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  const double startSample = static_cast<double>((start - nextOutput).count()) * kSampleRate / 1e6;
  CHECK(startSample >= 1.); // ahead of the next buffer
  CHECK(std::abs(static_cast<double>(clock[0]) - startSample) <= 1.);
  CHECK(reset[0] == clock[0]);
}

TEST_CASE("A calibration latency moves the pulses earlier by that latency", "[Engine]")
{
  const std::chrono::microseconds latency{17000}; // the default latency
  const double latencySamples = 17000e-6 * kSampleRate;
  SyncedEngine s;
  s.engine.setCalibrationLatency(latency);
  s.setPlaying(true, 0.);
  const auto r = render(s.engine, s.t0, 0, 3. * kQuantum);
  const auto clock = pulseStarts(r.clock);
  const auto reset = pulseStarts(r.reset);
  REQUIRE(clock.size() >= 2);
  REQUIRE(!reset.empty());
  // Sample 0 renders beat 0 plus the latency: the outputs open at the next loop start.
  const double loopStart = kQuantum * kSamplesPerBeat - latencySamples;
  CHECK(std::abs(static_cast<double>(clock[0]) - loopStart) <= 1.);
  CHECK(reset[0] == clock[0]);
  CHECK(std::abs(static_cast<double>(clock[1] - clock[0]) - kSamplesPerBeat / 4.) <= 1.);
}

TEST_CASE("A negative calibration latency moves the pulses later", "[Engine]")
{
  SyncedEngine s;
  s.engine.setCalibrationLatency(std::chrono::microseconds(-5000));
  s.setPlaying(true, 0.);
  const auto r = render(s.engine, s.t0, 0, 2. * kQuantum);
  const auto clock = pulseStarts(r.clock);
  const auto reset = pulseStarts(r.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  CHECK(std::abs(static_cast<double>(clock[0]) - 5000e-6 * kSampleRate) <= 1.);
  CHECK(reset[0] == clock[0]);
}

TEST_CASE("With a calibration latency, the run button's start alone opens at once", "[Engine]")
{
  PlayingEngine p(1.);
  p.engine.setCalibrationLatency(std::chrono::microseconds(23200));
  const auto r = render(p.engine, p.t0, 0, 2. * kQuantum);
  const auto clock = pulseStarts(r.clock);
  const auto reset = pulseStarts(r.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  CHECK(clock[0] == 0);
  CHECK(reset[0] == 0);
}

TEST_CASE("With sync and a calibration latency, the run button's start opens on its beat 0",
  "[Engine]")
{
  SyncedEngine s;
  const std::chrono::microseconds outputLatency{70000};
  const std::chrono::microseconds latency{23200};
  s.engine.setOutputLatency(outputLatency);
  s.engine.setCalibrationLatency(latency);
  const auto r = render(s.engine, s.t0, 0, 2.5); // stopped
  const auto renderedUs = llround(1e6 * static_cast<double>(r.clock.size()) / kSampleRate);
  const auto nextOutput = s.t0 + std::chrono::microseconds(renderedUs);
  const auto start = s.engine.syncStartTime(nextOutput - outputLatency);
  auto state = s.link.captureAppSessionState();
  state.setIsPlayingAndRequestBeatAtTime(true, start, 0., kQuantum);
  s.link.commitAppSessionState(state);
  const auto after = render(s.engine, s.t0, r.clock.size(), 2. * kQuantum);
  const auto clock = pulseStarts(after.clock);
  const auto reset = pulseStarts(after.reset);
  REQUIRE(!clock.empty());
  REQUIRE(!reset.empty());
  // Each sample renders its output time plus the latency.
  const double startSample =
    static_cast<double>((start - latency - nextOutput).count()) * kSampleRate / 1e6;
  CHECK(startSample >= 1.);
  CHECK(std::abs(static_cast<double>(clock[0]) - startSample) <= 1.);
  CHECK(reset[0] == clock[0]);
}

TEST_CASE("A calibration latency changed while playing loses no pulse and adds none",
  "[Engine]")
{
  for (const long long stepUs : {100LL, -100LL})
  {
    INFO("step " << stepUs << " us");
    PlayingEngine p(1.);
    auto r = render(p.engine, p.t0, 0, 4.);
    p.engine.setCalibrationLatency(std::chrono::microseconds(stepUs));
    const auto after = render(p.engine, p.t0, r.clock.size(), 4.);
    r.clock.insert(r.clock.end(), after.clock.begin(), after.clock.end());
    const auto clock = pulseStarts(r.clock);
    REQUIRE(clock.size() >= 32);
    for (std::size_t k = 1; k < 32; ++k)
    {
      INFO("pulse " << k);
      const double period = static_cast<double>(clock[k] - clock[k - 1]);
      CHECK(std::abs(period - kSamplesPerBeat / 4.) <= 2.5);
    }
  }
}
