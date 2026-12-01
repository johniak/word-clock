# Browser installer page (ESP32) — short design

Date: 2026-12-01. Status: approved in conversation (publish from `develop` for now).

## Why
Putting the firmware on an ESP32 today needs VS Code and PlatformIO. Since step 4 a clock needs no `config.h`:
it opens its own `WordClock-XXXX` network. So a person only has to get the firmware onto the board. A web page
with one **Install** button (like WLED's) does that from Chrome or Edge over a USB cable.

## Goals / non-goals
- Goal: `https://johniak.github.io/word-clock/` with one Install button that detects ESP32, ESP32-S3 or ESP32-C3 and
  flashes the matching build, then tells the person to join `WordClock-XXXX` from their phone.
- Goal: the page and firmware are built by GitHub Actions; nobody uploads files by hand.
- Non-goal: Improv Wi-Fi over serial (a possible later step), the Raspberry Pi, updates over Wi-Fi.
- Anti-goal: publishing firmware whose tests failed, or wrong flash offsets (a silently broken install).

## Approaches
- **ESP Web Tools (chosen).** A manifest lists the files per `chipFamily`; the library detects the chip and flashes.
  The same tool WLED and ESPHome use; no code of ours talks to the serial port.
- esptool-js directly: more code of our own for the same result.
- One merged binary per chip: needs an extra esptool step; the manifest's `parts` with offsets does the same.

## Decisions
- **Branch:** the site is published from `develop` on every push (user's choice B, "potem zmienimy"). The page says
  plainly it is a test build from `develop`, not yet confirmed on a real clock, and shows version + short commit.
  **At the first release this moves to `main`** (the trigger in `ci.yml` and the wording on the page).
- **Where it builds:** in the existing `esp32` CI job, after the tests, so the chips are built once. A separate
  `pages` job needs both test jobs and deploys only on a push to `develop`. On pull requests the site is uploaded as
  an ordinary artifact for inspection.
- **Offsets come from PlatformIO** (`pio project metadata --json-output`: `extra.flash_images` and
  `extra.application_offset`), never typed by hand. ESP32's bootloader is at 0x1000, the S3's and C3's at 0x0.
- **Manifest:** `parts` per chip (bootloader, partitions, boot_app0, app), `new_install_prompt_erase: true` (erasing
  is offered; not erasing keeps a clock's saved settings), `new_install_improv_wait_time: 0` (no Improv yet).
- **Page:** English like the clock's page, the clock's faceplate look (dark plate, engraved type). Phone width first:
  on a phone the button can't work, so the page says to open it on a computer in Chrome or Edge.
- **Repo settings:** Pages with GitHub Actions as the source; the `github-pages` environment allows `develop`.
- ESP Web Tools pinned to 10.4.0 from unpkg.

## Left to the builder
Page copy and layout within the above; file names.

## Done when
CI builds the site; locally served, the button renders, the manifest and every file load; each file's first bytes
look right. Real flashing needs a board and is checked by the user.
