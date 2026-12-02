/* The installer's clock face: the same letters, words and look as the clock's own page (web/app.js and
   web/app.css), showing the visitor's time. test_installer_site.py keeps ROWS and WORDS equal to app.js. */
(function () {
  "use strict";

  const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));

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

  const COLORS = ["--led-red", "--led-green", "--led-blue", "--led-yellow", "--led-magenta", "--led-cyan", "--led-white"];
  const randomColor = () => `var(${COLORS[Math.floor(Math.random() * COLORS.length)]})`;

  // Same rules as the clock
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
  const inReadingOrder = (ids) => ids.slice().sort((a, b) => WORDS[a][0] - WORDS[b][0] || WORDS[a][1] - WORDS[b][1]);

  const grid = document.getElementById("grid");
  const readout = document.getElementById("readout");
  const cells = ROWS.map((row) => [...row].map((ch) => {
    const s = document.createElement("span");
    s.className = "cell";
    s.textContent = ch;
    s.setAttribute("aria-hidden", "true");
    grid.appendChild(s);
    return s;
  }));

  function light(id, color) {
    const [r, c, len] = WORDS[id];
    for (let i = 0; i < len; i++) {
      cells[r][c + i].classList.add("on");
      cells[r][c + i].style.setProperty("--c", color);
    }
  }

  let shown = "";
  async function show() {
    const now = new Date();
    const ids = inReadingOrder(wordsFor(now.getHours(), now.getMinutes()));
    readout.innerHTML = `<strong>${now.getHours()}:${String(now.getMinutes()).padStart(2, "0")}</strong> where you are`;
    const key = ids.join();
    if (key === shown) return;
    shown = key;
    const words = ids.map((id) => WORDS[id][3]).join(" ");
    grid.setAttribute("aria-label", words.charAt(0).toUpperCase() + words.slice(1));
    for (const s of grid.children) { s.classList.remove("on"); s.style.removeProperty("--c"); }
    // Like the clock with random colours: every word its own colour, lit one after another
    for (const id of ids) {
      if (shown !== key) return;
      light(id, randomColor());
      if (!reducedMotion) await wait(160);
    }
  }

  show();
  document.addEventListener("visibilitychange", () => { if (!document.hidden) show(); });
  setTimeout(() => { show(); setInterval(show, 60000); }, 60000 - (Date.now() % 60000) + 50);

  // Where the browser can't install, the notice says what to do and the hint would only repeat it.
  // Chrome on Android has navigator.serial, but only for Bluetooth, so the install button would find no board.
  const phone = /Android/i.test(navigator.userAgent) || (navigator.userAgentData && navigator.userAgentData.mobile);
  if (phone) {
    document.querySelector("esp-web-install-button").hidden = true;
    document.getElementById("on-phone").hidden = false;
  }
  if (phone || !("serial" in navigator) || !window.isSecureContext) document.getElementById("hint").hidden = true;

  // The build this page installs, from the manifest
  fetch("manifest.json").then((r) => r.json()).then((m) => {
    document.getElementById("build").textContent = m.version;
  }).catch(() => {});
})();
