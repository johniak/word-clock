import os
import tempfile
import time
import unittest

import helpers  # noqa: F401
from clock_controller import ClockController
from clock_display_hal import FakeDisplayHAL
from settings import Settings
from system import FakeSystem
from word_clock import WordClock


def eventually(check, timeout=3.0):
    end = time.time() + timeout
    while time.time() < end:
        if check():
            return True
        time.sleep(0.005)
    return check()


class ClockControllerTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.hal = FakeDisplayHAL()
        self.settings = Settings(os.path.join(self.dir.name, "s.json"), {"brightness": 50, "timezone": None})
        self.system = FakeSystem(delay=0)
        self.ctl = ClockController(self.hal, WordClock(self.hal, None), self.settings, self.system,
                                   gif_path=None, tick=0.01, speed=0.002)
        self.ctl.start()
        self.assertTrue(eventually(lambda: self.ctl.status()["face"]))

    def tearDown(self):
        self.ctl.stop()
        self.dir.cleanup()

    def test_status_shape(self):
        s = self.ctl.status()
        for key in ("wifi", "timezone", "brightness", "uptime", "time", "face", "test"):
            self.assertIn(key, s)
        self.assertEqual(s["timezone"]["name"], "Europe/Warsaw")
        self.assertRegex(s["time"], r"^\d{2}:\d{2}$")

    def test_brightness_out_of_range(self):
        for bad in (4, 101, "40", None, True):
            with self.assertRaises(ValueError):
                self.ctl.set_brightness(bad)

    def test_brightness_applies_and_saves(self):
        self.ctl.set_brightness(40)
        self.assertTrue(eventually(lambda: abs(self.hal.brightness - 0.4) < 1e-9))
        self.assertEqual(self.settings.get("brightness"), 40)
        self.assertEqual(self.ctl.status()["brightness"], 40)

    def test_new_test_replaces_running_one(self):
        self.ctl.run_test("leds")
        self.ctl.run_test("words")
        self.assertEqual(self.ctl.current_test, "words")

    def test_resume_with_nothing_running(self):
        self.ctl.run_test("resume")
        self.assertIsNone(self.ctl.current_test)

    def test_unknown_test(self):
        with self.assertRaises(ValueError):
            self.ctl.run_test("disco")

    def test_time_comes_back_after_a_test(self):
        self.ctl.run_test("gif")
        self.assertTrue(eventually(lambda: self.ctl.current_test is None, timeout=5))
        it = self.hal.led_index(0, 0)
        self.assertTrue(eventually(lambda: self.hal.shown[it] != (0, 0, 0)))
        self.assertEqual(self.ctl.status()["face"][0]["word"], "IT")

    def test_unknown_timezone_keeps_settings(self):
        with self.assertRaises(ValueError):
            self.ctl.set_timezone("Mars/Base", "")
        self.assertIsNone(self.settings.get("timezone"))
        self.assertEqual(self.system.timezone(), "Europe/Warsaw")

    def test_set_timezone(self):
        self.ctl.set_timezone("Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0")
        self.assertEqual(self.ctl.status()["timezone"], {"name": "Europe/Lisbon", "posix": "WET0WEST,M3.5.0/1,M10.5.0"})
        self.assertEqual(self.settings.get("timezone")["name"], "Europe/Lisbon")


class LedTestPowerTest(unittest.TestCase):
    def test_full_face_frames_stay_dim(self):
        # 132 LEDs at full white would draw several amps from a USB-powered board.
        hal = FakeDisplayHAL()
        settings = Settings(os.path.join(tempfile.mkdtemp(), "s.json"), {"brightness": 100, "timezone": None})
        ctl = ClockController(hal, WordClock(hal, None), settings, FakeSystem(delay=0))
        frames = list(ctl._test_leds())
        self.assertTrue(frames)
        for i in range(hal.NUM_LEDS):
            self.assertLessEqual(max(hal.pixels[i]), 40)


class FlakyWordClock(WordClock):
    """Fails the first few times, like a broken GIF at the top of the hour."""

    def __init__(self, hal, failures):
        super().__init__(hal, None)
        self.failures = failures

    def display_time(self, now=None, force=False):
        if self.failures > 0:
            self.failures -= 1
            raise RuntimeError("boom")
        super().display_time(now, force)


class ClockSurvivesErrorsTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.hal = FakeDisplayHAL()
        self.settings = Settings(os.path.join(self.dir.name, "s.json"), {"brightness": 50, "timezone": None})

    def tearDown(self):
        self.ctl.stop()
        self.dir.cleanup()

    def test_clock_keeps_running_after_an_error(self):
        self.ctl = ClockController(self.hal, FlakyWordClock(self.hal, 3), self.settings, FakeSystem(delay=0),
                                   tick=0.01, speed=0.002)
        self.ctl.start()
        self.assertTrue(eventually(lambda: self.ctl.status()["face"]))
        self.assertTrue(self.ctl._thread.is_alive())

    def test_failing_test_ends_and_time_comes_back(self):
        self.ctl = ClockController(self.hal, WordClock(self.hal, None), self.settings, FakeSystem(delay=0),
                                   tick=0.01, speed=0.002)

        def broken():
            yield 0.01
            raise RuntimeError("LED strip unplugged")

        self.ctl._test_words = broken
        self.ctl.start()
        self.ctl.run_test("words")
        self.assertTrue(eventually(lambda: self.ctl.current_test is None))
        self.assertTrue(self.ctl._thread.is_alive())


if __name__ == "__main__":
    unittest.main()
