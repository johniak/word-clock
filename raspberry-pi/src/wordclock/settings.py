from __future__ import annotations

import json
import os
import threading


class Settings:
    """Settings changed from the web page, kept in a JSON file.

    A missing or broken file gives the defaults, and so does any value that fails its check in `checks`
    (a file edited by hand must not stop the clock from starting).
    """

    def __init__(self, path: str, defaults: dict, checks: dict | None = None):
        self.path = path
        self._lock = threading.Lock()
        self._values = dict(defaults)
        try:
            with open(path) as f:
                stored = json.load(f)
        except (OSError, ValueError):
            stored = None
        if isinstance(stored, dict):
            for key, value in stored.items():
                check = (checks or {}).get(key)
                if check is None or check(value):
                    self._values[key] = value

    def get(self, key):
        with self._lock:
            return self._values.get(key)

    def update(self, **values):
        """Saves first, so a failed write leaves the values as they were."""
        with self._lock:
            new = {**self._values, **values}
            tmp = self.path + ".tmp"
            with open(tmp, "w") as f:
                json.dump(new, f, indent=2)
            os.replace(tmp, self.path)
            self._values = new
