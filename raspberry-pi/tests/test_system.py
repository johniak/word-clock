import time
import unittest

import helpers  # noqa: F401
from system import FakeSystem, is_valid_timezone, parse_nmcli_scan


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
