# Browser Installer Page Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A GitHub Pages site with one Install button that flashes the word clock firmware onto an ESP32, S3 or C3.

**Architecture:** CI builds the three chips (already does), a tested Python script turns PlatformIO's metadata into a
site folder (page, files per chip, ESP Web Tools manifest), and a `pages` job deploys it on pushes to `develop`.

**Tech Stack:** PlatformIO, Python 3 unittest, ESP Web Tools 10.4.0, actions/upload-pages-artifact@v5, actions/deploy-pages@v5.

**Spec:** `docs/superpowers/specs/2026-12-01-browser-installer-design.md`

## Global Constraints
- Offsets only from `pio project metadata --json-output` (`extra.flash_images`, `extra.application_offset`, `prog_path`).
- chipFamily strings exactly `ESP32`, `ESP32-S3`, `ESP32-C3` for envs `esp32`, `esp32s3`, `esp32c3`.
- Deploy only on push to `develop`, only after the `pi` and `esp32` jobs pass.
- Page in English; says test build from `develop`, not confirmed on a real clock; shows version and short commit.

## Review Focus
- A metadata file path that does not exist (build skipped): the script must fail, not publish a manifest pointing nowhere.
- An env the script doesn't know (a new chip added later): fail loudly, not publish a build without a chipFamily.
- The page opened on a phone or in Firefox/Safari: a clear "use Chrome or Edge on a computer" message, no dead button.
- Two pushes in a row: deployments don't fight (concurrency group, no cancel of a running deploy).
- `boot_app0.bin` lives outside the build folder: it must still be copied.

---

### Task 1: Site builder script

**Files:** Create `esp/wordclock/scripts/installer_site.py`, `esp/wordclock/scripts/test_installer_site.py`.

**Interfaces — Produces:** `build_site(metadata: dict, version: str, commit: str, page: str, out: str) -> dict`
(returns the manifest it wrote). CLI: `python3 installer_site.py METADATA_JSON PAGE OUT` with version from the
repo's `VERSION`, commit from `GITHUB_SHA` or `git rev-parse HEAD`, shortened to 7.

- [ ] Tests (fake metadata pointing at temp files): manifest `name` "Word Clock", `version` "1.2.3 (develop abc1234)",
  `new_install_prompt_erase` true, `new_install_improv_wait_time` 0; builds in env order with the three chipFamily
  strings; ESP32 parts offsets `[4096, 32768, 57344, 65536]`, C3 `[0, 32768, 57344, 65536]`; every part `path`
  exists under `out` and holds the source file's bytes; `out/index.html` is the page; unknown env raises
  `ValueError`; missing file raises `FileNotFoundError`.
- [ ] Run `python3 -m unittest esp/wordclock/scripts/test_installer_site.py` → FAIL (no module).
- [ ] Implement; run again → PASS. Commit.

### Task 2: The page

**Files:** Create `installer/index.html` (self-contained, inline CSS).

- [ ] `<esp-web-install-button manifest="manifest.json">` with `unsupported` and `not-allowed` slots; script
  `https://unpkg.com/esp-web-tools@10.4.0/dist/web/install-button.js?module`.
- [ ] Copy: what you need (board, USB data cable, Chrome or Edge on a computer), Install, then join `WordClock-XXXX`
  from the phone; the "test build" note with version/commit filled from `manifest.json`.
- [ ] Check locally: build all three chips, run the script, serve `out` on localhost, open in Chrome: button renders,
  manifest and all files 200, console clean, phone width 375 px looks right. Commit.

### Task 3: CI, docs, repo settings

**Files:** Modify `.github/workflows/ci.yml`, `docs/installation_esp32.md`, `README.md` (link).

- [ ] `esp32` job: run the new unittest; after the chip build, `pio project metadata -e esp32 -e esp32s3 -e esp32c3
  --json-output-path metadata.json` and the script into `_site`; `actions/upload-pages-artifact@v5` with `_site`.
- [ ] `pages` job: `needs: [pi, esp32]`, `if: github.event_name == 'push' && github.ref == 'refs/heads/develop'`,
  permissions `pages: write`, `id-token: write`, environment `github-pages`, `actions/deploy-pages@v5`,
  concurrency group `pages`, `cancel-in-progress: false`.
- [ ] Docs: "Install from the browser" as the first way in `installation_esp32.md`; README link.
- [ ] Enable Pages (build type workflow), allow `develop` on the `github-pages` environment, read both back.
- [ ] Push, open PR to `develop`, CI green, download the artifact and inspect it. Do not merge.
