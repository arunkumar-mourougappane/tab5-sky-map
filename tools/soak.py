#!/usr/bin/env python3
"""Long run: keep switching screens and watch for crashes and lost memory.

Usage: soak.py PORT MINUTES
Needs the "console" build and pyserial. Changes no setting and saves nothing.
"""
import re
import sys
import time

import serial

import tablet

# (tap sequence, name). Every tour ends back on the map.
TOURS = [
    (["TAP 102 664", "TAP 364 242", "TAP 500 338", "TAP 1206 142"], "search and details"),
    (["TAP 102 664", "TAP 1216 142", "TAP 577 560", "TAP 64 54", "TAP 64 142"], "keyboard"),
    (["TAP 822 664", "TAP 64 142"], "settings"),
    (["TAP 164 44", "TAP 1216 142", "TAP 64 142"], "Wi-Fi scan"),
    (["TAP 822 664", "TAP 1216 142", "TAP 64 142"], "phone setup"),
    (["TAP 462 664", "TAP 64 142"], "align"),
    (["TAP 1212 664", "TAP 1032 664"], "zoom"),
    (["TAP 282 664", "DRAG 300 300 900 400", "DRAG 900 400 300 300", "TAP 282 664"], "pan"),
]


def main():
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = sys.argv[1], 115200, 2
    port.dtr, port.rts = False, False
    port.open()
    tablet.lines(port, 8, until="[sky] card=")
    port.write(b"MASK\n")
    end = time.time() + float(sys.argv[2]) * 60
    text, tours = "", 0

    def read(seconds):
        nonlocal text
        until = time.time() + seconds
        while time.time() < until:
            text += port.read(port.in_waiting or 1).decode("utf-8", "replace")

    while time.time() < end:
        steps, _ = TOURS[tours % len(TOURS)]
        for step in steps:
            port.write((step + "\n").encode())
            read(4 if "1216 142" in step else 1.2)
        read(10)
        tours += 1

    rows = re.findall(r"\[sky\] fps=(\d+) .*?max=([\d.]+) .*?internal=(\d+) psram=(\d+) up=(\d+)", text)
    crashes = len(re.findall(r"Guru Meditation|abort\(\)|Backtrace|rst:0x", text))
    if not rows:
        sys.exit("no reports from the tablet")
    internal = [int(r[2]) for r in rows]
    psram = [int(r[3]) for r in rows]
    worst = sorted(float(r[1]) for r in rows)
    print(f"tours={tours} reports={len(rows)} uptime_s={rows[-1][4]} restarts_or_crashes={crashes}")
    print(f"internal_free first={internal[0]} last={internal[-1]} lowest={min(internal)}")
    print(f"psram_free first={psram[0]} last={psram[-1]} lowest={min(psram)}")
    print(f"slowest_frame_ms median={worst[len(worst) // 2]} highest={worst[-1]}")
    sys.exit(1 if crashes or min(internal) < 100_000 else 0)


if __name__ == "__main__":
    main()
