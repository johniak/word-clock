/* Word Clock web interface. Vanilla JS, no build step. Talks only to window.api (api.js). */
(function () {
  "use strict";

  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => Array.from(el.querySelectorAll(s));
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (ch) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[ch]));

  const POLL_MS = 5000;
  const TEST_POLL_MS = 1000;   // while the clock reports a test, so its end shows up quickly
  const LOAD_RETRY_MS = 4000;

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

  // The firmware's colours, shown with screen-tuned values. Anything else is used as sent.
  const LED_VARS = {
    "#ff0000": "--led-red", "#00ff00": "--led-green", "#0000ff": "--led-blue", "#ffff00": "--led-yellow",
    "#ff00ff": "--led-magenta", "#00ffff": "--led-cyan", "#ffffff": "--led-white", "#a52a2a": "--led-brown",
  };
  const COLOR_VARS = Object.values(LED_VARS);
  const ledColor = (hex) => (LED_VARS[hex] ? `var(${LED_VARS[hex]})` : hex);
  const randomColor = () => `var(${COLOR_VARS[Math.floor(Math.random() * COLOR_VARS.length)]})`;

  // LED strip index for a cell. The strip snakes up from the bottom-right corner.
  function ledIndex(r, c) {
    const b = H - 1 - r;
    return b * W + (b % 2 === 0 ? W - 1 - c : c);
  }

  // Same rules as the clocks. The mock clock uses them to make up its answers.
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
  const readingOrder = (ids) => ids.filter((id) => WORDS[id]).sort((a, b) => WORDS[a][0] - WORDS[b][0] || WORDS[a][1] - WORDS[b][1]);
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
    if (!WORDS[id]) return;
    const [r, c, len] = WORDS[id];
    for (let i = 0; i < len; i++) {
      cells[r][c + i].classList.add("on");
      cells[r][c + i].style.setProperty("--c", color);
    }
  }

  /* ------------------------------------------------------------------ */
  /* Time zones                                                           */
  /* ------------------------------------------------------------------ */

  const CITIES = window.TIMEZONES; // [city, iana, posix]
  const zoneOf = (tz) => CITIES.find((c) => c[1] === tz);
  const cityOf = (tz) => (zoneOf(tz) || [String(tz || "").split("/").pop().replace(/_/g, " ")])[0];
  const posixOf = (tz) => (zoneOf(tz) || [])[2] || "";

  function clockIn(tz, date = new Date()) {
    try {
      const parts = new Intl.DateTimeFormat("en-GB", { timeZone: tz, hour: "numeric", minute: "numeric", hourCycle: "h23" }).formatToParts(date);
      const get = (t) => +parts.find((p) => p.type === t).value;
      return { h: get("hour"), m: get("minute") };
    } catch (e) {
      return { h: date.getHours(), m: date.getMinutes() };
    }
  }
  const hhmm = ({ h, m }) => `${h}:${String(m).padStart(2, "0")}`;

  // Offset in minutes from UTC
  function offsetOf(tz, date = new Date()) {
    try {
      const s = new Intl.DateTimeFormat("en-US", { timeZone: tz, timeZoneName: "longOffset" }).formatToParts(date).find((p) => p.type === "timeZoneName").value;
      const m = s.match(/GMT([+-])(\d{2}):(\d{2})/);
      return m ? (m[1] === "-" ? -1 : 1) * (+m[2] * 60 + +m[3]) : 0;
    } catch (e) {
      return 0;
    }
  }
  const fmtOffset = (min) => {
    const sign = min < 0 ? "−" : "+";
    const a = Math.abs(min);
    return `UTC${sign}${Math.floor(a / 60)}${a % 60 ? ":" + String(a % 60).padStart(2, "0") : ""}`;
  };

  // The next daylight-saving change within a year: first the day, then the hour within it
  function nextChange(tz) {
    const hour = 3600000;
    const now = Date.now();
    const start = offsetOf(tz, new Date(now));
    for (let d = 1; d <= 400; d++) {
      const t = now + d * 24 * hour;
      const o = offsetOf(tz, new Date(t));
      if (o === start) continue;
      let h = t - 24 * hour;
      while (offsetOf(tz, new Date(h + hour)) === start) h += hour;
      return { date: new Date(h + hour), forward: o > start };
    }
    return null;
  }

  // For the mock clock
  window.WC = { wordsFor, clockIn };

  /* ------------------------------------------------------------------ */
  /* App state                                                            */
  /* ------------------------------------------------------------------ */

  const app = {
    info: null,
    status: null,
    tz: "Europe/Warsaw",
    faceKey: "",
    testing: null,          // local test animation { name, cancelled }
    offline: false,
    brightnessTouched: 0,   // when the slider was last moved, so polling doesn't fight the finger
  };

  const readout = $("#readout");
  // The readout is a live region: write it only when the words change, or a screen reader repeats it every poll
  let readoutHtml = "";
  function setReadout(html) {
    if (html === readoutHtml) return;
    readoutHtml = html;
    readout.innerHTML = html;
  }
  const resumeBtn = $("#resume");

  const isNormal = () => app.info && app.info.mode === "normal";

  function renderFace({ animate = false } = {}) {
    if (app.testing || !isNormal() || !app.status) return;
    const face = app.status.face || [];
    const ids = face.map((f) => f.word);
    const key = face.map((f) => f.word + f.color).join();
    // A test started from another phone: the clock reports it, so show its name and the way back
    const remote = app.status.test;
    $$(".btn.test").forEach((b) => b.classList.toggle("running", b.dataset.test === remote));
    resumeBtn.hidden = !remote;
    grid.setAttribute("aria-label", sentence(ids));
    setReadout(app.offline
      ? "The clock isn't answering. Trying again…"
      : remote
        ? esc(TEST_LABEL[remote] || "Running a test")
        : `<strong>${esc(app.status.time)}</strong> in ${esc(cityOf(app.tz))}`);
    if (key === app.faceKey && !animate) return;
    app.faceKey = key;
    clearFace();
    if (animate && !reducedMotion) {
      (async () => {
        const pos = (f) => (WORDS[f.word] ? WORDS[f.word][0] * W + WORDS[f.word][1] : 999);
        for (const f of face.slice().sort((a, b) => pos(a) - pos(b))) {
          if (app.testing || app.faceKey !== key) return;
          lightWord(f.word, ledColor(f.color));
          await wait(160);
        }
      })();
    } else {
      face.forEach((f) => lightWord(f.word, ledColor(f.color)));
    }
  }

  async function refreshStatus({ animate = false } = {}) {
    try {
      app.status = await api.status();
      app.offline = false;
      app.tz = app.status.timezone.name || app.tz;
      fillLive();
    } catch (e) {
      app.offline = true;
    }
    renderFace({ animate });
    clearTimeout(testPoll);
    if (app.status?.test && !app.offline && !app.testing) {
      testPoll = setTimeout(() => { if (!document.hidden && isNormal() && !app.testing) refreshStatus(); }, TEST_POLL_MS);
    }
  }
  let testPoll;

  setInterval(() => {
    if (document.hidden || !isNormal() || app.testing) return;
    refreshStatus();
  }, POLL_MS);
  document.addEventListener("visibilitychange", () => { if (!document.hidden && isNormal()) refreshStatus(); });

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
    toastTimer = setTimeout(() => toastEl.classList.remove("show"), bad ? 5000 : 2600);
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
    app.brightnessTouched = Date.now();
    applyBrightness(+slider.value);
    clearTimeout(saveBrightnessTimer);
    saveBrightnessTimer = setTimeout(async () => {
      try {
        await api.setBrightness(+slider.value);
        if (app.status) app.status.brightness = +slider.value;
        toast("Brightness saved");
      } catch (e) {
        toast(e.message, true);
      }
    }, 600);
  });

  /* ------------------------------------------------------------------ */
  /* Tests: the clock runs them; the face here plays the same thing       */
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
      const fading = [];
      clearFace();
      for (let i = 0; i < W * H; i++) {
        if (t.cancelled) return;
        const s = byLed[i];
        s.classList.add("on");
        s.style.setProperty("--c", seq[Math.floor(i / 12) % 3]);
        fading.push(setTimeout(() => { if (!t.cancelled) s.classList.remove("on"); }, 260));
        await wait(reducedMotion ? 2 : 16);
      }
      fading.forEach(clearTimeout);  // the last LEDs would go dark in the middle of the full face
      for (const c of ["var(--led-red)", "var(--led-green)", "var(--led-blue)", "var(--led-white)"]) {
        if (t.cancelled) return;
        byLed.forEach((s) => { s.classList.add("on"); s.style.setProperty("--c", c); });
        await wait(550);
      }
    },
    async words(t) {
      for (const id of readingOrder(Object.keys(WORDS))) {
        if (t.cancelled) return;
        clearFace();
        lightWord(id, randomColor());
        setReadout(esc(`${TEST_LABEL.words}: ${WORDS[id][3]}`));
        await wait(420);
      }
    },
    async gif(t) {
      const end = Date.now() + 4000;  // the clocks play it for 4 s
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
    try {
      await api.test(name);
    } catch (e) {
      toast(e.message, true);
      return;
    }
    if (app.testing) app.testing.cancelled = true;
    const t = { name, cancelled: false };
    app.testing = t;
    $$(".btn.test").forEach((b) => b.classList.toggle("running", b === btn));
    setReadout(esc(TEST_LABEL[name]));
    resumeBtn.hidden = false;
    await TESTS[name](t);
    if (app.testing === t) endTest();
  }
  function endTest() {
    if (app.testing) app.testing.cancelled = true;
    app.testing = null;
    $$(".btn.test").forEach((b) => b.classList.remove("running"));
    resumeBtn.hidden = true;
    app.faceKey = "";
    refreshStatus();
  }
  $$(".btn.test").forEach((b) => b.addEventListener("click", () => runTest(b.dataset.test, b)));
  resumeBtn.addEventListener("click", async () => {
    try { await api.test("resume"); } catch (e) { toast(e.message, true); }
    endTest();
  });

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
  /* Wi-Fi                                                                */
  /* ------------------------------------------------------------------ */

  const LOCK = `<svg class="lock" viewBox="0 0 24 24" width="16" height="16" role="img" aria-label="Password protected"><rect x="5" y="11" width="14" height="9" rx="2" fill="none" stroke="currentColor" stroke-width="1.7"/><path d="M8 11V8a4 4 0 0 1 8 0v3" fill="none" stroke="currentColor" stroke-width="1.7"/></svg>`;
  const bars = (rssi) => {
    const n = rssi == null ? 0 : rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
    return `<span class="signal" role="img" aria-label="Signal ${n} of 4">${[1, 2, 3, 4].map((i) => `<i class="${i <= n ? "on" : ""}"></i>`).join("")}</span>`;
  };

  async function scanNetworks() {
    let res = await api.scan(true);
    const end = Date.now() + 25000;
    while (res.status !== "done" && Date.now() < end) {
      await wait(800);
      res = await api.scan(false);
    }
    if (res.status !== "done") throw new Error("The clock didn't finish looking for networks. Search again.");
    return res.networks.slice().sort((a, b) => b.rssi - a.rssi);
  }

  /*
   * Wait for the clock to report the outcome of joining `ssid`.
   * A clock with one radio leaves this network while it tries the new one, and comes back if it
   * can't join (the spec gives it 75 s). So losing it is not an answer: keep asking until the
   * time is up. onAway(true/false) reports when the clock stops or starts answering.
   * Resolves { state: "connected", ip }, { state: "failed" }, or { state: "moved" } if the clock
   * never came back.
   */
  async function waitForJoin({ ssid, timeoutMs = 90000, onAway = () => {} }) {
    const end = Date.now() + timeoutMs;
    let away = false;
    while (Date.now() < end) {
      await wait(1000);
      try {
        const s = await api.wifiState();
        if (away) { away = false; onAway(false); }
        if (s.ssid === ssid && (s.state === "connected" || s.state === "failed")) return s;
      } catch (e) {
        if (!away) { away = true; onAway(true); }
      }
    }
    return { state: "moved" };
  }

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
      try {
        nets = await scanNetworks();
      } catch (e) {
        nets = [];
        root.innerHTML = `<p class="form-error" role="alert">${esc(e.message)}</p><button type="button" class="link-btn" data-rescan>Search again</button>`;
        $("[data-rescan]", root).addEventListener("click", scan);
        return;
      }
      render();
    }

    function joinForm(net) {
      const needsPw = !net || net.secure;
      const action = mode === "connect" ? "Connect" : "Use this network";
      return `
        <form class="net-join" novalidate>
          ${!net ? `<div class="field"><label for="ssid-${mode}">Network name</label><input class="input" id="ssid-${mode}" name="ssid" autocomplete="off" autocapitalize="off" autocorrect="off" spellcheck="false" required maxlength="32" enterkeyhint="next"></div>` : ""}
          ${needsPw ? `
          <div class="field">
            <label for="pw-${mode}">Password${net ? ` for ${esc(net.ssid)}` : ""}</label>
            <div class="input-wrap">
              <input class="input" id="pw-${mode}" name="password" type="password" autocomplete="current-password" autocapitalize="off" autocorrect="off" spellcheck="false" maxlength="63" enterkeyhint="go">
              <button type="button" class="reveal-btn" aria-pressed="false">Show</button>
            </div>
          </div>` : `<p class="hint">${esc(net.ssid)} is an open network. Anyone nearby can see what the clock sends.</p>`}
          <p class="form-error" role="alert" hidden></p>
          <button class="btn btn-lit" type="submit">${action}</button>
        </form>`;
    }

    function render() {
      root.innerHTML = `
        ${nets.length ? "" : `<p class="hint">The clock can't see any networks. Move it closer to your router and search again.</p>`}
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
        const input = $("input", root);
        if (input) {
          input.focus();
          // keep the password field and its button above the phone keyboard
          $(".net-join", root)?.scrollIntoView({ block: "nearest", behavior: reducedMotion ? "auto" : "smooth" });
        }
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
      // The keyboard's "next" key on the network name moves on to the password instead of connecting
      form?.ssid?.addEventListener("keydown", (e) => {
        if (e.key === "Enter" && form.password) { e.preventDefault(); form.password.focus(); }
      });
    }

    async function submit(form) {
      const net = selected;
      const ssid = net ? net.ssid : form.ssid.value.trim();
      const password = form.password ? form.password.value : "";
      const err = $(".form-error", form);
      const btn = $("button[type=submit]", form);
      const showError = (msg) => { err.textContent = msg; err.hidden = false; };
      if (btn.classList.contains("busy")) return;  // Enter pressed again while it connects
      err.hidden = true;
      err.classList.remove("note");
      if (!ssid) { showError("Enter the network name."); form.ssid.focus(); return; }
      if (net && net.secure && !password) { showError(`Enter the password for ${ssid}.`); form.password.focus(); return; }
      if (password && password.length < 8) { showError("Wi‑Fi passwords have at least 8 characters."); form.password.focus(); return; }
      if (mode === "choose") return onDone({ ssid, password });

      const label = btn.textContent;
      btn.classList.add("busy");
      btn.textContent = `Connecting to ${ssid}`;
      try {
        await api.saveWifi({ ssid, password });
        const result = await waitForJoin({
          ssid,
          onAway: (isAway) => {
            err.classList.toggle("note", isAway);
            if (isAway) showError(`The clock left this network to try ${ssid}. If it can't join, it comes back here within a minute.`);
            else err.hidden = true;
          },
        });
        if (result.state === "failed") {
          showError(`The clock couldn't join ${ssid}. Check the password and try again. It's still on its previous network.`);
          form.password?.select();
        } else if (result.state === "moved") {
          root.innerHTML = `<div class="finish"><p><strong>The clock is joining ${esc(ssid)}.</strong> This page can't reach it from here any more. Connect this device to ${esc(ssid)} and open the clock at</p><p class="addr">${esc(app.info.hostname)}.local</p></div>`;
          return;
        } else {
          onDone({ ssid, ip: result.ip });
        }
      } catch (e) {
        showError(e.message);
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

  // onPick(value) is called with the chosen zone, or null while none of the cities is chosen
  function zonePicker(root, initial, onPick) {
    let value = zoneOf(initial) ? initial : null;
    root.innerHTML = `
      <div class="field">
        <label for="tz-q-${root.dataset.picker}">Search for a city</label>
        <input class="input" id="tz-q-${root.dataset.picker}" type="search" placeholder="Warsaw, London, Tokyo" autocomplete="off" autocorrect="off" enterkeyhint="search">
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
        ? hits.map(([city, tz]) => `<li role="none"><button type="button" class="zone-btn" role="option" data-tz="${tz}" aria-selected="${tz === value}"><span>${esc(city)}</span><small>${fmtOffset(offsetOf(tz))}</small></button></li>`).join("")
        : `<li class="zone-empty">No city called “${esc(q.value)}” here. Try the nearest big city in the same time zone.</li>`;
      $$(".zone-btn", list).forEach((b) => b.addEventListener("click", () => {
        value = b.dataset.tz;
        $$(".zone-btn", list).forEach((x) => x.setAttribute("aria-selected", x === b));
        showPreview();
      }));
      showPreview();
    }
    function showPreview() {
      preview.innerHTML = value
        ? `It's <strong>${hhmm(clockIn(value))}</strong> in ${esc(cityOf(value))} now.`
        : "Pick the city nearest to the clock.";
      onPick(value);
    }
    const scrollToSelected = () => requestAnimationFrame(() => $(`[aria-selected="true"]`, list)?.scrollIntoView({ block: "center" }));
    q.addEventListener("input", draw);
    draw();
    scrollToSelected();

    return {
      get value() { return value; },
      reset(v) { value = zoneOf(v) ? v : null; q.value = ""; draw(); scrollToSelected(); },
    };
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

  // Parts of the page that follow /api/status
  function fillLive() {
    const { info, status } = app;
    if (!info || !status) return;
    $("#wifi-ssid").textContent = status.wifi.ssid || "Not connected";
    $("#wifi-ip").innerHTML = `${esc(info.hostname)}.local${status.wifi.ip ? ` <span class="hint">or ${esc(status.wifi.ip)}</span>` : ""}`;
    $("#wifi-signal").outerHTML = bars(status.wifi.rssi).replace('class="signal"', 'class="signal" id="wifi-signal"');
    $("#about-uptime").textContent = fmtUptime(status.uptime);
    if (Date.now() - app.brightnessTouched > 3000 && document.activeElement !== slider) {
      slider.value = status.brightness;
      applyBrightness(status.brightness);
    }
    if ($("#tz-city").textContent !== cityOf(app.tz)) fillTimezone();
  }

  function fillNormal() {
    const { info } = app;
    $("#about-host").textContent = info.hostname;
    $("#about-platform").textContent = info.board;
    $("#about-version").textContent = info.version;
    $$("[data-cap]").forEach((el) => (el.hidden = !info.capabilities.includes(el.dataset.cap)));
    $$("[data-nocap]").forEach((el) => (el.hidden = info.capabilities.includes(el.dataset.nocap)));
    fillTimezone();
    fillLive();
  }

  const dlgWifi = $("#dlg-wifi");
  const dialogNets = netPicker($('.netpicker[data-picker="dialog"]'), {
    mode: "connect",
    current: () => app.status?.wifi.ssid,
    onDone: async ({ ssid }) => {
      closeDialog(dlgWifi);
      toast(`Connected to ${ssid}`);
      await refreshStatus();
    },
  });
  dlgWifi.addEventListener("opened", () => dialogNets.scan());

  const dlgTz = $("#dlg-tz");
  const tzSave = $("#tz-save");
  const tzError = $("#tz-error");
  const dialogZones = zonePicker($('.zonepicker[data-picker="dialog"]'), app.tz, (v) => { tzSave.disabled = !v; tzError.hidden = true; });
  dlgTz.addEventListener("opened", () => { tzError.hidden = true; dialogZones.reset(app.tz); });
  tzSave.addEventListener("click", async (e) => {
    const btn = e.currentTarget;
    const name = dialogZones.value;
    if (!name || btn.classList.contains("busy")) return;
    tzError.hidden = true;
    btn.classList.add("busy");
    try {
      await api.saveTimezone({ name, posix: posixOf(name) });
      app.tz = name;
      fillTimezone();
      closeDialog(dlgTz);
      toast(`Time zone set to ${cityOf(name)}`);
      app.faceKey = "";
      await refreshStatus({ animate: true });
    } catch (err) {
      // The toast would sit under the open dialog, so the error goes inside it
      tzError.textContent = err.message;
      tzError.hidden = false;
    } finally {
      btn.classList.remove("busy");
    }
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
    setReadout(`You're on the clock's own network, <strong>${esc(app.info.ap_ssid)}</strong>`);
    $("#setup-net").innerHTML = `Connected to the clock's network <strong>${esc(app.info.ap_ssid)}</strong>.`;
  }

  function goStep(n) {
    $$(".step").forEach((s) => {
      const i = +s.dataset.step;
      s.classList.toggle("active", i === n);
      s.classList.toggle("done", i < n);
    });
    if (n === 1) setup.nets.scan();
    if (n === 3) renderFinish();
    $(`.step[data-step="${n}"]`).scrollIntoView({ behavior: reducedMotion ? "auto" : "smooth", block: "nearest" });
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
        ${errorText ? `<p class="form-error" role="alert">${esc(errorText)}</p>` : ""}
        <p>The clock will join <strong>${esc(setup.wifi.ssid)}</strong> and show the time for <strong>${esc(cityOf(setup.tz))}</strong>.</p>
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
    const mark = (p, cls) => { $(`[data-p="${p}"]`, box).className = cls; };
    try {
      mark("save", "now");
      await api.saveTimezone({ name: setup.tz, posix: posixOf(setup.tz) });
      mark("save", "ok"); mark("join", "now");
      await api.saveWifi(setup.wifi);
    } catch (e) {
      renderFinish(e.message);
      return;
    }
    const result = await waitForJoin({ ssid: net });
    if (result.state !== "connected") {
      renderFinish(result.state === "failed"
        ? `The clock couldn't join ${net}. Go back to step 1 and check the password.`
        : `The clock stopped answering. If it shows the time, it joined ${net}: connect this phone to ${net} and open ${app.info.hostname}.local.`);
      return;
    }
    mark("join", "ok"); mark("time", "now");
    try { await api.finishSetup(); } catch (e) { /* the access point may already be closing */ }
    await wait(600);
    mark("time", "ok");

    app.tz = setup.tz;
    app.info.mode = "normal";
    app.faceKey = "";
    await refreshStatus({ animate: true });
    box.insertAdjacentHTML("beforeend", `
      <div class="finish">
        <p><strong>All set.</strong> The clock now shows the time, and its setup network will close. Connect this phone back to <strong>${esc(net)}</strong>, then open the clock at</p>
        <p class="addr">${esc(app.info.hostname)}.local</p>
        ${result.ip ? `<p>If that address doesn't open, use <strong>${esc(result.ip)}</strong>.</p>` : ""}
      </div>`);
  }

  function initSetup() {
    setup.wifi = null;
    setup.tz = Intl.DateTimeFormat().resolvedOptions().timeZone;
    setup.nets = netPicker($('.netpicker[data-picker="setup"]'), {
      mode: "choose",
      onDone: (w) => { setup.wifi = w; summary(1, w.ssid); goStep(2); },
    });
    setup.zones = zonePicker($('.zonepicker[data-picker="setup"]'), setup.tz, (v) => { $("#setup-zone-next").disabled = !v; });
    setupFace();
    goStep(1);
  }
  $("#setup-zone-next").addEventListener("click", () => {
    if (!setup.zones.value) return;
    setup.tz = setup.zones.value;
    summary(2, cityOf(setup.tz));
    goStep(3);
  });

  /* ------------------------------------------------------------------ */
  /* Boot                                                                 */
  /* ------------------------------------------------------------------ */

  let loadRetry;
  async function load() {
    clearTimeout(loadRetry);
    if (app.testing) app.testing.cancelled = true;
    app.testing = null;
    $$(".btn.test").forEach((b) => b.classList.remove("running"));
    resumeBtn.hidden = true;
    try {
      [app.info, app.status] = await Promise.all([api.info(), api.status()]);
    } catch (e) {
      setReadout(`${esc(e.message)} Trying again…`);
      loadRetry = setTimeout(load, LOAD_RETRY_MS);  // the clock may be busy for a moment or still joining Wi‑Fi
      return;
    }
    app.tz = app.status.timezone.name || app.tz;
    const isSetup = app.info.mode === "setup";
    $("#panel-normal").hidden = isSetup;
    $("#panel-setup").hidden = !isSetup;
    document.body.classList.toggle("is-setup", isSetup);
    if (isSetup) {
      initSetup();
    } else {
      fillNormal();
      app.faceKey = "";
      renderFace({ animate: true });
    }
  }

  async function boot() {
    try {
      await api.ready;
    } catch (e) {
      setReadout("The page couldn't start. Reload it.");
      return;
    }
    const proto = $(".proto");
    proto.hidden = !api.mock;
    if (api.mock) {
      // Prototype switcher (also from the URL: ?mode=setup&platform=rpi)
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
    }
    load();
  }

  boot();
})();
