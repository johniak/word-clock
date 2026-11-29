"""What the clock changes on the Raspberry Pi itself: Wi-Fi (nmcli) and the time zone (timedatectl).

NmcliSystem is used on the device. FakeSystem stands in for it during development and tests.
"""
from __future__ import annotations

import os
import re
import socket
import subprocess
import threading
import time
import traceback

ZONEINFO = "/usr/share/zoneinfo"
_ZONE_NAME = re.compile(r"^[A-Za-z][A-Za-z0-9_+\-]*(/[A-Za-z0-9_+\-]+)*$")


def is_valid_timezone(name: str) -> bool:
    return bool(name) and bool(_ZONE_NAME.match(name)) and os.path.isfile(os.path.join(ZONEINFO, name))


def _split_terse(line: str) -> list[str]:
    """Split one line of `nmcli -t` output, where ':' and '\\' inside values are escaped with '\\'."""
    fields, cur, i = [], [], 0
    while i < len(line):
        ch = line[i]
        if ch == "\\" and i + 1 < len(line):
            cur.append(line[i + 1])
            i += 2
            continue
        if ch == ":":
            fields.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
        i += 1
    fields.append("".join(cur))
    return fields


def parse_nmcli_scan(text: str) -> list[dict]:
    """Parse `nmcli -t -f SSID,SIGNAL,SECURITY dev wifi list`. Strongest entry per SSID, hidden ones dropped."""
    best: dict[str, dict] = {}
    for line in text.splitlines():
        if not line.strip():
            continue
        parts = _split_terse(line)
        if len(parts) < 3:
            continue
        ssid, signal, security = parts[0], parts[1], parts[2]
        if not ssid:
            continue
        try:
            rssi = int(signal) // 2 - 100  # nmcli reports 0-100 %
        except ValueError:
            continue
        net = {"ssid": ssid, "rssi": rssi, "secure": security not in ("", "--")}
        if ssid not in best or rssi > best[ssid]["rssi"]:
            best[ssid] = net
    return list(best.values())


class WifiBusy(Exception):
    """A Wi-Fi change is already in progress."""


def _local_ip() -> str | None:
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            s.connect(("10.255.255.255", 1))  # no packet is sent; this only picks the outgoing interface
            return s.getsockname()[0]
        finally:
            s.close()
    except OSError:
        return None


class System:
    """Interface. Scans and connects run in background threads; the rest may run a short command."""

    def __init__(self):
        self._lock = threading.Lock()
        self._scan: list[dict] | None = []
        self._scan_done_at = time.monotonic()
        self._state = {"state": "idle", "ssid": None, "ip": None}

    def hostname(self) -> str:
        return socket.gethostname().split(".")[0]

    def scan_result(self) -> list[dict] | None:
        with self._lock:
            return None if self._scan is None else list(self._scan)

    def scan_done_at(self) -> float:
        """time.monotonic() when the last scan finished."""
        with self._lock:
            return self._scan_done_at

    def wifi_state(self) -> dict:
        with self._lock:
            return dict(self._state)

    def start_scan(self):
        with self._lock:
            if self._scan is None:
                return
            self._scan = None
        threading.Thread(target=self._scan_safely, daemon=True).start()

    def connect_wifi(self, ssid: str, password: str):
        """Raises WifiBusy while an earlier change is still running: two attempts would undo each other."""
        with self._lock:
            if self._state["state"] == "connecting":
                raise WifiBusy()
            self._state = {"state": "connecting", "ssid": ssid, "ip": None}
        threading.Thread(target=self._connect_safely, args=(ssid, password), daemon=True).start()

    def _scan_safely(self):
        try:
            self._do_scan()
        except Exception:
            traceback.print_exc()
            self._set_scan([])

    def _connect_safely(self, ssid, password):
        try:
            self._do_connect(ssid, password)
        except Exception:
            traceback.print_exc()
            self._set_state("failed", ssid)

    def _set_scan(self, nets):
        with self._lock:
            self._scan = sorted(nets, key=lambda n: -n["rssi"])
            self._scan_done_at = time.monotonic()

    def _set_state(self, state, ssid, ip=None):
        with self._lock:
            self._state = {"state": state, "ssid": ssid, "ip": ip}

    # Implemented by subclasses
    def wifi_status(self) -> dict:
        raise NotImplementedError

    def timezone(self) -> str:
        raise NotImplementedError

    def set_timezone(self, name: str):
        raise NotImplementedError

    def _do_scan(self):
        raise NotImplementedError

    def _do_connect(self, ssid, password):
        raise NotImplementedError


class NmcliSystem(System):
    """Raspberry Pi OS Bookworm: NetworkManager and systemd. The service runs as root."""

    # Each open page asks for the status every 5 s. The Wi-Fi signal may lag a little; the time zone
    # only changes through set_timezone, which clears it.
    CACHE_SECONDS = {"wifi": 15, "timezone": 600}
    CONNECT_WAIT = 30   # seconds nmcli tries the new network
    FALLBACK_WAIT = 20  # seconds nmcli tries to get back on the previous one
    DHCP_SETTLE = 2     # seconds to wait for an address after joining

    def __init__(self):
        super().__init__()
        self._cache: dict[str, tuple[float, object]] = {}

    def _cached(self, key, fn):
        hit = self._cache.get(key)
        if hit and time.monotonic() - hit[0] < self.CACHE_SECONDS[key]:
            return hit[1]
        value = fn()
        self._cache[key] = (time.monotonic(), value)
        return value

    def _run(self, *args, timeout=40) -> subprocess.CompletedProcess:
        return subprocess.run(list(args), capture_output=True, text=True, timeout=timeout)

    def wifi_status(self) -> dict:
        return dict(self._cached("wifi", self._read_wifi_status))

    def _read_wifi_status(self) -> dict:
        ssid, rssi = None, None
        try:
            # --rescan no: reading the status must never start a scan (it briefly disturbs the radio)
            out = self._run("nmcli", "-t", "-f", "ACTIVE,SSID,SIGNAL", "dev", "wifi", "list", "--rescan", "no",
                            timeout=10).stdout
            for line in out.splitlines():
                parts = _split_terse(line)
                if len(parts) >= 3 and parts[0] == "yes":
                    ssid = parts[1]
                    rssi = int(parts[2]) // 2 - 100 if parts[2].isdigit() else None
                    break
        except (OSError, subprocess.SubprocessError):
            pass
        return {"ssid": ssid, "ip": _local_ip(), "rssi": rssi}

    def _do_scan(self):
        try:
            out = self._run("nmcli", "-t", "-f", "SSID,SIGNAL,SECURITY", "dev", "wifi", "list", "--rescan", "yes").stdout
            self._set_scan(parse_nmcli_scan(out))
        except (OSError, subprocess.SubprocessError):
            self._set_scan([])

    def _active_wifi_connection(self) -> str | None:
        try:
            out = self._run("nmcli", "-t", "-f", "NAME,TYPE", "con", "show", "--active", timeout=10).stdout
        except (OSError, subprocess.SubprocessError):
            return None
        for line in out.splitlines():
            parts = _split_terse(line)
            if len(parts) >= 2 and parts[1] == "802-11-wireless":
                return parts[0]
        return None

    def _do_connect(self, ssid, password):
        previous = self._active_wifi_connection()
        cmd = ["nmcli", "--wait", str(self.CONNECT_WAIT), "dev", "wifi", "connect", ssid]
        if password:
            cmd += ["password", password]
        try:
            ok = self._run(*cmd, timeout=self.CONNECT_WAIT + 5).returncode == 0
        except (OSError, subprocess.SubprocessError):
            ok = False
        if ok:
            time.sleep(self.DHCP_SETTLE)
            self._cache.pop("wifi", None)
            self._set_state("connected", ssid, _local_ip())
            return
        if previous:
            try:
                self._run("nmcli", "--wait", str(self.FALLBACK_WAIT), "con", "up", "id", previous,
                          timeout=self.FALLBACK_WAIT + 5)
            except (OSError, subprocess.SubprocessError):
                pass
        self._cache.pop("wifi", None)
        self._set_state("failed", ssid)

    def timezone(self) -> str:
        return self._cached("timezone", self._read_timezone)

    def _read_timezone(self) -> str:
        try:
            out = self._run("timedatectl", "show", "-p", "Timezone", "--value", timeout=10).stdout.strip()
            if out:
                return out
        except (OSError, subprocess.SubprocessError):
            pass
        return "UTC"

    def set_timezone(self, name: str):
        if not is_valid_timezone(name):
            raise ValueError(name)
        result = self._run("timedatectl", "set-timezone", name, timeout=15)
        if result.returncode != 0:
            raise RuntimeError(result.stderr.strip() or "timedatectl failed")
        time.tzset()  # this process picks up the new /etc/localtime
        self._cache.pop("timezone", None)


class FakeSystem(System):
    """For development on a computer and for tests. Passwords shorter than 8 characters, or containing "wrong", are rejected."""

    NETWORKS = [
        {"ssid": "Kowalscy-5G", "rssi": -52, "secure": True},
        {"ssid": "Kowalscy", "rssi": -61, "secure": True},
        {"ssid": "UPC2491773", "rssi": -70, "secure": True},
        {"ssid": "Pracownia", "rssi": -74, "secure": True},
        {"ssid": "FreeCafe", "rssi": -81, "secure": False},
    ]

    def __init__(self, delay: float = 1.5, timezone: str = "Europe/Warsaw", apply_tz: bool = False):
        super().__init__()
        self.delay = delay
        self.apply_tz = apply_tz
        self._tz = timezone
        self._wifi = {"ssid": "Kowalscy-5G", "ip": "192.168.1.42", "rssi": -58}
        if apply_tz:
            self._apply(timezone)

    def hostname(self) -> str:
        return "wordclock-dev"

    def wifi_status(self) -> dict:
        with self._lock:
            return dict(self._wifi)

    def _do_scan(self):
        time.sleep(self.delay)
        self._set_scan([dict(n) for n in self.NETWORKS])

    def _do_connect(self, ssid, password):
        time.sleep(self.delay)
        known = next((n for n in self.NETWORKS if n["ssid"] == ssid), None)
        needs_password = known["secure"] if known else bool(password)
        if needs_password and (len(password or "") < 8 or "wrong" in password):
            self._set_state("failed", ssid)
            return
        with self._lock:
            self._wifi = {"ssid": ssid, "ip": "192.168.1.77", "rssi": -55}
        self._set_state("connected", ssid, "192.168.1.77")

    def timezone(self) -> str:
        return self._tz

    def set_timezone(self, name: str):
        if not is_valid_timezone(name):
            raise ValueError(name)
        self._tz = name
        if self.apply_tz:
            self._apply(name)

    @staticmethod
    def _apply(name):
        os.environ["TZ"] = name
        time.tzset()
