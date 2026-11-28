import http.client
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
from clock_controller import ClockController
from clock_display_hal import FakeDisplayHAL
from settings import Settings
from system import FakeSystem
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
            s.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n".encode())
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
        self.assertTrue(all({"ssid", "rssi", "secure"} <= set(n) for n in body["networks"]))

    def test_wifi_connect_and_state(self):
        status, body = self.api("POST", "/api/wifi", {"ssid": "Kowalscy", "password": "abc"})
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

    def test_keep_alive_after_post_with_unread_body(self):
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
            s.sendall(b"POST /api/brightness HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                      b"Content-Length: -1\r\nConnection: close\r\n\r\n")
            data = s.recv(4096)
        self.assertEqual(int(data.split(b" ", 2)[1]), 400)

    def test_path_traversal(self):
        for path in ("/../secret.txt", "/%2e%2e/secret.txt", "/..%2fsecret.txt", "/../../etc/passwd"):
            status, data = self.raw_get(path)
            self.assertEqual(status, 404, path)
            self.assertNotIn(b"secret", data.split(b"\r\n\r\n", 1)[-1])


if __name__ == "__main__":
    unittest.main()
