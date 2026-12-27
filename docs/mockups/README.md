# Interactive prototype

Open `index.html` in a browser; no server or network needed.

Drag to pan, scroll or +/- to zoom, tap an object. The panel on the right turns the "tablet" and switches faults on.

Real: stars, deep-sky objects and constellation lines (the same selection as the SD catalog) and their positions, without precession or refraction. Invented: the ISS track, Moon and Jupiter positions, networks, GPS, battery and update results. Nothing talks to hardware, and speed and touch feel are not those of the tablet.

`sky-data.js` comes from `tools/build_mockup_data.py`. HYG and OpenNGC data are CC BY-SA 4.0; d3-celestial lines are BSD-3-Clause.

- [REVIEW.md](REVIEW.md): design and accessibility review, what was fixed, what is open
- `tests/states.js`: load it and call `__show("status", {night: true, bad: true})` to look at any screen; `__STATES` lists them.
- `tests/`: the scripts used for the review. Serve this folder, load `tests/audit.js` and `tests/flows.js` in the console, then run `__audit_all()` and `await __flows()`.
