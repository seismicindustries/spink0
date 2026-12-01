#!/usr/bin/env python3
"""Tests for support/network/spink-net and the dispatcher script 90-spink-net.

spink-net runs against a stand-in for nmcli (FakeNm), which records every argument list and
keeps the profiles, the active connection and the networks in range, as NetworkManager would.
A clock of its own replaces the waits. The dispatcher script runs as NetworkManager runs it,
with a stand-in systemctl on PATH.

Run: python3 tests/test_spink_net.py
"""

import importlib.machinery
import importlib.util
import json
import os
import subprocess
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SCRIPT = REPO / "support" / "network" / "spink-net"
DISPATCHER = REPO / "support" / "network" / "NetworkManager" / "dispatcher.d" / "90-spink-net"
WWW = REPO / "support" / "network" / "www"


def load_spink_net():
    loader = importlib.machinery.SourceFileLoader("spink_net", str(SCRIPT))
    spec = importlib.util.spec_from_loader("spink_net", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def escape(field):
    return field.replace("\\", "\\\\").replace(":", "\\:")


class FakeNm:
    """NetworkManager as nmcli shows it: saved profiles, the active one, the networks in range."""

    def __init__(self, error, saved=(), visible=(), active=None):
        self.error = error
        self.profiles = {"spink-ap": {"ssid": "spink-1a2b"}}
        for name in saved:
            self.profiles[name] = {"ssid": name}
        self.visible = list(visible)  # (ssid, signal, security)
        self.active = active
        self.calls = []
        self.scans_refused = 0  # this many scans fail before one succeeds
        self.modify_fails = False

    def __call__(self, *args, timeout=None):
        self.calls.append(args)
        a = list(args)
        if a[:2] == ["-t", "-f"]:
            return self.show(a[2], a[3:])
        if a[:2] == ["connection", "up"]:
            if a[2] not in self.profiles:
                raise self.error(f"unknown connection '{a[2]}'")
            self.active = a[2]
            return ""
        if a[:2] == ["connection", "down"]:
            if self.active != a[2]:
                raise self.error(f"'{a[2]}' is not an active connection")
            self.active = None
            return ""
        if a[:2] == ["connection", "delete"]:
            if a[2] not in self.profiles:
                raise self.error(f"unknown connection '{a[2]}'")
            del self.profiles[a[2]]
            if self.active == a[2]:
                self.active = None
            return ""
        if a[:2] == ["connection", "modify"]:
            if self.modify_fails:
                raise self.error("modify refused")
            if a[2] not in self.profiles:
                raise self.error(f"unknown connection '{a[2]}'")
            self.profiles[a[2]].setdefault("modified", []).append(a[3:])
            return ""
        if a[:2] == ["connection", "add"]:
            settings = dict(zip(a[2::2], a[3::2]))
            self.profiles[settings["con-name"]] = {"ssid": settings["ssid"], "settings": settings}
            return ""
        if a[:2] == ["device", "connect"]:
            in_range = {ssid: signal for ssid, signal, _ in self.visible}
            candidates = [name for name, p in self.profiles.items()
                          if name not in ("spink-ap", "spink-open") and p["ssid"] in in_range]
            if not candidates:
                raise self.error("no network to connect to")
            self.active = max(candidates, key=lambda name: in_range[self.profiles[name]["ssid"]])
            return ""
        if a[:3] == ["device", "wifi", "rescan"]:
            return ""
        raise AssertionError(f"unexpected nmcli call {args}")

    def show(self, fields, rest):
        if rest[:3] == ["connection", "show", "--active"]:
            return f"{escape(self.active)}:wlan0\nlo:lo\n" if self.active else "lo:lo\n"
        if rest[:2] == ["connection", "show"]:
            lines = [f"{escape(name)}:802-11-wireless" for name in self.profiles]
            return "\n".join(lines + ["usb0:802-3-ethernet"]) + "\n"
        if rest[:2] == ["device", "show"] and fields == "GENERAL.STATE":
            return "GENERAL.STATE:100 (connected)\n" if self.active else \
                "GENERAL.STATE:30 (disconnected)\n"
        if rest[:2] == ["device", "show"] and fields == "IP4.ADDRESS":
            return "IP4.ADDRESS[1]:10.42.0.1/24\n" if self.active else ""
        if rest[:3] == ["device", "wifi", "list"]:
            if self.scans_refused > 0:
                self.scans_refused -= 1
                raise self.error("Scanning not allowed immediately following previous scan")
            return "".join(f"{escape(s)}:{n}:{sec}\n" for s, n, sec in self.visible)
        raise AssertionError(f"unexpected nmcli show {fields} {rest}")

    def called(self, *args):
        return args in self.calls


class Base(unittest.TestCase):
    def setUp(self):
        self.net = load_spink_net()
        self.tmp = tempfile.TemporaryDirectory()
        self.net.LOCK_FILE = Path(self.tmp.name) / "switch.lock"
        self.now = 0.0
        self.net.monotonic = lambda: self.now
        self.net.sleep = self.advance
        self.net.log = lambda message: None

    def tearDown(self):
        self.tmp.cleanup()

    def advance(self, seconds):
        self.now += seconds

    def nm(self, **kwargs):
        fake = FakeNm(self.net.NmcliError, **kwargs)
        self.net.nmcli = fake
        return fake


class TerseTest(Base):
    def test_escaped_colons_stay_in_their_field(self):
        self.assertEqual(self.net.split_terse(r"a\:b:c\\d:"), ["a:b", "c\\d", ""])


class ModeTest(Base):
    def test_modes_follow_the_active_connection(self):
        nm = self.nm(saved=["homenet"])
        self.assertEqual(self.net.current_mode(), "none")
        for active, mode in (("spink-ap", "ap"), ("homenet", "known"), ("spink-open", "open")):
            nm.active = active
            self.assertEqual(self.net.current_mode(), mode)

    def test_saved_networks_leave_out_the_access_point_and_the_open_network(self):
        nm = self.nm(saved=["homenet", "studionet"])
        nm.profiles["spink-open"] = {"ssid": "cafe"}
        self.assertEqual(self.net.saved_networks(), ["homenet", "studionet"])


class AccessPointTest(Base):
    def test_ap_brings_up_the_access_point(self):
        nm = self.nm(saved=["homenet"], active="homenet")
        self.assertTrue(self.net.switch_to_ap())
        self.assertTrue(nm.called("connection", "up", "spink-ap"))
        self.assertEqual(nm.active, "spink-ap")

    def test_ap_fails_without_its_profile(self):
        nm = self.nm(saved=["homenet"], active="homenet")
        del nm.profiles["spink-ap"]
        self.assertFalse(self.net.switch_to_ap())

    def test_ap_from_the_open_network_deletes_its_profile(self):
        nm = self.nm(active="spink-open")
        nm.profiles["spink-open"] = {"ssid": "cafe"}
        self.assertTrue(self.net.switch_to_ap())
        self.assertNotIn("spink-open", nm.profiles)


class KnownTest(Base):
    def test_known_leaves_the_access_point_and_joins_a_saved_network(self):
        nm = self.nm(saved=["homenet"], visible=[("homenet", 70, "WPA2")], active="spink-ap")
        self.assertTrue(self.net.switch_to_known())
        self.assertTrue(nm.called("connection", "down", "spink-ap"))
        self.assertTrue(nm.called("device", "connect", "wlan0"))
        self.assertEqual(nm.active, "homenet")

    def test_known_fails_without_a_saved_or_an_open_network_in_range(self):
        nm = self.nm(saved=["homenet"], visible=[("cafe", 80, "WPA2")], active="spink-ap")
        self.assertFalse(self.net.switch_to_known())
        self.assertIsNone(nm.active)

    def test_known_waits_for_a_connection_after_a_failed_connect(self):
        waits = []
        self.net.wait_for = lambda *args, **kwargs: waits.append(args) or False
        self.nm(saved=["homenet"], visible=[("cafe", 80, "WPA2")], active="spink-ap")
        self.assertFalse(self.net.switch_to_known())
        self.assertEqual(waits, [(self.net.MODE_KNOWN,)])

    def test_a_saved_network_that_connects_during_the_wait_wins_over_an_open_one(self):
        nm = self.nm(saved=["homenet"], visible=[("cafe", 80, "")], active="spink-ap")

        def late_connect(mode):
            nm.active = "homenet"  # NetworkManager's own autoconnect, after the failed connect
            return True

        self.net.wait_for = late_connect
        self.assertTrue(self.net.switch_to_known())
        self.assertEqual(nm.active, "homenet")
        self.assertNotIn("spink-open", nm.profiles)

    def test_known_ends_with_the_strongest_open_network_when_no_saved_one_is_in_range(self):
        nm = self.nm(saved=["homenet"], active="spink-ap",
                     visible=[("cafe", 80, ""), ("bar", 40, ""), ("home", 90, "WPA2")])
        self.assertTrue(self.net.switch_to_known())
        self.assertEqual(nm.active, "spink-open")
        self.assertEqual(nm.profiles["spink-open"]["settings"]["ssid"], "cafe")

    def test_a_saved_network_in_range_wins_over_an_open_one(self):
        nm = self.nm(saved=["homenet"], active="spink-ap",
                     visible=[("homenet", 50, "WPA2"), ("cafe", 90, "")])
        self.assertTrue(self.net.switch_to_known())
        self.assertEqual(nm.active, "homenet")
        self.assertNotIn("spink-open", nm.profiles)

    def test_known_from_the_open_network_deletes_its_profile(self):
        nm = self.nm(saved=["homenet"], visible=[("homenet", 70, "WPA2")], active="spink-open")
        nm.profiles["spink-open"] = {"ssid": "cafe"}
        self.assertTrue(self.net.switch_to_known())
        self.assertNotIn("spink-open", nm.profiles)
        self.assertEqual(nm.active, "homenet")


class OpenTest(Base):
    def test_open_joins_the_strongest_open_network_with_a_profile_not_saved(self):
        nm = self.nm(saved=["homenet"], active="homenet",
                     visible=[("homenet", 90, "WPA2"), ("weak open", 30, ""),
                              ("cafe:1", 60, "--"), ("other", 80, "WPA1 WPA2")])
        self.assertTrue(self.net.switch_to_open())
        added = nm.profiles["spink-open"]["settings"]
        self.assertEqual(added["ssid"], "cafe:1")
        self.assertEqual(added["save"], "no")
        self.assertEqual(added["connection.autoconnect"], "no")
        self.assertEqual(nm.active, "spink-open")

    def test_open_fails_without_an_open_network_and_adds_nothing(self):
        nm = self.nm(saved=["homenet"], active="spink-ap", visible=[("homenet", 90, "WPA2")])
        self.assertFalse(self.net.switch_to_open())
        self.assertNotIn("spink-open", nm.profiles)
        scans = [c for c in nm.calls if c[3:6] == ("device", "wifi", "list")]
        self.assertEqual(len(scans), self.net.SCAN_ATTEMPTS)

    def test_open_scans_again_when_a_scan_is_refused(self):
        nm = self.nm(active="spink-ap", visible=[("cafe", 50, "")])
        nm.scans_refused = 1
        self.assertTrue(self.net.switch_to_open())
        self.assertEqual(nm.profiles["spink-open"]["ssid"], "cafe")

    def test_open_replaces_an_earlier_open_profile(self):
        nm = self.nm(active="spink-open", visible=[("bar", 50, "")])
        nm.profiles["spink-open"] = {"ssid": "cafe"}
        self.assertTrue(self.net.switch_to_open())
        self.assertTrue(nm.called("connection", "delete", "spink-open"))
        self.assertEqual(nm.profiles["spink-open"]["ssid"], "bar")


class FallbackTest(Base):
    def test_a_connection_within_the_wait_leaves_the_access_point_down(self):
        nm = self.nm(saved=["homenet"])
        original = self.advance

        def connect_after_ten(seconds):
            original(seconds)
            if self.now >= 10:
                nm.active = "homenet"

        self.net.sleep = connect_after_ten
        self.assertTrue(self.net.fallback())
        self.assertFalse(nm.called("connection", "up", "spink-ap"))

    def test_no_connection_after_the_wait_joins_an_open_network_before_the_access_point(self):
        nm = self.nm(saved=["homenet"], visible=[("cafe", 60, "")])
        self.assertTrue(self.net.fallback())
        self.assertGreaterEqual(self.now, self.net.FALLBACK_AFTER_S)
        self.assertEqual(nm.active, "spink-open")
        self.assertFalse(nm.called("connection", "up", "spink-ap"))

    def test_no_connection_and_no_open_network_starts_the_access_point(self):
        nm = self.nm(saved=["homenet"])
        self.assertTrue(self.net.fallback())
        self.assertGreaterEqual(self.now, self.net.FALLBACK_AFTER_S)
        self.assertEqual(nm.active, "spink-ap")


class JoinTest(Base):
    """The setup page's switch: the module leaves its access point for a network, and returns
    to it when none joins, so that the page stays reachable."""

    def test_join_takes_a_saved_network_in_range(self):
        nm = self.nm(saved=["homenet"], visible=[("homenet", 70, "WPA2")], active="spink-ap")
        self.assertTrue(self.net.switch_to_join())
        self.assertEqual(nm.active, "homenet")

    def test_join_returns_to_the_access_point_when_no_network_joins(self):
        nm = self.nm(saved=["homenet"], visible=[("other", 70, "WPA2")], active="spink-ap")
        self.assertTrue(self.net.switch_to_join())
        self.assertEqual(nm.active, "spink-ap")

    def test_the_join_command_exits_with_the_status_of_its_result(self):
        self.nm(saved=["homenet"], visible=[("homenet", 70, "WPA2")], active="spink-ap")
        self.assertEqual(self.net.main(["join"]), 0)


class CommandLineTest(Base):
    def test_exit_status_says_whether_the_mode_was_reached(self):
        self.nm(saved=["homenet"], visible=[("homenet", 70, "WPA2")], active="spink-ap")
        self.assertEqual(self.net.main(["known"]), 0)
        self.nm(saved=["homenet"], visible=[], active="spink-ap")
        self.assertEqual(self.net.main(["known"]), 1)
        self.assertEqual(self.net.main(["open"]), 1)


class SetupPageTest(Base):
    def setUp(self):
        super().setUp()
        self.fake = self.nm(saved=["homenet"], visible=[("homenet", 70, "WPA2")], active="spink-ap")
        self.net.WWW_DIR = WWW
        self.started = []
        self.net.start_switch = self.started.append
        self.persisted = []
        self.net.persist = lambda: self.persisted.append(True)
        self.server = self.net.ThreadingHTTPServer(("127.0.0.1", 0), self.net.Handler)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.base = f"http://127.0.0.1:{self.server.server_address[1]}"

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        super().tearDown()

    def request(self, method, path, body=None, raw=None):
        data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
        req = urllib.request.Request(self.base + path, data=data, method=method,
                                     headers={"Content-Type": "application/json"} if data else {})
        opener = urllib.request.build_opener(NoRedirect)
        try:
            with opener.open(req) as response:
                return response.status, response.headers, response.read()
        except urllib.error.HTTPError as e:
            return e.code, e.headers, e.read()

    def test_the_page_is_served(self):
        status, headers, body = self.request("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn(b"SPink", body)

    def test_other_paths_redirect_to_the_page(self):
        status, headers, _ = self.request("GET", "/generate_204")
        self.assertEqual(status, 302)
        self.assertEqual(headers["Location"], "http://10.42.0.1/")

    def test_a_captive_portal_probe_forks_no_nmcli(self):
        before = len(self.fake.calls)
        for path in ("/generate_204", "/hotspot-detect.html", "/ncsi.txt"):
            self.request("GET", path)
        self.assertEqual(len(self.fake.calls), before)

    def test_status_names_the_mode_and_the_connection(self):
        status, _, body = self.request("GET", "/api/status")
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body), {"mode": "ap", "connection": "spink-ap",
                                            "ip": "10.42.0.1"})

    def test_a_network_is_added_while_the_access_point_is_up(self):
        status, _, body = self.request("POST", "/api/networks",
                                       {"ssid": "home", "password": "secret123"})
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["saved"], ["home", "homenet"])
        settings = self.fake.profiles["home"]["settings"]
        self.assertEqual(settings["802-11-wireless-security.psk"], "secret123")
        self.assertEqual(settings["connection.autoconnect"], "yes")

    def test_a_saved_network_added_again_is_changed_in_place(self):
        status, _, _ = self.request("POST", "/api/networks", {"ssid": "homenet", "password": "newpass99"})
        self.assertEqual(status, 200)
        self.assertFalse(self.fake.called("connection", "delete", "homenet"))
        self.assertIn(["802-11-wireless-security.key-mgmt", "wpa-psk",
                       "802-11-wireless-security.psk", "newpass99"],
                      self.fake.profiles["homenet"]["modified"])

    def test_a_saved_network_added_again_without_a_password_loses_its_security(self):
        self.request("POST", "/api/networks", {"ssid": "homenet", "password": ""})
        self.assertIn(["remove", "802-11-wireless-security"],
                      self.fake.profiles["homenet"]["modified"])

    def test_a_refused_change_keeps_the_saved_network(self):
        self.fake.modify_fails = True
        status, _, _ = self.request("POST", "/api/networks", {"ssid": "homenet", "password": "newpass99"})
        self.assertEqual(status, 500)
        self.assertIn("homenet", self.fake.profiles)

    def test_an_open_network_is_added_without_security(self):
        status, _, _ = self.request("POST", "/api/networks", {"ssid": "studionet"})
        self.assertEqual(status, 200)
        settings = self.fake.profiles["studionet"]["settings"]
        self.assertNotIn("802-11-wireless-security.key-mgmt", settings)

    def test_changes_are_refused_while_the_access_point_is_down(self):
        self.fake.active = "homenet"
        status, _, _ = self.request("POST", "/api/networks", {"ssid": "home", "password": ""})
        self.assertEqual(status, 403)
        self.assertNotIn("home", self.fake.profiles)
        status, _, _ = self.request("DELETE", "/api/networks/homenet")
        self.assertEqual(status, 403)
        self.assertIn("homenet", self.fake.profiles)

    def test_names_and_passwords_out_of_range_are_refused(self):
        for body in ({"ssid": ""}, {"ssid": "x" * 33}, {"ssid": "spink-ap"},
                     {"ssid": "spink-open"}, {"ssid": "home", "password": "short"},
                     {"ssid": "home", "password": "p" * 64}):
            status, _, _ = self.request("POST", "/api/networks", body)
            self.assertEqual(status, 400, body)
        self.assertEqual(sorted(self.fake.profiles), ["homenet", "spink-ap"])

    def test_a_saved_or_removed_network_goes_through_to_the_real_root(self):
        self.request("POST", "/api/networks", {"ssid": "home", "password": "secret123"})
        self.assertEqual(len(self.persisted), 1)
        self.request("DELETE", "/api/networks/home")
        self.assertEqual(len(self.persisted), 2)
        self.request("POST", "/api/networks", {"ssid": ""})
        self.assertEqual(len(self.persisted), 2)

    def test_a_body_that_is_not_an_object_is_refused(self):
        status, _, _ = self.request("POST", "/api/networks", raw=b"[1, 2]")
        self.assertEqual(status, 400)

    def test_a_network_is_removed(self):
        status, _, body = self.request("DELETE", "/api/networks/homenet")
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["saved"], [])
        status, _, _ = self.request("DELETE", "/api/networks/spink-ap")
        self.assertEqual(status, 400)
        self.assertIn("spink-ap", self.fake.profiles)

    def test_join_known_answers_first_and_switches_after(self):
        status, _, body = self.request("POST", "/api/mode", {"mode": "known"})
        self.assertEqual(status, 200)
        self.assertEqual(self.started, ["join"])
        status, _, _ = self.request("POST", "/api/mode", {"mode": "ap"})
        self.assertEqual(status, 400)
        self.assertEqual(len(self.started), 1)


class StartSwitchTest(Base):
    """The setup page's unit stops when the access point goes down, and every process in it
    with it: the switch runs in a transient unit of its own."""

    def setUp(self):
        super().setUp()
        self.runs = []
        real = self.net.subprocess

        class Recorder:
            SubprocessError = real.SubprocessError
            TimeoutExpired = real.TimeoutExpired

            @staticmethod
            def run(args, **kwargs):
                self.runs.append(args)
                return real.CompletedProcess(args, 0, "", "")

        self.net.subprocess = Recorder

    def test_the_switch_runs_in_a_transient_unit_a_second_later(self):
        self.net.start_switch("join")
        [args] = self.runs
        self.assertRegex(args[2], r"^--unit=spink-net-join-\d+$")
        self.assertEqual(args[:2] + args[3:], ["systemd-run", "--collect", "--on-active=1",
                                               self.net.SELF, "join"])

    def test_a_second_tap_gets_a_unit_name_of_its_own(self):
        self.net.start_switch("join")
        self.net.start_switch("join")
        self.assertNotEqual(self.runs[0][2], self.runs[1][2])


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


class DispatcherTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.run_dir = root / "run"
        bin_dir = root / "bin"
        bin_dir.mkdir()
        self.systemctl_log = root / "systemctl.log"
        stub = bin_dir / "systemctl"
        stub.write_text(f"#!/bin/sh\necho \"$@\" >> '{self.systemctl_log}'\n")
        stub.chmod(0o755)
        self.active_file = root / "active"
        nmcli = bin_dir / "nmcli"
        nmcli.write_text(f"#!/bin/sh\ncat '{self.active_file}' 2>/dev/null\nexit 0\n")
        nmcli.chmod(0o755)
        self.persist_log = root / "persist.log"
        persist = bin_dir / "spink-persist"
        persist.write_text(f"#!/bin/sh\necho \"$@\" >> '{self.persist_log}'\n")
        persist.chmod(0o755)
        self.env = dict(os.environ, PATH=f"{bin_dir}:{os.environ['PATH']}",
                        SPINK_NET_RUN_DIR=str(self.run_dir), SPINK_PERSIST=str(persist))

    def tearDown(self):
        self.tmp.cleanup()

    def dispatch(self, interface, action, connection):
        env = dict(self.env, CONNECTION_ID=connection)
        subprocess.run([str(DISPATCHER), interface, action], env=env, check=True)

    def mode(self):
        return (self.run_dir / "mode").read_text().strip()

    def systemctl(self):
        return self.systemctl_log.read_text().splitlines() if self.systemctl_log.exists() else []

    def test_the_access_point_writes_ap_and_runs_the_setup_page(self):
        self.dispatch("wlan0", "up", "spink-ap")
        self.assertEqual(self.mode(), "ap")
        self.assertEqual(self.systemctl(), ["start --no-block spink-setup.service"])
        self.dispatch("wlan0", "down", "spink-ap")
        self.assertEqual(self.mode(), "none")
        self.assertEqual(self.systemctl()[-1], "stop --no-block spink-setup.service")

    def test_a_down_after_the_next_up_keeps_the_mode_of_the_connection_that_is_active(self):
        self.dispatch("wlan0", "up", "homenet")
        self.active_file.write_text("homenet\n")  # the connection that came up before this down
        self.dispatch("wlan0", "down", "spink-ap")
        self.assertEqual(self.mode(), "known")
        self.assertEqual(self.systemctl()[-1], "stop --no-block spink-setup.service")

    def test_a_down_of_the_connection_that_is_still_listed_writes_none(self):
        self.dispatch("wlan0", "up", "homenet")
        self.active_file.write_text("homenet\n")
        self.dispatch("wlan0", "down", "homenet")
        self.assertEqual(self.mode(), "none")

    def test_a_saved_network_writes_known_and_the_open_network_open(self):
        self.dispatch("wlan0", "up", "homenet")
        self.assertEqual(self.mode(), "known")
        self.dispatch("wlan0", "up", "spink-open")
        self.assertEqual(self.mode(), "open")
        self.assertEqual(self.systemctl(), [])

    def persisted(self):
        return self.persist_log.read_text().splitlines() if self.persist_log.exists() else []

    def test_a_saved_network_coming_up_goes_through_to_the_real_root(self):
        self.dispatch("wlan0", "up", "homenet")
        self.assertEqual(self.persisted(), ["/etc/NetworkManager/system-connections"])

    def test_the_open_network_and_a_down_are_not_written_through(self):
        self.dispatch("wlan0", "up", "spink-open")
        self.dispatch("wlan0", "down", "homenet")
        self.assertEqual(self.persisted(), [])

    def test_other_interfaces_and_actions_change_nothing(self):
        self.dispatch("usb0", "up", "usb0")
        self.dispatch("wlan0", "dhcp4-change", "homenet")
        self.assertFalse((self.run_dir / "mode").exists())
        self.assertEqual(self.systemctl(), [])


if __name__ == "__main__":
    unittest.main()
