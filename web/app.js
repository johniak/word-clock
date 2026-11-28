/* Word Clock web interface. Vanilla JS, no build step. Talks only to window.api. */
(function () {
  "use strict";

  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => Array.from(el.querySelectorAll(s));
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* ------------------------------------------------------------------ */
  /* Face layout: same letters and words as the device                    */
  /* ------------------------------------------------------------------ */

  const ROWS = [
    "ITLISASTHPMA",
    "ACFIFTEENDCO",
    "TWENTYFIVEXW",
    "THIRTYXTENXW",
    "MINUTESETOUR",
    "PASTORUFOURT",
    "SEVENXTWELVE",
    "NINEFIVECTWO",
    "EIGHTFELEVEN",
    "SIXTHREEONEG",
    "TENSEZOCLOCK",
  ];
  const W = 12, H = 11;

  // word id -> [row, col, length, spoken]
  const WORDS = {
    IT: [0, 0, 2, "it"], IS: [0, 3, 2, "is"],
    FIFTEEN: [1, 2, 7, "fifteen"],
    TWENTY: [2, 0, 6, "twenty"], TWENTYFIVE: [2, 0, 10, "twenty five"], FIVE: [2, 6, 4, "five"],
    THIRTY: [3, 0, 6, "thirty"], TEN: [3, 7, 3, "ten"],
    MINUTES: [4, 0, 7, "minutes"],
    PAST: [5, 0, 4, "past"], TO: [5, 3, 2, "to"], HOUR_4: [5, 7, 4, "four"],
    HOUR_7: [6, 0, 5, "seven"], HOUR_12: [6, 6, 6, "twelve"],
    HOUR_9: [7, 0, 4, "nine"], HOUR_5: [7, 4, 4, "five"], HOUR_2: [7, 9, 3, "two"],
    HOUR_8: [8, 0, 5, "eight"], HOUR_11: [8, 6, 6, "eleven"],
    HOUR_6: [9, 0, 3, "six"], HOUR_3: [9, 3, 5, "three"], HOUR_1: [9, 8, 3, "one"],
    HOUR_10: [10, 0, 3, "ten"], OCLOCK: [10, 6, 6, "o'clock"],
  };

  // The firmware's COLORS table, as CSS variables
  const COLORS = ["--led-red", "--led-green", "--led-blue", "--led-yellow", "--led-magenta", "--led-cyan", "--led-white", "--led-brown"];
  const randomColor = () => `var(${COLORS[Math.floor(Math.random() * COLORS.length)]})`;

  // LED strip index for a cell. The strip snakes up from the bottom-right corner.
  function ledIndex(r, c) {
    const b = H - 1 - r;
    return b * W + (b % 2 === 0 ? W - 1 - c : c);
  }

  // Same rules as WordClock::displayTime() on the device
  function minutesWord(m) {
    if (m < 5) return "OCLOCK";
    if (m < 10) return "FIVE";
    if (m < 15) return "TEN";
    if (m < 20) return "FIFTEEN";
    if (m < 25) return "TWENTY";
    if (m < 30) return "TWENTYFIVE";
    if (m < 35) return "THIRTY";
    if (m < 40) return "TWENTYFIVE";
    if (m < 45) return "TWENTY";
    if (m < 50) return "FIFTEEN";
    if (m < 55) return "TEN";
    return "FIVE";
  }
  function wordsFor(h24, m) {
    let hour = h24 % 12 || 12;
    const out = ["IT", "IS"];
    if (m < 5) out.push("OCLOCK");
    else if (m < 35) out.push(minutesWord(m), "MINUTES", "PAST");
    else { out.push(minutesWord(m), "MINUTES", "TO"); hour = (hour % 12) + 1; }
    out.push("HOUR_" + hour);
    return out;
  }
  // Order the words the way you read them on the face
  const readingOrder = (ids) => ids.slice().sort((a, b) => WORDS[a][0] - WORDS[b][0] || WORDS[a][1] - WORDS[b][1]);
  const sentence = (ids) => {
    const s = readingOrder(ids).map((id) => WORDS[id][3]).join(" ");
    return s.charAt(0).toUpperCase() + s.slice(1);
  };

  /* ------------------------------------------------------------------ */
  /* Face rendering                                                       */
  /* ------------------------------------------------------------------ */

  const grid = $("#grid");
  const cells = [];       // cells[r][c]
  const byLed = [];       // byLed[ledIndex] = cell
  ROWS.forEach((row, r) => {
    cells[r] = [];
    [...row].forEach((ch, c) => {
      const s = document.createElement("span");
      s.className = "cell";
      s.textContent = ch;
      s.setAttribute("aria-hidden", "true");
      grid.appendChild(s);
      cells[r][c] = s;
      byLed[ledIndex(r, c)] = s;
    });
  });

  function clearFace() {
    for (const s of grid.children) { s.classList.remove("on"); s.style.removeProperty("--c"); }
  }
  function lightWord(id, color) {
    const [r, c, len] = WORDS[id];
    for (let i = 0; i < len; i++) {
      cells[r][c + i].classList.add("on");
      cells[r][c + i].style.setProperty("--c", color);
    }
  }

  /* ------------------------------------------------------------------ */
  /* Time zones                                                           */
  /* ------------------------------------------------------------------ */

  const CITIES = [
    ["Warsaw", "Europe/Warsaw"], ["Berlin", "Europe/Berlin"], ["Amsterdam", "Europe/Amsterdam"],
    ["Prague", "Europe/Prague"], ["Vienna", "Europe/Vienna"], ["Paris", "Europe/Paris"],
    ["Madrid", "Europe/Madrid"], ["Rome", "Europe/Rome"], ["Stockholm", "Europe/Stockholm"],
    ["Oslo", "Europe/Oslo"], ["Copenhagen", "Europe/Copenhagen"], ["London", "Europe/London"],
    ["Dublin", "Europe/Dublin"], ["Lisbon", "Europe/Lisbon"], ["Helsinki", "Europe/Helsinki"],
    ["Vilnius", "Europe/Vilnius"], ["Kyiv", "Europe/Kyiv"], ["Athens", "Europe/Athens"],
    ["Bucharest", "Europe/Bucharest"], ["Istanbul", "Europe/Istanbul"], ["Reykjavik", "Atlantic/Reykjavik"],
    ["New York", "America/New_York"], ["Chicago", "America/Chicago"], ["Denver", "America/Denver"],
    ["Phoenix", "America/Phoenix"], ["Los Angeles", "America/Los_Angeles"], ["Toronto", "America/Toronto"],
    ["Mexico City", "America/Mexico_City"], ["São Paulo", "America/Sao_Paulo"], ["Buenos Aires", "America/Argentina/Buenos_Aires"],
    ["Dubai", "Asia/Dubai"], ["Kolkata", "Asia/Kolkata"], ["Bangkok", "Asia/Bangkok"],
    ["Singapore", "Asia/Singapore"], ["Hong Kong", "Asia/Hong_Kong"], ["Shanghai", "Asia/Shanghai"],
    ["Tokyo", "Asia/Tokyo"], ["Seoul", "Asia/Seoul"], ["Sydney", "Australia/Sydney"],
    ["Brisbane", "Australia/Brisbane"], ["Auckland", "Pacific/Auckland"], ["Johannesburg", "Africa/Johannesburg"],
    ["Cairo", "Africa/Cairo"], ["Nairobi", "Africa/Nairobi"], ["UTC", "UTC"],
  ];
  const cityOf = (tz) => (CITIES.find((c) => c[1] === tz) || [tz.split("/").pop().replace(/_/g, " ")])[0];

  function clockIn(tz, date = new Date()) {
    const parts = new Intl.DateTimeFormat("en-GB", { timeZone: tz, hour: "numeric", minute: "numeric", hourCycle: "h23" }).formatToParts(date);
    const get = (t) => +parts.find((p) => p.type === t).value;
    return { h: get("hour"), m: get("minute") };
  }
  const hhmm = ({ h, m }) => `${h}:${String(m).padStart(2, "0")}`;

  // Offset in minutes from UTC
  function offsetOf(tz, date = new Date()) {
    const s = new Intl.DateTimeFormat("en-US", { timeZone: tz, timeZoneName: "longOffset" }).formatToParts(date).find((p) => p.type === "timeZoneName").value;
    const m = s.match(/GMT([+-])(\d{2}):(\d{2})/);
    return m ? (m[1] === "-" ? -1 : 1) * (+m[2] * 60 + +m[3]) : 0;
  }
  const fmtOffset = (min) => {
    const sign = min < 0 ? "−" : "+";
    const a = Math.abs(min);
    return `UTC${sign}${Math.floor(a / 60)}${a % 60 ? ":" + String(a % 60).padStart(2, "0") : ""}`;
  };

  // The next daylight-saving change within a year, found day by day
  function nextChange(tz) {
    const now = Date.now();
    const day = 86400000;
    const start = offsetOf(tz, new Date(now));
    for (let d = 1; d <= 400; d++) {
      const t = new Date(now + d * day);
      const o = offsetOf(tz, t);
      if (o !== start) return { date: t, forward: o > start };
    }
    return null;
  }

  /* ------------------------------------------------------------------ */
  /* App state                                                            */
  /* ------------------------------------------------------------------ */

  const app = {
    info: null,
    status: null,
    tz: "Europe/Warsaw",
    key: "",              // words currently shown, to keep colours steady
    colors: {},
    testing: null,         // { name, cancelled }
    booted: false,
  };

  const readout = $("#readout");
  const resumeBtn = $("#resume");

  async function showTime({ animate = false } = {}) {
    if (app.testing || app.info?.mode === "setup") return;
    const t = clockIn(app.tz);
    const ids = wordsFor(t.h, t.m);
    const key = ids.join();
    grid.setAttribute("aria-label", sentence(ids));
    readout.innerHTML = `<strong>${hhmm(t)}</strong> in ${cityOf(app.tz)}`;
    if (key === app.key && !animate) return;
    if (key !== app.key) { app.colors = {}; ids.forEach((id) => (app.colors[id] = randomColor())); }
    app.key = key;
    clearFace();
    if (animate && !reducedMotion) {
      for (const id of readingOrder(ids)) {
        if (app.testing) return;
        lightWord(id, app.colors[id]);
        await wait(160);
      }
    } else {
      ids.forEach((id) => lightWord(id, app.colors[id]));
    }
  }

  setInterval(() => showTime(), 1000);

  /* ------------------------------------------------------------------ */
  /* Toast                                                                */
  /* ------------------------------------------------------------------ */

  const toastEl = $("#toast");
  let toastTimer;
  function toast(msg, bad = false) {
    toastEl.textContent = msg;
    toastEl.classList.toggle("bad", bad);
    toastEl.classList.add("show");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => toastEl.classList.remove("show"), 2600);
  }

  /* ------------------------------------------------------------------ */
  /* Brightness                                                           */
  /* ------------------------------------------------------------------ */

  const slider = $("#brightness");
  const sliderOut = $("#brightness-value");
  let saveBrightnessTimer;
  function applyBrightness(v) {
    document.documentElement.style.setProperty("--level", (0.25 + 0.75 * (v / 100)).toFixed(3));
    slider.style.setProperty("--fill", ((v - 5) / 95) * 100 + "%");
    sliderOut.textContent = v + "%";
  }
  slider.addEventListener("input", () => {
    applyBrightness(+slider.value);
    clearTimeout(saveBrightnessTimer);
    saveBrightnessTimer = setTimeout(async () => {
      await api.setBrightness(+slider.value);
      toast("Brightness saved");
    }, 600);
  });

  /* ------------------------------------------------------------------ */
  /* Tests                                                                */
  /* ------------------------------------------------------------------ */

  const HEART_BIG = [
    "............",
    "..##....##..",
    ".####..####.",
    "############",
    "############",
    "############",
    ".##########.",
    "..########..",
    "...######...",
    "....####....",
    ".....##.....",
  ];
  const HEART_SMALL = [
    "............",
    "............",
    "...##..##...",
    "..########..",
    "..########..",
    "..########..",
    "...######...",
    "....####....",
    ".....##.....",
    "............",
    "............",
  ];
  function drawBitmap(rows) {
    clearFace();
    rows.forEach((row, r) => [...row].forEach((ch, c) => {
      if (ch !== "#") return;
      const edge = rows[r - 1]?.[c] !== "#" || rows[r + 1]?.[c] !== "#" || row[c - 1] !== "#" || row[c + 1] !== "#";
      cells[r][c].classList.add("on");
      cells[r][c].style.setProperty("--c", edge ? "var(--led-magenta)" : "var(--led-red)");
    }));
  }

  const TEST_LABEL = { leds: "Testing every LED", words: "Testing every word", gif: "Playing the hourly animation" };

  const TESTS = {
    async leds(t) {
      const seq = ["var(--led-red)", "var(--led-green)", "var(--led-blue)"];
      clearFace();
      for (let i = 0; i < W * H; i++) {
        if (t.cancelled) return;
        const s = byLed[i];
        s.classList.add("on");
        s.style.setProperty("--c", seq[Math.floor(i / 12) % 3]);
        setTimeout(() => { if (!t.cancelled) s.classList.remove("on"); }, 260);
        await wait(reducedMotion ? 2 : 16);
      }
      for (const c of ["var(--led-red)", "var(--led-green)", "var(--led-blue)", "var(--led-white)"]) {
        if (t.cancelled) return;
        byLed.forEach((s) => { s.classList.add("on"); s.style.setProperty("--c", c); });
        await wait(550);
      }
    },
    async words(t) {
      const ids = readingOrder(Object.keys(WORDS));
      for (const id of ids) {
        if (t.cancelled) return;
        clearFace();
        lightWord(id, randomColor());
        readout.textContent = `${TEST_LABEL.words}: ${WORDS[id][3]}`;
        await wait(420);
      }
    },
    async gif(t) {
      const end = Date.now() + 4000;  // the device plays it for 4 s
      let big = true;
      while (Date.now() < end) {
        if (t.cancelled) return;
        drawBitmap(big ? HEART_BIG : HEART_SMALL);
        big = !big;
        await wait(big ? 520 : 300);
      }
    },
  };

  async function runTest(name, btn) {
    if (app.testing) app.testing.cancelled = true;
    const t = { name, cancelled: false };
    app.testing = t;
    $$(".btn.test").forEach((b) => b.classList.toggle("running", b === btn));
    readout.textContent = TEST_LABEL[name];
    resumeBtn.hidden = false;
    await api.test(name);
    await TESTS[name](t);
    if (app.testing === t) endTest();
  }
  function endTest() {
    if (app.testing) app.testing.cancelled = true;
    app.testing = null;
    $$(".btn.test").forEach((b) => b.classList.remove("running"));
    resumeBtn.hidden = true;
    app.key = "";
    showTime();
  }
  $$(".btn.test").forEach((b) => b.addEventListener("click", () => runTest(b.dataset.test, b)));
  resumeBtn.addEventListener("click", async () => { await api.test("resume"); endTest(); });

  /* ------------------------------------------------------------------ */
  /* Dialogs                                                              */
  /* ------------------------------------------------------------------ */

  function openDialog(d) {
    d.showModal();
    d.dispatchEvent(new Event("opened"));
  }
  function closeDialog(d) {
    if (!d.open || d.classList.contains("closing")) return;
    d.classList.add("closing");
    d.addEventListener("animationend", () => { d.classList.remove("closing"); d.close(); }, { once: true });
  }
  $$("[data-open]").forEach((b) => b.addEventListener("click", () => openDialog($("#" + b.dataset.open))));
  $$("dialog").forEach((d) => {
    d.addEventListener("cancel", (e) => { e.preventDefault(); closeDialog(d); });
    d.addEventListener("click", (e) => {
      if (e.target.closest("[data-close]")) return closeDialog(d);
      if (e.target !== d) return;
      const r = d.getBoundingClientRect();
      if (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom) closeDialog(d);
    });
  });

  /* ------------------------------------------------------------------ */
  /* Network picker (used in setup and in the Change network dialog)      */
  /* ------------------------------------------------------------------ */

  const LOCK = `<svg class="lock" viewBox="0 0 24 24" width="16" height="16" aria-label="Password protected"><rect x="5" y="11" width="14" height="9" rx="2" fill="none" stroke="currentColor" stroke-width="1.7"/><path d="M8 11V8a4 4 0 0 1 8 0v3" fill="none" stroke="currentColor" stroke-width="1.7"/></svg>`;
  const bars = (rssi) => {
    const n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
    return `<span class="signal" aria-label="Signal ${n} of 4">${[1, 2, 3, 4].map((i) => `<i class="${i <= n ? "on" : ""}"></i>`).join("")}</span>`;
  };
  const esc = (s) => String(s).replace(/[&<>"']/g, (ch) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[ch]));

  /*
   * mode "connect": joins the network right away (Change network dialog)
   * mode "choose":  only collects ssid + password (first setup, step 1)
   */
  function netPicker(root, { mode, current, onDone }) {
    let nets = [];
    let selected = null;
    let manual = false;

    async function scan() {
      root.innerHTML = `<div class="scanning"><span class="scan-dots" aria-hidden="true"><span>W</span><span>I</span><span>F</span></span>Looking for networks near the clock</div>`;
      nets = (await api.scan()).sort((a, b) => b.rssi - a.rssi);
      render();
    }

    function joinForm(net) {
      const needsPw = !net || net.secure;
      const action = mode === "connect" ? "Connect" : "Use this network";
      return `
        <form class="net-join" novalidate>
          ${!net ? `<div class="field"><label for="ssid-${mode}">Network name</label><input class="input" id="ssid-${mode}" name="ssid" autocomplete="off" autocapitalize="off" spellcheck="false" required></div>` : ""}
          ${needsPw ? `
          <div class="field">
            <label for="pw-${mode}">Password${net ? ` for ${esc(net.ssid)}` : ""}</label>
            <div class="input-wrap">
              <input class="input" id="pw-${mode}" name="password" type="password" autocomplete="current-password" autocapitalize="off" spellcheck="false">
              <button type="button" class="reveal-btn" aria-pressed="false">Show</button>
            </div>
          </div>` : `<p class="hint">${esc(net.ssid)} is an open network. Anyone nearby can see what the clock sends.</p>`}
          <p class="form-error" hidden></p>
          <button class="btn btn-lit" type="submit">${action}</button>
        </form>`;
    }

    function render() {
      root.innerHTML = `
        <ul class="nets">
          ${nets.map((n, i) => `
            <li class="net${n.ssid === current?.() ? " current" : ""}${selected === n ? " selected" : ""}">
              <button type="button" class="net-btn" data-i="${i}" aria-expanded="${selected === n}">
                <span class="net-name">${esc(n.ssid)}</span>${n.secure ? LOCK : "<span></span>"}${bars(n.rssi)}
              </button>
              ${selected === n ? joinForm(n) : ""}
            </li>`).join("")}
        </ul>
        ${manual ? joinForm(null) : `<button type="button" class="link-btn" data-manual>Network not listed? Enter its name</button>`}
        <button type="button" class="link-btn" data-rescan>Search again</button>`;

      $$(".net-btn", root).forEach((b) => b.addEventListener("click", () => {
        const n = nets[+b.dataset.i];
        selected = selected === n ? null : n;
        manual = false;
        render();
        $("input", root)?.focus();
      }));
      $("[data-manual]", root)?.addEventListener("click", () => { manual = true; selected = null; render(); $("input", root).focus(); });
      $("[data-rescan]", root).addEventListener("click", () => { selected = null; manual = false; scan(); });
      $$(".reveal-btn", root).forEach((b) => b.addEventListener("click", () => {
        const input = b.previousElementSibling;
        const show = input.type === "password";
        input.type = show ? "text" : "password";
        b.textContent = show ? "Hide" : "Show";
        b.setAttribute("aria-pressed", show);
      }));
      const form = $("form", root);
      form?.addEventListener("submit", (e) => { e.preventDefault(); submit(form); });
    }

    async function submit(form) {
      const net = selected;
      const ssid = net ? net.ssid : form.ssid.value.trim();
      const password = form.password ? form.password.value : "";
      const err = $(".form-error", form);
      const btn = $("button[type=submit]", form);
      err.hidden = true;
      if (!ssid) { err.textContent = "Enter the network name."; err.hidden = false; form.ssid.focus(); return; }
      const secure = net ? net.secure : password.length > 0;
      if (mode === "choose") return onDone({ ssid, password, secure });

      const label = btn.textContent;
      btn.classList.add("busy");
      btn.textContent = `Connecting to ${ssid}`;
      try {
        const res = await api.saveWifi({ ssid, password, secure });
        onDone({ ssid, ip: res.ip });
      } catch (e) {
        err.textContent = `${ssid} didn't accept that password. Check it and try again.`;
        err.hidden = false;
        form.password?.select();
      } finally {
        btn.classList.remove("busy");
        btn.textContent = label;
      }
    }

    return { scan };
  }

  /* ------------------------------------------------------------------ */
  /* Time zone picker                                                     */
  /* ------------------------------------------------------------------ */

  function zonePicker(root, initial) {
    let value = CITIES.some((c) => c[1] === initial) ? initial : "Europe/Warsaw";
    root.innerHTML = `
      <div class="field">
        <label for="tz-q-${root.dataset.picker}">Search for a city</label>
        <input class="input" id="tz-q-${root.dataset.picker}" type="search" placeholder="Warsaw, London, Tokyo" autocomplete="off">
      </div>
      <ul class="zones" role="listbox" aria-label="Time zones"></ul>
      <p class="zone-preview" aria-live="polite"></p>`;
    const q = $("input", root);
    const list = $(".zones", root);
    const preview = $(".zone-preview", root);

    function draw() {
      const term = q.value.trim().toLowerCase();
      const hits = CITIES.filter(([city, tz]) => !term || city.toLowerCase().includes(term) || tz.toLowerCase().includes(term));
      list.innerHTML = hits.length
        ? hits.map(([city, tz]) => `<li><button type="button" class="zone-btn" role="option" data-tz="${tz}" aria-selected="${tz === value}"><span>${city}</span><small>${fmtOffset(offsetOf(tz))}</small></button></li>`).join("")
        : `<li class="zone-empty">No city called “${esc(q.value)}” here. Try the nearest big city in the same time zone.</li>`;
      $$(".zone-btn", list).forEach((b) => b.addEventListener("click", () => {
        value = b.dataset.tz;
        $$(".zone-btn", list).forEach((x) => x.setAttribute("aria-selected", x === b));
        showPreview();
      }));
      showPreview();
    }
    function showPreview() {
      preview.innerHTML = `It's <strong>${hhmm(clockIn(value))}</strong> in ${cityOf(value)} now.`;
    }
    q.addEventListener("input", draw);
    draw();
    requestAnimationFrame(() => $(`[aria-selected="true"]`, list)?.scrollIntoView({ block: "center" }));

    return { get value() { return value; }, reset(v) { value = v; q.value = ""; draw(); requestAnimationFrame(() => $(`[aria-selected="true"]`, list)?.scrollIntoView({ block: "center" })); } };
  }

  /* ------------------------------------------------------------------ */
  /* Normal mode                                                          */
  /* ------------------------------------------------------------------ */

  function fmtUptime(sec) {
    const d = Math.floor(sec / 86400), h = Math.floor((sec % 86400) / 3600), m = Math.floor((sec % 3600) / 60);
    const p = (n, w) => `${n} ${w}${n === 1 ? "" : "s"}`;
    return d ? `${p(d, "day")}, ${p(h, "hour")}` : h ? `${p(h, "hour")}, ${p(m, "minute")}` : p(m, "minute");
  }

  function fillTimezone() {
    $("#tz-city").textContent = cityOf(app.tz);
    $("#tz-offset").textContent = fmtOffset(offsetOf(app.tz));
    const ch = nextChange(app.tz);
    $("#tz-next").textContent = ch
      ? `Clocks go ${ch.forward ? "forward" : "back"} on ${ch.date.toLocaleDateString("en-GB", { weekday: "long", day: "numeric", month: "long", timeZone: app.tz })}. The clock changes on its own.`
      : `${cityOf(app.tz)} has no summer time, so the offset stays the same all year.`;
  }

  function fillNormal() {
    const { info, status } = app;
    $("#wifi-ssid").textContent = status.wifi.ssid;
    $("#wifi-ip").innerHTML = `${info.hostname}.local <span class="hint">or ${status.wifi.ip}</span>`;
    $("#wifi-signal").outerHTML = bars(status.wifi.rssi).replace('class="signal"', 'class="signal" id="wifi-signal"');
    fillTimezone();
    $("#about-host").textContent = info.hostname;
    $("#about-platform").textContent = info.board;
    $("#about-version").textContent = info.version;
    $("#about-uptime").textContent = fmtUptime(status.uptime);
    slider.value = status.brightness;
    applyBrightness(status.brightness);
    $$("[data-cap]").forEach((el) => (el.hidden = !info.capabilities.includes(el.dataset.cap)));
  }

  // Change network dialog
  const dlgWifi = $("#dlg-wifi");
  const dialogNets = netPicker($('.netpicker[data-picker="dialog"]'), {
    mode: "connect",
    current: () => app.status?.wifi.ssid,
    onDone: ({ ssid, ip }) => {
      app.status.wifi = { ssid, ip, rssi: -55 };
      fillNormal();
      closeDialog(dlgWifi);
      toast(`Connected to ${ssid}`);
    },
  });
  dlgWifi.addEventListener("opened", () => dialogNets.scan());

  // Change time zone dialog
  const dlgTz = $("#dlg-tz");
  const dialogZones = zonePicker($('.zonepicker[data-picker="dialog"]'), app.tz);
  dlgTz.addEventListener("opened", () => dialogZones.reset(app.tz));
  $("#tz-save").addEventListener("click", async (e) => {
    const btn = e.currentTarget;
    btn.classList.add("busy");
    await api.saveTimezone({ name: dialogZones.value });
    btn.classList.remove("busy");
    app.tz = dialogZones.value;
    app.status.timezone.name = app.tz;
    fillTimezone();
    closeDialog(dlgTz);
    toast(`Time zone set to ${cityOf(app.tz)}`);
    app.key = "";
    showTime({ animate: true });
  });

  /* ------------------------------------------------------------------ */
  /* Setup mode                                                           */
  /* ------------------------------------------------------------------ */

  const setup = { wifi: null, tz: null, nets: null, zones: null };

  function setupFace() {
    clearFace();
    lightWord("IT", "var(--led-white)");
    lightWord("IS", "var(--led-white)");
    grid.setAttribute("aria-label", "It is");
    readout.innerHTML = `You're on the clock's own network, <strong>${esc(app.info.ap_ssid)}</strong>`;
  }

  function goStep(n) {
    $$(".step").forEach((s) => {
      const i = +s.dataset.step;
      s.classList.toggle("active", i === n);
      s.classList.toggle("done", i < n);
    });
    if (n === 1) setup.nets.scan();
    if (n === 3) renderFinish();
    const active = $(`.step[data-step="${n}"]`);
    active.scrollIntoView({ behavior: reducedMotion ? "auto" : "smooth", block: "nearest" });
  }

  function summary(n, text) {
    const el = $(`.step[data-step="${n}"] .step-summary`);
    el.innerHTML = `<span>${esc(text)}</span><button type="button" class="link-btn">Change</button>`;
    $("button", el).addEventListener("click", () => goStep(n));
  }

  function renderFinish(errorText) {
    const box = $("#setup-finish");
    box.innerHTML = `
      <div class="finish">
        ${errorText ? `<p class="form-error">${esc(errorText)}</p>` : ""}
        <p>The clock will join <strong>${esc(setup.wifi.ssid)}</strong> and show the time for <strong>${cityOf(setup.tz)}</strong>.</p>
        <button class="btn btn-lit" id="setup-go">Save and connect</button>
      </div>`;
    $("#setup-go").addEventListener("click", connect);
  }

  async function connect() {
    const box = $("#setup-finish");
    const net = setup.wifi.ssid;
    box.innerHTML = `
      <div class="finish">
        <ul class="progress">
          <li data-p="save">Saving your settings</li>
          <li data-p="join">Joining ${esc(net)}</li>
          <li data-p="time">Getting the time</li>
        </ul>
      </div>`;
    const mark = (p, cls) => { const li = $(`[data-p="${p}"]`, box); li.className = cls; };
    mark("save", "now");
    await api.saveTimezone({ name: setup.tz });
    await wait(500);
    mark("save", "ok"); mark("join", "now");
    let res;
    try {
      res = await api.saveWifi(setup.wifi);
    } catch (e) {
      renderFinish(`${net} didn't accept the password. Go back to step 1 and check it.`);
      return;
    }
    mark("join", "ok"); mark("time", "now");
    await wait(900);
    mark("time", "ok");

    app.tz = setup.tz;
    app.status.wifi = { ssid: net, ip: res.ip, rssi: -55 };
    app.info.mode = "normal-pending";
    app.key = "";
    await showTime({ animate: true });
    box.insertAdjacentHTML("beforeend", `
      <div class="finish">
        <p><strong>All set.</strong> The clock now shows the time, and its setup network has closed. Connect this phone back to <strong>${esc(net)}</strong>, then open the clock at</p>
        <p class="addr">${app.info.hostname}.local</p>
        <p>If that address doesn't open, use <strong>${res.ip}</strong>.</p>
      </div>`);
  }

  function initSetup() {
    setup.wifi = null;
    setup.tz = Intl.DateTimeFormat().resolvedOptions().timeZone;
    setup.nets = netPicker($('.netpicker[data-picker="setup"]'), {
      mode: "choose",
      onDone: (w) => { setup.wifi = w; summary(1, w.ssid); goStep(2); },
    });
    setup.zones = zonePicker($('.zonepicker[data-picker="setup"]'), setup.tz);
    setupFace();
    goStep(1);
  }
  $("#setup-zone-next").addEventListener("click", () => {
    setup.tz = setup.zones.value;
    summary(2, cityOf(setup.tz));
    goStep(3);
  });

  /* ------------------------------------------------------------------ */
  /* Boot                                                                 */
  /* ------------------------------------------------------------------ */

  async function load() {
    endTestSilently();
    [app.info, app.status] = await Promise.all([api.info(), api.status()]);
    app.tz = app.status.timezone.name;
    const isSetup = app.info.mode === "setup";
    $("#panel-normal").hidden = isSetup;
    $("#panel-setup").hidden = !isSetup;
    document.body.classList.toggle("is-setup", isSetup);
    if (isSetup) {
      initSetup();
    } else {
      fillNormal();
      app.key = "";
      showTime({ animate: true });
    }
  }
  function endTestSilently() {
    if (app.testing) app.testing.cancelled = true;
    app.testing = null;
    $$(".btn.test").forEach((b) => b.classList.remove("running"));
    resumeBtn.hidden = true;
  }

  // Prototype controls (also from the URL: ?mode=setup&platform=rpi)
  const qs = new URLSearchParams(location.search);
  if (qs.get("mode")) api._proto.setMode(qs.get("mode"));
  if (qs.get("platform")) api._proto.setPlatform(qs.get("platform"));
  $$("[data-proto-mode]").forEach((x) => x.setAttribute("aria-pressed", x.dataset.protoMode === (qs.get("mode") || "normal")));
  $$("[data-proto-platform]").forEach((x) => x.setAttribute("aria-pressed", x.dataset.protoPlatform === (qs.get("platform") || "esp32")));
  $$("[data-proto-mode]").forEach((b) => b.addEventListener("click", () => {
    $$("[data-proto-mode]").forEach((x) => x.setAttribute("aria-pressed", x === b));
    api._proto.setMode(b.dataset.protoMode);
    load();
  }));
  $$("[data-proto-platform]").forEach((b) => b.addEventListener("click", () => {
    $$("[data-proto-platform]").forEach((x) => x.setAttribute("aria-pressed", x === b));
    api._proto.setPlatform(b.dataset.protoPlatform);
    load();
  }));

  load();
})();
