import json
import os
import tempfile
import unittest

import helpers  # noqa: F401
from settings import Settings

DEFAULTS = {"brightness": 50, "timezone": None}


class SettingsTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.dir.name, "wordclock.json")

    def tearDown(self):
        self.dir.cleanup()

    def test_missing_file_gives_defaults(self):
        s = Settings(self.path, DEFAULTS)
        self.assertEqual(s.get("brightness"), 50)
        self.assertIsNone(s.get("timezone"))

    def test_corrupt_file_gives_defaults_and_is_rewritten_on_save(self):
        with open(self.path, "w") as f:
            f.write("{not json")
        s = Settings(self.path, DEFAULTS)
        self.assertEqual(s.get("brightness"), 50)
        s.update(brightness=70)
        with open(self.path) as f:
            self.assertEqual(json.load(f)["brightness"], 70)

    def test_values_of_the_wrong_type_fall_back_to_defaults(self):
        with open(self.path, "w") as f:
            json.dump({"brightness": "50", "timezone": "Europe/Warsaw"}, f)
        checks = {"brightness": lambda v: isinstance(v, int) and not isinstance(v, bool),
                  "timezone": lambda v: v is None or isinstance(v, dict)}
        s = Settings(self.path, {"brightness": 30, "timezone": None}, checks)
        self.assertEqual(s.get("brightness"), 30)
        self.assertIsNone(s.get("timezone"))

    def test_failed_save_keeps_the_old_value(self):
        s = Settings(os.path.join(self.dir.name, "missing-dir", "w.json"), DEFAULTS)
        with self.assertRaises(OSError):
            s.update(brightness=80)
        self.assertEqual(s.get("brightness"), 50)

    def test_update_persists(self):
        Settings(self.path, DEFAULTS).update(brightness=40, timezone={"name": "Europe/Warsaw", "posix": "CET-1CEST,M3.5.0,M10.5.0/3"})
        s = Settings(self.path, DEFAULTS)
        self.assertEqual(s.get("brightness"), 40)
        self.assertEqual(s.get("timezone")["name"], "Europe/Warsaw")


if __name__ == "__main__":
    unittest.main()
