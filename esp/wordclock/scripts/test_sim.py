"""Checks that need raw sockets, which the contract test does not use.

Against the simulator (build it first with `pio run -e sim`):
    python3 -m unittest esp/wordclock/scripts/test_sim.py
Against a real clock:
    CLOCK_URL=http://192.168.1.50 python3 -m unittest esp/wordclock/scripts/test_sim.py
"""
import json
import os
import socket
import subprocess
import threading
import time
import unittest
import urllib.request
from urllib.parse import urlsplit

HERE = os.path.dirname(os.path.abspath(__file__))
BINARY = os.path.join(HERE, "..", ".pio", "build", "sim", "program")
CLOCK_URL = os.environ.get("CLOCK_URL", "").rstrip("/")


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@unittest.skipUnless(CLOCK_URL or os.path.exists(BINARY), "build the simulator first: pio run -e sim")
class ClockSocketTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.process = None
        if CLOCK_URL:
            url = urlsplit(CLOCK_URL)
            cls.host, cls.port = url.hostname, url.port or 80
            return
        cls.host, cls.port = "127.0.0.1", free_port()
        cls.process = subprocess.Popen([BINARY, str(cls.port)], stdout=subprocess.PIPE)
        cls.process.stdout.readline()  # "Word clock simulator at ..." is printed once it listens

    @classmethod
    def tearDownClass(cls):
        if cls.process:
            cls.process.terminate()
            cls.process.wait(5)
            cls.process.stdout.close()

    def get(self, path):
        with urllib.request.urlopen(f"http://{self.host}:{self.port}{path}", timeout=10) as r:
            return json.loads(r.read())

    def post_in_two_halves(self, path, body, between):
        """Sends half the body, calls between(), sends the rest. Returns (status, parsed body)."""
        with socket.create_connection((self.host, self.port), timeout=15) as s:
            head = (f"POST {path} HTTP/1.1\r\nHost: {self.host}\r\nContent-Type: application/json\r\n"
                    f"Content-Length: {len(body)}\r\nConnection: close\r\n\r\n").encode()
            half = len(body) // 2
            s.sendall(head + body[:half])
            between()
            s.sendall(body[half:])
            answer = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                answer += chunk
                head_end = answer.find(b"\r\n\r\n")
                if head_end >= 0:  # stop once the whole body is in; the clock may keep the connection open
                    length = [int(line.split(b":")[1]) for line in answer[:head_end].split(b"\r\n")
                              if line.lower().startswith(b"content-length:")]
                    if length and len(answer) >= head_end + 4 + length[0]:
                        break
        head, _, payload = answer.partition(b"\r\n\r\n")
        return int(head.split()[1]), json.loads(payload)

    def test_a_status_poll_in_the_middle_of_a_post_does_not_disturb_it(self):
        before = self.get("/api/status")["brightness"]
        target = 41 if before != 41 else 42
        polls = []
        count = 6 if CLOCK_URL else 20  # the chip takes a handful of connections at once, not twenty

        def poll_meanwhile():
            threads = [threading.Thread(target=lambda: polls.append(self.get("/api/status")["brightness"]))
                       for _ in range(count)]
            for t in threads:
                t.start()
            for t in threads:
                t.join()
            time.sleep(0.3)

        try:
            status, answer = self.post_in_two_halves("/api/brightness", json.dumps({"value": target}).encode(),
                                                     poll_meanwhile)
            self.assertEqual((status, answer), (200, {"ok": True}))
            self.assertEqual(polls, [before] * count)  # every poll was answered, with the old value
            self.assertEqual(self.get("/api/status")["brightness"], target)
        finally:
            req = urllib.request.Request(f"http://{self.host}:{self.port}/api/brightness",
                                         data=json.dumps({"value": before}).encode(),
                                         headers={"Content-Type": "application/json"})
            urllib.request.urlopen(req, timeout=10).close()

    def test_two_posts_at_once_keep_their_own_bodies(self):
        before = self.get("/api/status")
        results = {}

        def other_post():
            results["tz"] = self.post_in_two_halves(
                "/api/timezone", json.dumps({"name": "Asia/Tokyo", "posix": "JST-9"}).encode(), lambda: time.sleep(0.2))

        try:
            t = threading.Thread(target=other_post)
            status, answer = self.post_in_two_halves("/api/brightness", json.dumps({"value": 55}).encode(),
                                                     lambda: (t.start(), time.sleep(0.4)))
            t.join()
            self.assertEqual((status, answer), (200, {"ok": True}))
            self.assertEqual(results["tz"], (200, {"ok": True}))
            after = self.get("/api/status")
            self.assertEqual(after["brightness"], 55)
            self.assertEqual(after["timezone"]["name"], "Asia/Tokyo")
        finally:
            for path, body in (("/api/brightness", {"value": before["brightness"]}), ("/api/timezone", before["timezone"])):
                req = urllib.request.Request(f"http://{self.host}:{self.port}{path}", data=json.dumps(body).encode(),
                                             headers={"Content-Type": "application/json"})
                urllib.request.urlopen(req, timeout=10).close()

    def test_the_page_is_served_gzipped(self):
        req = urllib.request.Request(f"http://{self.host}:{self.port}/")
        with urllib.request.urlopen(req, timeout=10) as r:
            self.assertEqual(r.headers.get("Content-Encoding"), "gzip")
            self.assertEqual(r.read()[:2], b"\x1f\x8b")

    @unittest.skipIf(CLOCK_URL, "the chip's web server closes the connection instead (see the spec)")
    def test_a_body_that_stops_arriving_gets_an_answer(self):
        with socket.create_connection((self.host, self.port), timeout=15) as s:
            s.sendall(b"POST /api/brightness HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
                      b"Content-Length: 30\r\n\r\n{\"val")
            answer = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                answer += chunk
        self.assertTrue(answer.startswith(b"HTTP/1.1 400"), answer[:60])
        self.assertIn(b'"bad_json"', answer)


if __name__ == "__main__":
    unittest.main()


@unittest.skipIf(CLOCK_URL, "starts its own simulator with no network")
@unittest.skipUnless(os.path.exists(BINARY), "build the simulator first: pio run -e sim")
class SetupModeTest(unittest.TestCase):
    """A clock with no network: the wizard's calls, as the page makes them."""

    def setUp(self):
        self.port = free_port()
        self.process = subprocess.Popen([BINARY, str(self.port), "--setup"], stdout=subprocess.PIPE)
        self.process.stdout.readline()

    def tearDown(self):
        self.process.terminate()
        self.process.wait(5)
        self.process.stdout.close()

    def call(self, path, body=None):
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}",
                                     data=None if body is None else json.dumps(body).encode(),
                                     headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=10) as r:
            return json.loads(r.read())

    def test_setup_joins_a_network_and_closes(self):
        self.assertEqual(self.call("/api/info")["mode"], "setup")
        self.assertEqual(self.call("/api/wifi", {"ssid": "Pracownia", "password": "pracownia1"}), {"ok": True})
        deadline = time.time() + 20
        while self.call("/api/wifi/state")["state"] == "connecting" and time.time() < deadline:
            time.sleep(0.3)
        self.assertEqual(self.call("/api/wifi/state")["state"], "connected")
        self.assertEqual(self.call("/api/info")["mode"], "setup")  # the phone is still on it
        self.assertEqual(self.call("/api/setup/finish", {}), {"ok": True})
        deadline = time.time() + 6
        while self.call("/api/info")["mode"] == "setup" and time.time() < deadline:
            time.sleep(0.3)
        self.assertEqual(self.call("/api/info")["mode"], "normal")
