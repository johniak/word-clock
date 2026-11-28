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

    def test_update_persists(self):
        Settings(self.path, DEFAULTS).update(brightness=40, timezone={"name": "Europe/Warsaw", "posix": "CET-1CEST,M3.5.0,M10.5.0/3"})
        s = Settings(self.path, DEFAULTS)
        self.assertEqual(s.get("brightness"), 40)
        self.assertEqual(s.get("timezone")["name"], "Europe/Warsaw")


if __name__ == "__main__":
    unittest.main()
