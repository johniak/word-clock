/*
 * Mock of the clock's JSON API. The real ESP32 and Raspberry Pi backends will
 * answer the same calls; app.js only talks to window.api.
 *
 *   GET  /api/info        -> device identity and capabilities
 *   GET  /api/status      -> wifi, time zone, brightness, uptime
 *   GET  /api/wifi/scan   -> visible networks
 *   POST /api/wifi        -> { ssid, password }
 *   POST /api/timezone    -> { name, posix }
 *   POST /api/brightness  -> { value }
 *   POST /api/test        -> { name: "leds" | "words" | "gif" | "resume" }
 */
(function () {
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const bootedAt = Date.now() - (3 * 86400 + 4 * 3600 + 17 * 60) * 1000;

  const state = {
    platform: "esp32",
    mode: "normal",
    wifi: { ssid: "Kowalscy-5G", ip: "192.168.1.42", rssi: -58 },
    timezone: { name: "Europe/Warsaw" },
    brightness: 60,
  };

  const PLATFORMS = {
    esp32: {
      label: "ESP32 DevKit v1",
      hostname: "wordclock-3fa2",
      apSsid: "WordClock-3FA2",
      capabilities: ["wifi", "captive_portal", "timezone", "brightness", "tests", "reset_button"],
    },
    rpi: {
      label: "Raspberry Pi Zero 2 W",
      hostname: "wordclock-pi",
      apSsid: "WordClock-Pi",
      capabilities: ["wifi", "captive_portal", "timezone", "brightness", "tests"],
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

  window.api = {
    async info() {
      await wait(120);
      const p = PLATFORMS[state.platform];
      return { platform: state.platform, board: p.label, hostname: p.hostname, ap_ssid: p.apSsid, version: "1.4.0", capabilities: p.capabilities, mode: state.mode };
    },
    async status() {
      await wait(80);
      return {
        wifi: { ...state.wifi },
        timezone: { ...state.timezone },
        brightness: state.brightness,
        uptime: Math.floor((Date.now() - bootedAt) / 1000),
      };
    },
    async scan() {
      await wait(1600);
      return NETWORKS.map((n) => ({ ...n, rssi: n.rssi + Math.round(Math.random() * 6 - 3) }));
    },
    async saveWifi({ ssid, password, secure }) {
      await wait(1800);
      if (secure && (!password || password.length < 8)) {
        const e = new Error("wrong_password");
        e.ssid = ssid;
        throw e;
      }
      state.wifi = { ssid, ip: "192.168.1." + (20 + Math.floor(Math.random() * 200)), rssi: -55 };
      return { ok: true, ip: state.wifi.ip };
    },
    async saveTimezone({ name }) {
      await wait(400);
      state.timezone = { name };
      return { ok: true };
    },
    async setBrightness(value) {
      await wait(150);
      state.brightness = value;
      return { ok: true };
    },
    async test(name) {
      await wait(60);
      return { ok: true, name };
    },

    // Prototype-only hooks
    _proto: {
      setPlatform(p) { state.platform = p; },
      setMode(m) { state.mode = m; },
    },
  };
})();
