"""
Clock Display Hardware Abstraction Layer

Display letters and indexes
131 ITLISASTHPMA 120
108 ACFIFTEENDCO 119
107 TWENTYFIVEXW 096
084 THIRTYXTENXW 095
083 MINUTESETOUR 072
060 PASTORUFOURT 071
059 SEVENXTWELVE 048
036 NINEFIVECTWO 047
035 EIGHTFELEVEN 024
012 SIXTHREEONEG 023
011 TENSEZOCLOCK 000
"""


class ClockDisplayHAL:
    WIDTH = 12
    HEIGHT = 11
    NUM_LEDS = WIDTH * HEIGHT

    WORDS_TO_LEDS = {
        "HOUR_1": (20, 22),
        "HOUR_2": (45, 47),
        "HOUR_3": (15, 19),
        "HOUR_4": (67, 70),
        "HOUR_5": (40, 43),
        "HOUR_6": (12, 14),
        "HOUR_7": (55, 59),
        "HOUR_8": (31, 35),
        "HOUR_9": (36, 39),
        "HOUR_10": (9, 11),
        "HOUR_11": (24, 29),
        "HOUR_12": (48, 53),
        "OCLOCK": (0, 5),
        "PAST": (60, 63),
        "TO": (63, 64),
        "MINUTES": (77, 83),
        "THIRTY": (84, 89),
        "TWENTY": (102, 107),
        "TWENTYFIVE": (98, 107),
        "FIVE": (98, 101),
        "TEN": (91, 93),
        "FIFTEEN": (110, 116),
        "IS": (127, 128),
        "IT": (130, 131),
    }

    def __init__(self, board_pin, brightness):
        # Imported here so the rest of the code (and the tests) run without the hardware libraries.
        import board
        import neopixel

        self.pixels = neopixel.NeoPixel(getattr(board, board_pin), self.NUM_LEDS, brightness=brightness, auto_write=False)

    @property
    def brightness(self):
        return self.pixels.brightness

    def set_brightness(self, value):
        self.pixels.brightness = value

    def display_word(self, word, color):
        start, end = ClockDisplayHAL.WORDS_TO_LEDS[word]
        for i in range(start, end + 1):
            self.pixels[i] = color

    @classmethod
    def led_index(cls, x, y):
        if y % 2 == 0:
            row_index = cls.NUM_LEDS - (y * cls.WIDTH)
            index = row_index - (x + 1)
        else:
            row_index = cls.NUM_LEDS - ((y + 1) * cls.WIDTH)
            index = row_index + x
        if index < 0 or index >= cls.NUM_LEDS:
            raise ValueError(f"Invalid x={x}, y={y}. Hardware only supports x=0-11, y=0-10")
        return index

    # Kept for existing callers
    def cartesian_to_word_clock_led_strip_index(self, x, y):
        return self.led_index(x, y)

    def set_pixel(self, x, y, color, width=12):
        self.pixels[self.led_index(x, y)] = color

    def clear_pixels(self, show=True):
        self.pixels.fill((0, 0, 0))
        if show:
            self.show()

    def show(self):
        self.pixels.show()


class _MemoryPixels:
    """Stands in for neopixel.NeoPixel: a list of colours plus a brightness."""

    def __init__(self, count, brightness):
        self._data = [(0, 0, 0)] * count
        self.brightness = brightness

    def __getitem__(self, i):
        return self._data[i]

    def __setitem__(self, i, color):
        self._data[i] = tuple(color)

    def __len__(self):
        return len(self._data)

    def fill(self, color):
        self._data = [tuple(color)] * len(self._data)

    def show(self):
        pass


class FakeDisplayHAL(ClockDisplayHAL):
    """Display without hardware, for development and tests. `shown` is what the LEDs would show."""

    def __init__(self, brightness=0.5):
        self.pixels = _MemoryPixels(self.NUM_LEDS, brightness)
        self.shown = [(0, 0, 0)] * self.NUM_LEDS

    def show(self):
        self.shown = list(self.pixels._data)
