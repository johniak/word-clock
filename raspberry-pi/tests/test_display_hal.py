import unittest

import helpers  # noqa: F401  (puts src/wordclock on sys.path)
from clock_display_hal import FakeDisplayHAL


class FakeDisplayHALTest(unittest.TestCase):
    def test_led_index_follows_the_strip_from_the_bottom_right(self):
        hal = FakeDisplayHAL()
        self.assertEqual(hal.led_index(0, 0), 131)
        self.assertEqual(hal.led_index(0, 1), 108)
        self.assertEqual(hal.led_index(11, 10), 0)

    def test_word_is_visible_only_after_show(self):
        hal = FakeDisplayHAL()
        hal.display_word("IT", (255, 0, 0))
        self.assertEqual(hal.shown[130], (0, 0, 0))
        hal.show()
        self.assertEqual(hal.shown[130], (255, 0, 0))
        self.assertEqual(hal.shown[131], (255, 0, 0))
        self.assertEqual(hal.shown[129], (0, 0, 0))

    def test_set_brightness(self):
        hal = FakeDisplayHAL(brightness=0.5)
        hal.set_brightness(0.3)
        self.assertEqual(hal.brightness, 0.3)


if __name__ == "__main__":
    unittest.main()
