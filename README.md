# Word Clock Project

> [!IMPORTANT]
> **ESP32 time zone setting changed.** Older ESP32 builds switched daylight saving time on the wrong dates outside the US, e.g. in Poland (see [#17](https://github.com/johniak/word-clock/issues/17)). The ESP32 config now uses a `TIMEZONE` POSIX TZ string (with its name in `TIMEZONE_NAME`) instead of `GMT_OFFSET_SEC` / `DAYLIGHT_OFFSET_SEC`. If you already have a `config.h`, replace those two lines with the two from `config.h.example` and re-upload; after that the time zone can be changed on the clock's web page. See [ESP32 installation](docs/installation_esp32.md).

## Overview
The Word Clock project features two main platforms: ESP32 and Raspberry Pi. This project allows you to display the time in a creative word format and includes functionalities for handling GIF animations.


You can find printing models on https://makerworld.com/en/models/686196#profileId-614840


## [Device Build Instructions here ](docs/device_build.md)

![Word Clock demo](wordclock.jpg)
## Directory Structure
```
word-clock/
├── .gitignore
├── README.md
├── VERSION
├── docs/
├── esp/
│   └── wordclock/
├── raspberry-pi/
│   ├── heart_art_small.gif
│   ├── install.sh
│   ├── requirements.txt
│   ├── src/
│   │   └── wordclock/
│   │       ├── __init__.py
│   │       ├── clock_controller.py
│   │       ├── clock_display_hal.py
│   │       ├── gif.py
│   │       ├── main.py
│   │       ├── settings.py
│   │       ├── system.py
│   │       ├── web_server.py
│   │       └── word_clock.py
│   ├── sync.sh
│   └── tests/
├── tools/
│   ├── api_contract_test.py
│   └── gen_timezones.py
└── web/
```

## Web interface

The clock has its own web page. Open it from any phone or computer on the same network to:

- see the face as the clock shows it right now,
- change the Wi‑Fi and the time zone,
- set the brightness,
- test every LED, every word and the hourly animation.

The page is the same on the Raspberry Pi and the ESP32: one set of files in [`web/`](web/) and one JSON API that both clocks answer. The Raspberry Pi version is available now. The ESP32 version is written and passes the same API tests on a simulator, but has not been confirmed on a real clock yet. The ESP32 opens its own Wi‑Fi network for the first setup, so it needs no `config.h`; the Raspberry Pi still gets its first network from Raspberry Pi OS.

To try the page without a clock, open `web/index.html` in a browser, run the Raspberry Pi code on your computer with `--dev` (see [Raspberry Pi installation](docs/installation_raspberry.md#development-without-a-raspberry-pi)), or run the ESP32 simulator (see [ESP32 installation](docs/installation_esp32.md#development-without-an-esp32)). `tools/api_contract_test.py` checks that a clock answers the API the way the page expects.

The idea of configuring the clock from a web page comes from [bmellink's fork](https://github.com/bmellink/word-clock) (see [#11](https://github.com/johniak/word-clock/issues/11)). Thank you!

## Setup Instructions

### Raspberry Pi

Docs for Raspberry Pi installation can be found [here](docs/installation_raspberry.md)

### ESP32

Install from the browser at [johniak.github.io/word-clock](https://johniak.github.io/word-clock/) (Chrome or Edge, board on USB), or see the [ESP32 installation docs](docs/installation_esp32.md).

## Development

The `sync.sh` script is included to help synchronize files between a source directory and a target directory in real-time. This ensures that any changes made in the source directory are reflected in the target directory.

### How to Use Sync Script

1. **Run the Sync Script**
   To synchronize the files, execute the following command in the terminal:
   ```bash
   chmod +x sync.sh
   ./sync.sh /path/to/source /path/to/target
   ```
   Replace `/path/to/source` and `/path/to/target` with the actual paths you want to synchronize.

2. **Automatic Sync**
   You can run this script in the background or set it up as a service to keep your directories synchronized without needing to run the script manually each time.

## Development Guidelines

- **Code Structure**: Follow the existing file organization within the `src/wordclock` directory. This helps maintain clarity in functionality.

- **Comments**: Keep comments to the most important parts of the code, as specified in your development preferences.

- **Contributing**: For any contributions or issues, please raise a pull request or create an issue in the GitHub repository.

## Notes

- Ensure that your Raspberry Pi has a stable internet connection for the initial setup and for the synchronization process.
- For the ESP32, make sure you build for your chip (`esp32`, `esp32s3` or `esp32c3`) in PlatformIO.

Legal:
The provided project, including all instructions and materials, is shared for informational purposes only and is offered without any express or implied warranties. I disclaim all liability for any damages, losses, or injuries that may occur as a result of using, modifying, or following the instructions in this project. The project is shared 'as is,' and I make no guarantees regarding its functionality or suitability for any particular purpose. Use this project at your own risk, and be aware that results may vary based on individual implementation.
