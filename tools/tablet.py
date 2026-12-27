#!/usr/bin/env python3
"""Drive the running application over USB serial: tap, drag and take screenshots.

Usage: tablet.py PORT step [step ...]
  steps: mask  failjoin:away|password  wait:SECONDS  tap:X,Y  drag:X0,Y0,X1,Y1  stats  age  dropstars  halfswap  spoil  clock  sats  shot:FILE.png  log:SECONDS
"mask" hides Wi-Fi network names on screen; use it before any screenshot that could show them.
Opening the port resets the tablet, so one run is one session. Needs pyserial
(PlatformIO's Python has it). Screenshots are half size (640 x 360).
"""
import struct
import sys
import time
import zlib

import serial


def png(path, width, height, raw):
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            v = (raw[2 * (y * width + x)] << 8) | raw[2 * (y * width + x) + 1]
            rows += bytes(((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b""))


def lines(port, seconds, until=None):
    end = time.time() + seconds
    while time.time() < end:
        try:
            if not port.is_open:
                port.open()
            line = port.readline().decode("utf-8", "replace").rstrip()
        except (serial.SerialException, OSError):  # the port drops while the P4 resets
            port.close()
            time.sleep(0.5)
            continue
        if line:
            print(line, flush=True)
            if until and line.startswith(until):
                return line
    return None


def shot(port, path):
    port.reset_input_buffer()
    port.write(b"SHOT\n")
    end = time.time() + 15
    while time.time() < end:
        line = port.readline()
        at = line.find(b"SHOT ")
        if at >= 0:
            width, height = map(int, line[at + 5:].split())
            raw = port.read(width * height * 2)
            if len(raw) != width * height * 2:
                sys.exit(f"screenshot cut short: {len(raw)} bytes")
            png(path, width, height, raw)
            print(f"saved {path}")
            return
    sys.exit("no screenshot reply")


def main():
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = sys.argv[1], 115200, 2
    port.dtr, port.rts = False, False
    port.open()
    lines(port, 8, until="[sky] card=")
    time.sleep(1)
    for step in sys.argv[2:]:
        kind, _, value = step.partition(":")
        if kind == "wait":
            time.sleep(float(value))
        elif kind in ("tap", "drag"):
            port.write(f"{kind.upper()} {value.replace(',', ' ')}\n".encode())
            time.sleep(0.6)
        elif kind == "failjoin":
            port.write(f"FAILJOIN {value}\n".encode())
            time.sleep(0.6)
        elif kind == "mask":
            port.write(b"MASK\n")
            time.sleep(0.6)
        elif kind == "age":  # as if aligned ten minutes earlier
            port.write(b"AGE\n")
            time.sleep(0.6)
        elif kind in ("dropstars", "halfswap", "spoil"):  # star file update tests
            port.write(f"{kind.upper()}\n".encode())
            if kind == "halfswap":
                lines(port, 3, until="HALFSWAP")
            else:
                time.sleep(0.8)
        elif kind == "sats":
            port.write(b"SATS\n")
            lines(port, 3, until="SATSEND")
        elif kind == "stats":
            port.write(b"STATS\n")
            lines(port, 3, until="STATS")
        elif kind == "clock":  # tablet time minus this computer's time
            port.reset_input_buffer()
            sent = time.time()
            port.write(b"STATS\n")
            line = lines(port, 3, until="STATS")
            if line:
                there = float(line.split("unix=")[1].split()[0])
                print(f"CLOCK offset {there - (sent + time.time()) / 2:+.2f} s")
        elif kind == "shot":
            shot(port, value)
        elif kind == "log":
            lines(port, float(value))
        else:
            sys.exit(f"unknown step: {step}")


if __name__ == "__main__":
    main()
