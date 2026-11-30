#!/bin/bash
##
## The read-only root: raspi-config's overlay file system (overlayroot=tmpfs). With it on,
## every write lands in RAM and is gone after a power cycle, so that switching the case off
## cannot damage the root file system. The settings and the saved WiFi networks are written
## through by spink-persist. A change takes effect at the next reboot.
##
## Before an update (install.sh, apt): off, reboot, update, on, reboot.
##
##   sudo support/root-ro.sh on|off|status
##

set -e

case "$1" in
  on)
    raspi-config nonint enable_overlayfs
    echo "root-ro.sh: the root is read-only after the next reboot"
    ;;
  off)
    raspi-config nonint disable_overlayfs
    echo "root-ro.sh: the root is writable after the next reboot"
    ;;
  status)
    if grep -q "overlayroot=tmpfs" /proc/cmdline; then
      echo "root-ro.sh: read-only now"
    else
      echo "root-ro.sh: writable now"
    fi
    ;;
  *)
    echo "usage: sudo $0 on|off|status" >&2
    exit 2
    ;;
esac
