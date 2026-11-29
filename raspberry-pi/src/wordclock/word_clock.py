from __future__ import annotations

import random
import traceback
from datetime import datetime


def words_for(hour24: int, minute: int) -> list[str]:
    """The words the clock lights for a time, in the order the firmware lights them."""
    hour = hour24 % 12 or 12
    words = ["IT", "IS"]
    if minute < 5:
        words.append("OCLOCK")
    else:
        words.append(minutes_word(minute))
        words.append("MINUTES")
        if minute < 35:
            words.append("PAST")
        else:
            words.append("TO")
            hour = hour % 12 + 1
    words.append(f"HOUR_{hour}")
    return words


def minutes_word(minute: int) -> str:
    if minute < 5:
        return "OCLOCK"
    if minute < 10:
        return "FIVE"
    if minute < 15:
        return "TEN"
    if minute < 20:
        return "FIFTEEN"
    if minute < 25:
        return "TWENTY"
    if minute < 30:
        return "TWENTYFIVE"
    if minute < 35:
        return "THIRTY"
    if minute < 40:
        return "TWENTYFIVE"
    if minute < 45:
        return "TWENTY"
    if minute < 50:
        return "FIFTEEN"
    if minute < 55:
        return "TEN"
    return "FIVE"


def to_hex(color) -> str:
    return "#%02x%02x%02x" % tuple(color)


class WordClock:
    COLORS = [
        (255, 0, 0),  # Red
        (0, 255, 0),  # Green
        (0, 0, 255),  # Blue
        (255, 255, 0),  # Yellow
        (255, 0, 255),  # Magenta
        (0, 255, 255),  # Cyan
        (255, 255, 255),  # White
        (165, 42, 42),  # Brown
    ]

    def __init__(self, clock_display_hal, gif_path):
        self.last_hour = -1
        self.clock_display_hal = clock_display_hal
        self.gif_path = gif_path
        self._shown_words: list[str] = []
        self.face: list[dict] = []  # [{"word": "IT", "color": "#rrggbb"}], what the LEDs show

    def get_random_color(self):
        return random.choice(WordClock.COLORS)

    def display_time(self, now: datetime | None = None, force: bool = False):
        now = now or datetime.now()
        hour = now.hour % 12 or 12

        if hour != self.last_hour and self.gif_path and now.minute == 0:
            self.last_hour = hour  # played once per hour, even if it fails
            force = True
            try:
                from gif import display_gif  # needs Pillow; only loaded when the animation plays

                display_gif(self.gif_path, self.clock_display_hal)
            except Exception:
                traceback.print_exc()

        words = words_for(now.hour, now.minute)
        if words == self._shown_words and not force:
            return

        if words == self._shown_words:
            colors = [tuple(int(f["color"][i:i + 2], 16) for i in (1, 3, 5)) for f in self.face]
        else:
            colors = [self.get_random_color() for _ in words]

        self.clock_display_hal.clear_pixels(show=False)
        for word, color in zip(words, colors):
            self.clock_display_hal.display_word(word, color)
        self.clock_display_hal.show()

        self._shown_words = words
        self.face = [{"word": w, "color": to_hex(c)} for w, c in zip(words, colors)]
