// Every screen and state, for looking at: __show("name", {night, bad}). __STATES lists the names.
(() => {
  const base = JSON.parse(JSON.stringify({ ...S, sel: null, guide: null }));
  const obj = n => OBJECTS.find(o => o.name === n);
  const states = {
    sky: {}, "sky-nocard": { screen: "sky", noSD: true }, info: { screen: "info", sel: "Betelgeuse" }, "info-sat": { screen: "info", sel: "ISS" },
    "info-m": { screen: "info", sel: "M42" }, "info-below": { screen: "info", sel: "Vega", clockAdd: 4 * 3600e3 }, guide: { screen: "guide", guide: "ISS" },
    search: { screen: "search" }, "search-type": { screen: "search", typing: true, input: "m4" }, "search-none": { screen: "search", typing: true, input: "zzz" }, "search-results": { screen: "search", input: "m4" },
    align: { screen: "align" }, chooser: { screen: "chooser" }, gps: { screen: "gps" }, calibrating: { screen: "gps", calib: 40 }, calibrated: { screen: "gps", calib: 100 },
    location: { screen: "location" }, "location-bad": { screen: "location", input: "99", error: "Type two numbers: latitude, longitude." },
    settings: { screen: "settings" }, wifi: { screen: "wifi" }, "wifi-empty": { screen: "wifi", nets: [] }, confirm: { screen: "wifi", confirm: "Phone hotspot" },
    scanning: { screen: "scan", scanning: true }, scan: { screen: "scan" }, "name": { screen: "password", pick: null }, password: { screen: "password", pick: "CoffeeShop", input: "x".repeat(63), show: true },
    "password-bad": { screen: "password", pick: "CoffeeShop", input: "abc", error: "That password is too short. It needs at least 8 characters." },
    update: { screen: "update" }, downloading: { screen: "update", update: { p: 40, kind: "sat" } }, "update-failed": { screen: "update", update: { p: 30, error: "The satellite server did not answer. Try again later." } },
    "update-done": { screen: "update", update: { p: 100, done: "Satellite orbits are current." } }, web: { screen: "web" }, phone: { screen: "phone" },
    status: { screen: "status" }, "status-ok": { screen: "status", aligned: 1, satAge: 0 }
  };
  window.__STATES = Object.keys(states);
  window.__show = (name, { night = false, bad = false } = {}) => {
    const st = { ...states[name] };
    Object.assign(S, JSON.parse(JSON.stringify(base)), { stack: ["sky"], night }, bad ? { noSD: true, noFix: true, offline: true, lowBatt: true, satDown: true } : {});
    const add = st.clockAdd || 0; delete st.clockAdd;
    Object.assign(S, st); S.clock += add;
    if (st.sel) S.sel = obj(st.sel); if (st.guide) S.guide = obj(st.guide);
    if (S.aligned === 1) S.aligned = S.clock;
    render(); return name;
  };
})();
