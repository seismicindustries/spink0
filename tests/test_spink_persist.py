#!/usr/bin/env python3
"""Tests for support/spink-persist.

The overlay's view of the root and the real root below it are two temporary directories; a
stand-in mount on PATH logs its arguments (and fails when told to), and a mounts file of the
test's own says whether the real root is mounted, as /proc/mounts does with the overlay.

Run: python3 tests/test_spink_persist.py
"""

import os
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SCRIPT = REPO / "support" / "spink-persist"


class PersistTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.view = root / "view"
        self.lower = root / "lower"
        self.view.mkdir()
        self.lower.mkdir()
        bin_dir = root / "bin"
        bin_dir.mkdir()
        self.mount_log = root / "mount.log"
        self.mount_fails = root / "mount.fails"
        stub = bin_dir / "mount"
        self.mount_fails_ro = root / "mount.fails.ro"
        stub.write_text(f"#!/bin/sh\necho \"$@\" >> '{self.mount_log}'\n"
                        f"[ -e '{self.mount_fails}' ] && exit 32\n"
                        f"case \"$*\" in *remount,ro*) [ -e '{self.mount_fails_ro}' ] && exit 32;; esac\n"
                        "exit 0\n")
        stub.chmod(0o755)
        self.mounts = root / "mounts"
        self.set_overlay(True)
        self.env = dict(os.environ, PATH=f"{bin_dir}:{os.environ['PATH']}",
                        SPINK_VIEW_ROOT=str(self.view), SPINK_ROOT_RO=str(self.lower),
                        SPINK_PROC_MOUNTS=str(self.mounts),
                        SPINK_PERSIST_LOCK=str(root / "persist.lock"))

    def tearDown(self):
        self.tmp.cleanup()

    def set_overlay(self, on):
        lines = ["overlayroot / overlay rw,relatime 0 0"] if on else ["/dev/root / ext4 rw 0 0"]
        if on:
            lines.append(f"/dev/mmcblk0p2 {self.lower} ext4 ro,relatime 0 0")
        self.mounts.write_text("\n".join(lines) + "\n")

    def persist(self, *paths):
        return subprocess.run([str(SCRIPT), *paths], env=self.env, capture_output=True,
                              text=True).returncode

    def persist_result(self, *paths):
        return subprocess.run([str(SCRIPT), *paths], env=self.env, capture_output=True, text=True)

    def write(self, base, path, text, mode=0o644):
        target = base / path.lstrip("/")
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text)
        target.chmod(mode)
        return target

    def mount_calls(self):
        return self.mount_log.read_text().splitlines() if self.mount_log.exists() else []

    def test_a_failed_read_only_remount_is_reported_beside_the_error_before_it(self):
        source = self.write(self.view, "/var/lib/pinkd/settings", "latencyUs=23300\n", mode=0)
        self.mount_fails_ro.write_text("")
        result = self.persist_result("/var/lib/pinkd")
        source.chmod(0o644)
        self.assertEqual(result.returncode, 1)
        self.assertIn("remount ro failed", result.stderr)
        self.assertIn("settings", result.stderr)  # the copy's own error names the file

    def test_a_failed_read_only_remount_alone_is_reported(self):
        self.write(self.view, "/var/lib/pinkd/settings", "latencyUs=23300\n")
        self.mount_fails_ro.write_text("")
        result = self.persist_result("/var/lib/pinkd")
        self.assertEqual(result.returncode, 1)
        self.assertIn("remount ro failed", result.stderr)

    def test_without_the_overlay_nothing_happens(self):
        self.set_overlay(False)
        self.write(self.view, "/var/lib/pinkd/settings", "latencyUs=23300\n")
        self.assertEqual(self.persist("/var/lib/pinkd"), 0)
        self.assertFalse((self.lower / "var/lib/pinkd/settings").exists())
        self.assertEqual(self.mount_calls(), [])

    def test_a_new_file_is_copied_between_a_read_write_and_a_read_only_remount(self):
        self.write(self.view, "/var/lib/pinkd/settings", "latencyUs=23300\n")
        self.assertEqual(self.persist("/var/lib/pinkd"), 0)
        self.assertEqual((self.lower / "var/lib/pinkd/settings").read_text(), "latencyUs=23300\n")
        self.assertEqual(self.mount_calls(), [f"-o remount,rw {self.lower}",
                                              f"-o remount,ro {self.lower}"])

    def test_an_unchanged_file_remounts_nothing(self):
        self.write(self.view, "/var/lib/pinkd/settings", "a\n")
        self.write(self.lower, "/var/lib/pinkd/settings", "a\n")
        self.assertEqual(self.persist("/var/lib/pinkd"), 0)
        self.assertEqual(self.mount_calls(), [])

    def test_a_changed_file_replaces_the_one_below(self):
        self.write(self.view, "/var/lib/pinkd/settings", "new\n")
        self.write(self.lower, "/var/lib/pinkd/settings", "old\n")
        self.assertEqual(self.persist("/var/lib/pinkd"), 0)
        self.assertEqual((self.lower / "var/lib/pinkd/settings").read_text(), "new\n")

    def test_a_file_deleted_above_is_deleted_below(self):
        conns = "/etc/NetworkManager/system-connections"
        self.write(self.view, f"{conns}/homenet.nmconnection", "a\n", 0o600)
        self.write(self.lower, f"{conns}/homenet.nmconnection", "a\n", 0o600)
        self.write(self.lower, f"{conns}/cafe.nmconnection", "b\n", 0o600)
        self.assertEqual(self.persist(conns), 0)
        self.assertFalse((self.lower / conns.lstrip("/") / "cafe.nmconnection").exists())
        self.assertTrue((self.lower / conns.lstrip("/") / "homenet.nmconnection").exists())

    def test_a_path_gone_above_is_removed_below(self):
        self.write(self.lower, "/var/lib/pinkd/settings", "old\n")
        self.assertEqual(self.persist("/var/lib/pinkd/settings"), 0)
        self.assertFalse((self.lower / "var/lib/pinkd/settings").exists())

    def test_the_mode_is_kept(self):
        conns = "/etc/NetworkManager/system-connections"
        self.write(self.view, f"{conns}/home.nmconnection", "psk=secret\n", 0o600)
        self.assertEqual(self.persist(conns), 0)
        copied = self.lower / conns.lstrip("/") / "home.nmconnection"
        self.assertEqual(stat.S_IMODE(copied.stat().st_mode), 0o600)

    def test_a_mode_change_alone_is_copied(self):
        self.write(self.view, "/var/lib/pinkd/settings", "a\n", 0o600)
        self.write(self.lower, "/var/lib/pinkd/settings", "a\n", 0o644)
        self.assertEqual(self.persist("/var/lib/pinkd"), 0)
        mode = (self.lower / "var/lib/pinkd/settings").stat().st_mode
        self.assertEqual(stat.S_IMODE(mode), 0o600)

    def test_a_failed_remount_writes_nothing_and_fails(self):
        self.mount_fails.touch()
        self.write(self.view, "/var/lib/pinkd/settings", "new\n")
        self.assertNotEqual(self.persist("/var/lib/pinkd"), 0)
        self.assertFalse((self.lower / "var/lib/pinkd/settings").exists())

    def test_a_relative_path_is_refused(self):
        self.write(self.view, "/var/lib/pinkd/settings", "new\n")
        self.assertNotEqual(self.persist("var/lib/pinkd"), 0)
        self.assertEqual(self.mount_calls(), [])


if __name__ == "__main__":
    unittest.main()
