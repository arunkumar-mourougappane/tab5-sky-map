window.__flows = async function () {
  const out = [], wait = ms => new Promise(r => setTimeout(r, ms));
  const ok = (name, cond) => out.push((cond ? "pass " : "FAIL ") + name);
  const tap = act => { const el = ui.querySelector(`[data-act="${CSS.escape(act)}"]`); if (!el) throw new Error("no control " + act); el.click(); };
  const type = text => [...text].forEach(c => tap("key:" + c));
  const sim = (key, on) => { const el = document.querySelector(`[data-sim="${key}"]`); el.checked = on; el.dispatchEvent(new Event("change", { bubbles: true })); };
  try {
    tap("go:search"); tap("typing"); type("vega"); tap("pick:Vega"); ok("search opens details", S.screen === "info" && S.sel.name === "Vega");
    tap("guide:Vega"); ok("guide starts", S.screen === "guide" && ui.textContent.includes("Vega")); tap("stopguide"); ok("stop guiding", S.screen === "sky");
    tap("go:align"); tap("chooser"); const first = ui.querySelector('[data-act^="alignon:"]').dataset.act; first && tap(first);
    ok("choose align object", S.screen === "align" && first.endsWith(S.alignTarget)); tap("setheading"); ok("set heading", S.aligned !== null && S.screen === "sky" && !!ui.querySelector('[aria-label="Aligned just now"]'));
    tap("go:wifi"); tap("forget:Cabin"); ok("forget asks first", S.nets.some(n => n.ssid === "Cabin") && !!ui.querySelector('[role="alertdialog"]'));
    ok("background inert under dialog", ui.querySelector(".page").inert && cv.inert);
    tap("keep"); ok("keep keeps", S.nets.some(n => n.ssid === "Cabin")); tap("forget:Cabin"); tap("reallyforget"); ok("forget forgets", !S.nets.some(n => n.ssid === "Cabin"));
    tap("scan"); ok("scan shows progress", ui.textContent.includes("Scanning")); await wait(1700);
    tap("net:CoffeeShop"); type("abc"); tap("savenet"); ok("short password refused", ui.textContent.includes("too short") && S.screen === "password");
    type("defgh"); ok("password hidden", ui.querySelector(".field").textContent.includes("••••••••")); tap("show"); ok("show reveals", ui.querySelector(".field").textContent.includes("abcdefgh"));
    tap("savenet"); ok("saved and joined", S.screen === "wifi" && S.joined === "CoffeeShop"); tap("back"); tap("back"); ok("back to sky", S.screen === "sky");
    tap("go:settings"); tap("go:update"); sim("satDown", true); tap("update:sat"); await wait(1500); ok("satellite failure explained", ui.textContent.includes("did not answer") && S.satAge === 12);
    tap("updateclose"); sim("satDown", false); tap("update:sat"); for (let i = 0; i < 100 && !S.update?.done; i++) await wait(150); ok("update succeeds", S.satAge === 0 && ui.textContent.includes("Updated"));
    tap("updateclose"); tap("update:stars"); tap("updateclose"); await wait(800); ok("cancel stops update", S.update === null); tap("back");
    tap("go:web"); tap("go:phone"); const f = ui.querySelector('[data-form="net"]'); f.elements.ssid.value = "Observatory"; f.elements.pass.value = "12345678"; f.requestSubmit();
    ok("phone page saves network", S.nets.some(n => n.ssid === "Observatory")); tap("back"); tap("back"); tap("back");
    tap("go:gps"); tap("go:location"); type("99"); tap("savelocation"); ok("bad location refused", ui.textContent.includes("two numbers"));
    S.input = ""; type("-33.9,18.4"); tap("savelocation"); ok("location applied", S.lat === -33.9 && S.lon === 18.4 && S.screen === "gps");
    tap("calibrate"); await wait(4600); ok("calibration finishes", ui.textContent.includes("Calibrated")); tap("back");
    sim("noSD", true); ok("no card banner", ui.textContent.includes("No SD card")); sim("noSD", false);
    tap("night"); ok("night on", dev.classList.contains("night")); tap("night");
    tap("follow"); ok("follow off", !S.follow); tap("follow"); ok("follow on", S.follow);
    const f0 = S.view.fov; tap("zoom:-1"); ok("zoom in", S.view.fov < f0);
    document.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape" }));
  } catch (e) { out.push("FAIL threw " + e.message); }
  return out.join("\n").replace(/[=&?]/g, " ");
};
