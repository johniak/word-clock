from __future__ import annotations

import json
import os
import threading


class Settings:
    """Settings changed from the web page, kept in a JSON file. Missing or broken file → defaults."""

    def __init__(self, path: str, defaults: dict):
        self.path = path
        self._lock = threading.Lock()
        self._values = dict(defaults)
        try:
            with open(path) as f:
                stored = json.load(f)
            if isinstance(stored, dict):
                self._values.update(stored)
        except (OSError, ValueError):
            pass

    def get(self, key):
        with self._lock:
            return self._values.get(key)

    def update(self, **values):
        with self._lock:
            self._values.update(values)
            tmp = self.path + ".tmp"
            with open(tmp, "w") as f:
                json.dump(self._values, f, indent=2)
            os.replace(tmp, self.path)
