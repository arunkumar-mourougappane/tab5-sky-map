# Architecture

## Tasks

| Task | Core | Does | Rate |
|---|---|---|---|
| `render` | 1 | Draws the map and widgets, PPA flush, touch | up to 12 fps |
| `sensors` | 0 | IMU fusion | 100 Hz or better |
| `gps` | 0 | UART, NMEA, time discipline | 1 Hz data |
| `astro` | 0 | Alt/az for planets and satellites, pass prediction | 1 Hz; selected satellite 10 Hz |
| `net` | 0 | Wi-Fi, web server, downloads | on demand |

Tasks publish immutable snapshots. `render` copies the latest one under a short lock and draws unlocked. Touch, IMU and power monitor share one I2C bus, so all access goes through one mutex.

## Memory rules

1. **Settings live in NVS** (`Preferences`). Nothing needed to boot lives only on the SD card.
2. **Temporary and bulk data lives in PSRAM:** catalogs, frame buffers, labels, search results, download and JSON buffers, scan results, web responses. Allocate with `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)` or `ps_malloc`; give ArduinoJson and LVGL PSRAM allocators.
3. **Internal RAM is for** task stacks on hot paths, DMA and SDIO buffers, ISR data and small hot state. TLS needs a large contiguous internal block (about 40 KB in an earlier project).
4. Allocate large buffers once at start. No per-frame allocation, no Arduino `String` in loops.
5. Log free internal, largest internal block and free PSRAM at start, after Wi-Fi, after each update. Budget: never below 100 KB free internal.

| Buffer | Size (PSRAM) |
|---|---|
| Landscape frame | 1.8 MB |
| Stars, 8,920 x 16 B | 143 KB |
| Deep sky, 1,735 x 32 B | 56 KB |
| Satellites, about 200 x 160 B | 32 KB |
| Download staging | 1 MB |

## Rendering

1. Clear a 1280 x 720 buffer in PSRAM (PPA fill, to be measured; 29 ms on the CPU).
2. Project and draw stars, lines, objects, labels.
3. Compose status bar, buttons and sheets.
4. PPA rotate into the DSI frame buffer (43 ms), with a timeout and CPU fallback as in the wall panel. The wall panel saw the PPA stop answering once.

Skip the frame when nothing moved more than a pixel. **Open risk:** rotating into the live frame buffer may tear; a second frame buffer needs a lower-level display driver. Judge by eye in milestone 1.

LVGL composing over the map buffer is the plan and is unproven. If it costs too much, draw the few controls directly.

Projection: stereographic, centred on the pointing direction, field 30 to 120 degrees. Stars are stored as J2000 unit vectors; one rotation matrix (precession, sidereal time, location, attitude) is rebuilt per frame. Precession matters: about 0.4 degrees since J2000. Refraction is applied near the horizon.

## Pointing

```
accel + gyro -> attitude filter -> tilt (absolute) + yaw (relative)
alignment    -> yaw offset
result       -> direction out of the back of the tablet
```

- Gyro bias is re-estimated whenever the tablet is still; accelerometer gravity corrects tilt continuously.
- **Align:** tablet flat, top edge at a known object, confirm. Then drag the map to fine-tune. A drag changes only the yaw offset.
- The status bar shows the age of the alignment.
- Modes: **Follow** (sensors), **Manual** (drag and pinch), **Guide** (arrows to a chosen object).

## Time and place

Priority for time: GPS, then NTP, then the RTC. The RTC is kept in UTC and only written from GPS or NTP. Test sync status, not "the year looks plausible": M5Unified loads the RTC into the system clock at boot.

Priority for place: GPS fix, last saved fix (NVS), manual entry. Low-Earth satellites move about a degree a second overhead, so time must be right to under a second.

## Settings in NVS

Saved Wi-Fi (up to 16), last location, time zone, display options, night mode, gyro bias, seed hash. The `default_16MB.csv` NVS partition is 20 KB, enough for this. Writes happen on change, not periodically.

**NVS is not encrypted.** Anyone with the tablet and a USB cable can read saved passwords. Flash encryption burns eFuses and is not planned.

## Wi-Fi

- Join the strongest saved network in range; try the next on failure; back off from 30 s to 5 min. One task owns the radio (`src/net.cpp`); names and passwords are never logged.
- Scan from the tablet; save on a successful join.
- `.env` entries are compiled in (`include/wifi_seed.h`) and merged into NVS when the set changes, so a forgotten network does not return on every boot.
- 2.4 GHz only. Radio queries go to the C6 and can block for seconds, so poll signal strength no more than every 10 s, off the render task.

## SD card

```
/skymap/
  manifest.json        version, row counts, SHA-256 of each file
  stars.bin            header + fixed records, sorted by magnitude
  dso.bin              header + fixed records
  names.bin            string table
  lines.bin            constellation polylines
  sats/visual.csv      as downloaded, with a .meta file holding fetch time
  source/              public source files as downloaded (not read by the application)
```

- "Object database" on the card means these files. Fixed records load straight into PSRAM; no database engine.
- A small bright-star and constellation set is built into the firmware, so a missing card still shows a sky.
- The card may hold other files. Only `/skymap/` is touched.

`tools/build_catalog.py` (**implemented**) builds the `.bin` files from HYG, OpenNGC and d3-celestial on a computer: 8,920 stars, 1,787 deep-sky objects (109 Messier; M102 is the usual gap), 238 KB. The record layout is in its docstring.

## Updates from the tablet

| What | From | How often |
|---|---|---|
| Satellite orbits | CelesTrak, groups `stations` and `visual`, CSV | at most every 2 h, enforced on the tablet from the saved fetch time |
| Star and deep-sky files | the [catalog-v1 release](https://github.com/arunkumar-mourougappane/tab5-sky-map/releases/tag/catalog-v1) of this repository | rarely: only when the converter or its source catalogs change |

Both satellite orbits and star and deep-sky files can be downloaded on the tablet (decided 2026-12-26). The tablet has downloaded the public source files over verified HTTPS and saved them; it cannot yet fetch converted files, because they are not published anywhere.

Download to `*.new`, check size, SHA-256 (catalog) or row parse (satellites), then rename, keeping `*.old` until the next good load. FAT rename is not atomic across several files, so the manifest is written last and checked at boot. HTTPS verifies the certificate against a CA bundle (the probe's `setInsecure()` must not reach the application). Orbits older than 3 days are flagged.

Star positions do not need refreshing: precession is computed on the tablet, and proper motion over a decade is under an arcminute for the fastest bright stars. Sun, Moon and planets are computed. Only satellite orbits go stale.

### Star file updates as built

- "Check now" on Database updates reads `manifest.json` from the `catalog-v1` release and downloads only the files that differ from the card. Nothing checks by itself.
- Each file goes to `*.new`, is checked for size and SHA-256 as it arrives and again when read back from the card. When all are good, `/skymap/update.ready` is written and they are renamed into place; a start-up that finds the marker finishes the job, and one that finds `*.new` without it deletes them.
- The new files are used after a restart.
- The manifest and the files come from the same release over verified HTTPS, so the checksums guard against damage, not against someone who can change the release.
- To publish new files, replace the release's assets. A new file format needs a new tag and a new build.

## Web configuration

Two ways in: the tablet's own access point (WPA2, random password shown as a QR code) or its address on the home network. Both only while the setup screen is open.

- A 4-digit PIN from the screen; 5 wrong tries end the session.
- Saved passwords are never sent to the browser.
- Check `Host` and `Origin` on every change, to block DNS rebinding and cross-site posts.
- Closes after 10 minutes idle.
- Plain HTTP. On the home network, others on it could read what is typed; the access-point path is encrypted by WPA2.

## Failure behaviour

| Failure | Behaviour |
|---|---|
| No SD card | Built-in bright stars; banner |
| Corrupt file | Use `*.old`, else built-in |
| No GPS fix | Last saved place, marked |
| No network | Everything except updates |
| Not aligned | Map works; directions marked untrusted |
| PPA stalls | CPU copy |

## Satellites as built

- Eight satellites that can be seen by eye: ISS, Tiangong, Terra, Aqua, ALOS-2, NOAA 19, the ACS3 solar sail and BlueWalker 3. Positions use near-Earth SGP4 (`lib/skymath/src/sgp4.h`).
- Orbits come from CelesTrak where it can be reached, otherwise SatNOGS (data from Space-Track), with AMSAT as a last resort for the station. HTTPS certificates are checked.
- `/skymap/sats.txt` holds the element lines. A new file is written as `sats.new` and swapped in, keeping `sats.old`, which is read if the swap was interrupted.
- One update at most every 2 hours, remembered across restarts; by itself when the data is a day old, retrying 6 hours after a failure.

## Web setup as built

- Opened from the phone button on Settings; the server and the tablet's own WPA2 network (random 10-character password, shown with a QR code) exist only while that screen is up. It also answers on the home network address.
- A random 4-digit PIN unlocks a session token; the fifth wrong PIN closes setup, as do 10 idle minutes.
- Every request must carry a Host that is one of the tablet's addresses; every change also needs an Origin matching it. The rules are in `lib/netlist/src/websetup.h` with host tests.
- The page adds Wi-Fi networks (saved without joining) and a location used while the GPS has no fix. It lists saved names only after unlocking and never sends a password.
- The page is plain HTTP. On the tablet's own network WPA2 protects what is typed; over the home network, others on that network could read it.
