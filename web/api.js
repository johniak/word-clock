/*
 * window.api: the clock's JSON API. Same calls on ESP32 and Raspberry Pi.
 * Spec: docs/superpowers/specs/2026-11-28-web-interface-design.md
 *
 * Opened from a file (file://) or with ?mock in the address, the page uses api-mock.js instead,
 * so it can be designed and tried without a clock.
 */
(function () {
  "use strict";

  class ApiError extends Error {
    constructor(status, code, message) {
      super(message);
      this.status = status;
      this.code = code;
    }
  }
  window.ApiError = ApiError;

  const TIMEOUT_MS = 5000; // a clock that left the network makes fetch hang instead of failing

  async function call(method, path, body) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), TIMEOUT_MS);
    const opts = { method, headers: {}, signal: controller.signal };
    if (body !== undefined) {
      opts.headers["Content-Type"] = "application/json";
      opts.body = JSON.stringify(body);
    }
    let res;
    let data = null;
    try {
      res = await fetch(path, opts);
      try {
        data = await res.json();
      } catch (e) {
        if (controller.signal.aborted) throw e;  // timed out while reading; otherwise the body is not JSON
      }
    } catch (e) {
      throw new ApiError(0, "offline", "The clock isn't answering. Check that this device is on the same network as the clock.");
    } finally {
      clearTimeout(timer);
    }
    if (res.ok && data === null) {
      throw new ApiError(res.status, "bad_answer", "The clock sent an answer this page can't read. Reload the page.");
    }
    if (!res.ok) {
      throw new ApiError(res.status, (data && data.error) || "http_" + res.status, (data && data.message) || `The clock answered with an error (${res.status}).`);
    }
    return data;
  }

  const real = {
    mock: false,
    ready: Promise.resolve(),
    info: () => call("GET", "/api/info"),
    status: () => call("GET", "/api/status"),
    scan: (refresh) => call("GET", "/api/wifi/scan" + (refresh ? "?refresh=1" : "")),
    saveWifi: ({ ssid, password }) => call("POST", "/api/wifi", { ssid, password: password || "" }),
    wifiState: () => call("GET", "/api/wifi/state"),
    saveTimezone: ({ name, posix }) => call("POST", "/api/timezone", { name, posix }),
    setBrightness: (value) => call("POST", "/api/brightness", { value }),
    test: (name) => call("POST", "/api/test", { name }),
    finishSetup: () => call("POST", "/api/setup/finish", {}),
  };

  const useMock = location.protocol === "file:" || new URLSearchParams(location.search).has("mock");
  if (!useMock) {
    window.api = real;
    return;
  }
  // api-mock.js replaces window.api when it loads
  window.api = {
    ready: new Promise((resolve, reject) => {
      const s = document.createElement("script");
      s.src = "api-mock.js";
      s.onload = () => resolve();
      s.onerror = () => reject(new Error("api-mock.js missing"));
      document.head.appendChild(s);
    }),
  };
})();
