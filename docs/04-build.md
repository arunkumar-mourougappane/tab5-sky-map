# Build, flash, restore

## Commands

```sh
pio run                               # application
pio run -t upload -t monitor          # flash and watch
pio run -e console -t upload          # the same, with the serial test console
pio test -e native                    # host tests
pio run -e hwprobe -t upload          # hardware probe (replaces the application)
python3 -m unittest discover -s test/scripts
```

The probe keeps the tablet busy for about 90 s and prints over serial. It prints no network names or coordinates. It joins the `.env` network and makes one request to CelesTrak without certificate checking.

## Driving the app over serial

These scripts need the `console` build. The normal build ignores the port, because the console can tap the screen and read the setup PIN. Flash the normal build again when done.

```sh
python3 tools/tablet.py PORT wait:4 tap:822,664 shot:settings.png stats
```

Coordinates are panel pixels (1280 x 720); screenshots are half size. Opening the port restarts the tablet. Needs pyserial.

The console also has steps for trying the star file updater: `dropstars` deletes the four files from the card, `halfswap` imitates a power cut during an install, and `spoil` makes the next check expect a wrong checksum. After `dropstars`, run "Check now" to put the files back.

## Web setup checks

```sh
python3 tools/webtest.py PORT
```

Needs the `console` build. Run with the tablet and computer on the same network. It opens the setup screen over USB, tries wrong PINs, foreign addresses and origins, and removes what it added.

## Long run

```sh
python3 tools/soak.py PORT MINUTES
```

Needs the `console` build. It keeps switching screens, then reports restarts, crashes and the lowest free memory. It changes no setting.

## SD card test and tool

```sh
pio test -e m5stack-tab5 -f test_sdcard --without-testing   # build and flash the test
SD_WIPE=1 pio test ... (same)                               # this build FORMATS the card, once
```

PlatformIO's own test reader loses the port when the P4 resets, so read the output with a serial monitor. After a wipe run, flash something else straight away.

```sh
python3 tools/build_catalog.py SOURCE_DIR catalog --fetch   # build the catalog
pio run -e cardtool -t upload
python3 tools/cardtool.py PORT list | backup DIR | restore DIR | push catalog | fetch
```

`cardtool.py` needs pyserial; PlatformIO's Python has it. A restore of many files has not been tried.

The card was formatted on 2026-12-26. Its 174 files (GPS logs and tracks from `tab5-gps-monitor`, and macOS index files) were first copied, with a checksum per 256 KB, to `~/tab5-private/sdcard-backup-2026-12-26/`.

## Wi-Fi from `.env`

Copy `.env.example` to `.env`. `scripts/env_to_header.py` runs before each build and writes `include/wifi_seed.h`. Both files are gitignored. Up to 8 networks (`WIFI_SSID_2`, ...).

A firmware image built this way contains the password. Do not attach it to a release.

The application adds these networks to its saved list, again whenever `.env` changes.

## Restoring what was on the tablet

Before the first flash, the whole 16 MB was saved to `~/tab5-private/tab5-flash-before-skymap-2026-12-26.bin` (outside the repository; it may hold credentials).

```sh
esptool --chip esp32p4 --port /dev/cu.usbmodem2101 write-flash 0x0 ~/tab5-private/tab5-flash-before-skymap-2026-12-26.bin
```

## Toolchain problems

- pioarduino deletes and rebuilds `~/.platformio/penv` when its Python differs from the running PlatformIO's. With two installs (3.13 and 3.11 here) builds failed with a missing certificate bundle.
- Workaround used for this work: `PLATFORMIO_CORE_DIR=<some other folder> pio run`.
- An earlier project found the `pio` inside `~/.platformio/penv` too old and that it uninstalls the pioarduino platform. So keep one current `pio` on `PATH` and remove the rest.
- `tab5-gps-monitor` saw parallel builds fail now and then with missing M5GFX objects on 55.03.35; `pio run -j 1` avoided it. Not seen here.
- If upload cannot connect, hold the power button until the green LED blinks.
