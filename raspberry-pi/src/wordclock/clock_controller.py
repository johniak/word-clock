"""Runs the clock in one thread and lets the web server change it safely.

Only the controller thread touches the LEDs. Other threads leave requests (brightness, a test,
"show the time again") and wake it up.
"""
from __future__ import annotations

import random
import threading
import time
import traceback
from datetime import datetime

from word_clock import WordClock

HEART_BIG = [
    "............",
    "..##....##..",
    ".####..####.",
    "############",
    "############",
    "############",
    ".##########.",
    "..########..",
    "...######...",
    "....####....",
    ".....##.....",
]
HEART_SMALL = [
    "............",
    "............",
    "...##..##...",
    "..########..",
    "..########..",
    "..########..",
    "...######...",
    "....####....",
    ".....##.....",
    "............",
    "............",
]

RED, GREEN, BLUE, WHITE, OFF = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (0, 0, 0)
TESTS = ("leds", "words", "gif")
# The whole face lit at once: keep each LED dim. 132 LEDs at full white would draw several amps,
# far more than the ~20 LEDs the time lights, and more than a USB-powered board can give.
FULL_FACE_LEVEL = 0.15
GIF_SECONDS = 4.0


class ClockController:
    def __init__(self, hal, word_clock: WordClock, settings, system, gif_path: str | None = None,
                 tick: float = 1.0, speed: float = 1.0):
        self.hal = hal
        self.word_clock = word_clock
        self.settings = settings
        self.system = system
        self.gif_path = gif_path
        self.tick = tick
        self.speed = speed  # scales test timings; tests use a small value

        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._running = False
        self._thread: threading.Thread | None = None
        self._started = time.monotonic()

        self._test_name: str | None = None
        self._test_gen = None
        self._force = False
        self._pending_brightness: float | None = None

        self.hal.set_brightness(self.settings.get("brightness") / 100)

    # ---- lifecycle ----

    def start(self):
        self._running = True
        self._thread = threading.Thread(target=self._loop, name="clock", daemon=True)
        self._thread.start()

    def stop(self):
        self._running = False
        self._wake.set()
        if self._thread:
            self._thread.join(timeout=5)

    # ---- called from the web server ----

    @property
    def current_test(self) -> str | None:
        with self._lock:
            return self._test_name

    def status(self) -> dict:
        tz_name = self.system.timezone()
        stored = self.settings.get("timezone") or {}
        return {
            "wifi": self.system.wifi_status(),
            "timezone": {"name": tz_name, "posix": stored.get("posix", "") if stored.get("name") == tz_name else ""},
            "brightness": self.settings.get("brightness"),
            "uptime": int(time.monotonic() - self._started),
            "time": datetime.now().strftime("%H:%M"),
            "face": list(self.word_clock.face),
            "test": self.current_test,
        }

    def set_brightness(self, value):
        if isinstance(value, bool) or not isinstance(value, int) or not 5 <= value <= 100:
            raise ValueError("brightness must be a whole number from 5 to 100")
        self.settings.update(brightness=value)
        with self._lock:
            self._pending_brightness = value / 100
        self._wake.set()

    def set_timezone(self, name: str, posix: str):
        self.system.set_timezone(name)  # raises ValueError for unknown zones, before anything is saved
        self.settings.update(timezone={"name": name, "posix": posix or ""})
        with self._lock:
            self._force = True
        self._wake.set()

    def run_test(self, name: str):
        if name == "resume":
            with self._lock:
                self._test_name, self._test_gen, self._force = None, None, True
            self._wake.set()
            return
        if name not in TESTS:
            raise ValueError(f"unknown test {name!r}")
        gen = {"leds": self._test_leds, "words": self._test_words, "gif": self._test_gif}[name]()
        with self._lock:
            self._test_name, self._test_gen = name, gen
        self._wake.set()

    # ---- the clock thread ----

    def _loop(self):
        # The clock must keep ticking whatever goes wrong in one pass (a broken GIF, an LED error):
        # the web server would otherwise keep serving a frozen face and systemd would never restart us.
        while self._running:
            try:
                self._step()
            except Exception:
                traceback.print_exc()
                with self._lock:
                    self._test_name, self._test_gen, self._force = None, None, True
                self._sleep(self.tick)

    def _step(self):
        with self._lock:
            gen = self._test_gen
            brightness, self._pending_brightness = self._pending_brightness, None
            force, self._force = self._force, False

        if brightness is not None:
            self.hal.set_brightness(brightness)
            self.hal.show()

        if gen is not None:
            try:
                delay = next(gen)
            except StopIteration:
                with self._lock:
                    if self._test_gen is gen:
                        self._test_name, self._test_gen = None, None
                self.word_clock.display_time(force=True)
                return
            self._sleep(delay * self.speed)
            return

        self.word_clock.display_time(force=force)
        self._sleep(self.tick)

    def _sleep(self, seconds):
        self._wake.wait(seconds)
        self._wake.clear()

    # ---- tests: generators that draw a frame and yield how long to hold it ----

    def _test_leds(self):
        hal = self.hal
        colors = (RED, GREEN, BLUE)
        hal.clear_pixels(show=False)
        for i in range(hal.NUM_LEDS):
            hal.pixels[i] = colors[(i // hal.WIDTH) % 3]
            if i >= hal.WIDTH:
                hal.pixels[i - hal.WIDTH] = OFF
            hal.show()
            yield 0.016
        for color in (RED, GREEN, BLUE, WHITE):
            hal.pixels.fill(tuple(round(c * FULL_FACE_LEVEL) for c in color))
            hal.show()
            yield 0.55

    def _test_words(self):
        hal = self.hal
        def reading_position(word):
            led = max(hal.WORDS_TO_LEDS[word])  # either end of the word sits in the same row
            band = led // hal.WIDTH
            col = hal.WIDTH - 1 - led % hal.WIDTH if band % 2 == 0 else led % hal.WIDTH
            start = min(hal.WORDS_TO_LEDS[word])
            start_col = hal.WIDTH - 1 - start % hal.WIDTH if band % 2 == 0 else start % hal.WIDTH
            return (hal.HEIGHT - 1 - band, min(col, start_col))

        words = sorted(hal.WORDS_TO_LEDS, key=reading_position)
        for word in words:
            hal.clear_pixels(show=False)
            hal.display_word(word, random.choice(WordClock.COLORS))
            hal.show()
            yield 0.42

    def _test_gif(self):
        frames = self._gif_frames()
        if frames:
            end = time.monotonic() + GIF_SECONDS * self.speed
            i = 0
            while time.monotonic() < end:
                self._draw_rgb(frames[i % len(frames)])
                i += 1
                yield 0.1
            return
        for n in range(8):  # no GIF: a beating heart instead
            self._draw_bitmap(HEART_BIG if n % 2 == 0 else HEART_SMALL)
            yield 0.52 if n % 2 == 0 else 0.3

    def _gif_frames(self):
        if not self.gif_path:
            return None
        try:
            from PIL import Image, ImageSequence
        except ImportError:
            return None
        try:
            img = Image.open(self.gif_path)
        except OSError:
            return None
        frames = []
        for frame in ImageSequence.Iterator(img):
            small = frame.convert("RGBA").resize((self.hal.WIDTH, self.hal.HEIGHT))
            px = small.load()
            frames.append([[px[x, y] for x in range(self.hal.WIDTH)] for y in range(self.hal.HEIGHT)])
        return frames

    def _draw_rgb(self, rows):
        for y, row in enumerate(rows):
            for x, (r, g, b, a) in enumerate(row):
                self.hal.set_pixel(x, y, (r, g, b) if a else OFF)
        self.hal.show()

    def _draw_bitmap(self, rows):
        self.hal.clear_pixels(show=False)
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch == "#":
                    self.hal.set_pixel(x, y, RED)
        self.hal.show()
