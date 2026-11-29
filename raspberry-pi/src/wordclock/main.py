from __future__ import annotations

import argparse
import os
import shutil
import signal
import threading

from clock_controller import ClockController
from clock_display_hal import ClockDisplayHAL, FakeDisplayHAL
from settings import Settings
from system import FakeSystem, NmcliSystem
from web_server import make_server
from word_clock import WordClock

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))


def read_version() -> str:
    try:
        with open(os.path.join(REPO, "VERSION")) as f:
            return f.read().strip()
    except OSError:
        return "unknown"


def board_name(dev: bool) -> str:
    if dev:
        return "Development computer"
    try:
        with open("/proc/device-tree/model") as f:
            return f.read().strip("\x00\n ")
    except OSError:
        return "Raspberry Pi"


def main():
    parser = argparse.ArgumentParser(description="Run the Word Clock.")
    parser.add_argument("--pin", type=str, help="The PIN number for the clock display, e.g. D12.")
    parser.add_argument("--brightness", type=float, default=0.05,
                        help="Brightness 0.05-1.0 used until it is changed on the web page.")
    parser.add_argument("--gif", type=str, help="The path to the GIF played on the hour.")
    parser.add_argument("--config", type=str,
                        help="Settings file (default /etc/wordclock.json; wordclock-dev.json with --dev).")
    parser.add_argument("--web-root", type=str, default=os.path.join(REPO, "web"), help="Folder with the web interface.")
    parser.add_argument("--web-port", type=int, help="Port for the web interface (default 80; 8080 with --dev).")
    parser.add_argument("--dev", action="store_true", help="Run without LEDs and without changing the system.")
    args = parser.parse_args()

    if not args.dev and not args.pin:
        parser.error("--pin is required (or use --dev)")

    config = args.config or ("wordclock-dev.json" if args.dev else "/etc/wordclock.json")
    port = args.web_port if args.web_port is not None else (8080 if args.dev else 80)
    settings = Settings(
        config,
        {"brightness": max(5, min(100, round(args.brightness * 100))), "timezone": None},
        checks={
            "brightness": lambda v: isinstance(v, int) and not isinstance(v, bool) and 5 <= v <= 100,
            "timezone": lambda v: v is None or (isinstance(v, dict) and isinstance(v.get("name"), str)
                                                and isinstance(v.get("posix", ""), str)),
        },
    )

    if args.dev:
        hal = FakeDisplayHAL()
        stored_tz = (settings.get("timezone") or {}).get("name") or "Europe/Warsaw"
        system = FakeSystem(timezone=stored_tz, apply_tz=True)
    else:
        hal = ClockDisplayHAL(args.pin, settings.get("brightness") / 100)
        system = NmcliSystem()

    word_clock = WordClock(hal, args.gif)
    controller = ClockController(hal, word_clock, settings, system, gif_path=args.gif)
    info = {
        "platform": "rpi",
        "board": board_name(args.dev),
        "hostname": system.hostname(),
        "ap_ssid": "WordClock-Pi",
        "version": read_version(),
        # Wi-Fi changes need NetworkManager (Raspberry Pi OS Bookworm and later)
        "capabilities": (["wifi"] if args.dev or shutil.which("nmcli") else []) + ["timezone", "brightness", "tests"],
        "mode": "normal",
    }

    controller.start()
    try:
        server = make_server(controller, system, args.web_root, port, info)
    except OSError as e:
        # The clock keeps running even if the page can't be served.
        print(f"Web interface not started on port {port}: {e}", flush=True)
        server = None
    if server:
        threading.Thread(target=server.serve_forever, name="web", daemon=True).start()
        port = server.server_address[1]
        print(f"Web interface: http://{system.hostname()}.local{'' if port == 80 else ':' + str(port)}/", flush=True)

    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    try:
        stop.wait()
    except KeyboardInterrupt:
        pass
    finally:
        if server:
            server.shutdown()
        controller.stop()
        hal.clear_pixels()


if __name__ == "__main__":
    main()
