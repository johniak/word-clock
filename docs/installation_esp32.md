# ESP32 Installation Instructions

## Install from the browser

The quickest way: open **[johniak.github.io/word-clock](https://johniak.github.io/word-clock/)** in Chrome or Edge on a computer, plug the board in with a USB cable and press **Install on the clock**. The page finds the chip (ESP32, ESP32‑S3 or ESP32‑C3) by itself. Then join the clock's own network from your phone (see *The clock's own network* below).

The page installs a test build from the `develop` branch for now: it has not been tried on a real clock yet. It is rebuilt after every change that passes the tests.

## Build it yourself

You need Visual Studio Code with [PlatformIO](https://platformio.org/) installed (or the `pio` command line tool) to build the code and upload it to the ESP32.

> This version of the firmware, the first with the web page, passes its tests on a computer but has not been confirmed on a real clock yet.

1. **Open the project**

   Open the `esp/wordclock/` directory in PlatformIO.

1. **Tell the clock your Wi‑Fi (optional)**

   You can skip this: a clock without a network opens its own Wi‑Fi network, and you set it up from your phone (see *The clock's own network* below). To build your network in instead, make a copy of `esp/wordclock/src/config.h.example`, name it `esp/wordclock/src/config.h`, and put your Wi‑Fi name and password in it.

   `config.h` only gives the clock the values it starts with. Everything else (time zone, brightness, later also another Wi‑Fi network) you can change on the clock's web page, and the clock keeps what you set there, also after a firmware update.

   A network you set on the page later is kept on the clock and tried first. If the clock cannot join it, it tries the one from `config.h` half a minute later. To move a clock to a new router, use its own network (below), or put the new network in `config.h` and upload again. To wipe everything the clock has stored, run `pio run -e esp32 -t erase` and upload again.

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

## The clock's own network

When the clock has no Wi‑Fi it opens its own open network, `WordClock-XXXX` (the same four characters as its `wordclock-xxxx` name):

- right after it starts, if it has no network at all;
- after 3 minutes without its network (a new router, a changed password, or a router that comes back after a power cut);
- at once when you hold the **BOOT** button on the board for 3 seconds. The clock then forgets the network set on its page. A network from `config.h` is not forgotten: it is built into the firmware.

Join `WordClock-XXXX` with your phone. The clock's page opens by itself (if it does not, open `http://192.168.4.1/`). Pick your home network, type its password, check the city and tap **Save and connect**. When the clock has joined, its network closes and your phone goes back to your home network; the clock is then at `http://wordclock-xxxx.local/`.

While its network is open and nobody is connected to it, the clock tries its old network every 5 minutes (every 30 minutes if something stays connected). Once it is back on it, its own network closes a minute after the last phone left.

## Development without an ESP32

What the clock does (the words, the tests, the Wi‑Fi rules, the web API) lives in `esp/wordclock/lib/clockcore` and runs on a computer too.

```bash
cd esp/wordclock
pio test -e native                                 # the tests
pio run -e sim && .pio/build/sim/program 8081      # the clock with pretend LEDs and pretend Wi‑Fi
```

Then open http://localhost:8081. In the simulator any Wi‑Fi password of 8 or more characters works, unless it contains `wrong`. Add `--setup` to start it as a clock with no network, showing the first-setup steps.

Check a simulator or a real clock against the API the page expects:

```bash
python3 tools/api_contract_test.py http://localhost:8081 --write
CLOCK_URL=http://localhost:8081 python3 -m unittest esp/wordclock/scripts/test_sim.py
```
