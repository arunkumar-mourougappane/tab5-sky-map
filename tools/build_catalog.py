#!/usr/bin/env python3
"""Convert public catalogs into the files the tablet keeps in /skymap on its SD card.

Usage: build_catalog.py SOURCE_DIR OUT_DIR [--mag 6.5] [--fetch]

SOURCE_DIR holds hyg.csv.gz, ngc.csv, addendum.csv and lines.json (--fetch gets them).
Sources: HYG v4.4 and OpenNGC (both CC BY-SA 4.0), d3-celestial lines (BSD-3-Clause).

Every .bin starts with: "SKY1", u16 version, u16 record size, u32 count, u32 reserved.
All numbers are little-endian.
  stars.bin  f32 ra_deg, f32 dec_deg, i16 mag*100, i16 bv*100, u32 name_offset
  dso.bin    f32 ra_deg, f32 dec_deg, i16 mag*100, u16 major_arcmin*10,
             u8 type, u8 messier, u16 reserved, u32 name_offset, u32 id_offset
  lines.bin  record size 0; per polyline: u16 points, then points x (f32 ra, f32 dec)
  names.bin  NUL-terminated UTF-8 strings; offset 0 is the empty string
"""
import argparse
import csv
import gzip
import hashlib
import json
import struct
import urllib.request
from pathlib import Path

VERSION = 1
SOURCES = {
    "hyg.csv.gz": "https://codeberg.org/astronexus/hyg/media/branch/main/data/hyg/CURRENT/hyg_v44.csv.gz",
    "ngc.csv": "https://raw.githubusercontent.com/mattiaverga/OpenNGC/master/database_files/NGC.csv",
    "addendum.csv": "https://raw.githubusercontent.com/mattiaverga/OpenNGC/master/database_files/addendum.csv",
    "lines.json": "https://raw.githubusercontent.com/ofrohn/d3-celestial/master/data/constellations.lines.json",
}
DSO_TYPES = ["?", "G", "OCl", "GCl", "PN", "Neb", "HII", "SNR", "RfN", "EmN", "Cl+N",
             "GPair", "GTrpl", "GGroup", "*Ass", "*", "**", "DrkN", "Nova", "Other"]


class Names:
    def __init__(self):
        self.blob = bytearray(b"\0")
        self.seen = {"": 0}

    def add(self, text):
        if text not in self.seen:
            self.seen[text] = len(self.blob)
            self.blob += text.encode("utf-8") + b"\0"
        return self.seen[text]


def header(record_size, count):
    return struct.pack("<4sHHII", b"SKY1", VERSION, record_size, count, 0)


def degrees(text, hours=False):
    """'hh:mm:ss.s' or '+dd:mm:ss' to degrees."""
    sign = -1 if text.lstrip().startswith("-") else 1
    a, b, c = (abs(float(part)) for part in text.split(":"))
    return sign * (a + b / 60 + c / 3600) * (15 if hours else 1)


def star_rows(lines, limit):
    for row in csv.DictReader(lines):
        if row["id"] == "0" or float(row["mag"]) > limit:  # id 0 is the Sun
            continue
        name = row["proper"] or (f"{row['bf']}".strip() if row["bf"] else "")
        yield (float(row["ra"]) * 15, float(row["dec"]), float(row["mag"]), float(row["ci"] or 0.6), name)


def pack_stars(rows, names):
    records = sorted(rows, key=lambda r: r[2])  # brightest first, so a reader can stop early
    body = b"".join(struct.pack("<ffhhI", ra, dec, round(mag * 100), round(bv * 100), names.add(name))
                    for ra, dec, mag, bv, name in records)
    return header(16, len(records)) + body, len(records)


def dso_rows(rows, limit=12.0):
    for row in rows:
        if row["Type"] in ("NonEx", "Dup") or not row["RA"] or not row["Dec"]:
            continue
        magnitude = row["V-Mag"] or row["B-Mag"]
        messier = int(row["M"]) if row["M"] else 0
        if not messier and (not magnitude or float(magnitude) > limit):
            continue
        yield {
            "ra": degrees(row["RA"], hours=True),
            "dec": degrees(row["Dec"]),
            "mag": float(magnitude) if magnitude else 99.0,
            "major": float(row["MajAx"] or 0),
            "type": DSO_TYPES.index(row["Type"]) if row["Type"] in DSO_TYPES else len(DSO_TYPES) - 1,
            "messier": messier,
            "name": row["Common names"].split(",")[0],
            "id": row["Name"],
        }


def pack_dso(items, names):
    records = sorted(items, key=lambda d: d["mag"])
    body = b"".join(struct.pack("<ffhHBBHII", d["ra"], d["dec"], round(d["mag"] * 100),
                                min(round(d["major"] * 10), 65535), d["type"], d["messier"], 0,
                                names.add(d["name"]), names.add(d["id"]))
                    for d in records)
    return header(24, len(records)) + body, len(records)


def pack_lines(geojson):
    polylines = [segment for feature in geojson["features"] for segment in feature["geometry"]["coordinates"]]
    body = b"".join(struct.pack("<H", len(line)) + b"".join(struct.pack("<ff", ra % 360, dec) for ra, dec in line)
                    for line in polylines)
    return header(0, len(polylines)) + body, len(polylines)


def build(source, out, limit):
    source, out = Path(source), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    names = Names()
    with gzip.open(source / "hyg.csv.gz", "rt", encoding="utf-8") as handle:
        stars = pack_stars(star_rows(handle, limit), names)
    deep = []
    for filename in ("ngc.csv", "addendum.csv"):
        with open(source / filename, encoding="utf-8", newline="") as handle:
            deep += dso_rows(csv.DictReader(handle, delimiter=";"))
    lines = pack_lines(json.loads((source / "lines.json").read_text(encoding="utf-8")))
    outputs = {"stars.bin": stars, "dso.bin": pack_dso(deep, names), "lines.bin": lines}
    outputs["names.bin"] = (bytes(names.blob), len(names.seen))

    manifest = {"format": VERSION, "star_magnitude_limit": limit, "files": {}}
    for filename, (data, count) in outputs.items():
        (out / filename).write_bytes(data)
        manifest["files"][filename] = {"bytes": len(data), "count": count,
                                       "sha256": hashlib.sha256(data).hexdigest()}
    manifest["messier_objects"] = len({d["messier"] for d in deep if d["messier"]})
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def fetch(source):
    Path(source).mkdir(parents=True, exist_ok=True)
    for filename, url in SOURCES.items():
        request = urllib.request.Request(url, headers={"User-Agent": "sky-map-catalog"})
        with urllib.request.urlopen(request, timeout=120) as reply:
            (Path(source) / filename).write_bytes(reply.read())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("source")
    parser.add_argument("out")
    parser.add_argument("--mag", type=float, default=6.5)
    parser.add_argument("--fetch", action="store_true")
    args = parser.parse_args()
    if args.fetch:
        fetch(args.source)
    print(json.dumps(build(args.source, args.out, args.mag), indent=2))
