import re
import unittest
from datetime import datetime

import helpers  # noqa: F401
from clock_display_hal import FakeDisplayHAL
from word_clock import WordClock, words_for


class WordsForTest(unittest.TestCase):
    def test_minutes_to_next_hour(self):
        self.assertEqual(words_for(22, 49), ["IT", "IS", "FIFTEEN", "MINUTES", "TO", "HOUR_11"])

    def test_oclock_at_midnight(self):
        self.assertEqual(words_for(0, 2), ["IT", "IS", "OCLOCK", "HOUR_12"])

    def test_to_wraps_eleven_to_twelve(self):
        self.assertEqual(words_for(11, 35)[-1], "HOUR_12")

    def test_thirty_past(self):
        words = words_for(12, 30)
        self.assertIn("THIRTY", words)
        self.assertIn("PAST", words)
        self.assertEqual(words[-1], "HOUR_12")


class WordClockFaceTest(unittest.TestCase):
    def setUp(self):
        self.hal = FakeDisplayHAL()
        self.clock = WordClock(self.hal, gif_path=None)

    def test_face_matches_words_and_has_hex_colors(self):
        self.clock.display_time(datetime(2026, 11, 28, 22, 49))
        self.assertEqual([f["word"] for f in self.clock.face], words_for(22, 49))
        for f in self.clock.face:
            self.assertRegex(f["color"], r"^#[0-9a-f]{6}$")

    def test_face_is_lit_on_the_display(self):
        self.clock.display_time(datetime(2026, 11, 28, 22, 49))
        color = self.clock.face[0]["color"]
        rgb = tuple(int(color[i:i + 2], 16) for i in (1, 3, 5))
        self.assertEqual(self.hal.shown[130], rgb)

    def test_colors_stay_the_same_within_a_minute(self):
        self.clock.display_time(datetime(2026, 11, 28, 22, 49, 1))
        first = list(self.clock.face)
        for s in range(2, 50):
            self.clock.display_time(datetime(2026, 11, 28, 22, 49, s))
        self.assertEqual(self.clock.face, first)

    def test_force_shows_again_after_something_else_was_drawn(self):
        self.clock.display_time(datetime(2026, 11, 28, 22, 49))
        self.hal.clear_pixels()
        self.clock.display_time(datetime(2026, 11, 28, 22, 49), force=True)
        self.assertNotEqual(self.hal.shown[130], (0, 0, 0))


class HourlyGifTest(unittest.TestCase):
    def test_a_broken_gif_does_not_stop_the_time_on_the_hour(self):
        hal = FakeDisplayHAL()
        clock = WordClock(hal, gif_path="/no/such/file.gif")
        clock.display_time(datetime(2026, 11, 28, 10, 0, 1))
        self.assertEqual([f["word"] for f in clock.face], words_for(10, 0))
        clock.display_time(datetime(2026, 11, 28, 10, 0, 2))  # the GIF is not retried every second
        self.assertEqual(clock.last_hour, 10)


if __name__ == "__main__":
    unittest.main()
