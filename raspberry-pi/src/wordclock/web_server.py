"""Serves the web interface (the shared web/ folder) and the clock's JSON API.

The API is the same one the ESP32 serves; see docs/superpowers/specs/2026-11-28-web-interface-design.md.
"""
from __future__ import annotations

import json
import mimetypes
import os
import posixpath
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlsplit

MAX_BODY = 4096
SCAN_FRESH_SECONDS = 15

CONTENT_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".json": "application/json",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".ico": "image/x-icon",
}


class ApiError(Exception):
    def __init__(self, status: int, code: str, message: str):
        super().__init__(message)
        self.status, self.code, self.message = status, code, message


class ClockServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, controller, system, web_root: str, info: dict):
        self.controller = controller
        self.system = system
        self.web_root = os.path.realpath(web_root)
        self.info = info
        self.scan_lock = threading.Lock()
        self.scan_started = 0.0
        super().__init__(address, Handler)


class Handler(BaseHTTPRequestHandler):
    server: ClockServer
    protocol_version = "HTTP/1.1"
    timeout = 15  # seconds a client may stay silent before the connection is dropped

    # ---- plumbing ----

    def log_message(self, fmt, *args):  # keep the journal quiet; errors still go through log_error
        pass

    def _send(self, status: int, body: bytes, content_type: str, extra=None):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-cache")
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def _json(self, status: int, data):
        self._send(status, json.dumps(data).encode(), "application/json")

    def _read_raw_body(self):
        """Read the whole body before answering, so the next request on a kept-alive connection starts clean."""
        self._raw = b""
        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            length = -1
        if length < 0:
            self.close_connection = True
            raise ApiError(400, "bad_json", "The request body could not be read.")
        if length > MAX_BODY:
            self.close_connection = True
            raise ApiError(413, "too_large", "The request body is too large.")
        self._raw = self.rfile.read(length) if length else b""

    def _body(self) -> dict:
        try:
            data = json.loads(self._raw or b"{}")
        except ValueError:
            raise ApiError(400, "bad_json", "The request body is not valid JSON.")
        if not isinstance(data, dict):
            raise ApiError(400, "bad_json", "The request body must be a JSON object.")
        return data

    def do_GET(self):
        self._dispatch("GET")

    def do_HEAD(self):
        self._dispatch("GET")

    def do_POST(self):
        self._dispatch("POST")

    def _dispatch(self, method: str):
        url = urlsplit(self.path)
        if url.path.startswith("/api/"):
            route = ROUTES.get((method, url.path))
            try:
                if method == "POST":
                    self._read_raw_body()
                    # A page on another site can POST text/plain without asking first; requiring JSON makes
                    # the browser ask (CORS preflight), and this server never says yes.
                    ctype = (self.headers.get("Content-Type") or "").split(";")[0].strip().lower()
                    if ctype != "application/json":
                        raise ApiError(415, "bad_content_type", "Send the request as application/json.")
                if route is None:
                    known = any(p == url.path for (_, p) in ROUTES)
                    raise ApiError(405 if known else 404, "method_not_allowed" if known else "not_found",
                                   "This address does not take that request." if known else "There is no such API address.")
                status, data = route(self, parse_qs(url.query))
                self._json(status, data)
            except ApiError as e:
                self._json(e.status, {"error": e.code, "message": e.message})
            except Exception as e:  # never let one request take the server down
                self.log_error("API error on %s: %r", url.path, e)
                self._json(500, {"error": "internal", "message": "The clock hit an error. Try again."})
            return
        if method != "GET":
            self.close_connection = True  # the body was not read
            self._json(405, {"error": "method_not_allowed", "message": "Only GET works here."})
            return
        self._static(url.path)

    def _static(self, path: str):
        root = self.server.web_root
        rel = posixpath.normpath(unquote(path)).lstrip("/")
        full = os.path.realpath(os.path.join(root, rel))
        if full != root and not full.startswith(root + os.sep):
            return self._not_found()
        if os.path.isdir(full):
            full = os.path.join(full, "index.html")
        if not os.path.isfile(full):
            return self._not_found()
        ext = os.path.splitext(full)[1].lower()
        ctype = CONTENT_TYPES.get(ext) or mimetypes.guess_type(full)[0] or "application/octet-stream"
        with open(full, "rb") as f:
            self._send(200, f.read(), ctype)

    def _not_found(self):
        self._send(404, b"Not found", "text/plain; charset=utf-8")

    # ---- API ----

    def api_info(self, q):
        return 200, self.server.info

    def api_status(self, q):
        return 200, self.server.controller.status()

    def api_scan(self, q):
        srv = self.server
        with srv.scan_lock:
            result = srv.system.scan_result()
            stale = time.monotonic() - srv.scan_started > SCAN_FRESH_SECONDS
            if result is not None and (stale or "refresh" in q):
                srv.scan_started = time.monotonic()
                srv.system.start_scan()
                result = None
        if result is None:
            return 200, {"status": "scanning"}
        return 200, {"status": "done", "networks": result}

    def api_wifi(self, q):
        body = self._body()
        ssid, password = body.get("ssid"), body.get("password", "")
        if not isinstance(ssid, str) or not 1 <= len(ssid.encode()) <= 32:
            raise ApiError(400, "bad_value", "Enter the network name.")
        if not isinstance(password, str) or len(password) > 63:
            raise ApiError(400, "bad_value", "The password must be text of at most 63 characters.")
        self.server.system.connect_wifi(ssid, password)
        return 202, {"ok": True}

    def api_wifi_state(self, q):
        return 200, self.server.system.wifi_state()

    def api_timezone(self, q):
        body = self._body()
        name, posix = body.get("name"), body.get("posix", "")
        if not isinstance(name, str) or not isinstance(posix, str):
            raise ApiError(400, "bad_timezone", "Pick a time zone from the list.")
        try:
            self.server.controller.set_timezone(name, posix)
        except ValueError:
            raise ApiError(400, "bad_timezone", f"{name} is not a time zone this clock knows.")
        return 200, {"ok": True}

    def api_brightness(self, q):
        try:
            self.server.controller.set_brightness(self._body().get("value"))
        except ValueError:
            raise ApiError(400, "bad_value", "Brightness must be a whole number from 5 to 100.")
        return 200, {"ok": True}

    def api_test(self, q):
        try:
            self.server.controller.run_test(self._body().get("name"))
        except ValueError:
            raise ApiError(400, "bad_test", "Pick leds, words, gif or resume.")
        return 200, {"ok": True}

    def api_setup_finish(self, q):
        return 200, {"ok": True}  # the access point arrives in step 4


ROUTES = {
    ("GET", "/api/info"): Handler.api_info,
    ("GET", "/api/status"): Handler.api_status,
    ("GET", "/api/wifi/scan"): Handler.api_scan,
    ("POST", "/api/wifi"): Handler.api_wifi,
    ("GET", "/api/wifi/state"): Handler.api_wifi_state,
    ("POST", "/api/timezone"): Handler.api_timezone,
    ("POST", "/api/brightness"): Handler.api_brightness,
    ("POST", "/api/test"): Handler.api_test,
    ("POST", "/api/setup/finish"): Handler.api_setup_finish,
}


def make_server(controller, system, web_root: str, port: int, info: dict, host: str = "") -> ClockServer:
    return ClockServer((host, port), controller, system, web_root, info)
