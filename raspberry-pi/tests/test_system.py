import time
import unittest

import helpers  # noqa: F401
import subprocess

import threading

from system import FakeSystem, NmcliSystem, WifiBusy, is_valid_timezone, parse_nmcli_scan


def wait_for_state(system, timeout=2.0):
    end = time.time() + timeout
    while time.time() < end:
        state = system.wifi_state()
        if state["state"] not in ("connecting", "idle"):
            return state
        time.sleep(0.01)
    return system.wifi_state()


class ParseNmcliScanTest(unittest.TestCase):
    def test_parses_dedupes_and_converts_signal(self):
        text = "Home\\:Net:80:WPA2\nHome\\:Net:40:WPA2\n:70:WPA2\nCafe:30:\n"
        self.assertEqual(parse_nmcli_scan(text), [
            {"ssid": "Home:Net", "rssi": -60, "secure": True},
            {"ssid": "Cafe", "rssi": -85, "secure": False},
        ])

    def test_double_dash_security_means_open(self):
        self.assertEqual(parse_nmcli_scan("Open:50:--\n"), [{"ssid": "Open", "rssi": -75, "secure": False}])


class TimezoneValidationTest(unittest.TestCase):
    def test_known_zones(self):
        self.assertTrue(is_valid_timezone("Europe/Warsaw"))
        self.assertTrue(is_valid_timezone("UTC"))

    def test_unknown_and_unsafe_names(self):
        self.assertFalse(is_valid_timezone("Mars/Base"))
        self.assertFalse(is_valid_timezone("../../etc/passwd"))
        self.assertFalse(is_valid_timezone(""))


class RecordingNmcli(NmcliSystem):
    def __init__(self):
        super().__init__()
        self.calls = []

    def _run(self, *args, timeout=40):
        self.calls.append(args)
        out = "yes:Home:80\nno:Other:40\n" if args[0] == "nmcli" else "Europe/Warsaw\n"
        return subprocess.CompletedProcess(args, 0, out, "")


class NmcliStatusTest(unittest.TestCase):
    def test_status_never_triggers_a_rescan(self):
        s = RecordingNmcli()
        self.assertEqual(s.wifi_status()["ssid"], "Home")
        nmcli = [c for c in s.calls if c[0] == "nmcli"]
        self.assertTrue(nmcli and all("--rescan" in c and c[c.index("--rescan") + 1] == "no" for c in nmcli))

    def test_status_is_cached_between_polls(self):
        s = RecordingNmcli()
        for _ in range(5):
            s.wifi_status()
            s.timezone()
        self.assertEqual(len([c for c in s.calls if c[0] == "nmcli"]), 1)
        self.assertEqual(len([c for c in s.calls if c[0] == "timedatectl"]), 1)


class ScriptedNmcli(NmcliSystem):
    """Answers nmcli/timedatectl calls from a script: {first argv words that follow the program: (returncode, stdout) or an exception}."""

    DHCP_SETTLE = 0

    def __init__(self, script):
        super().__init__()
        self.script = script
        self.calls = []

    def _run(self, *args, timeout=40):
        self.calls.append(args)
        for prefix, answer in self.script.items():
            if " ".join(args).find(prefix) != -1:
                if isinstance(answer, BaseException):
                    raise answer
                if callable(answer):
                    answer = answer()
                return subprocess.CompletedProcess(args, answer[0], answer[1], "")
        return subprocess.CompletedProcess(args, 0, "", "")


def wait_for_scan(system, timeout=2.0):
    end = time.time() + timeout
    while system.scan_result() is None and time.time() < end:
        time.sleep(0.01)
    return system.scan_result()


class NmcliConnectTest(unittest.TestCase):
    ACTIVE = {"con show --active": (0, "Home:802-11-wireless\nlo:loopback\n")}

    def test_good_password_connects_without_touching_the_old_network(self):
        s = ScriptedNmcli({**self.ACTIVE, "dev wifi connect": (0, "")})
        s.connect_wifi("Cafe", "secret-pass")
        self.assertEqual(wait_for_state(s, 5)["state"], "connected")
        self.assertIn(("nmcli", "--wait", "30", "dev", "wifi", "connect", "Cafe", "password", "secret-pass"), s.calls)
        self.assertFalse(any("up" in c for c in s.calls))

    def test_wrong_password_goes_back_to_the_previous_network(self):
        s = ScriptedNmcli({**self.ACTIVE, "dev wifi connect": (4, "")})
        s.connect_wifi("Cafe", "bad-pass-1")
        self.assertEqual(wait_for_state(s)["state"], "failed")
        self.assertIn(("nmcli", "--wait", "20", "con", "up", "id", "Home"), s.calls)

    def test_open_network_is_joined_without_a_password(self):
        s = ScriptedNmcli({**self.ACTIVE, "dev wifi connect": (0, "")})
        s.connect_wifi("FreeCafe", "")
        wait_for_state(s, 5)
        self.assertIn(("nmcli", "--wait", "30", "dev", "wifi", "connect", "FreeCafe"), s.calls)

    def test_a_second_connect_while_the_first_runs_is_refused(self):
        gate = threading.Event()
        s = ScriptedNmcli({**self.ACTIVE, "dev wifi connect": lambda: (gate.wait(2), (4, ""))[1]})
        s.connect_wifi("Slow", "password-1")
        with self.assertRaises(WifiBusy):
            s.connect_wifi("Other", "password-2")
        gate.set()
        self.assertEqual(wait_for_state(s)["ssid"], "Slow")

    def test_unexpected_error_ends_in_failed_not_connecting_forever(self):
        s = ScriptedNmcli({**self.ACTIVE, "dev wifi connect": ValueError("embedded null byte")})
        s.connect_wifi("Cafe", "password-1")
        self.assertEqual(wait_for_state(s)["state"], "failed")

    def test_scan_lists_networks(self):
        s = ScriptedNmcli({"dev wifi list --rescan yes": (0, "Home:80:WPA2\nCafe:30:\n")})
        s.start_scan()
        self.assertEqual([n["ssid"] for n in wait_for_scan(s)], ["Home", "Cafe"])

    def test_scan_that_crashes_gives_an_empty_list_and_can_run_again(self):
        s = ScriptedNmcli({"dev wifi list --rescan yes": ValueError("boom")})
        s.start_scan()
        self.assertEqual(wait_for_scan(s), [])
        s.script = {"dev wifi list --rescan yes": (0, "Home:80:WPA2\n")}
        s.start_scan()
        self.assertEqual([n["ssid"] for n in wait_for_scan(s)], ["Home"])


class NmcliTimezoneTest(unittest.TestCase):
    def test_set_timezone_uses_timedatectl_and_refreshes_the_cache(self):
        s = ScriptedNmcli({"show -p Timezone": (0, "Europe/Warsaw\n")})
        self.assertEqual(s.timezone(), "Europe/Warsaw")
        s.script = {"show -p Timezone": (0, "Europe/Lisbon\n")}
        s.set_timezone("Europe/Lisbon")
        self.assertIn(("timedatectl", "set-timezone", "Europe/Lisbon"), s.calls)
        self.assertEqual(s.timezone(), "Europe/Lisbon")

    def test_timedatectl_failure_is_reported(self):
        s = ScriptedNmcli({"set-timezone": (1, "")})
        with self.assertRaises(RuntimeError):
            s.set_timezone("Europe/Lisbon")

    def test_time_zone_is_not_reread_on_every_poll(self):
        s = ScriptedNmcli({"show -p Timezone": (0, "Europe/Warsaw\n")})
        s.timezone()
        s._cache["timezone"] = (s._cache["timezone"][0] - 60, s._cache["timezone"][1])  # a minute later
        s.timezone()
        self.assertEqual(len([c for c in s.calls if c[0] == "timedatectl"]), 1)


class FakeSystemTest(unittest.TestCase):
    def test_set_unknown_timezone_raises(self):
        s = FakeSystem(delay=0)
        with self.assertRaises(ValueError):
            s.set_timezone("Mars/Base")

    def test_set_timezone(self):
        s = FakeSystem(delay=0)
        s.set_timezone("Europe/Lisbon")
        self.assertEqual(s.timezone(), "Europe/Lisbon")

    def test_short_password_fails(self):
        s = FakeSystem(delay=0)
        s.connect_wifi("Kowalscy", "abc")
        self.assertEqual(wait_for_state(s)["state"], "failed")
        self.assertNotEqual(s.wifi_status()["ssid"], "Kowalscy")

    def test_password_with_wrong_in_it_fails(self):
        s = FakeSystem(delay=0)
        s.connect_wifi("Kowalscy", "wrong-password")
        self.assertEqual(wait_for_state(s)["state"], "failed")

    def test_good_password_connects(self):
        s = FakeSystem(delay=0)
        s.connect_wifi("Kowalscy", "correct-horse")
        state = wait_for_state(s)
        self.assertEqual(state["state"], "connected")
        self.assertEqual(s.wifi_status()["ssid"], "Kowalscy")

    def test_scan_finishes(self):
        s = FakeSystem(delay=0)
        s.start_scan()
        end = time.time() + 2
        while s.scan_result() is None and time.time() < end:
            time.sleep(0.01)
        self.assertTrue(len(s.scan_result()) > 0)


if __name__ == "__main__":
    unittest.main()
