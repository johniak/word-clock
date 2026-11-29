/*
 * Pretend clock for designing the page without hardware. Loaded by api.js when the page is
 * opened from a file or with ?mock. Same calls as the real API, with made-up answers.
 */
(function () {
  "use strict";
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const bootedAt = Date.now() - (3 * 86400 + 4 * 3600 + 17 * 60) * 1000;
  const FIRMWARE_COLORS = ["#ff0000", "#00ff00", "#0000ff", "#ffff00", "#ff00ff", "#00ffff", "#ffffff", "#a52a2a"];
  const pick = () => FIRMWARE_COLORS[Math.floor(Math.random() * FIRMWARE_COLORS.length)];

  const PLATFORMS = {
    esp32: {
      board: "ESP32 DevKit v1", hostname: "wordclock-3fa2", ap_ssid: "WordClock-3FA2",
      capabilities: ["wifi", "captive_portal", "timezone", "brightness", "tests", "reset_button"],
    },
    rpi: {
      board: "Raspberry Pi Zero 2 W", hostname: "wordclock-pi", ap_ssid: "WordClock-Pi",
      capabilities: ["wifi", "timezone", "brightness", "tests"],
    },
  };

  const NETWORKS = [
    { ssid: "Kowalscy-5G", rssi: -52, secure: true },
    { ssid: "Kowalscy", rssi: -61, secure: true },
    { ssid: "UPC2491773", rssi: -70, secure: true },
    { ssid: "Pracownia", rssi: -74, secure: true },
    { ssid: "FreeCafe", rssi: -81, secure: false },
    { ssid: "DIRECT-HP-LaserJet", rssi: -86, secure: true },
  ];
  const TEST_MS = { leds: 4400, words: 10500, gif: 4000 };

  const state = {
    platform: "esp32",
    mode: "normal",
    wifi: { ssid: "Kowalscy-5G", ip: "192.168.1.42", rssi: -58 },
    wifiState: { state: "idle", ssid: null, ip: null },
    timezone: { name: "Europe/Warsaw", posix: "CET-1CEST,M3.5.0,M10.5.0/3" },
    brightness: 60,
    scanDoneAt: 0,
    face: { key: "", items: [] },
    test: null,
    testTimer: null,
  };

  // The real clock computes its own face; here we borrow the page's word rules (window.WC from app.js).
  function face() {
    const t = window.WC.clockIn(state.timezone.name);
    const words = window.WC.wordsFor(t.h, t.m);
    const key = words.join();
    if (key !== state.face.key) state.face = { key, items: words.map((w) => ({ word: w, color: pick() })) };
    return { time: `${String(t.h).padStart(2, "0")}:${String(t.m).padStart(2, "0")}`, items: state.face.items };
  }

  function fail(status, error, message) {
    const e = new window.ApiError(status, error, message);
    return Promise.reject(e);
  }

  window.api = {
    mock: true,
    ready: Promise.resolve(),
    async info() {
      await wait(120);
      return { platform: state.platform, version: "1.0.0", mode: state.mode, ...PLATFORMS[state.platform] };
    },
    async status() {
      await wait(80);
      const f = face();
      return {
        wifi: { ...state.wifi },
        timezone: { ...state.timezone },
        brightness: state.brightness,
        uptime: Math.floor((Date.now() - bootedAt) / 1000),
        time: f.time,
        face: f.items.map((i) => ({ ...i })),
        test: state.test,
      };
    },
    async scan(refresh) {
      await wait(60);
      if (refresh || !state.scanDoneAt) state.scanDoneAt = Date.now() + 1600;
      if (Date.now() < state.scanDoneAt) return { status: "scanning" };
      return { status: "done", networks: NETWORKS.map((n) => ({ ...n, rssi: n.rssi + Math.round(Math.random() * 6 - 3) })) };
    },
    async saveWifi({ ssid, password }) {
      await wait(150);
      if (!ssid) return fail(400, "bad_value", "Enter the network name.");
      if (password && (password.length < 8 || password.length > 63)) return fail(400, "bad_value", "The password must be empty (open network) or 8 to 63 characters.");
      if (state.wifiState.state === "connecting") return fail(409, "busy", "The clock is still trying the last network. Wait a moment.");
      state.wifiState = { state: "connecting", ssid, ip: null };
      const known = NETWORKS.find((n) => n.ssid === ssid);
      const needsPw = known ? known.secure : !!password;
      setTimeout(() => {
        if (needsPw && ((password || "").length < 8 || password.includes("wrong"))) {
          state.wifiState = { state: "failed", ssid, ip: null };
          return;
        }
        const ip = "192.168.1." + (20 + Math.floor(Math.random() * 200));
        state.wifi = { ssid, ip, rssi: -55 };
        state.wifiState = { state: "connected", ssid, ip };
      }, 1800);
      return { ok: true };
    },
    async wifiState() {
      await wait(60);
      return { ...state.wifiState };
    },
    async saveTimezone({ name, posix }) {
      await wait(300);
      if (!window.TIMEZONES.some((z) => z[1] === name)) return fail(400, "bad_timezone", `${name} is not a time zone this clock knows.`);
      state.timezone = { name, posix };
      state.face.key = "";
      return { ok: true };
    },
    async setBrightness(value) {
      await wait(120);
      if (!Number.isInteger(value) || value < 5 || value > 100) return fail(400, "bad_value", "Brightness must be a whole number from 5 to 100.");
      state.brightness = value;
      return { ok: true };
    },
    async test(name) {
      await wait(60);
      clearTimeout(state.testTimer);
      if (name === "resume") { state.test = null; return { ok: true }; }
      if (!TEST_MS[name]) return fail(400, "bad_test", "Pick leds, words, gif or resume.");
      state.test = name;
      state.testTimer = setTimeout(() => { state.test = null; }, TEST_MS[name]);
      return { ok: true };
    },
    async finishSetup() {
      await wait(100);
      state.mode = "normal";
      return { ok: true };
    },

    // Prototype switcher only
    _proto: {
      setPlatform(p) { state.platform = p; },
      setMode(m) { state.mode = m; },
    },
  };
})();
