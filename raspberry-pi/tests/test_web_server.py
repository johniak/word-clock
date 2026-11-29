import contextlib
import http.client
import io
import json
import os
import socket
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request

import helpers  # noqa: F401
import web_server
from clock_controller import ClockController
from clock_display_hal import FakeDisplayHAL
from settings import Settings
from system import FakeSystem, WifiBusy
from web_server import make_server
from word_clock import WordClock

INFO = {"platform": "rpi", "board": "Raspberry Pi", "hostname": "wordclock-dev", "ap_ssid": "WordClock-Pi",
        "version": "1.0.0", "capabilities": ["wifi", "timezone", "brightness", "tests"], "mode": "normal"}


class WebServerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        cls.web = os.path.join(cls.dir.name, "web")
        os.mkdir(cls.web)
        with open(os.path.join(cls.web, "index.html"), "w") as f:
            f.write("<!doctype html><title>clock</title>")
        with open(os.path.join(cls.dir.name, "secret.txt"), "w") as f:
            f.write("secret")
        hal = FakeDisplayHAL()
        cls.system = FakeSystem(delay=0)
        settings = Settings(os.path.join(cls.dir.name, "s.json"), {"brightness": 50, "timezone": None})
        cls.ctl = ClockController(hal, WordClock(hal, None), settings, cls.system, tick=0.01, speed=0.002)
        cls.ctl.start()
        cls.server = make_server(cls.ctl, cls.system, cls.web, 0, INFO)
        cls.port = cls.server.server_address[1]
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.ctl.stop()
        cls.dir.cleanup()

    def request(self, method, path, body=None, raw=None):
        data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}", data=data, method=method)
        if data is not None:
            req.add_header("Content-Type", "application/json")
        try:
            with urllib.request.urlopen(req, timeout=5) as r:
                return r.status, r.headers, r.read()
        except urllib.error.HTTPError as e:
            with e:
                return e.code, e.headers, e.read()

    def api(self, method, path, body=None, raw=None):
        status, _, data = self.request(method, path, body, raw)
        return status, json.loads(data)

    def raw_get(self, path):
        """Send the path exactly as written (urllib would normalise '..')."""
        with socket.create_connection(("127.0.0.1", self.port), timeout=5) as s:
            s.sendall(f"GET {path} HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n".encode())
            data = b""
            while chunk := s.recv(4096):
                data += chunk
        return int(data.split(b" ", 2)[1]), data

    def test_info(self):
        status, body = self.api("GET", "/api/info")
        self.assertEqual(status, 200)
        for key in ("platform", "board", "hostname", "ap_ssid", "version", "capabilities", "mode"):
            self.assertIn(key, body)

    def test_status(self):
        status, body = self.api("GET", "/api/status")
        self.assertEqual(status, 200)
        self.assertIn("face", body)

    def test_brightness_round_trip(self):
        self.assertEqual(self.api("POST", "/api/brightness", {"value": 30}), (200, {"ok": True}))
        self.assertEqual(self.api("GET", "/api/status")[1]["brightness"], 30)

    def test_bad_json(self):
        status, body = self.api("POST", "/api/brightness", raw=b"abc")
        self.assertEqual(status, 400)
        self.assertEqual(body["error"], "bad_json")
        self.assertIn("message", body)

    def test_bad_brightness(self):
        for bad in ({"value": 0}, {"value": "abc"}, {}, [1]):
            status, body = self.api("POST", "/api/brightness", bad)
            self.assertEqual(status, 400, bad)
            self.assertIn(body["error"], ("bad_value", "bad_json"))

    def test_bad_timezone(self):
        status, body = self.api("POST", "/api/timezone", {"name": "Mars/Base", "posix": ""})
        self.assertEqual(status, 400)
        self.assertEqual(body["error"], "bad_timezone")

    def test_tests_and_resume(self):
        self.assertEqual(self.api("POST", "/api/test", {"name": "words"})[0], 200)
        self.assertEqual(self.api("POST", "/api/test", {"name": "resume"})[0], 200)
        self.assertEqual(self.api("POST", "/api/test", {"name": "disco"})[1]["error"], "bad_test")

    def test_scan_then_done(self):
        status, body = self.api("GET", "/api/wifi/scan?refresh=1")
        self.assertEqual(status, 200)
        end = time.time() + 3
        while body["status"] != "done" and time.time() < end:
            time.sleep(0.02)
            body = self.api("GET", "/api/wifi/scan")[1]
        self.assertEqual(body["status"], "done")
        self.assertTrue(body["networks"])
        self.assertTrue(all({"ssid", "rssi", "secure"} <= set(n) for n in body["networks"]))

    def test_wifi_connect_and_state(self):
        status, body = self.api("POST", "/api/wifi", {"ssid": "Kowalscy", "password": "wrong-password"})
        self.assertEqual((status, body), (202, {"ok": True}))
        end = time.time() + 3
        state = {}
        while time.time() < end:
            state = self.api("GET", "/api/wifi/state")[1]
            if state["state"] in ("failed", "connected"):
                break
            time.sleep(0.02)
        self.assertEqual(state["state"], "failed")

    def test_wifi_missing_ssid(self):
        status, body = self.api("POST", "/api/wifi", {"password": "x"})
        self.assertEqual(status, 400)
        self.assertEqual(body["error"], "bad_value")

    def test_unknown_api(self):
        status, body = self.api("GET", "/api/nope")
        self.assertEqual(status, 404)
        self.assertEqual(body["error"], "not_found")

    def test_index(self):
        status, headers, data = self.request("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("text/html", headers["Content-Type"])
        self.assertIn(b"clock", data)

    def test_post_without_json_content_type_is_refused(self):
        # Another website can send text/plain without a preflight; JSON content type forces one.
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}/api/brightness", data=b'{"value": 20}', method="POST")
        req.add_header("Content-Type", "text/plain")
        try:
            urllib.request.urlopen(req, timeout=5)
            self.fail("expected 415")
        except urllib.error.HTTPError as e:
            with e:
                self.assertEqual(e.code, 415)
                self.assertEqual(json.loads(e.read())["error"], "bad_content_type")
        self.assertNotEqual(self.api("GET", "/api/status")[1]["brightness"], 20)

    def test_keep_alive_after_a_post(self):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            conn.request("POST", "/api/setup/finish", body=b"{}", headers={"Content-Type": "application/json"})
            r = conn.getresponse()
            r.read()
            self.assertEqual(r.status, 200)
            conn.request("GET", "/api/info")
            r = conn.getresponse()
            self.assertEqual(r.status, 200)
            self.assertIn("platform", json.loads(r.read()))
        finally:
            conn.close()

    def test_negative_content_length(self):
        with socket.create_connection(("127.0.0.1", self.port), timeout=5) as s:
            s.sendall(b"POST /api/brightness HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n"
                      b"Content-Length: -1\r\nConnection: close\r\n\r\n")
            data = s.recv(4096)
        self.assertEqual(int(data.split(b" ", 2)[1]), 400)

    def test_path_traversal(self):
        for path in ("/../secret.txt", "/%2e%2e/secret.txt", "/..%2fsecret.txt", "/../../etc/passwd"):
            status, data = self.raw_get(path)
            self.assertEqual(status, 404, path)
            self.assertNotIn(b"secret", data.split(b"\r\n\r\n", 1)[-1])

    def raw(self, request: bytes) -> int:
        return self.raw_response(request)[0]

    def raw_response(self, request: bytes):
        with socket.create_connection(("127.0.0.1", self.port), timeout=5) as s:
            s.sendall(request)
            data = b""
            while chunk := s.recv(4096):
                data += chunk
        head, _, body = data.partition(b"\r\n\r\n")
        headers = dict(line.split(": ", 1) for line in head.decode().split("\r\n")[1:])
        return int(data.split(b" ", 2)[1]), headers, body

    def test_server_error_is_logged(self):
        original = self.ctl.status
        self.ctl.status = lambda: 1 / 0
        err = io.StringIO()
        try:
            with contextlib.redirect_stderr(err):
                status, body = self.api("GET", "/api/status")
        finally:
            self.ctl.status = original
        self.assertEqual((status, body["error"]), (500, "internal"))
        self.assertIn("ZeroDivisionError", err.getvalue())

    def test_second_wifi_change_while_one_runs_is_refused(self):
        original = self.system.connect_wifi
        def busy(ssid, password):
            raise WifiBusy()
        self.system.connect_wifi = busy
        try:
            status, body = self.api("POST", "/api/wifi", {"ssid": "Kowalscy", "password": "correct-horse"})
        finally:
            self.system.connect_wifi = original
        self.assertEqual((status, body["error"]), (409, "busy"))

    def test_wifi_name_or_password_with_control_characters(self):
        for body in ({"ssid": "Ho\u0000me", "password": "correct-horse"},
                     {"ssid": "Home", "password": "correct\nhorse"},
                     {"ssid": "Home\ud800", "password": "correct-horse"}):
            status, data = self.api("POST", "/api/wifi", raw=json.dumps(body).encode())
            self.assertEqual((status, data["error"]), (400, "bad_value"), body)

    def test_api_refuses_foreign_host_names(self):
        # DNS rebinding: a page on evil.example resolves its own name to the clock's address.
        status = self.raw(b"GET /api/status HTTP/1.1\r\nHost: evil.example\r\nConnection: close\r\n\r\n")
        self.assertEqual(status, 403)
        for host in (b"localhost", b"wordclock-dev.local:8080", b"wordclock-dev", b"192.168.1.42", b"[::1]:80"):
            status = self.raw(b"GET /api/info HTTP/1.1\r\nHost: " + host + b"\r\nConnection: close\r\n\r\n")
            self.assertEqual(status, 200, host)

    def test_nul_in_path_is_not_found(self):
        self.assertEqual(self.raw_get("/%00")[0], 404)

    def test_chunked_body_is_refused(self):
        status = self.raw(b"POST /api/brightness HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n"
                          b"Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n9\r\n{\"value\":9}\r\n0\r\n\r\n")
        self.assertEqual(status, 411)

    def test_foreign_host_page_is_sent_to_the_clock_address(self):
        # A captive portal (or a router name like clock.fritz.box) opens the page under a name the API refuses
        for path in (b"/", b"/hotspot-detect.html"):
            status, headers, _ = self.raw_response(b"GET " + path + b" HTTP/1.1\r\nHost: captive.apple.com\r\nConnection: close\r\n\r\n")
            self.assertEqual(status, 302, path)
            self.assertEqual(headers["Location"], f"http://127.0.0.1:{self.port}/")

    def test_bad_host_message_names_the_working_address(self):
        status, _, body = self.raw_response(b"GET /api/info HTTP/1.1\r\nHost: clock.fritz.box\r\nConnection: close\r\n\r\n")
        self.assertEqual(status, 403)
        self.assertIn(f"http://127.0.0.1:{self.port}/", json.loads(body)["message"])

    def test_host_with_trailing_dot(self):
        status = self.raw(b"GET /api/info HTTP/1.1\r\nHost: wordclock-dev.local.\r\nConnection: close\r\n\r\n")
        self.assertEqual(status, 200)

    def test_other_methods_answer_in_json(self):
        for method in ("PUT", "DELETE", "OPTIONS", "PATCH"):
            status, headers, body = self.raw_response(method.encode() + b" /api/info HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            self.assertEqual(status, 405, method)
            self.assertEqual(json.loads(body)["error"], "method_not_allowed", method)

    def test_body_shorter_than_its_length(self):
        old = web_server.BODY_SECONDS
        web_server.BODY_SECONDS = 0.3
        err = io.StringIO()
        try:
            with contextlib.redirect_stderr(err):
                status, _, body = self.raw_response(b"POST /api/brightness HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n"
                                                    b"Content-Length: 40\r\n\r\n{\"value\"")
        finally:
            web_server.BODY_SECONDS = old
        self.assertEqual((status, json.loads(body)["error"]), (400, "bad_json"))
        self.assertEqual(err.getvalue(), "")

    def test_wifi_password_too_short(self):
        status, body = self.api("POST", "/api/wifi", {"ssid": "Kowalscy", "password": "1234567"})
        self.assertEqual((status, body["error"]), (400, "bad_value"))

    def test_scan_slower_than_the_fresh_window_is_still_delivered(self):
        old_fresh, old_scan = web_server.SCAN_FRESH_SECONDS, self.system._do_scan
        web_server.SCAN_FRESH_SECONDS = 0.2
        def slow():
            time.sleep(0.4)
            self.system._set_scan([{"ssid": "Slow", "rssi": -50, "secure": True}])
        self.system._do_scan = slow
        try:
            body = self.api("GET", "/api/wifi/scan?refresh=1")[1]
            end = time.time() + 3
            while body["status"] != "done" and time.time() < end:
                time.sleep(0.05)
                body = self.api("GET", "/api/wifi/scan")[1]
        finally:
            web_server.SCAN_FRESH_SECONDS, self.system._do_scan = old_fresh, old_scan
        self.assertEqual(body["status"], "done")

    def test_scan_result_nobody_collected_goes_stale(self):
        old_fresh = web_server.SCAN_FRESH_SECONDS
        web_server.SCAN_FRESH_SECONDS = 0.2
        try:
            self.api("GET", "/api/wifi/scan?refresh=1")
            end = time.time() + 3
            while self.system.scan_result() is None and time.time() < end:
                time.sleep(0.02)
            time.sleep(0.4)  # finished, never polled, now older than the window
            body = self.api("GET", "/api/wifi/scan")[1]
        finally:
            web_server.SCAN_FRESH_SECONDS = old_fresh
        self.assertEqual(body["status"], "scanning")


if __name__ == "__main__":
    unittest.main()
