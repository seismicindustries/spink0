# spink0
![pic of the spink-0 PCB adaption](hardware/spink-0.jpg)

This repository contains the source code and the schematics for an Ableton Link to clock/reset converter.

And the necessary changes & hardware files for the spink-0 adaption.

## Repository layout

| Path | Contents |
|---|---|
| `src/` | `pinkd`, the Link daemon (C++17): clock/reset via PWM audio, MIDI out, front panel |
| `modules/link` | git submodule: [Ableton Link](https://github.com/Ableton/link) 4.1.1 |
| `support/network/` | `spink-net`: WLAN mode switching and the setup page (Python, NetworkManager); `ap/`: the access point (hostapd, dnsmasq) |
| `support/systemd/` | `pinkd.service`, `spink-netd.service` |
| `hardware/spink0_adaption/` | spink0 main board (`060_spink0_MB`, KiCad 9) and display board (`060_spink0_DB`, KiCad 5) |
| `hardware/old_pink-0_hw/` | original pink-0 board (Eagle) |

## How it works

- **`pinkd`** joins the Link session and renders the clock (right channel) and reset (left channel)
  as audio on the Pi's PWM pins (GPIO13 / GPIO18), buffered by the op-amp stage. It also sends
  MIDI clock on GPIO14 and runs the front panel. It writes its state to `/run/spink/status.json`.
- **`spink-netd`** keeps the module reachable: NetworkManager joins saved WLAN networks by itself
  and keeps retrying them; when no saved network is in range (or on request), the module opens its
  own access point `spink-XXXX` with a setup page. The access point runs on hostapd (NetworkManager
  hands the WLAN interface over while it is up).
- Both run as systemd services and are restarted automatically.

## Front panel

| Control | Action |
|---|---|
| encoder | change the value shown: tempo (0.25 BPM steps), loop length, clock multiplier |
| encoder button, short press | next page: tempo → length → clock multiplier → Link peers (`2P`) |
| encoder button, **held 3 s** | start the access point: shows `----`, then `AP` for 3 s, then the current page again |
| run button | start / stop the clock (on press); with [start/stop sync](#startstop-sync-and-saved-settings) the whole Link session |
| run button, **held 3 s** | join the strongest saved network in range: shows `----`, then `NET` (joined) or `----` (none yet, NetworkManager keeps trying). The press also starts/stops the clock. |
| **hold the encoder button, then press run** | open / close the [offset settings](#offsets) |

## Installation

### Requirements

- Raspberry Pi Zero W with the spink0 boards.
- **Raspberry Pi OS Lite (32-bit), current release** (Debian 13 "Trixie" based or newer: the
  build needs libgpiod 2, Bookworm only has 1.x), written with Raspberry Pi Imager. In the
  Imager settings, enable SSH and set the **WLAN country** (and optionally your WLAN, so the Pi is
  reachable for the installation).
- Solder jumpers J5/J6 on the main board set so that **GPIO20 drives the tempo LED** and GPIO14
  goes to the MIDI driver.

### Install

On the Pi:

```bash
sudo apt-get install -y git
git clone --recursive https://github.com/seismicindustries/spink0.git
cd spink0
./install.sh
sudo reboot
```

Optional: `SPINK_AP_PSK=yourpassword ./install.sh` sets the access point password (default: the
one already set, on a first install `spinkspink`), `SPINK_WIFI_COUNTRY=CH ./install.sh` sets the
WLAN country if the Imager did not.

`install.sh`:

1. installs the build tools and `libgpiod-dev`, `portaudio19-dev`, `libasound2-dev`,
   `network-manager`, `hostapd`, and updates `firmware-brcm80211` (WLAN chip firmware, see below),
2. fetches the Link submodule, builds `pinkd` and installs it to `/usr/local/bin/pinkd`,
3. installs `spink-net` to `/usr/local/bin` and the setup page to `/usr/local/share/spink/www`,
4. configures NetworkManager (WLAN power saving off, unlimited reconnect attempts) and the access
   point: `/etc/spink/hostapd.conf` (`spink-` + the end of the MAC address, WPA2, channel 6) and
   `/etc/spink/dnsmasq-ap.conf` (addresses 10.42.0.x, every DNS name answered with 10.42.0.1 for
   the captive portal); removes the NetworkManager access point `spink-ap` of earlier versions,
5. adds to `/boot/firmware/config.txt`: `dtparam=audio=on`, `force_turbo=1`, `enable_uart=1`,
   `dtoverlay=disable-bt`, `dtoverlay=midi-uart0`; in `cmdline.txt` (backup: `cmdline.txt.bak`)
   removes the serial console and adds `snd_bcm2835.enable_headphones=1` (the firmware turns the
   PWM audio output off on the Pi Zero, which has no headphone jack). Bluetooth is not available
   afterwards,
6. installs and enables `pinkd.service` and `spink-netd.service`, and installs
   `spink-ap.service` / `spink-ap-dhcp.service` (not enabled: `spink-net` starts and stops them).

To update: `git pull && git submodule update --init --recursive && ./install.sh && sudo reboot`.

### Manual build

```bash
sudo apt-get install -y cmake build-essential pkg-config libgpiod-dev portaudio19-dev libasound2-dev
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
sudo cmake --install build   # /usr/local/bin/pinkd
```

| CMake option | Default | Meaning |
|---|---|---|
| `USE_PI_ZERO` | `ON` | front panel (display, encoder, buttons, LEDs) via libgpiod |

On a desktop (macOS: `brew install cmake pkg-config portaudio`) the same build runs without GPIO
and MIDI, for development.

## Using it

### Logs

```bash
journalctl -u pinkd -f        # audio device, Link peers, start/stop, underruns, timeline jumps
journalctl -u spink-netd -f   # WLAN mode changes, saved networks
```

### Setup page and WLAN

- Hold the encoder button for 3 s to start the access point, and the run button for 3 s to leave
  it and join the strongest saved network in range.
- In access point mode, join `spink-XXXX` (password `spinkspink` unless changed). Most phones open
  the setup page by themselves; otherwise go to `http://10.42.0.1/`.
- The page shows tempo, Link peers and clock state, and manages the saved WLAN networks.
- **Changes are only possible in access point mode.** On a venue network the page is read only,
  so nobody else on that network can reconfigure the module.
- "Join saved network" (or the run button held 3 s) leaves access point mode; the module then
  joins the strongest saved network in range. Without one in range, it opens the access point
  again after about a minute.
- Networks are saved with WPA2 (or open), never WPA3.
- On the command line: `spink-net status|ap|client|toggle`.

### WLAN on the Pi Zero W

Findings on a test unit (Raspberry Pi OS Trixie, kernel 6.18, December 2026):

- **Firmware:** with the WLAN chip firmware of `firmware-brcm80211` up to `+rpt2` (Cypress
  7.45.98, 2021) every access point start fails (`vndr ie set error : -52`, "802.1X supplicant
  took too long"). From `+rpt3` the Pi Zero W gets the newer firmware 7.45.96.s1 and the access
  point comes up in about 10 s. `install.sh` updates the package; `journalctl -k | grep Firmware`
  shows the version in use.
- **Access point on hostapd:** with NetworkManager's own access point mode the access point came up
  and was visible, but no phone or laptop could join it: not one join attempt reached
  wpa_supplicant. With hostapd (as RaspAP uses) a laptop and a phone joined right away. While the
  access point is up, NetworkManager leaves wlan0 alone (`nmcli device set wlan0 managed no`) and
  cannot scan, so the setup page shows the networks found just before the access point started.
- **Router settings matter.** With the newer firmware the module never joined a router in
  WPA2/WPA3 mixed mode (over 100 rejects in 20 minutes). With the router set to
  - **WPA2 only** (no WPA3, no WPA2/WPA3 transition mode),
  - **Fast roaming (802.11r / FT) off**,
  - **2.4 GHz mode 802.11n** (not ax) with 20 MHz channel width,

  it joins after a boot within a minute or two, and every switch from the access point back to
  the network took about 10 s (3 of 3; before the router change 1 of 3).
- **Rejects:** the chip still sometimes gives up on a connect itself
  (`journalctl -u wpa_supplicant`: `CTRL-EVENT-ASSOC-REJECT bssid=00:00:00:00:00:00
  status_code=16`), most often on quick reconnects. Kernel (6.12 or 6.18), NetworkManager or not,
  and driver options (`brcmfmac feature_disable`) make no difference. After a few rejects
  NetworkManager treats the password as wrong ("no-secrets") and never tries that network again
  by itself, so `spink-netd` starts a connect to the strongest saved network in range every
  minute, and does not start its access point while one is in range.
- The log line `FT: Invalid key management type` is harmless.

### Offsets

The analog outputs (clock and reset together) and MIDI out each have an offset against the Link
timeline, to line up gear that reacts late (or early):

- **positive** = the output comes later, **negative** = earlier (to make up for a receiver that
  reacts late), **-99.0 to +99.0 ms in 0.5 ms steps**.
- **open / close:** hold the encoder button and press run. Neither button does its usual job then.
- **in the settings:**
  - the display shows `CLr` (clock/reset) for a second and the **ppqn LED blinks**: offset of the analog outputs,
  - a short press on the encoder button switches to `MIDI`, the **length LED blinks**: offset of
    MIDI out (and back),
  - turning the encoder changes the value, shown in ms (`-12.5`),
  - run still starts / stops the clock, so the effect can be checked right away.
- the settings close by themselves after 10 s without input. Closing saves them to
  `/var/lib/spink/settings.conf` (`ERR` on the display if that fails, see
  [saved settings](#startstop-sync-and-saved-settings)); they are loaded at start
  (`journalctl -t pinkd` shows them) and are part of `/run/spink/status.json`.
- with a negative offset, a start is placed that much later on the timeline (at most 99 ms), so
  the first clock pulse and the MIDI Start are not missed.
- changing an offset while the clock runs shifts the output by 0.5 ms per step: a pulse can come
  a little early or late once.

How much offset a device needs can be measured, for example by recording its output in Live
(with Link on) and reading the distance to the grid.

### Start/stop sync and saved settings

- **start/stop sync** (Link): the run button starts and stops the whole Link session, and peers
  that support it (Live's play button, many Link apps) start and stop spink. With other peers, a
  start lands on the next bar boundary of the session (loop length = quantum), so the first clock
  pulse, the reset pulse and the MIDI Start all come on the downbeat. If the session is already
  playing when spink joins, spink starts with it. The run LED follows the session.
- **saved settings:** tempo, loop length, clock multiplier (ppqn) and the offsets are written to
  `/var/lib/spink/settings.conf` 2 s after the last change, and loaded at start. The tempo saved
  is the one set on the module; in a Link session the session's tempo wins as usual.
- start/stop sync can be switched off in that file, with pinkd stopped:
  ```bash
  sudo systemctl stop pinkd
  sudo sed -i 's/^start_stop_sync=.*/start_stop_sync=0/' /var/lib/spink/settings.conf
  sudo systemctl start pinkd
  ```
  The start line in the log (`journalctl -t pinkd`) shows the settings in effect.

### Audio device

`pinkd` uses the Pi's PWM audio output ("Headphones"). To use another device, set
`Environment=PINK_AUDIO_DEVICE=<part of the device name>` in `pinkd.service`. The sample rate is
the lowest of 11025 / 22050 / 44100 / 48000 Hz the device accepts.

### MIDI out

The MIDI OUT jack sends MIDI clock (24 per beat) locked to the Link session:

- clock runs continuously, also while stopped, so connected devices follow the tempo,
- **Start** right before the clock tick on beat 0, the same point where the CV clock and reset
  outputs start (run button),
- **Stop** when the run button stops the clock,
- if a start comes too late for beat 0, **Song Position Pointer + Continue** on the next 16th,
  so devices still lock in phase.

MIDI clock is always 24 per beat; the clock multiplier only affects the CV clock output.

Hardware:

- solder jumpers **J5/J6 on 2–3**: GPIO14 to the MIDI driver (J6), GPIO20 to the tempo LED (J5),
- solder jumpers **J2/J3** select the TRS type of the 3.5 mm jack (stereo jack). Always set both
  the same way; mixed, both jack contacts are on the same net and nothing is sent:

  | J2 and J3 | tip | ring | TRS type |
  |---|---|---|---|
  | both 1–2 | source (+5 V via 220 Ω, DIN pin 4) | sink (DIN pin 5) | A (MIDI standard; Korg, Make Noise, most newer devices) |
  | both 2–3 | sink (DIN pin 5) | source (+5 V via 220 Ω, DIN pin 4) | B (Arturia BeatStep Pro, older Novation) |

- the sleeve is not connected: the MIDI current loop runs only over tip and ring (DIN pins 4 and 5).
- use a **MIDI** TRS-to-DIN adapter of the matching type. Some devices also come with TRS-to-DIN
  adapters for analog clock (the BeatStep Pro's sync adapters, for example): these look the same
  but do not carry MIDI.
- to check the output without a receiver: GPIO14 shows a 128 µs low pulse per clock byte (0xF8 at
  31250 baud: start bit plus three 0 bits) every 1/24 beat; with a resistor of a few kΩ between
  tip and ring, the same pulse appears at the Q3 collector, switching between 0 and 5 V.

`pinkd` opens `/dev/serial0` at "38400" baud, which `dtoverlay=midi-uart0` turns into 31250.
Without that setup (or on a desktop build) MIDI out is disabled and a warning is logged.

## Tested on hardware

Run on a spink0 with a Pi Zero W (Raspberry Pi OS Trixie, December 2026):

- the display digit on **GPIO15** (UART RX) works next to MIDI out on GPIO14,
- PWM audio: `audio: bcm2835 Headphones (hw:0,0) @ 11025 Hz` in `journalctl -u pinkd` (the ALSA
  "Evaluate error" lines before it come from PortAudio probing devices and are harmless),
- MIDI clock out on `/dev/serial0`: an Elektron Digitone follows tempo, start and stop (Digitone:
  SETTINGS → MIDI CONFIG → SYNC → CLOCK RECEIVE and TRANSPORT RECEIVE on; J2/J3 on 2–3 with a
  type B adapter),
- WLAN: access point, joining saved networks and switching between them, see
  [WLAN on the Pi Zero W](#wlan-on-the-pi-zero-w).
