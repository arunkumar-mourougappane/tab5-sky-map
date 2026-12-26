window.__audit_all = function () {
  const errs = [];
  const lum = c => { const v = c.match(/\d+(\.\d+)?/g).slice(0, 3).map(x => { x /= 255; return x <= .03928 ? x / 12.92 : ((x + .055) / 1.055) ** 2.4; }); return .2126 * v[0] + .7152 * v[1] + .0722 * v[2]; };
  const bgOf = el => { for (; el; el = el.parentElement) { const b = getComputedStyle(el).backgroundColor, a = b.match(/[\d.]+/g); if (a && (a.length < 4 || +a[3] > .5)) return b; } return "rgb(5,7,13)"; };
  const audit = () => {
    const out = [], dr = dev.getBoundingClientRect(), k = dr.width / 1280; let min = 99;
    ui.querySelectorAll("*").forEach(el => {
      if (el.closest("svg")) return; const r = el.getBoundingClientRect(); if (!r.width) return;
      if (el.matches(".sw") && (r.width / k < 90 || r.height / k < 50)) out.push("SWITCH collapsed");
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
    try { render(); const a = audit(), m = S.night ? "night" : "day"; mins[m] = Math.min(mins[m], a.min); a.out.forEach(o => (by[o] = by[o] || []).push(tag)); }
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
