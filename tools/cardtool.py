#!/usr/bin/env python3
"""Work with the tablet's SD card over USB. Flash the tool first: pio run -e cardtool -t upload

  cardtool.py PORT list
  cardtool.py PORT backup DEST_DIR      copy every file off the card, verifying each
  cardtool.py PORT restore SRC_DIR     copy a backup back onto the card
  cardtool.py PORT push CATALOG_DIR     copy a built catalog to /skymap
  cardtool.py PORT fetch                the tablet downloads the source catalogs to /skymap/source

Needs pyserial (PlatformIO's Python has it).
"""
import sys
import time
import zlib
from pathlib import Path

import serial

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_catalog import SOURCES  # noqa: E402

CHUNK = 4096
PIECE = 256 * 1024


class Tablet:
    def __init__(self, port):
        self.serial = serial.Serial()
        self.serial.port, self.serial.baudrate, self.serial.timeout = port, 115200, 2
        self.serial.dtr = self.serial.rts = False
        self.open()

    def open(self):
        """Opening the port resets the board, so wait until the tool answers."""
        deadline = time.time() + 40
        while time.time() < deadline:
            try:
                if not self.serial.is_open:
                    self.serial.open()
                self.serial.write(b"PING\n")
                reply = self.serial.readline().strip()
                if reply == b"PONG":
                    time.sleep(0.5)
                    self.serial.reset_input_buffer()
                    return
                if reply.startswith(b"ERR"):
                    raise SystemExit(reply.decode())
            except serial.SerialException:
                self.serial.close()
                time.sleep(0.5)
        raise SystemExit("the card tool did not answer; is it flashed?")

    def send(self, text):
        self.serial.write(text.encode("utf-8") + b"\n")

    def reply(self, *prefixes, wait=30):
        deadline = time.time() + wait
        while time.time() < deadline:
            line = self.serial.readline().decode("utf-8", "replace").rstrip("\r\n")
            if line.startswith("ERR"):
                raise RuntimeError(line)
            if line.startswith(prefixes):
                return line
        raise RuntimeError(f"no reply, expected {prefixes}")

    def list(self):
        self.send("LIST")
        files = []
        while (line := self.reply("F ", "END")) != "END":
            _, size, path = line.split(" ", 2)
            files.append((path, int(size)))
        return files

    def get_piece(self, path, offset, length):
        self.send(f"GET {offset} {length} {path}")
        size = int(self.reply("DATA ").split()[1])
        data = bytearray()
        while len(data) < size:
            part = self.serial.read(min(65536, size - len(data)))
            if not part:
                raise RuntimeError(f"stalled in {path}")
            data += part
        if int(self.reply("CRC ").split()[1], 16) != zlib.crc32(data):
            raise RuntimeError(f"checksum mismatch: {path}")
        return bytes(data)

    def get(self, path, size):
        """Read in pieces, so lost serial bytes cost one piece and not the whole file."""
        data = bytearray()
        attempts = 0
        while len(data) < size:
            try:
                piece = self.get_piece(path, len(data), PIECE)
                if not piece:
                    raise RuntimeError(f"short file: {path}")
                data += piece
                attempts = 0
            except (RuntimeError, ValueError, IndexError):
                attempts += 1
                if attempts > 5:
                    raise RuntimeError(f"gave up at byte {len(data)} of {path}")
                time.sleep(6)  # let the tablet abandon the old transfer
                self.serial.reset_input_buffer()
        return bytes(data)

    def put(self, path, data):
        self.send(f"PUT {len(data)} {path}")
        self.reply("GO")
        for start in range(0, len(data), CHUNK):
            self.serial.write(data[start:start + CHUNK])
            self.reply("ACK")
        if int(self.reply("CRC ").split()[1], 16) != zlib.crc32(data):
            raise RuntimeError(f"checksum mismatch: {path}")

    def fetch(self, url, path):
        self.send(f"FETCH {url} {path}")
        _, size, crc, millis = self.reply("OK ", wait=600).split()
        return int(size), int(crc, 16), int(millis)


def safe_target(root, card_path):
    """A name read from the card must not escape the destination folder."""
    target = (root / card_path.lstrip("/")).resolve()
    if not target.is_relative_to(root.resolve()):
        raise RuntimeError(f"unsafe path on card: {card_path!r}")
    return target


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    port, command, *rest = sys.argv[1:]
    tablet = Tablet(port)
    if command == "list":
        for path, size in tablet.list():
            print(f"{size:>10}  {path}")
    elif command == "backup":
        root = Path(rest[0])
        root.mkdir(parents=True, exist_ok=True)
        files, total, failed = tablet.list(), 0, []
        for path, size in files:
            try:
                target = safe_target(root, path)
                if target.is_file() and target.stat().st_size == size:
                    total += size  # verified by an earlier run
                    continue
                data = tablet.get(path, size)
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
                total += len(data)
            except RuntimeError as error:
                failed.append(f"{path}: {error}")
        print(f"backed up {len(files) - len(failed)} of {len(files)} files, {total} bytes")
        if failed:
            raise SystemExit("FAILED:\n" + "\n".join(failed))
    elif command == "restore":
        root = Path(rest[0])
        files = sorted(p for p in root.rglob("*") if p.is_file())
        for source in files:
            tablet.put("/" + source.relative_to(root).as_posix(), source.read_bytes())
        print(f"restored {len(files)} files")
    elif command == "push":
        for source in sorted(Path(rest[0]).iterdir(), key=lambda p: p.name == "manifest.json"):
            data = source.read_bytes()  # the manifest goes last
            tablet.put(f"/skymap/{source.name}", data)
            print(f"/skymap/{source.name}: {len(data)} bytes, verified")
    elif command == "fetch":
        for name, url in SOURCES.items():
            size, crc, millis = tablet.fetch(url, f"/skymap/source/{name}")
            print(f"/skymap/source/{name}: {size} bytes, crc {crc:08x}, {millis / 1000:.1f} s")
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
