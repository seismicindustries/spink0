#!/bin/bash
        ##########    Copyright (C) 2016 Vincenzo Pacella
        ##      ##    Distributed under MIT license, see file LICENSE
        ##      ##    or <http://opensource.org/licenses/MIT>
        ##      ##
##########      ############################################################# shaduzlabs.com #######
##
## spink0 installer for Raspberry Pi OS Lite (32-bit, current release) on a Raspberry Pi Zero W.
## Run as the normal user from the repository root:   ./install.sh
##
## Optional environment variables:
##   SPINK_AP_PSK          password of the module's access point (default: the current one, on a
##                         first install spinkspink)
##   SPINK_WIFI_COUNTRY    WLAN country code (e.g. CH, DE), if not set in Raspberry Pi Imager
##
## The script can be run again after a `git pull` to rebuild and reinstall.

set -euo pipefail

cd "$(dirname "$0")"

AP_PSK="${SPINK_AP_PSK:-}"
MARKER="# spink0 (install.sh)"

step() { echo -e "\n[ \033[1m\033[96mspink0\033[m ] $*"; }
fail() { echo -e "[ \033[1m\033[31mERROR\033[m ] $*" >&2; exit 1; }

# Checks -----------------------------------------------------------------------------------------

grep -q "Raspberry Pi" /proc/device-tree/model 2>/dev/null || fail "This installer runs on a Raspberry Pi only."
[ "$(id -u)" -ne 0 ] || fail "Run as the normal user (the script uses sudo where needed)."
[ -z "$AP_PSK" ] || { [ ${#AP_PSK} -ge 8 ] && [ ${#AP_PSK} -le 63 ]; } \
  || fail "SPINK_AP_PSK must be 8 to 63 characters."

BOOT=/boot/firmware
[ -f $BOOT/config.txt ] || fail "$BOOT/config.txt not found: this installer needs a current Raspberry Pi OS."

# Packages ---------------------------------------------------------------------------------------

step "Install packages"
sudo apt-get update
sudo apt-get install -y git cmake build-essential pkg-config \
  libgpiod-dev portaudio19-dev libasound2-dev alsa-utils \
  network-manager python3 firmware-brcm80211 hostapd dnsmasq-base
# (pinctrl and raspi-config come with Raspberry Pi OS)
# firmware-brcm80211 1:20260519-1~bpo13+1+rpt3 or newer: WLAN chip firmware for the Pi Zero W
# with which its access point works (with the older firmware every access point start fails).
# hostapd runs the access point (spink-ap.service); its own hostapd.service stays off.

step "Fetch submodules (Ableton Link)"
git submodule sync --recursive
git submodule update --init --recursive

# Build ------------------------------------------------------------------------------------------

step "Build pinkd (takes a while on a Pi Zero)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DUSE_PI_ZERO=ON
cmake --build build -j1 # -j1: the Pi Zero has 512 MB, Link + asio need it
sudo cmake --install build # /usr/local/bin/pinkd

step "Install the network daemon and the setup page"
sudo install -m 755 support/network/spink-net /usr/local/bin/spink-net
sudo install -d /usr/local/share/spink/www
sudo install -m 644 support/network/www/index.html /usr/local/share/spink/www/index.html

# Network ----------------------------------------------------------------------------------------

step "Configure NetworkManager"
sudo install -m 644 support/network/NetworkManager/conf.d/spink.conf /etc/NetworkManager/conf.d/spink.conf
# driver options of an earlier version: they made no difference, back to the Raspberry Pi OS defaults
sudo rm -f /etc/modprobe.d/spink-brcmfmac.conf
# captive portal file of the earlier NetworkManager access point (now in dnsmasq-ap.conf)
sudo rm -f /etc/NetworkManager/dnsmasq-shared.d/spink-captive.conf

if [ -n "${SPINK_WIFI_COUNTRY:-}" ]; then
  sudo raspi-config nonint do_wifi_country "$SPINK_WIFI_COUNTRY"
fi
if [ -z "$(sudo raspi-config nonint get_wifi_country 2>/dev/null || true)" ]; then
  echo "WARNING: no WLAN country set. Set it in Raspberry Pi Imager, with raspi-config, or run"
  echo "         SPINK_WIFI_COUNTRY=CH ./install.sh   (use your country code)"
fi
sudo rfkill unblock wifi || true
sudo systemctl reload NetworkManager || true

step "Configure the access point (hostapd + dnsmasq)"
# Network name: "spink-" + the last 4 hex digits of the WLAN MAC address. Password: SPINK_AP_PSK,
# else the one already set (also from the NetworkManager access point of earlier versions).
SUFFIX=$(tr -d ':' < /sys/class/net/wlan0/address | tail -c 5)
AP_SSID="spink-${SUFFIX}"
if [ -z "$AP_PSK" ]; then
  AP_PSK=$(sudo sed -n 's/^wpa_passphrase=//p' /etc/spink/hostapd.conf 2>/dev/null || true)
fi
if [ -z "$AP_PSK" ] && nmcli -t -f NAME connection show | grep -qx "spink-ap"; then
  AP_PSK=$(sudo nmcli -s -g 802-11-wireless-security.psk connection show spink-ap || true)
fi
AP_PSK="${AP_PSK:-spinkspink}"
WIFI_COUNTRY=$(sudo raspi-config nonint get_wifi_country 2>/dev/null || true)

sudo install -d -m 755 /etc/spink
sudo install -m 600 /dev/null /etc/spink/hostapd.conf
sudo tee /etc/spink/hostapd.conf > /dev/null <<EOF
# spink0 access point, written by install.sh (run it again to change the password)
interface=wlan0
driver=nl80211
ctrl_interface=/run/hostapd
ssid=$AP_SSID
hw_mode=g
channel=6
ieee80211n=1
wmm_enabled=1
${WIFI_COUNTRY:+country_code=$WIFI_COUNTRY
ieee80211d=1
}auth_algs=1
wpa=2
wpa_key_mgmt=WPA-PSK
rsn_pairwise=CCMP
wpa_passphrase=$AP_PSK
EOF
sudo install -m 644 support/network/ap/dnsmasq-ap.conf /etc/spink/dnsmasq-ap.conf
# the NetworkManager access point of earlier versions: no one could join it
if nmcli -t -f NAME connection show | grep -qx "spink-ap"; then
  sudo nmcli connection delete spink-ap
fi

# Boot configuration -----------------------------------------------------------------------------

step "Configure the boot settings (config.txt, cmdline.txt)"
if ! grep -qF "$MARKER" $BOOT/config.txt; then
  sudo tee -a $BOOT/config.txt > /dev/null <<EOF

[all]
$MARKER
# PWM audio for the clock/reset outputs (pins are set by pinkd.service)
dtparam=audio=on
# fixed CPU clock: frequency scaling causes latency spikes
force_turbo=1
# MIDI out on GPIO14: full UART instead of Bluetooth, 31250 baud (38400 requested -> 31250)
enable_uart=1
dtoverlay=disable-bt
dtoverlay=midi-uart0
EOF
fi
# cmdline.txt (backup: cmdline.txt.bak):
# - no serial console on the MIDI UART
# - PWM audio on: the firmware turns it off on boards without a headphone jack (Pi Zero), so
#   there would be no audio device for the clock/reset outputs
sudo sed -i.bak -E \
  -e 's/ ?console=(serial0|ttyAMA0|ttyS0),[0-9]+//g' \
  -e 's/ ?snd_bcm2835\.enable_headphones=[01]//g' \
  -e 's/^ +//' \
  -e 's/$/ snd_bcm2835.enable_headphones=1/' \
  $BOOT/cmdline.txt
sudo systemctl disable hciuart.service 2>/dev/null || true
sudo systemctl disable serial-getty@ttyAMA0.service serial-getty@serial0.service 2>/dev/null || true

# Services ---------------------------------------------------------------------------------------

step "Install and enable the services"
sudo install -m 644 support/systemd/pinkd.service /etc/systemd/system/pinkd.service
sudo install -m 644 support/systemd/spink-netd.service /etc/systemd/system/spink-netd.service
# access point units: not enabled, spink-net starts and stops them
sudo install -m 644 support/network/ap/spink-ap.service /etc/systemd/system/spink-ap.service
sudo install -m 644 support/network/ap/spink-ap-dhcp.service \
  /etc/systemd/system/spink-ap-dhcp.service
sudo systemctl daemon-reload
sudo systemctl enable pinkd.service spink-netd.service

step "Done. Reboot now:  sudo reboot"
cat <<EOF

  Access point (hold the encoder button for 3 s, or automatic when no known network is in range):
    network:   $AP_SSID
    password:  $AP_PSK
    setup:     http://10.42.0.1/  (opens by itself on most phones)

  Logs:  journalctl -u pinkd -f      journalctl -u spink-netd -f

EOF
