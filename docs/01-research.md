# Research

Dates are 2026-12-26. "Measured" means on this project's Tab5 with `tools/hwprobe`.

## Hardware, measured

| Item | Result |
|---|---|
| Chip | ESP32-P4 rev 1.3, ESP32-C6 for Wi-Fi |
| Display | 1280 x 720 landscape (panel is natively 720 x 1280) |
| IMU | BMI270, about 170 to 180 samples/s when polled through M5Unified |
| Gyro bias at rest | 0.04, -0.2, -0.15 deg/s on x, y, z |
| Gyro drift after removing bias, two 60 s runs | x 0.54 / -0.18, y -1.41 / -1.20, z -0.21 / -0.02 deg |
| Battery | 99 %, 8.18 V, charging (about 730 mA) |
| GPS | 1 Hz NMEA (GGA, RMC, GSV, GSA), fix quality 2, 32 to 34 satellites used |
| SD card | 29,857 MB, mounted over SDMMC; about 95 MB already on it |
| Wi-Fi scan | 16 to 29 networks in 3.3 to 3.9 s |
| Join from `.env` | 2.4 s, then NTP synced |
| Free heap at boot | 524 KB internal, 31.7 MB PSRAM |
| Free heap after scan and join | 461 KB internal (no UI loaded) |

### SD card, measured (`test_sdcard`, FAT32, 4-bit at the default clock)

| Item | Result |
|---|---|
| Sequential write | 6.7 to 7.2 MB/s (worst 32 KB chunk 21 ms) |
| Sequential read | 6.4 to 6.5 MB/s |
| 143 KB star file into PSRAM | 24 ms |
| Create 200 long-named files | 6.5 to 7.9 s (small writes are slow) |
| Rename onto an existing name | refused, as the updater assumes |
| Format to FAT32 | 0.6 s |
| Tablet downloading HYG (13.6 MB) over HTTPS | 49 s |

### Display timings, measured (one full frame)

| Method | Time |
|---|---|
| `M5Canvas::pushSprite`, landscape | 640 ms |
| PPA rotate of a landscape PSRAM buffer into the frame buffer | **43 ms** |
| Portrait buffer, `memcpy` and cache write-back | 44 ms (plus 28 ms to clear) |
| Clear a full buffer on the CPU | 29 ms |
| Rotate and project 9,000 stars, draw the 1,468 in view | 9 ms |

Clear, draw and PPA rotate add up to about 80 ms, roughly 12 frames a second before labels and widgets.

## Hardware, from documentation

- No magnetometer: the [Tab5 page](https://docs.m5stack.com/en/core/Tab5) lists only the BMI270. This is an absence in the spec, not a statement by M5Stack.
- The battery (NP-F550, 7.4 V 2000 mAh) ships with the Tab5 Kit, not the bare Tab5.
- Power monitor INA226, clock RX8130CE, both on the internal I2C bus.
- GPS is the [M5Stack GPS/BDS Unit with SMA antenna](https://docs.m5stack.com/en/unit/Unit-GPS%20SMA) (ATGM336H, AT6668), 115200 baud, on Port.A: Tab5 RX = G54, TX = G53. Same wiring as `tab5-gps-monitor`.

## What this means for the design

**Heading.** Accelerometer and gyro give tilt absolutely and rotation relatively. Nothing on the board gives compass direction, and GPS course only exists while moving. The user has to set the heading against a known object. An external magnetometer is not planned: Port.A is taken by the GPS.

**Drift.** Up to about 1.4 deg per minute on one sensor axis in a short test. Which sensor axis is vertical depends on how the tablet is held, so assume heading can drift that much. A one-minute desk test is not a characterisation; see the roadmap.

**Sensor axes.** The accelerometer read z = -0.98 g with the tablet at rest. The mapping from sensor axes to "out of the back of the screen" must be confirmed with a guided test before any pointing code is trusted.

## Catalogs

| Data | Source | Licence | Size measured |
|---|---|---|---|
| Stars | [HYG v4.4](https://codeberg.org/astronexus/hyg) | CC BY-SA 4.0 | 119,614 rows, 34 MB CSV. mag <= 5: 1,638; <= 6: 5,071; <= 6.5: 8,921; <= 8: 41,487 |
| Deep sky | [OpenNGC](https://github.com/mattiaverga/OpenNGC) `NGC.csv` | CC BY-SA 4.0 | 13,970 rows; 13,309 after dropping duplicates and non-existent; 1,735 at mag <= 12; 107 rows carry a Messier number |
| Constellation lines | [d3-celestial](https://github.com/ofrohn/d3-celestial) | BSD-3-Clause | 89 features, 743 segments |
| Satellite orbits | [CelesTrak GP](https://celestrak.org/NORAD/documentation/gp-data-formats.php) | See [usage policy](http://celestrak.org/usage-policy.php) | not measured |
| Sun, Moon, planets | computed, not stored | | |

Messier: the list has 110 objects and `NGC.csv` had 107 rows with a number. Check `addendum.csv` for the rest.

The converted star and deep-sky files are adaptations of CC BY-SA data, so they carry the same licence and attribution. The firmware code stays MIT.

### CelesTrak rules that shape the updater

From search results quoting CelesTrak's own pages; the pages themselves timed out from this network.

- Data changes every 2 hours, and a repeat download inside that window is refused (enforced since 2026-03-26).
- More than 50 HTTP errors in 2 hours gets a client blocked. Do not retry 403 or 404.
- Catalog numbers passed 99,999 on 2026-07-11. New objects are not in the TLE format. Use CSV or JSON (OMM).

**Unresolved:** `celestrak.org` did not answer from this network: the Mac (curl and another fetch tool) and the Tab5 all timed out. Cause unknown. Satellite features cannot be tested until it does.

## Libraries

| Job | Choice | Why |
|---|---|---|
| Sun, Moon, planets, coordinate transforms | [Astronomy Engine](https://github.com/cosinekitty/astronomy) C (MIT) | Stated accuracy of 1 arcminute |
| Satellite positions | Vallado's SGP4, initialised from numbers with `sgp4init` | [Hopperpop's library](https://github.com/Hopperpop/Sgp4-Library) only accepts TLE text, which cannot describe new objects |
| NMEA | TinyGPSPlus plus own GSV/GSA parsing | Proven in `tab5-gps-monitor` |
| Widgets | LVGL 9.6 | Proven in `tab5-home-assistant`; gives keyboard and scrolling lists |
| Display and board | M5Unified 0.2.29 | |

## Platform version

pioarduino **55.03.312**, the version the owner's wall panel runs. Earlier projects recorded trouble elsewhere in the 55.03.x line: Wi-Fi scan failing on 55.03.35, a DMA memory crash on 55.03.39, and a reported backlight flicker on newer releases. Scan and join worked on 312 in the probe. Flicker over a long session has not been checked here.

## Prior art in the owner's repositories

- `tab5-gps-monitor`: GPS wiring, NMEA parsing, task layout, dirty-rectangle rendering.
- `tab5-home-assistant`: `gallery/fast_flush.cpp` (PPA path with timeout and CPU fallback), `.env` pre-build step, provisioning access point and web page. That project's README says GPL-3.0; this one is MIT. As author you may relicense your own code, but do it knowingly, and check any third-party code inside it.
- `tab5-google-weather`: platform version history.
