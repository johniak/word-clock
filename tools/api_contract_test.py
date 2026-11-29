#!/usr/bin/env python3
"""Checks that a word clock answers the web API the way the web interface expects.

Run it against any clock, Raspberry Pi or ESP32:

    python3 tools/api_contract_test.py http://wordclock-3fa2.local
    python3 tools/api_contract_test.py http://localhost:8080 --write   # also changes and restores the time zone

It leaves the clock as it found it. It never changes Wi-Fi. Exit code 1 if any check fails.
Spec: docs/superpowers/specs/2026-11-28-web-interface-design.md
"""
import argparse
import json
import re
import sys
import time
import urllib.error
import urllib.request

WORD_IDS = {"IT", "IS", "FIFTEEN", "TWENTY", "TWENTYFIVE", "FIVE", "THIRTY", "TEN", "MINUTES", "PAST", "TO",
            "OCLOCK"} | {f"HOUR_{h}" for h in range(1, 13)}
CAPABILITIES = {"wifi", "captive_portal", "timezone", "brightness", "tests", "reset_button"}

failures = []


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


no_redirect = urllib.request.build_opener(NoRedirect)


def call(base, method, path, body=None, raw=None, content_type="application/json", host=None, with_headers=False):
    data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
    req = urllib.request.Request(base + path, data=data, method=method)
    if host:
        req.add_header("Host", host)
    if data is not None:
        req.add_header("Content-Type", content_type)
    try:
        with no_redirect.open(req, timeout=10) as r:
            status, headers, text = r.status, r.headers, r.read()
    except urllib.error.HTTPError as e:
        with e:
            status, headers, text = e.code, e.headers, e.read()
    try:
        parsed = json.loads(text or b"null")
    except ValueError:
        parsed = text
    return (status, parsed, headers) if with_headers else (status, parsed)


def check(name, fn):
    try:
        fn()
        print(f"  ok    {name}")
    except AssertionError as e:
        failures.append(name)
        print(f"  FAIL  {name}: {e}")
    except Exception as e:  # network errors and the like
        failures.append(name)
        print(f"  FAIL  {name}: {type(e).__name__}: {e}")


def expect(cond, message):
    if not cond:
        raise AssertionError(message)


def eventually(fn, timeout, step=0.3):
    end = time.time() + timeout
    while True:
        value = fn()
        if value or time.time() > end:
            return value
        time.sleep(step)


def is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("base_url")
    p.add_argument("--write", action="store_true", help="also test changing the time zone (restored afterwards)")
    args = p.parse_args()
    base = args.base_url.rstrip("/")
    print(f"Checking {base}")

    def info():
        status, body = call(base, "GET", "/api/info")
        expect(status == 200, f"status {status}")
        for key in ("platform", "board", "hostname", "ap_ssid", "version", "capabilities", "mode"):
            expect(key in body, f"missing {key}")
        expect(body["platform"] in ("esp32", "rpi"), f"platform {body['platform']!r}")
        expect(body["mode"] in ("normal", "setup"), f"mode {body['mode']!r}")
        expect(isinstance(body["capabilities"], list) and set(body["capabilities"]) <= CAPABILITIES,
               f"capabilities {body['capabilities']!r}")

    def status_shape():
        status, s = call(base, "GET", "/api/status")
        expect(status == 200, f"status {status}")
        expect({"ssid", "ip", "rssi"} <= set(s["wifi"]), f"wifi {s['wifi']!r}")
        expect(s["wifi"]["rssi"] is None or is_int(s["wifi"]["rssi"]), "wifi.rssi must be an int or null")
        expect(isinstance(s["timezone"]["name"], str) and isinstance(s["timezone"]["posix"], str), "timezone shape")
        expect(is_int(s["brightness"]) and 5 <= s["brightness"] <= 100, f"brightness {s['brightness']!r}")
        expect(is_int(s["uptime"]) and s["uptime"] >= 0, f"uptime {s['uptime']!r}")
        expect(re.fullmatch(r"\d{2}:\d{2}", s["time"]) is not None, f"time {s['time']!r}")
        expect(isinstance(s["face"], list), "face must be a list")
        for f in s["face"]:
            expect(f.get("word") in WORD_IDS, f"unknown word {f.get('word')!r}")
            expect(re.fullmatch(r"#[0-9a-f]{6}", f.get("color", "")) is not None, f"color {f.get('color')!r}")
        expect(s["test"] in (None, "leds", "words", "gif"), f"test {s['test']!r}")

    def errors():
        status, body = call(base, "POST", "/api/brightness", raw=b"abc")
        expect(status == 400 and body.get("error") == "bad_json" and body.get("message"), f"bad json -> {status} {body}")
        status, body = call(base, "POST", "/api/brightness", {"value": 0})
        expect(status == 400 and body.get("error") == "bad_value", f"brightness 0 -> {status} {body}")
        status, body = call(base, "POST", "/api/test", {"name": "disco"})
        expect(status == 400 and body.get("error") == "bad_test", f"test disco -> {status} {body}")
        # Other websites can send text/plain without a CORS preflight, so it must be refused.
        status, body = call(base, "POST", "/api/brightness", raw=b'{"value": 20}', content_type="text/plain")
        expect(status == 415 and body.get("error") == "bad_content_type", f"text/plain POST -> {status} {body}")
        status, body = call(base, "GET", "/api/nope")
        expect(status == 404 and body.get("error") == "not_found", f"unknown api -> {status} {body}")
        status, body = call(base, "GET", "/api/brightness")
        expect(status == 405 and body.get("error") == "method_not_allowed", f"GET on a POST address -> {status} {body}")
        status, body = call(base, "POST", "/api/wifi", {"ssid": "", "password": ""})
        expect(status == 400 and body.get("error") == "bad_value", f"Wi-Fi without a name -> {status} {body}")
        # Invalid for both clocks: the Pi checks the name, the ESP32 the POSIX string
        status, body = call(base, "POST", "/api/timezone", {"name": "Mars/Base", "posix": "not a zone"})
        expect(status == 400 and body.get("error") == "bad_timezone", f"unknown zone -> {status} {body}")
        # DNS rebinding: the API only answers to the clock's own names and to IP addresses.
        status, body = call(base, "GET", "/api/info", host="evil.example")
        expect(status == 403 and body.get("error") == "bad_host", f"foreign Host header -> {status} {body}")
        status, body = call(base, "POST", "/api/brightness", raw=b'{"value": 20, "pad": "' + b"x" * 5000 + b'"}')
        expect(status == 413 and body.get("error") == "too_large", f"body over 4 KB -> {status} {body}")
        status, body = call(base, "PUT", "/api/brightness", {"value": 20})
        expect(status == 405 and body.get("error") == "method_not_allowed", f"PUT -> {status} {body}")

    def captive_redirect():
        # A page asked for under a foreign name goes to the clock's own address, where the API answers
        status, _, headers = call(base, "GET", "/", host="captive.apple.com", with_headers=True)
        location = headers.get("Location") or ""
        expect(status == 302 and location.startswith("http://") and "captive.apple.com" not in location,
               f"foreign Host on / -> {status} Location {location!r}")

    def brightness():
        before = call(base, "GET", "/api/status")[1]["brightness"]
        target = 37 if before != 37 else 38
        try:
            expect(call(base, "POST", "/api/brightness", {"value": target}) == (200, {"ok": True}), "set failed")
            expect(call(base, "GET", "/api/status")[1]["brightness"] == target, "status did not change")
        finally:
            call(base, "POST", "/api/brightness", {"value": before})

    def scan():
        status, body = call(base, "GET", "/api/wifi/scan?refresh=1")
        expect(status == 200 and body.get("status") in ("scanning", "done"), f"{status} {body}")
        body = eventually(lambda: (lambda b: b if b.get("status") == "done" else None)(call(base, "GET", "/api/wifi/scan")[1]), 25)
        expect(body, "scan did not finish within 25 s")
        for n in body["networks"]:
            expect(isinstance(n.get("ssid"), str) and is_int(n.get("rssi")) and isinstance(n.get("secure"), bool),
                   f"network {n!r}")

    def wifi_state():
        status, body = call(base, "GET", "/api/wifi/state")
        expect(status == 200 and body.get("state") in ("idle", "connecting", "connected", "failed"), f"{status} {body}")
        expect({"ssid", "ip"} <= set(body), f"{body}")

    def tests():
        try:
            expect(call(base, "POST", "/api/test", {"name": "words"}) == (200, {"ok": True}), "start failed")
            expect(eventually(lambda: call(base, "GET", "/api/status")[1]["test"] == "words", 3), "status.test is not 'words'")
            expect(call(base, "POST", "/api/test", {"name": "resume"}) == (200, {"ok": True}), "resume failed")
            expect(eventually(lambda: call(base, "GET", "/api/status")[1]["test"] is None, 3), "test did not stop")
        finally:
            call(base, "POST", "/api/test", {"name": "resume"})

    def timezone():
        before = call(base, "GET", "/api/status")[1]["timezone"]
        target = {"name": "Europe/Lisbon", "posix": "WET0WEST,M3.5.0/1,M10.5.0"}
        if before["name"] == target["name"]:
            target = {"name": "Europe/Warsaw", "posix": "CET-1CEST,M3.5.0,M10.5.0/3"}
        try:
            expect(call(base, "POST", "/api/timezone", target) == (200, {"ok": True}), "set failed")
            expect(call(base, "GET", "/api/status")[1]["timezone"]["name"] == target["name"], "status did not change")
        finally:
            call(base, "POST", "/api/timezone", before)

    check("GET /api/info", info)
    check("GET /api/status", status_shape)
    check("errors are JSON with a code and a message", errors)
    check("a page under a foreign name is sent to the clock's address", captive_redirect)
    check("brightness round trip", brightness)
    check("Wi-Fi scan", scan)
    check("GET /api/wifi/state", wifi_state)
    check("tests start and resume", tests)
    if args.write:
        check("time zone round trip", timezone)

    print("All checks passed." if not failures else f"{len(failures)} check(s) failed.")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
