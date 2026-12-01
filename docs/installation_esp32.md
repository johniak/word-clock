# ESP32 Installation Instructions

You need Visual Studio Code with [PlatformIO](https://platformio.org/) installed (or the `pio` command line tool) to build the code and upload it to the ESP32.

> This version of the firmware, the first with the web page, passes its tests on a computer but has not been confirmed on a real clock yet.

1. **Open the project**

   Open the `esp/wordclock/` directory in PlatformIO.

1. **Tell the clock your Wi‑Fi**

   Make a copy of `esp/wordclock/src/config.h.example`, name it `esp/wordclock/src/config.h`, and put your Wi‑Fi name and password in it.

   `config.h` only gives the clock the values it starts with. Everything else (time zone, brightness, later also another Wi‑Fi network) you can change on the clock's web page, and the clock keeps what you set there, also after a firmware update.

   The firmware builds without `config.h` too, but a clock with no Wi‑Fi network cannot be reached yet: setting it up through the clock's own Wi‑Fi network is the next step of the project.

   A network you set on the page later is kept on the clock and tried first. If the clock cannot join it, it tries the one from `config.h` half a minute later. So to move a clock to a new router, put the new network in `config.h` and upload again. To wipe everything the clock has stored, run `pio run -e esp32 -t erase` and upload again.

   Coming from an older version? `GMT_OFFSET_SEC` and `DAYLIGHT_OFFSET_SEC` are gone. The build stops with a message until you replace them with `TIMEZONE` and `TIMEZONE_NAME` as in `config.h.example`.

1. **Pick your chip**

   There is one build per chip, not per board:

   | Chip | Build | LED data pin | Notes |
   |---|---|---|---|
   | ESP32 (DevKit v1, WROOM, WROVER, D1 mini ESP32) | `esp32` | 13 | the chip the clock was built on |
   | ESP32‑S3 | `esp32s3` | 13 | builds, not tried on a real clock yet |
   | ESP32‑C3 | `esp32c3` | 4 | builds, not tried on a real clock yet |

   The board needs at least 4 MB of flash. To use another pin, set `LED_PIN` in `config.h`.

1. Connect your Word Clock following the [device build instructions](device_build.md).

1. **Upload the code**

   Connect the board to your computer and upload with the PlatformIO upload button for your chip's build, or from a terminal:

   ```bash
   cd esp/wordclock
   pio run -e esp32 -t upload
   ```

1. **Open the clock's page**

   Once the clock is on your Wi‑Fi, open `http://wordclock-xxxx.local/` on a phone or computer on the same network. `xxxx` is different for every clock. The clock prints its name and address on the serial port when it starts (`pio device monitor`, 115200 baud). If the name does not open, use the address with the numbers instead.

   The LEDs stay dark until the clock has the time from the internet, which takes a few seconds after it joins the Wi‑Fi.

## Development without an ESP32

What the clock does (the words, the tests, the Wi‑Fi rules, the web API) lives in `esp/wordclock/lib/clockcore` and runs on a computer too.

```bash
cd esp/wordclock
pio test -e native                                 # the tests
pio run -e sim && .pio/build/sim/program 8081      # the clock with pretend LEDs and pretend Wi‑Fi
```

Then open http://localhost:8081. In the simulator any Wi‑Fi password of 8 or more characters works, unless it contains `wrong`.

Check a simulator or a real clock against the API the page expects:

```bash
python3 tools/api_contract_test.py http://localhost:8081 --write
CLOCK_URL=http://localhost:8081 python3 -m unittest esp/wordclock/scripts/test_sim.py
```
