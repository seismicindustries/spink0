# SPinkZ

A Eurorack module that turns Ableton Link into clock and reset. It runs on a Raspberry Pi
Zero W and follows the tempo and phase of a Link session: Live, or any other Link app on the
same network.

This repository holds the source code and the schematics. It continues seismic industries'
spink0, which builds on Vincenzo Pacella's pink-0.

Changes over spink0:

- Ableton Link 4.1.1 (was 1.0.0 from 2016), C++17, pink-0's later fixes merged in.
- Raspberry Pi OS Trixie Lite with Linux 6.18 (was a 2018 PREEMPT_RT image); setup script,
  systemd service.
- Stock kernel; only the audio thread runs at realtime priority, so that SSH logins and the
  like do not interrupt the outputs (was PREEMPT_RT, four SCHED_RR input threads, `nice -20`).
- No lost pulses (was up to one every 3 minutes) and no extra resets.
- The reset starts on the same sample as its clock pulse (was 91 µs late).
- Link's offset updates every 30 s are smoothed (were jumps of up to 3 ms).
- The audio stream recovers by itself after a stall; a restart keeps the play state.
- Buttons act on the push, debounced; the encoder steps once per detent (was once per two).
- CPU load at rest about 13 % of the core (was about 50 %).
- Lost pulses and audio dropouts logged once a minute; host tests.

## Outputs

- **Clock:** a square wave locked to the session's beat, half a period on and half off. The
  clock rate counts in 16th notes: 1 gives 16ths (4 pulses a beat), 1/4 one pulse a beat,
  and the list runs from 1/64 to 128.
- **Reset:** a 20 ms pulse at the start of each loop, together with that loop's first clock
  pulse. The loop length is set in beats.

Both outputs come from the Pi's PWM audio on GPIO18 and GPIO13, computed sample by sample at
11025 Hz, so the edges fall on a 90.7 µs grid.

At power-on both jacks sit at the pulse level for about a second, until the Pi's firmware
drives these pins; from then on they stay idle until the outputs start. The pull-ups under
Hardware remove that second.

## Controls

- **Run button:** a push starts or stops the outputs. With other peers in the session, the
  clock starts at the session's next loop start; alone, it starts at once. The module always
  powers up stopped; a restart of the software keeps the play state. With `Sync` on the
  transport page, a push starts or stops the whole Link session, and the session starts and
  stops the module: its outputs start at their first loop start at or after the session's
  start, with the reset and the clock together.
- **After the software starts** (at power-on, after a restart, after the audio stream was
  reopened), both outputs stay idle for 30 s while Link joins the session and the audio
  output settles. A push of run in that time, and a restart that keeps the play state, start
  the outputs at the first loop start after it, with the reset and the clock together.
- **Encoder:** turning changes the value on the current page. The tempo (for the whole Link
  session) and the latency step by turning speed: 0.1 BPM or 0.1 ms per detent turned one by
  one, 1 for a steady turn, 5 for a fast one. The loop length steps by 0.25 beats, the clock
  rate through its list.
- **Encoder button:** a push moves to the next page: tempo, length, latency (the length LED
  blinks), clock rate (LED `ppqn`), transport (the `ppqn` LED blinks), number of peers (`nP`).
- **Latency page:** the latency of the module's outputs in ms, from -99.9 to 99.9; a larger
  value sends the pulses earlier. A new module starts at 17.0 ms, the delay of the Pi's audio
  path to the jacks, measured with Live 12.4 and an Audient iD44: with it, the pulses line up
  with Live's own audio in Live's recording of them. Record with the track's monitoring and
  Keep Latency off: with monitoring on, Live places the recording about one round trip of the
  interface later. Other interfaces can need a few ms more or less (a Roland VT-4: 23.1 ms):
  record the reset beside a click from Live, read the gap in ms, and turn the latency page by
  it. The setting is kept across power cycles.
- **Transport page:** turning the encoder switches between `FrEE`, where the module starts
  and stops on its own run button, and `Sync`, Link's start/stop sync. The setting is kept
  across power cycles; a new module starts in `FrEE`. Switched to `FrEE`, the module stops.
- **Settings:** the latency and the transport setting are saved 2 s after the last turn of
  the encoder, and at the switch-off with `OFF`.
- **Switching off:** on the peers page, turn the encoder until the display shows `OFF`, then
  push run: the display shows `---` while the Pi shuts down, and goes dark. Switch the case off
  a few seconds after that. `OFF` goes back to the peer count after 5 s, at the next turn, or
  at the next page. Switching the case off while the Pi runs can damage its SD card.

## Setting up a module

1. Flash Raspberry Pi OS Lite, 32-bit (Trixie), with Raspberry Pi Imager. In its settings,
   set a hostname, a user, SSH with a public key, and the WiFi network with its country.
2. Log in over SSH and get the code:
   ```
   sudo apt-get install -y git
   git clone https://github.com/efluon/SPinkZ.git
   cd SPinkZ
   ```
3. Set up the system once, then reboot:
   ```
   sudo support/setup-pi.sh
   sudo reboot
   ```
   `setup-pi.sh` switches on the PWM audio on GPIO18/13 and the full UART on GPIO14 for the
   MIDI out jack, removes the serial console, switches Bluetooth off and makes the PWM audio
   ALSA's default device. It keeps GPIO18/13 high while the Pi boots, so that the jacks stay
   idle (pinkd switches them to PWM once its audio runs), and turns cloud-init off after
   the first boot. Running it again changes nothing.
4. Build, test and install:
   ```
   cd SPinkZ
   ./install.sh
   ```
   This takes about an hour on a Pi Zero. `install.sh` installs the dependencies from
   Raspberry Pi OS, builds with a temporary 1 GB swap file, runs the tests, and installs
   `pinkd` with the systemd service `pinkd.service`.

## Running

- `systemctl status pinkd` and `journalctl -u pinkd`. Once a minute `pinkd` logs the
  timing of its clock, with the number of lost pulses, and, after a minute with audio
  dropouts, their count.
- systemd restarts `pinkd` when its audio stream has stopped for 10 s and reopening it has
  not helped.
- The Pi Zero has a single core: an SSH login can cause audio dropouts. Keep sessions short
  while the clock matters.

## Network

Link finds its peers on the local network. The module and Live must be on the same network,
and the network must let its clients reach each other; many public networks do not. The
module uses NetworkManager, so a network is added with
`sudo nmcli --ask device wifi connect <SSID>`.

## Not done yet

- MIDI clock on the MIDI out jack. The hardware is there (GPIO14).
- Switching between WiFi networks and an access point on the module. The mode-switch
  scripts in `support/modeswitch` were written for an older OS and are not installed.

## Development

On a Mac with Homebrew, `./install.sh` installs cmake, pkgconf and PortAudio, then builds
and runs the tests. The tests alone:

```
cmake --build build --target pink_tests && ./build/pink_tests
```

## Hardware

`hardware/` holds pink-0's board files and the spink0 boards in `hardware/spink0_adaption`
(`060_spink0_MB`, `060_spink0_DB`).

### Pull-ups on the PWM pins

Each output is driven by a PWM pin of the Pi through a transistor: a low pin gives the pulse
level at the jack. For about a second after power-on, until the firmware drives these pins
high, they are inputs pulled low, so both jacks sit at the pulse level and a connected clock
or reset input sees a rising edge. A pull-up on each pin keeps the jacks idle while the pins
are inputs.

Solder one resistor of 4.7k to 10k from each PWM pin of header J1 to 3.3 V, on the underside
of the main board (sketch: `hardware/spink0_adaption/060_spink0_MB/pullups_bottom.svg`):

- pin 12 (GPIO18, the clock output) to pin 17 (3.3 V),
- pin 33 (GPIO13, the reset output) to pin 17.

Pin 17 carries the Pi's 3.3 V through the header and has no trace on the main board; pin 1
is 3.3 V too. Connect the pull-ups to 3.3 V only: 5 V on a GPIO pin can destroy the Pi.

## Credits and licences

- pink-0: Vincenzo Pacella (shaduzlabs). The software is under the MIT licence
  (`LICENSE-SW`).
- spink0: seismic industries, Raffael Segmueller and Lukas Preisig (`contributors.txt`).
- The hardware is under Creative Commons Attribution-NonCommercial-ShareAlike 3.0
  (`LICENSE-HW`).
- Ableton Link (`modules/link`) has its own licence, GPLv2 or later, or a proprietary licence
  from Ableton (`modules/link/LICENSE.md`).
