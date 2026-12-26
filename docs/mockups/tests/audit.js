window.__audit_all = function () {
  const errs = [];
  const lum = c => { const v = c.match(/\d+(\.\d+)?/g).slice(0, 3).map(x => { x /= 255; return x <= .03928 ? x / 12.92 : ((x + .055) / 1.055) ** 2.4; }); return .2126 * v[0] + .7152 * v[1] + .0722 * v[2]; };
  const bgOf = el => { for (; el; el = el.parentElement) { const b = getComputedStyle(el).backgroundColor, a = b.match(/[\d.]+/g); if (a && (a.length < 4 || +a[3] > .5)) return b; } return "rgb(5,7,13)"; };
  const audit = () => {
    const out = [], dr = dev.getBoundingClientRect(), k = dr.width / 1280; let min = 99;
    ui.querySelectorAll("*").forEach(el => {
      if (el.closest("svg")) return; const r = el.getBoundingClientRect(); if (!r.width) return;
      if (el.matches(".sw") && (r.width / k < 90 || r.height / k < 50)) out.push("SWITCH collapsed");
      const sheet = el.closest(".sheet"); if (sheet && el.matches("button") && r.bottom > sheet.getBoundingClientRect().bottom - 8 * k) out.push("PAST SHEET " + el.textContent);
      const scroller = el.closest(".body,.phone"), R = (r.right - dr.left) / k, B = (r.bottom - dr.top) / k, L = (r.left - dr.left) / k, t = el.textContent.trim().slice(0, 30);
      if (!scroller && (R > 1281 || B > 721 || L < -1)) out.push(`OUT ${el.tagName} ${t} r ${R.toFixed()} b ${B.toFixed()}`);
      if (el.matches("button") && !el.closest(".phone") && (el.offsetHeight < 86 || el.offsetWidth < 86)) out.push(`SMALL ${t} ${el.offsetWidth}x${el.offsetHeight}`);
      if (el.matches(".b,.field,.bar button") && el.scrollWidth > el.clientWidth + 2) out.push("CLIP " + t);
      if (el.matches(".body") && el.scrollHeight > el.clientHeight + 4) out.push("SCROLLS by " + (el.scrollHeight - el.clientHeight));
      if ([...el.childNodes].some(n => n.nodeType === 3 && n.textContent.trim()) && !el.closest(".phone")) {
        const s = getComputedStyle(el); if (parseFloat(s.fontSize) < 24) out.push(`TINY ${s.fontSize} ${t}`);
        if (!el.closest("[disabled]")) { const a = lum(s.color), b = lum(bgOf(el)), c = (Math.max(a, b) + .05) / (Math.min(a, b) + .05); min = Math.min(min, c); if (c < 4.5) out.push(`CONTRAST ${c.toFixed(2)} ${t}`); }
      }
    });
    return { out: [...new Set(out)], min };
  };
  const by = {}, mins = { day: 99, night: 99 }; let count = 0;
  const reset = { night: false, noSD: false, noFix: false, offline: false, lowBatt: false, satDown: false, typing: false, sym: false, shift: false, show: false, error: "", confirm: null, update: null, input: "", scanning: false, pick: "CoffeeShop" };
  const nets = JSON.stringify(S.nets);
  const run = (name, st) => {
    Object.assign(S, reset, { stack: ["sky"], sel: byName("Betelgeuse"), guide: byName("ISS"), screen: name }, st); count++;
    const tag = (S.night ? "night " : "") + (S.noSD ? "bad " : "") + name;
    try { render(); __inset().forEach(o => (by["INSET " + o] = by["INSET " + o] || []).push(tag)); const a = audit(), m = S.night ? "night" : "day"; mins[m] = Math.min(mins[m], a.min); a.out.forEach(o => (by[o] = by[o] || []).push(tag)); }
    catch (e) { errs.push(tag + " " + e.message); }
  };
  for (const night of [false, true]) for (const bad of [false, true]) for (const name of Object.keys(SCREENS)) run(name, { night, noSD: bad, noFix: bad, offline: bad, lowBatt: bad, satDown: bad });
  run("search", { typing: true, input: "m4" }); run("password", { error: "That password is too short. It needs at least 8 characters.", input: "abc" });
  run("password", { input: "x".repeat(63), show: true }); run("wifi", { confirm: "Phone hotspot" });
  run("update", { update: { error: "The satellite server did not answer. Try again later." } }); run("update", { update: { p: 40 } }); run("password", { sym: true, shift: true });
  run("search", { typing: true }); run("search", { typing: true, input: "zzz" }); run("password", { pick: null }); run("settings", { night: true }); run("web", {});
  Object.assign(S, reset, { screen: "sky", stack: [], sel: null, guide: null }); render();
  return [`runs ${count}`, `errors ${errs.join("; ")}`, `min contrast day ${mins.day.toFixed(2)} night ${mins.night.toFixed(2)}`,
    ...Object.entries(by).map(([k, v]) => `${k} :: ${v.length} e.g. ${v[0]}`)].join("\n").replace(/[=&?]/g, " ");
};
// A button inside a row, card or dialog keeps a gap from its container's edge.
window.__inset = function () {
  const out = [], k = document.querySelector("#dev").getBoundingClientRect().width / 1280;
  document.querySelectorAll("#ui .row .b, #ui .card .b, #ui .sheet .b, #ui .dock .b").forEach(el => {
    const a = el.getBoundingClientRect(), c = el.closest(".row,.card,.sheet,.dock").getBoundingClientRect();
    const gap = Math.min(a.left - c.left, a.top - c.top, c.right - a.right, c.bottom - a.bottom) / k;
    if (gap < 5) out.push(`${S.screen}: ${el.getAttribute("aria-label") || el.textContent.trim()} gap ${gap.toFixed(0)}`);
  });
  return out;
};
// Every button is the thing actually hit at its centre (nothing paints over it).
window.__covered = function () {
  return Object.keys(SCREENS).flatMap(name => {
    Object.assign(S, { stack: ["sky"], screen: name, sel: OBJECTS.find(o => o.name === "Betelgeuse"), guide: OBJECTS.find(o => o.name === "ISS"), confirm: null }); render();
    return [...document.querySelectorAll("#ui button")].filter(el => {
      const r = el.getBoundingClientRect(), hit = document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2);
      return hit && !el.contains(hit) && !el.closest(".body,.phone");
    }).map(el => `${name}: ${el.getAttribute("aria-label") || el.textContent.trim()}`);
  });
};
// Separate boxes keep at least 7 px between them, on every screen.
window.__spacing = function () {
  const k = document.querySelector("#dev").getBoundingClientRect().width / 1280, out = new Set();
  for (const name of Object.keys(SCREENS)) {
    Object.assign(S, { stack: ["sky"], screen: name, sel: OBJECTS.find(o => o.name === "Betelgeuse"), guide: OBJECTS.find(o => o.name === "ISS"), confirm: null }); render();
    const boxes = [...document.querySelectorAll("#ui .pill, #ui .head>.b, #ui .head>.field, #ui .card, #ui .body>.row, #ui .sheet, #ui .dock, #ui .float, #ui .chips>.b")];
    const dr = document.querySelector("#dev").getBoundingClientRect();
    [...document.querySelectorAll("#ui .b, #ui .field, #ui .pill, #ui .card, #ui .sheet, #ui .dock, #ui .phone")].filter(el => !el.closest(".body")).forEach(el => {
      const r = el.getBoundingClientRect(), edge = Math.min(r.left - dr.left, r.top - dr.top, dr.right - r.right, dr.bottom - r.bottom) / k;
      if (edge < 6.5) out.add(`${name}: "${(el.getAttribute("aria-label") || el.textContent).trim().slice(0, 16)}" ${edge.toFixed(0)}px from the edge`);
    });
    boxes.forEach((a, i) => boxes.slice(i + 1).forEach(b => {
      if (a.contains(b) || b.contains(a)) return;
      const p = a.getBoundingClientRect(), q = b.getBoundingClientRect(), scroller = el => el.closest(".body");
      if (scroller(a) && scroller(a).scrollHeight > scroller(a).clientHeight + 2) return;
      const gap = Math.max(q.left - p.right, p.left - q.right, q.top - p.bottom, p.top - q.bottom) / k;
      if (gap < 6.5) out.add(`${name}: ${a.className.split(" ")[0]} "${a.textContent.trim().slice(0, 16)}" / ${b.className.split(" ")[0]} "${b.textContent.trim().slice(0, 16)}" ${gap.toFixed(0)}px`);
    }));
  }
  return [...out];
};
