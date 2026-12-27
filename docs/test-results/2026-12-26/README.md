# Test results, 2026-12-26

Run on one Tab5 (ESP32-P4 rev 1.3) with a 32 GB card and the M5Stack GPS unit.

| File | What ran | Result |
|---|---|---|
| `host-unit-tests.log` | `python3 -m unittest discover -s test/scripts -v` | 11 pass |
| `sdcard-keep.log` | `test_sdcard`, card kept | 11 pass, wipe skipped |
| `sdcard-wipe.log` | `test_sdcard` with `SD_WIPE=1` | 12 pass |
| `card-download.log` | tablet download, catalog push, listing | all verified |
| `hwprobe-run1.log`, `hwprobe-run2.log` | `env:hwprobe` | measurements; CelesTrak request failed |

The logs are filtered: names of files that were on the card are left out.

Not tested: removing the card while running, power loss during a write, other cards, exFAT, SD use while Wi-Fi is busy (an earlier project reported that working).

## Later run: asset check

`hwprobe-assets.log` (extended probe) and `sdcard-keep-run2.log` (card kept).

- Passed: GPS, SD card (11 tests, wipe skipped), catalog files match the host build, NVS, IMU, touch (5 of 5), Wi-Fi scan and join, NTP, microphone, speaker (heard by the microphone), battery gauge, PSRAM.
- Flagged: the clock chip runs but reports its low-voltage flag.
- Failed: CelesTrak (no connection). HYG, OpenNGC and d3-celestial answered with certificate checking.
- Needs eyes: colour bars and brightness steps.
- Not tested: camera, USB host, RS485, headphone jack.
