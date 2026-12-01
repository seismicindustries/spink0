#!/bin/bash
##
## One-time system setup for a spink0 on a fresh Raspberry Pi OS card (Pi Zero W).
## Run with sudo, then reboot. Running it again changes nothing.
##
## - PWM audio on GPIO18/13: the board's clock and reset outputs. The firmware
##   switches the analog output off on boards without an audio jack (the Zero),
##   so cmdline.txt switches it back on. A low pin gives the pulse level at the jack, so
##   the pins boot as outputs driven high (the jacks idle); pinkd.service switches them to
##   PWM once its stream runs.
## - cloud-init off once the first boot is done: on every later boot it costs about 48 s
##   before pinkd starts.
## - The full UART (PL011) on GPIO14 at MIDI rate; Bluetooth gives it up.
## - No serial console, so boot messages never reach the MIDI out jack.
## - ALSA's default device is the PWM audio card, not HDMI.
## - The module's access point, a NetworkManager profile that spink-net starts.
## - No kernels for other Pis, no WiFi firmware for other chips: a Zero W boots the v6 kernel
##   and has a Broadcom chip, and every kernel update rewrites each installed kernel.
##

set -e

if [ "$(id -u)" -ne 0 ]; then
  echo "setup-pi.sh: run with sudo" >&2
  exit 1
fi

BOOT=/boot/firmware
[ -d "$BOOT" ] || BOOT=/boot
CONFIG="$BOOT/config.txt"
CMDLINE="$BOOT/cmdline.txt"

## config.txt: one marked block in an [all] section, appended once.
if ! grep -q '^# spink0 begin' "$CONFIG"; then
  cp "$CONFIG" "$CONFIG.spink0-backup"
  cat >> "$CONFIG" <<'EOF'

# spink0 begin
[all]
dtparam=audio=on
gpio=13,18=op,dh
enable_uart=1
dtoverlay=disable-bt
dtoverlay=midi-uart0
# spink0 end
EOF
  echo "config.txt: spink0 block added (backup: $CONFIG.spink0-backup)"
fi

## A spink0 block that still routes the pins to PWM at boot gets the gpio line instead.
if grep -q '^dtoverlay=pwm-2chan,pin=18,func=2,pin2=13,func2=4$' "$CONFIG"; then
  sed -i 's/^dtoverlay=pwm-2chan,pin=18,func=2,pin2=13,func2=4$/gpio=13,18=op,dh/' "$CONFIG"
  echo "config.txt: GPIO18/13 boot high, pinkd switches them to PWM"
fi

## cmdline.txt is a single line; drop the serial console from it.
if grep -q 'console=serial0' "$CMDLINE"; then
  [ -f "$CMDLINE.spink0-backup" ] || cp "$CMDLINE" "$CMDLINE.spink0-backup"
  sed -i -E 's/console=serial0,[0-9]+ ?//' "$CMDLINE"
  echo "cmdline.txt: serial console removed (backup: $CMDLINE.spink0-backup)"
fi

## The firmware puts enable_headphones=0 in front of cmdline.txt; the last setting wins.
if ! grep -q 'snd_bcm2835.enable_headphones=1' "$CMDLINE"; then
  [ -f "$CMDLINE.spink0-backup" ] || cp "$CMDLINE" "$CMDLINE.spink0-backup"
  sed -i -E 's/[[:space:]]*$/ snd_bcm2835.enable_headphones=1/' "$CMDLINE"
  echo "cmdline.txt: analog audio switched on (backup: $CMDLINE.spink0-backup)"
fi

## No login prompt on the UART, and Bluetooth stays off it.
for unit in serial-getty@ttyAMA0.service serial-getty@ttyS0.service serial-getty@serial0.service; do
  systemctl mask "$unit" >/dev/null 2>&1 || true
done
systemctl disable --now hciuart.service >/dev/null 2>&1 || true

## ALSA default: the PWM audio card ("Headphones"), never the HDMI card KMS registers.
cat > /etc/asound.conf <<'EOF'
pcm.!default {
  type plug
  slave.pcm "hw:CARD=Headphones"
}
ctl.!default {
  type hw
  card Headphones
}
EOF
echo "asound.conf: default device is the Headphones card"

## The access point spink-XXXX (the last 4 hex digits of the WiFi MAC), open, without a
## password: with WPA2 the Zero W rejects every client's key (an invalid MIC in message 2 of the
## 4-way handshake, though the key is right). NetworkManager never starts it by itself: an
## access point is always available, so it could win over a client network not scanned yet.
## Settings from seismic industries' spink0 (commit 8c34836).
if ! nmcli -t -f NAME connection show | grep -qx spink-ap; then
  SUFFIX=$(tr -d ':' < /sys/class/net/wlan0/address | tail -c 5)
  nmcli connection add type wifi ifname wlan0 con-name spink-ap autoconnect no \
    ssid "spink-$SUFFIX" \
    802-11-wireless.mode ap 802-11-wireless.band bg 802-11-wireless.channel 6 \
    ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method disabled >/dev/null
  echo "NetworkManager: access point spink-$SUFFIX added (open)"
fi
## A profile made with a password loses it.
if [ -n "$(nmcli -g 802-11-wireless-security.key-mgmt connection show spink-ap 2>/dev/null)" ]
then
  nmcli connection modify spink-ap remove 802-11-wireless-security
  echo "NetworkManager: access point open, without a password"
fi

## Packages the module never uses (about 400 MB of kernels, 200 MB of firmware); only those
## installed, so that a second run removes nothing. The kernel flavour that is running
## (the end of `uname -r`, like rpi-v6) stays: on a Pi 2, 3 or Zero 2 it is a v7 or v8.
FLAVOUR=$(uname -r | sed 's/.*-rpi-/rpi-/')
REMOVE=$(dpkg-query -W -f='${binary:Package} ${Status}\n' \
  'linux-image-rpi-v7' 'linux-image-rpi-v8' 'linux-headers-rpi-v7' \
  'linux-image-*-rpi-v7' 'linux-image-*-rpi-v8' 'linux-headers-*-rpi-v7' \
  firmware-atheros firmware-mediatek firmware-realtek firmware-libertas mkvtoolnix 2>/dev/null \
  | awk -v flavour="-$FLAVOUR" '/ install ok installed$/ {
      name = $1; sub(/:.*/, "", name)
      if (substr(name, length(name) - length(flavour) + 1) != flavour) print $1 }')
if [ -n "$REMOVE" ]; then
  apt-get purge -y $REMOVE
  echo "removed: $(echo $REMOVE)"
fi
apt-get clean

## cloud-init provisions the first boot only.
if [ -d /etc/cloud ] && [ ! -e /etc/cloud/cloud-init.disabled ]; then
  touch /etc/cloud/cloud-init.disabled
  echo "cloud-init: off from the next boot on (delete /etc/cloud/cloud-init.disabled to undo)"
fi

echo "setup-pi.sh: done, reboot now"
