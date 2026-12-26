/* Interactive prototype. Device behaviour is imitated; nothing here talks to hardware. */
"use strict";
const D = Math.PI / 180;
const $ = s => document.querySelector(s);
const cv = $("#sky"), ctx = cv.getContext("2d"), ui = $("#ui"), dev = $("#dev");

const S = {
  screen: "sky", stack: [], lat: 40, lon: -90,
  clock: Date.UTC(2026, 11, 27, 3, 0, 0),
  point: { az: 135, alt: 35 },   // where the back of the tablet points
  view: { az: 135, alt: 35, fov: 80 }, follow: true,
  sel: null, guide: null, aligned: null, alignTarget: "Sirius",
  night: false, lines: true, mag: 6, bright: 100,
  noSD: false, noFix: false, offline: false, lowBatt: false, noBatt: false, satDown: false,
  nets: [{ ssid: "HomeNet", builtIn: true }, { ssid: "Cabin" }, { ssid: "Phone hotspot" }],
  joined: "HomeNet", scanning: false, pick: null,
  input: "", shift: false, sym: false, show: false, error: "", confirm: null,
  cat: "bright", update: null, satAge: 12, calib: null, pin: 4829, phoneMsg: ""
};

/* ---------- objects ---------- */
const obj = (name, sub, ra, dec, mag, kind, extra = {}) => ({ name, sub, ra, dec, mag, kind, ...extra });
const OBJECTS = [
  ...STARS.filter(s => s[4]).map(s => obj(s[4], "Star", s[0], s[1], s[2], "star")),
  ...DSO.map(d => obj(d[5] ? `M${d[5]}` : d[3], d[4] || d[3], d[0], d[1], d[2], d[5] ? "messier" : "deep")),
  obj("Moon", "Example position", 62, 22, -11, "planet"),
  obj("Jupiter", "Example position", 140, 16, -2.4, "planet"),
  obj("ISS", "Example pass, not a real orbit", 0, 0, -3, "sat")
];
const byName = n => OBJECTS.find(o => o.name === n);

/* ---------- astronomy (precession and refraction left out of the prototype) ---------- */
const jd = () => S.clock / 86400000 + 2440587.5;
const lst = () => ((280.46061837 + 360.98564736629 * (jd() - 2451545) + S.lon) % 360 + 360) % 360;
const vecAltAz = (az, alt) => [Math.cos(alt * D) * Math.sin(az * D), Math.cos(alt * D) * Math.cos(az * D), Math.sin(alt * D)];
function enu(ra, dec, t = lst()) {
  const H = (t - ra) * D, d = dec * D, p = S.lat * D;
  return [-Math.cos(d) * Math.sin(H),
    Math.sin(d) * Math.cos(p) - Math.cos(d) * Math.cos(H) * Math.sin(p),
    Math.sin(d) * Math.sin(p) + Math.cos(d) * Math.cos(H) * Math.cos(p)];
}
function vecOf(o) {
  if (o.kind !== "sat") return enu(o.ra, o.dec);
  const k = ((S.clock / 1000) % 300) / 300;          // invented 5-minute arc, west to north-east
  return vecAltAz((250 + 160 * k) % 360, 8 + 56 * Math.sin(Math.PI * k));
}
const altAz = v => ({ alt: Math.asin(Math.max(-1, Math.min(1, v[2]))) / D, az: (Math.atan2(v[0], v[1]) / D + 360) % 360 });
const timeText = (ms = S.clock) => new Date(ms - 6 * 3600000).toISOString().slice(11, 16);
function riseSet(o) {
  if (o.kind === "sat") return ["Pass ends", timeText(S.clock + (300 - (S.clock / 1000) % 300) * 1000)];
  const c = -Math.tan(S.lat * D) * Math.tan(o.dec * D);
  if (c < -1) return ["Sets", "never sets"];
  if (c > 1) return ["Rises", "never rises"];
  const H0 = Math.acos(c) / D, H = ((lst() - o.ra + 540) % 360) - 180, up = altAz(vecOf(o)).alt > 0;
  const degrees = (((up ? H0 : -H0) - H) % 360 + 360) % 360;
  return [up ? "Sets" : "Rises", timeText(S.clock + degrees / 360.98564736629 * 86400000)];
}
function hms(ra) { const h = ra / 15; return `${Math.floor(h)}h ${String(Math.floor(h % 1 * 60)).padStart(2, "0")}m`; }
const dms = dec => `${dec < 0 ? "−" : "+"}${Math.floor(Math.abs(dec))}° ${String(Math.floor(Math.abs(dec) % 1 * 60)).padStart(2, "0")}′`;

/* ---------- drawing ---------- */
function camera() {
  const v = S.view, f = vecAltAz(v.az, v.alt), r = [Math.cos(v.az * D), -Math.sin(v.az * D), 0];
  const u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]];
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const k = 640 / (2 * Math.tan(v.fov * D / 4));
  return { f, r, u, dot, project(p) { const z = dot(p, f); if (z < -0.3) return null; const s = 2 * k / (1 + z); return [640 + dot(p, r) * s, 360 - dot(p, u) * s]; } };
}
function draw() {
  const n = S.night, C = camera(), t = lst();
  const col = n ? { bg: "#0a0000", line: "#8a2a22", hor: "#a8352c", text: "#ff5a4d", star: () => "#ff5a4d", deep: "#e8483c", sel: "#ff5a4d" }
    : { bg: "#05070d", line: "#47649c", hor: "#4f9a6c", text: "#c3cfea", star: bv => bv < 0 ? "#aecbff" : bv < .6 ? "#eef2ff" : bv < 1.2 ? "#ffe9b8" : "#ffc08a", deep: "#ff9ad5", sel: "#7cbcff" };
  ctx.fillStyle = col.bg; ctx.fillRect(0, 0, 1280, 720); ctx.lineWidth = 2;
  const path = pts => { ctx.beginPath(); let pen = false; for (const p of pts) { const q = C.project(p); if (!q) { pen = false; continue; } pen ? ctx.lineTo(...q) : ctx.moveTo(...q); pen = true; } ctx.stroke(); };
  if (S.lines) { ctx.strokeStyle = col.line; for (const l of LINES) path(l.map(([ra, dec]) => enu(ra, dec, t))); }
  ctx.strokeStyle = col.hor; path(Array.from({ length: 121 }, (_, i) => vecAltAz(i * 3, 0)));
  ctx.font = "600 30px system-ui"; ctx.fillStyle = col.hor;
  ["N", "NE", "E", "SE", "S", "SW", "W", "NW"].forEach((label, i) => { const q = C.project(vecAltAz(i * 45, 0)); if (q) ctx.fillText(label, q[0] - 12, q[1] + 34); });
  const limit = S.noSD ? 4 : S.mag, used = [];
  const label = (text, x, y) => {                      // skip labels that would overlap
    const w = ctx.measureText(text).width, box = [x, y - 24, x + w, y + 6];
    if (used.some(b => box[0] < b[2] && box[2] > b[0] && box[1] < b[3] && box[3] > b[1])) return;
    used.push(box); ctx.fillText(text, x, y);
  };
  const names = [];
  for (const [ra, dec, mag, bv, name] of STARS) {
    if (mag > limit) break;                            // brightest first, as in stars.bin
    const p = enu(ra, dec, t), q = C.project(p);
    if (!q || q[0] < -10 || q[0] > 1290 || q[1] < -10 || q[1] > 730) continue;
    ctx.globalAlpha = p[2] < 0 ? .3 : 1; ctx.fillStyle = col.star(bv);
    ctx.beginPath(); ctx.arc(q[0], q[1], Math.max(1.5, (6.6 - mag) * 1.05), 0, 7); ctx.fill();
    if (name && mag < (S.view.fov < 50 ? 4 : 1.8)) names.push([name, q, p[2] < 0]);
  }
  ctx.globalAlpha = 1; ctx.font = "26px system-ui";
  for (const o of OBJECTS) {
    if (o.kind === "star" || (S.noSD && o.kind !== "planet")) continue;
    if (o.kind === "deep" && !(S.view.fov < 40 && o.mag < 10)) continue;
    if (o.kind === "messier" && !(o.mag < 6.5 || S.view.fov < 60)) continue;
    const p = vecOf(o), q = C.project(p); if (!q) continue;
    ctx.globalAlpha = p[2] < 0 ? .3 : 1; ctx.strokeStyle = ctx.fillStyle = o.kind === "sat" || o.kind === "planet" ? (n ? "#ff5a4d" : "#ffc65c") : col.deep;
    ctx.beginPath(); o.kind === "sat" ? ctx.rect(q[0] - 9, q[1] - 9, 18, 18) : ctx.arc(q[0], q[1], 11, 0, 7); ctx.stroke();
    label(o.name, q[0] + 18, q[1] + 8);
  }
  ctx.globalAlpha = 1; ctx.fillStyle = col.text;
  for (const [name, q] of names) label(name, q[0] + 14, q[1] - 8);
  if (S.sel) { const q = C.project(vecOf(S.sel)); if (q) { ctx.strokeStyle = col.sel; ctx.lineWidth = 4; ctx.beginPath(); ctx.arc(q[0], q[1], 32, 0, 7); ctx.stroke(); } }
  if (S.follow) { ctx.strokeStyle = col.text; ctx.lineWidth = 2; ctx.beginPath(); ctx.arc(640, 360, 44, 0, 7); for (const [x, y] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) { ctx.moveTo(640 + x * 30, 360 + y * 30); ctx.lineTo(640 + x * 62, 360 + y * 62); } ctx.stroke(); }
  if (S.guide) guideArrow(C);
}
function guidance() {
  const t = altAz(vecOf(S.guide)), da = ((t.az - S.point.az + 540) % 360) - 180, dl = t.alt - S.point.alt;
  const a = vecAltAz(t.az, t.alt), b = vecAltAz(S.point.az, S.point.alt);
  const sep = Math.acos(Math.max(-1, Math.min(1, a[0] * b[0] + a[1] * b[1] + a[2] * b[2]))) / D;
  return { da, dl, sep, below: t.alt < 0 };
}
function guideArrow(C) {
  const p = vecOf(S.guide), q = C.project(p);
  if (q && q[0] > 60 && q[0] < 1220 && q[1] > 150 && q[1] < 570) return;
  const a = Math.atan2(-C.dot(p, C.u), C.dot(p, C.r));
  ctx.save(); ctx.translate(640 + 250 * Math.cos(a), 360 + 190 * Math.sin(a)); ctx.rotate(a);
  ctx.fillStyle = S.night ? "#ff5a4d" : "#ffc65c"; ctx.beginPath(); ctx.moveTo(70, 0); ctx.lineTo(-10, -50); ctx.lineTo(-10, -20); ctx.lineTo(-70, -20); ctx.lineTo(-70, 20); ctx.lineTo(-10, 20); ctx.lineTo(-10, 50); ctx.fill(); ctx.restore();
}

/* ---------- widgets ---------- */
const esc = s => String(s).replace(/[&<>"]/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
const btn = (label, act, cls = "", extra = "") => `<button class="b ${cls}" data-act="${esc(act)}" ${extra}>${label}</button>`;
const icon = d => `<svg width="34" height="30" viewBox="0 0 32 28" fill="none" stroke="currentColor" stroke-width="2.6" aria-hidden="true">${d}</svg>`;
const ageText = () => { const m = Math.floor((S.clock - S.aligned) / 60000); return m < 1 ? "Aligned just now" : `Aligned ${m} min ago`; };
const batteryLevel = () => S.lowBatt ? 14 : 86;
function statusBar() {
  const gps = S.noFix ? `<span class="warn">No GPS fix</span>` : "GPS 14 sats";
  const wifi = S.screen === "web" || S.screen === "phone" ? "Setup network" : S.offline ? `<span class="dim">Offline</span>` : esc(S.joined || "Offline");
  const align = S.aligned === null ? `<span class="warn">Not aligned</span>` : `<span id="age">${ageText()}</span>`;
  const batt = S.noBatt ? "USB power" : `<span class="${S.lowBatt ? "bad" : ""}">${batteryLevel()}%${S.lowBatt ? " low" : " ⚡"}</span>`;
  const b = (to, html, name) => `<button data-act="go:${to}" aria-label="${name}">${html}</button>`;
  return `<nav class="bar" aria-label="Status">
  ${b("gps", icon('<circle cx="16" cy="14" r="8"/><path d="M16 1v7M16 20v7M3 14h7M22 14h7"/>') + gps, `GPS, ${S.noFix ? "no fix" : "fix"}`)}
  ${b("wifi", icon('<path d="M3 10q13-11 26 0M8 16q8-7 16 0"/><circle cx="16" cy="22" r="2.5"/>' + (S.offline ? '<path d="M4 2l24 24"/>' : "")) + wifi, "Wi-Fi networks")}
  ${b("status", icon('<path d="M8 3h11l6 6v16H8z"/>' + (S.noSD ? '<path d="M11 13l10 9M21 13l-10 9"/>' : "")) + (S.noSD ? '<span class="bad">No card</span>' : "SD"), "SD card status")}
  <span class="sp"></span>
  ${b("align", align, "Alignment")}
  ${b("status", `<span id="clock">${timeText()}</span>`, "Time")}
  ${b("status", icon('<rect x="1" y="7" width="26" height="14" rx="3"/><path d="M29 11v6"/>') + batt, "Power")}</nav>`;
}
const dock = () => `<div class="dock">${btn("Search", "go:search")}${btn(S.follow ? "Following" : "Follow", "follow", S.follow ? "pri" : "", `aria-pressed="${S.follow}"`)}${btn("Align", "go:align")}${btn("Night", "night", S.night ? "pri" : "", `aria-pressed="${S.night}"`)}${btn("Settings", "go:settings")}</div>`;
const page = (title, body, right = "", after = "") => `<section class="page" aria-label="${title}"><div class="head">${btn("‹ Back", "back")}<h2>${title}</h2><span class="sp"></span>${right}</div><div class="body">${body}</div>${after}</section>`;
function keyboard(done) {
  const rows = S.sym ? ["1234567890", "!@#$%^&*()", "-_=+[]{};:", "'\",.<>/?\\|"] : ["1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm,.-"];
  const key = c => { const k = S.shift ? c.toUpperCase() : c; return btn(esc(k), "key:" + k); };
  return `<div class="kb">${rows.map(r => `<div>${[...r].map(key).join("")}</div>`).join("")}<div>
  ${btn(S.shift ? "⇧ on" : "⇧ Shift", "shift", "wide")}${btn(S.sym ? "abc" : "#+=", "sym", "wide")}${btn("Space", "key: ", "wide")}${btn("⌫ Delete", "del", "wide")}${done}</div></div>`;
}
/* Keyboard screens take the whole panel: with the status bar the keys do not fit in 720 px. */
const typingPage = (title, value, placeholder, middle, done, right = "", leave = "back") =>
  `<section class="page full" aria-label="${title}"><div class="head">${btn("‹ Back", leave)}${field(value, placeholder)}${right}</div><div class="mid">${middle}</div>${keyboard(done)}</section>`;
const field = (value, placeholder) => `<div class="field" aria-live="off">${value ? esc(value) : `<span class="dim">${placeholder}</span>`}<span aria-hidden="true">|</span></div>`;
const row = (act, left, right = "", extra = "") => `<button class="row" data-act="${esc(act)}" ${extra}><span>${left}</span><span class="sp"></span><span>${right}</span></button>`;
const toggle = (label, key) => row("toggle:" + key, label, `<span class="sw"></span>`, `role="switch" aria-checked="${!!S[key]}"`);
const upText = o => { const a = altAz(vecOf(o)).alt; return a > 0 ? `<span class="good">Up ${a.toFixed(0)}°</span>` : `<span class="dim">Below horizon</span>`; };

function results() {
  let list = OBJECTS;
  const q = S.input.trim().toLowerCase();
  if (q) list = list.filter(o => o.name.toLowerCase().startsWith(q) || o.sub.toLowerCase().includes(q));
  else if (S.cat === "bright") list = list.filter(o => o.mag < 2 && altAz(vecOf(o)).alt > 5);
  else list = list.filter(o => o.kind === S.cat);
  if (S.noSD) list = list.filter(o => o.kind === "planet" || (o.kind === "star" && o.mag < 4));
  return [...list].sort((a, b) => (q && (b.name.toLowerCase() === q) - (a.name.toLowerCase() === q)) || a.mag - b.mag).slice(0, 12);
}

/* ---------- screens ---------- */
const SCREENS = {
  sky() {
    const chips = [];
    if (S.noSD) chips.push(btn("No SD card: bright stars only", "go:status", "float danger", 'style="left:16px;top:104px"'));
    else if (S.aligned === null) chips.push(btn("Directions not set. Align now", "go:align", "float", 'style="left:16px;top:104px"'));
    return statusBar() + chips.join("") + btn("Track ISS (example)", "guide:ISS", "float", 'style="right:16px;top:104px"') +
      `<div class="card float" id="readout" style="left:16px;bottom:128px;padding:10px 18px;pointer-events:none"></div>` +
      btn("+", "zoom:-1", "float", 'style="right:16px;bottom:232px" aria-label="Zoom in"') + btn("−", "zoom:1", "float", 'style="right:16px;bottom:128px" aria-label="Zoom out"') + dock();
  },
  info() {
    const o = S.sel, a = altAz(vecOf(o)), rs = riseSet(o);
    return statusBar() + `<section class="sheet" aria-label="Object details"><div style="display:flex;gap:12px"><div><h2>${esc(o.name)}</h2><div class="dim">${esc(o.sub)}</div></div><span class="sp"></span>${btn("✕", "close", "", 'aria-label="Close details"')}</div>
    <dl class="kv" id="facts"><dt>Altitude</dt><dd>${a.alt.toFixed(1)}°${a.alt < 0 ? " (below)" : ""}</dd><dt>Azimuth</dt><dd>${a.az.toFixed(1)}°</dd>${o.kind === "sat" ? "" : `<dt>Magnitude</dt><dd>${o.mag > 90 ? "not listed" : o.mag.toFixed(1)}</dd><dt>RA</dt><dd>${hms(o.ra)}</dd><dt>Dec</dt><dd>${dms(o.dec)}</dd>`}<dt>${rs[0]}</dt><dd>${rs[1]}</dd></dl>
    <span class="sp"></span>${btn("Guide me there", "guide:" + o.name, "pri")}${o.kind === "sat" ? "" : btn("Align on this", "alignon:" + o.name)}</section>`;
  },
  guide() {
    const g = guidance(), there = g.sep < 4;
    return statusBar() + `<div class="card float" style="left:16px;top:104px;width:520px" id="guidecard"><h2>${esc(S.guide.name)}</h2>
    ${g.below ? `<p class="warn">Below the horizon now. ${riseSet(S.guide).join(" ")}.</p>` : there ? `<p class="good" style="font-size:44px">✓ On target</p>` :
      `<p style="font-size:40px">${Math.abs(g.da) > 2 ? `Turn ${g.da > 0 ? "right" : "left"} ${Math.abs(g.da).toFixed(0)}°` : "Direction good"}<br>${Math.abs(g.dl) > 2 ? `Tilt ${g.dl > 0 ? "up" : "down"} ${Math.abs(g.dl).toFixed(0)}°` : "Height good"}</p>`}
    ${S.aligned === null ? '<p class="warn">Not aligned: left and right may be wrong.</p>' : ""}</div>
    <div class="dock">${btn("Stop guiding", "stopguide", "danger")}${btn("Object details", "details")}${btn("Align", "go:align")}</div>`;
  },
  search() {
    const cats = [["bright", "Bright now"], ["planet", "Planets"], ["messier", "Messier"], ["sat", "Satellites"]];
    const list = results(), none = `No match for “${esc(S.input)}”. Try Vega or M31.`;
    if (S.typing) return typingPage("Search by name", S.input, "Name or number",
      list.length ? list.slice(0, 3).map(o => btn(`${esc(o.name)} ${altAz(vecOf(o)).alt > 0 ? "" : "· below"}`, "pick:" + o.name)).join("") : `<p role="status">${none}</p>`,
      btn("All results", "typing", "wide pri"), btn("Clear", "clear"), "typing");
    return statusBar() + page("Find an object",
      `<div class="chips">${cats.map(([k, t]) => btn(t, "cat:" + k, !S.input && S.cat === k ? "pri" : "", `aria-pressed="${!S.input && S.cat === k}"`)).join("")}</div>
      ${list.length ? list.map(o => row("pick:" + o.name, `<b>${esc(o.name)}</b> <span class="dim">${o.sub === o.name ? "" : esc(o.sub)}</span>`, upText(o))).join("") : `<p style="padding:24px">${S.input ? none : "Nothing in this group is above the horizon now."}</p>`}`,
      `${S.input ? btn(esc(S.input) + " ✕", "clear") : ""}${btn("Type a name", "typing", "pri")}`);
  },
  align() {
    const o = byName(S.alignTarget), a = altAz(vecOf(o)), dirs = ["north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"];
    return statusBar() + page("Align the map", `<div class="cols" style="grid-template-columns:1.3fr 1fr">
    <div class="card"><p>1. Find <b>${esc(o.name)}</b>, ${a.alt > 0 ? `${a.alt < 30 ? "low" : "high"} in the ${dirs[Math.round(a.az / 45) % 8]}` : "<span class='warn'>below the horizon: choose another</span>"}.</p>
    <p>2. Hold the tablet flat, screen up.</p><p>3. Point the top edge at ${esc(o.name)}.</p><p>4. Hold still, then press <b>Set heading</b>.</p><p class="dim">Do not align on the Sun.</p></div>
    <div class="card" style="display:flex;justify-content:center"><svg viewBox="70 0 260 310" height="270" role="img" aria-label="Tablet lying flat, top edge pointing at the object" style="color:var(--ink)"><path d="M200 8l8 18 19 3-14 13 4 19-17-10-17 10 4-19-14-13 19-3z" fill="currentColor"/><path d="M200 160V85m-14 18 14-20 14 20" stroke="currentColor" stroke-width="6" fill="none"/><path d="M120 180h160l45 110H75z" fill="none" stroke="currentColor" stroke-width="5"/><text x="200" y="215" fill="currentColor" font-size="24" text-anchor="middle">top edge</text></svg></div></div>`,
      "", `<div class="head">${btn("Choose another object", "chooser")}<span class="sp"></span>${btn("Set heading", "setheading", "pri", a.alt > 0 ? "" : "disabled")}</div>`);
  },
  chooser() {
    const list = OBJECTS.filter(o => o.mag < 1.5 && o.kind !== "sat" && altAz(vecOf(o)).alt > 5).sort((a, b) => a.mag - b.mag);
    return statusBar() + page("Align on which object?", list.map(o => row("alignon:" + o.name, `<b>${esc(o.name)}</b>`, upText(o))).join(""));
  },
  gps() {
    const c = S.calib;
    return statusBar() + page("GPS and motion", `<div class="cols" style="grid-template-columns:1fr 1fr">
    <div class="card"><h2 class="${S.noFix ? "warn" : "good"}">${S.noFix ? "Searching for satellites" : "3D fix"}</h2><dl class="kv"><dt>Satellites used</dt><dd>${S.noFix ? 0 : 14}</dd><dt>Position</dt><dd>${S.lat.toFixed(2)}, ${S.lon.toFixed(2)}</dd><dt>From</dt><dd>${S.manual ? "typed by you" : S.noFix ? "last saved fix" : "GPS"}</dd><dt>Time from</dt><dd>${S.noFix ? "clock chip" : "GPS"}</dd></dl></div>
    <div class="card"><h2>Motion sensor</h2><p>${c === null ? "Calibrate with the tablet lying still. It takes 5 seconds." : c < 100 ? "Hold still…" : "<span class='good'>✓ Calibrated just now</span>"}</p>${c !== null && c < 100 ? `<div class="prog"><i style="width:${c}%"></i></div>` : ""}<p style="margin-top:18px">${btn("Calibrate", "calibrate", "", c !== null && c < 100 ? "disabled" : "")}</p></div></div>`,
      btn("Type a location", "go:location"));
  },
  location() {
    return typingPage("Type a location", S.input, "Latitude, longitude",
      S.error ? `<p class="bad" role="alert">${S.error}</p>` : `<p class="dim">South and west are negative. Example: 40.0, -90.0</p>`, btn("Save", "savelocation", "wide pri"));
  },
  settings() {
    return statusBar() + page("Settings", `<div class="cols" style="grid-template-columns:1fr 1fr"><div>
    ${row("go:wifi", "Wi-Fi networks", "›")}${row("go:update", "Object database", "›")}${row("go:web", "Set up from a phone", "›")}${row("go:gps", "GPS and motion", "›")}${row("go:status", "Status and problems", "›")}</div>
    <div>${toggle("Constellation lines", "lines")}${toggle("Night (red) mode", "night")}${row("cycle:mag", "Faintest star", `mag ${S.mag}`)}${row("cycle:bright", "Brightness", `${S.bright}%`)}</div></div>`);
  },
  wifi() {
    return statusBar() + page("Saved networks", S.nets.length ? S.nets.map(n => `<div class="row"><span><b>${esc(n.ssid)}</b> <span class="dim">${n.builtIn ? "built in" : ""}</span></span><span class="sp"></span>
    ${n.ssid === S.joined && !S.offline ? '<span class="good">✓ Connected</span>' : btn("Join", "join:" + n.ssid)}${btn("Forget", "forget:" + n.ssid, "danger", `aria-label="Forget ${esc(n.ssid)}"`)}</div>`).join("")
      : `<p style="padding:24px">No saved networks. Scan to add one. The sky map works without Wi-Fi; only updates need it.</p>`, btn("Scan", "scan", "pri"));
  },
  scan() {
    const found = S.offline ? [] : [["CoffeeShop", "Password", "Strong"], ["Neighbour-2G", "Password", "Fair"], ["Library Guest", "Open", "Weak"]];
    return statusBar() + page("Networks nearby", S.scanning ? `<p style="padding:24px" role="status">Scanning… this takes about 4 seconds.</p>` :
      (found.length ? found.map(([n, s, q]) => row(s === "Open" ? "openjoin:" + n : "net:" + n, `<b>${n}</b>`, `<span class="dim">${s} · ${q}</span>`)).join("") : `<p style="padding:24px">No networks found. Move closer to the router, then scan again.</p>`) +
      row("net:", "Other network…", "›") + `<p class="dim" style="padding:12px">Only 2.4 GHz networks can be seen.</p>`, btn("Scan again", "scan", "", S.scanning ? "disabled" : ""));
  },
  password() {
    const naming = !S.pick;
    return typingPage(naming ? "Network name" : "Password", naming || S.show ? S.input : "•".repeat(S.input.length), naming ? "Network name" : "Password",
      S.error ? `<p class="bad" role="alert">${S.error}</p>` : `<p class="dim">${naming ? "Type the network's name exactly." : `Password for <b>${esc(S.pick)}</b>, 8 to 63 characters.`}</p>`,
      btn(naming ? "Next" : "Save and join", "savenet", "wide pri"), naming ? "" : btn(S.show ? "Hide" : "Show", "show"));
  },
  update() {
    const u = S.update;
    return statusBar() + page("Object database", `<div class="cols" style="grid-template-columns:1fr 1fr">
    <div class="card"><h2>On the card</h2>${S.noSD ? '<p class="bad">No SD card. Insert one to store the database.</p>' : `<dl class="kv"><dt>Stars</dt><dd>${STARS.length.toLocaleString("en-US")}</dd><dt>Deep sky</dt><dd>${DSO.length.toLocaleString("en-US")}</dd><dt>Satellite orbits</dt><dd class="${S.satAge > 3 ? "warn" : "good"}">${S.satAge === 0 ? "just updated" : S.satAge + " days old"}</dd></dl>`}</div>
    <div class="card">${!u ? `<p>Satellite orbits go stale in days. Stars rarely change.</p><p>${btn("Update satellites", "update:sat", "pri", S.noSD ? "disabled" : "")}</p><p style="margin-top:12px">${btn("Update stars and deep sky", "update:stars", "", S.noSD ? "disabled" : "")}</p>`
      : u.error ? `<h2 class="bad">Update failed</h2><p role="alert">${u.error}</p><p>Your current data is unchanged.</p>${btn("OK", "updateclose", "pri")}`
        : u.done ? `<h2 class="good">✓ Updated</h2><p>${u.done}</p>${btn("OK", "updateclose", "pri")}`
          : `<h2>Downloading…</h2><div class="prog"><i style="width:${u.p}%"></i></div><p>Your current data stays in use until this finishes.</p>${btn("Cancel", "updateclose")}`}</div></div>`);
  },
  web() {
    return statusBar() + page("Set up from a phone", `<div class="cols" style="grid-template-columns:330px 1fr">
    <div class="card" style="display:flex;justify-content:center;align-items:center"><div style="text-align:center"><div class="qr" role="img" aria-label="Placeholder for the QR code to join the setup network"></div><p class="dim">QR placeholder</p></div></div>
    <div class="card"><p>1. Scan the code to join <b>SkyMap-4F2A</b>.</p><p>2. Open <b>http://192.168.4.1</b></p><p>3. Type this PIN:</p><p style="font-size:72px;letter-spacing:14px">${S.pin}</p><p class="dim">Closes after 10 minutes without use.</p>
    <p>${btn("Stop setup", "back", "danger")} ${btn("Show phone page", "go:phone")}</p></div></div>`);
  },
  phone() {
    return statusBar() + page("What the phone shows", `<div class="phone"><h3>Sky Map setup</h3><p role="status"><b>${S.phoneMsg}</b></p><p><b>Saved:</b> ${S.nets.map(n => esc(n.ssid)).join(", ") || "none"}</p>
    <form data-form="net"><label>Network name<input name="ssid" required maxlength="32"></label><label>Password (blank if open)<input name="pass" type="password" minlength="8" maxlength="63"></label><button>Save network</button></form>
    <form data-form="loc"><label>Latitude<input name="lat" type="number" step="any" min="-90" max="90" required></label><label>Longitude<input name="lon" type="number" step="any" min="-180" max="180" required></label><button>Save location</button></form></div>`);
  },
  status() {
    const items = [];
    if (S.noSD) items.push(['<b class="bad">No SD card.</b> Only bright stars and planets.', "Try again", "retrysd"]);
    if (S.noFix) items.push(['<b class="warn">No GPS fix.</b> Using the last location.', "Details", "go:gps"]);
    if (S.aligned === null) items.push(['<b class="warn">Not aligned.</b> Directions may be wrong.', "Align", "go:align"]);
    if (S.lowBatt) items.push(['<b class="bad">Battery 14%.</b> Connect USB-C power.', "", ""]);
    if (S.satAge > 3) items.push([`<b class="warn">Satellite data ${S.satAge} days old.</b> Passes may be off.`, "Update", "go:update"]);
    return statusBar() + page("Status", items.length ? items.map(([text, label, act]) => `<div class="row"><span>${text}</span><span class="sp"></span>${label ? btn(label, act) : ""}</div>`).join("") : '<p class="good" style="padding:24px">✓ Everything is working.</p>');
  }
};

function render() {
  const held = document.activeElement, key = held?.dataset?.act;
  const nth = key ? [...ui.querySelectorAll(`[data-act="${CSS.escape(key)}"]`)].indexOf(held) : 0;   // some controls share an action
  dev.classList.toggle("night", S.night);
  $("#dim").style.opacity = (100 - S.bright) / 140;
  let html = SCREENS[S.screen]();
  if (S.confirm) html += `<div class="scrim"><div class="card" role="alertdialog" aria-label="Forget network" style="width:720px"><h2>Forget ${esc(S.confirm)}?</h2><p>The saved password is deleted. You will need to type it again to reconnect.</p><p style="display:flex;gap:16px;margin-top:20px">${btn("Keep", "keep", "pri")}${btn("Forget network", "reallyforget", "danger")}</p></div></div>`;
  // While a dialog is open nothing behind it can be reached; a full page also hides the map from the keyboard.
  cv.inert = !!S.confirm || !["sky", "info", "guide"].includes(S.screen);
  const moved = S.shown !== S.screen;
  S.shown = S.screen;
  ui.innerHTML = html;
  if (S.confirm) [...ui.children].forEach(node => { node.inert = !node.classList.contains("scrim"); });
  if (S.confirm) ui.querySelector('[data-act="keep"]').focus();
  else if (key) {
    const same = ui.querySelectorAll(`[data-act="${CSS.escape(key)}"]`)[Math.max(0, nth)];
    (same || (moved ? ui.querySelector(".page button, .sheet button, button") : null))?.focus({ preventScroll: true });
  }
  if (moved) say(ui.querySelector("section")?.getAttribute("aria-label") || "Sky map");
  readout(); draw();
}
function readout() { const r = $("#readout"); if (r) r.textContent = `Az ${S.view.az.toFixed(0)}° · Alt ${S.view.alt.toFixed(0)}° · Field ${S.view.fov.toFixed(0)}°${S.follow ? "" : " · panned"}`; }
function go(screen) {
  if (screen === S.screen) return;
  if (screen === "sky") S.stack = []; else S.stack.push(S.screen);
  S.screen = screen; S.error = ""; S.typing = false;
  if (["search", "location"].includes(screen)) S.input = "";
  render();
}
function back() { S.screen = S.stack.pop() || "sky"; S.error = ""; S.typing = false; if (S.screen === "sky") S.sel = null; render(); }
const say = text => { $("#live").textContent = text; };
function followNow() { S.follow = true; Object.assign(S.view, { az: S.point.az, alt: S.point.alt }); }
function centre(o) { const a = altAz(vecOf(o)); S.follow = false; Object.assign(S.view, { az: a.az, alt: Math.max(-10, Math.min(85, a.alt)) }); }
function zoom(f) { S.view.fov = Math.max(30, Math.min(120, S.view.fov * f)); readout(); draw(); }
function scan() { S.scanning = true; render(); setTimeout(() => { S.scanning = false; if (S.screen === "scan") render(); say("Scan finished"); }, 1500); }
function update(kind) {
  S.update = { p: 0, kind }; render();
  const mine = S.update;
  const step = () => {
    if (S.update !== mine) return;                     // cancelled
    mine.p += 10;
    if (S.offline) mine.error = "No Wi-Fi connection. Join a network, then try again.";
    else if (kind === "sat" && S.satDown && mine.p >= 30) mine.error = "The satellite server did not answer. Try again later.";
    else if (mine.p >= 100) { mine.done = kind === "sat" ? "Satellite orbits are current." : "Star and deep-sky files are current."; if (kind === "sat") S.satAge = 0; }
    if (S.screen === "update") render();
    if (!mine.error && !mine.done) setTimeout(step, 300);
  };
  setTimeout(step, 300);
}
function addNet(ssid) { if (!S.nets.some(n => n.ssid === ssid) && S.nets.length < 16) S.nets.push({ ssid }); if (!S.offline) S.joined = ssid; }

const ACT = {
  go, back, night() { S.night = !S.night; render(); },
  follow() { S.follow ? (S.follow = false) : followNow(); render(); },
  zoom(d) { zoom(d > 0 ? 1.25 : .8); },
  close() { S.sel = null; back(); },
  guide(name) { S.guide = byName(name); S.sel = null; followNow(); S.stack = ["sky"]; S.screen = "guide"; render(); },
  stopguide() { S.guide = null; go("sky"); },
  details() { S.sel = S.guide; go("info"); },
  cat(c) { S.cat = c; S.input = ""; render(); },
  typing() { S.typing = !S.typing; render(); },
  clear() { S.input = ""; render(); },
  pick(name) { S.sel = byName(name); centre(S.sel); S.typing = false; go("info"); },
  key(k) { if (S.input.length < 63) S.input += k; if (S.shift) S.shift = false; S.error = ""; render(); },
  del() { S.input = S.input.slice(0, -1); render(); },
  shift() { S.shift = !S.shift; render(); },
  sym() { S.sym = !S.sym; render(); },
  show() { S.show = !S.show; render(); },
  chooser() { go("chooser"); },
  alignon(name) { S.alignTarget = name; S.sel = null; if (S.screen === "chooser") back(); else go("align"); },
  setheading() { S.aligned = S.clock; followNow(); say("Heading set"); go("sky"); },
  calibrate() { S.calib = 0; render(); const t = setInterval(() => { S.calib += 10; if (S.calib >= 100) clearInterval(t); if (S.screen === "gps") render(); }, 400); },
  savelocation() {
    const m = S.input.match(/^\s*(-?\d+(\.\d+)?)\s*,\s*(-?\d+(\.\d+)?)\s*$/);
    if (!m || Math.abs(+m[1]) > 90 || Math.abs(+m[3]) > 180) { S.error = "Type two numbers with a comma, for example 40.0, -90.0"; return render(); }
    S.lat = +m[1]; S.lon = +m[3]; S.manual = true; back();
  },
  toggle(k) { S[k] = !S[k]; render(); },
  cycle(k) { const set = k === "mag" ? [4, 5, 6, 6.5] : [100, 70, 40, 20]; S[k] = set[(set.indexOf(S[k]) + 1) % set.length]; render(); },
  join(n) { if (!S.offline) S.joined = n; render(); say(S.offline ? "Not in range" : "Connected"); },
  forget(n) { S.confirm = n; render(); },
  keep() { S.confirm = null; render(); },
  reallyforget() { S.nets = S.nets.filter(n => n.ssid !== S.confirm); if (S.joined === S.confirm) S.joined = null; S.confirm = null; render(); },
  scan() { go("scan"); scan(); },
  net(n) { S.pick = n; S.input = ""; S.show = false; go("password"); },
  openjoin(n) { addNet(n); go("wifi"); },
  savenet() {
    if (!S.pick) { if (!S.input) { S.error = "Type the network name."; return render(); } if (S.input.length > 32) { S.error = "Names are at most 32 characters."; return render(); } S.pick = S.input; S.input = ""; return render(); }
    if (S.input.length < 8) { S.error = "That password is too short. It needs at least 8 characters."; return render(); }
    addNet(S.pick); S.input = ""; S.stack = ["sky", "settings"]; S.screen = "wifi"; render();
  },
  update, updateclose() { S.update = null; render(); },
  retrysd() { render(); say(S.noSD ? "Still no card" : "Card found"); }
};

document.addEventListener("click", e => {
  const demo = e.target.closest("[data-demo]");
  if (demo) {
    const [da, dl] = { up: [0, 10], down: [0, -10], left: [-15, 0], right: [15, 0] }[demo.dataset.demo];
    S.point.az = (S.point.az + da + 360) % 360; S.point.alt = Math.max(-20, Math.min(85, S.point.alt + dl));
    if (S.follow) followNow();
    return render();
  }
  const el = e.target.closest("#ui [data-act]");
  if (!el || el.disabled) return;
  const at = el.dataset.act.indexOf(":");
  at < 0 ? ACT[el.dataset.act]() : ACT[el.dataset.act.slice(0, at)](el.dataset.act.slice(at + 1));
});
document.addEventListener("change", e => { const k = e.target.dataset.sim; if (k) { S[k] = e.target.checked; render(); } });
document.addEventListener("submit", e => {
  e.preventDefault();
  const f = e.target.elements;
  if (e.target.dataset.form === "net") { addNet(f.ssid.value); S.phoneMsg = "Network saved."; }
  else { S.lat = +f.lat.value; S.lon = +f.lon.value; S.manual = true; S.phoneMsg = "Location saved."; }
  render();
});
document.addEventListener("keydown", e => {
  if (e.key === "Escape") { if (S.confirm) ACT.keep(); else if (S.screen !== "sky") back(); }
  if (e.target !== cv) return;
  const step = S.view.fov / 12, move = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, step], ArrowDown: [0, -step] }[e.key];
  if (move) { e.preventDefault(); pan(...move); } else if (e.key === "+" || e.key === "=") zoom(.8); else if (e.key === "-") zoom(1.25);
});
function pan(daz, dalt) {
  if (S.follow) { S.follow = false; if (S.screen === "sky") setTimeout(render); }
  S.view.az = (S.view.az + daz + 360) % 360; S.view.alt = Math.max(-20, Math.min(85, S.view.alt + dalt)); readout(); draw();
}
/* Tap and drag. A tap is acted on at release, as on the device. */
let drag = null;
const local = e => { const r = cv.getBoundingClientRect(); return [(e.clientX - r.left) * 1280 / r.width, (e.clientY - r.top) * 720 / r.height]; };
cv.addEventListener("pointerdown", e => { const [x, y] = local(e); drag = { x, y, x0: x, y0: y, moved: false }; try { cv.setPointerCapture(e.pointerId); } catch { /* synthetic events */ } });
cv.addEventListener("pointermove", e => {
  if (!drag) return;
  const [x, y] = local(e);
  if (!drag.moved && Math.hypot(x - drag.x0, y - drag.y0) < 14) return;
  drag.moved = true; const k = S.view.fov / 1280; pan(-(x - drag.x) * k, (y - drag.y) * k); drag.x = x; drag.y = y;
});
cv.addEventListener("pointerup", e => {
  if (!drag) return;
  const moved = drag.moved; drag = null;
  if (moved || !["sky", "info"].includes(S.screen)) return;
  const [x, y] = local(e), C = camera();
  let best = null, score = 44;
  for (const o of OBJECTS) {
    if (S.noSD && !(o.kind === "planet" || (o.kind === "star" && o.mag < 4))) continue;
    if (o.kind === "star" && o.mag > S.mag) continue;
    if (o.kind === "deep" && S.view.fov >= 40) continue;
    if (o.kind === "messier" && !(o.mag < 6.5 || S.view.fov < 60)) continue;
    const q = C.project(vecOf(o)); if (!q) continue;
    const d = Math.hypot(q[0] - x, q[1] - y) + Math.min(o.mag, 10);   // brighter wins a near tie
    if (d < score) { best = o; score = d; }
  }
  if (best) { S.sel = best; say(best.name + " selected"); S.screen === "info" ? render() : go("info"); }
});
cv.addEventListener("wheel", e => { e.preventDefault(); zoom(e.deltaY > 0 ? 1.08 : .93); }, { passive: false });

function fit() { dev.style.transform = `scale(${$("#stage").clientWidth / 1280})`; }
addEventListener("resize", fit);
setInterval(() => {                                     // one tick a second, without rebuilding forms or focus
  S.clock += 1000; draw();
  const c = $("#clock"); if (c) c.textContent = timeText();
  const age = $("#age"); if (age) age.textContent = ageText();
  if (S.screen === "guide") { const t = document.createElement("template"); t.innerHTML = SCREENS.guide(); $("#guidecard").innerHTML = t.content.querySelector("#guidecard").innerHTML;
    const there = guidance().sep < 4; if (there && !S.there) say("On target"); S.there = there; }
}, 1000);
fit();
if (SCREENS[location.hash.slice(1)] && !["info", "guide"].includes(location.hash.slice(1))) S.screen = location.hash.slice(1);
render();
