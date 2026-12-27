# Roadmap

Each milestone ends with a check on the tablet.

| # | Milestone | Done when |
|---|---|---|
| 0 | Project, probe, `.env` step, design | **Done**, except that satellite download is unproven |
| 1 | Renderer: built-in stars, PPA flush, pan and pinch, LVGL on top | 10 fps or better; no visible tearing or flicker in 30 min |
| 2 | GPS, time, place, coordinate maths | Positions within 0.1 deg of a reference (JPL Horizons) in host tests |
| 3 | Attitude and Align | Axis signs confirmed; error on a known star measured after 0, 5 and 15 min |
| 4 | SD loader, search, object info (converter and card tests done) | Counts match the manifest; card removal does not crash |
| 5 | Wi-Fi manager: saved list, scan, keyboard, symbols, battery | Join, forget and reboot behave; internal RAM stays above 100 KB |
| 6 | Satellites: SGP4, passes, guide | SGP4 test vectors pass; an ISS pass is observed |
| 7 | Updates | Interrupted download leaves the old data usable; 2-hour rule held across reboots |
| 8 | Web setup | Wrong PIN, foreign Origin and Host are refused; passwords never returned |
| 9 | Night mode, power, long run | Overnight run; battery life measured on battery |

## Build stages (2026-12-26)

| Stage | Content | State |
|---|---|---|
| 1 | App shell: status bar, dock, details, pan and zoom, align, guide, night mode, saved settings | **Built**, driven over serial on the tablet; hand use and sky accuracy not yet checked |
| 2 | Search with on-screen keyboard, bright-now and Messier lists | **Built**, driven over serial on the tablet; typing by hand not yet checked |
| 3 | Wi-Fi: saved networks, scan, password entry, animated joining | **Built**, driven over serial on the tablet; typing a real password and forgetting a network not yet tried |
| 4 | Sun, Moon, planets, top-bar compass | **Built**, positions tested against JPL Horizons; not yet checked against the real sky |
| 5 | Satellites, passes and orbit updates | **Built**. ISS position agrees with a live tracker to about 1 km; no pass yet watched in the sky |
| 6 | Web setup | **Built**; rules checked from a computer over the home network with `tools/webtest.py`; joining the tablet's own network from a phone not yet tried |
| 7 | Night mode, power, long run | **Built**: every screen red at night, backlight dims when idle, 30-minute long run. Battery life and an overnight run not measured |
| 8 | Star and deep-sky updates over Wi-Fi | **Built**, tried on the tablet: up to date, full download, bad checksum, interrupted swap |

The app draws its own controls with M5GFX; LVGL and the PPA path in the architecture are not used.

## Open decisions

1. **Where do converted catalog files come from?** The tablet download stays (decided 2026-12-26). Proposed host: GitHub Releases of this repository, which needs it pushed there.
2. ~~Star depth~~ **Decided 2026-12-26:** mag 6.5 (8,921 stars).
3. **Reuse of code from `tab5-home-assistant`** (GPL-3.0 there, MIT here): yours to relicense.
4. **If alignment proves too coarse or drifts too fast,** an external magnetometer on the expansion bus, or more frequent re-align prompts.

## Risks

| Risk | Handling |
|---|---|
| Heading drift makes Follow mode annoying | Measure in milestone 3 before polishing |
| Frame rate with labels and widgets | Prove in milestone 1 |
| CelesTrak unreachable | Diagnose from another network before milestone 6 |
| Internal RAM during TLS | Memory rules; watch the log |
