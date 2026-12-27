import gzip
import hashlib
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import build_catalog as cat  # noqa: E402

HYG = ("id,proper,bf,ra,dec,mag,ci\n"
       "0,Sol,,0,0,-26.7,0.65\n"
       "1,Faint,,1,1,7.0,0.1\n"
       "2,,9Alp CMa,6.75,-16.7,1.0,\n"
       "3,Sirius,,6.75,-16.7,-1.44,0.01\n")
NGC = ("Name;Type;RA;Dec;MajAx;B-Mag;V-Mag;M;Common names\n"
       "NGC1976;Cl+N;05:35:16.5;-05:23:23;90.00;;4.00;042;Orion Nebula,Great Nebula\n"
       "NGC0001;G;00:07:15.8;+27:42:29;1.5;13.6;;;\n"
       "NGC0002;Dup;00:07:15.8;+27:42:29;;;;;\n")
ADDENDUM = "Name;Type;RA;Dec;MajAx;B-Mag;V-Mag;M;Common names\nMel022;OCl;03:47:00;+24:07:00;150;;1.2;045;Pleiades\n"
LINES = {"features": [{"geometry": {"coordinates": [[[-10, 5], [20, 6]]]}}]}


class BuildCatalog(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        source = Path(self.tmp.name) / "src"
        source.mkdir()
        with gzip.open(source / "hyg.csv.gz", "wt", encoding="utf-8") as handle:
            handle.write(HYG)
        (source / "ngc.csv").write_text(NGC)
        (source / "addendum.csv").write_text(ADDENDUM)
        (source / "lines.json").write_text(json.dumps(LINES))
        self.out = Path(self.tmp.name) / "out"
        self.manifest = cat.build(source, self.out, 6.5)

    def records(self, filename, layout):
        data = (self.out / filename).read_bytes()
        magic, version, size, count, _ = struct.unpack_from("<4sHHII", data)
        self.assertEqual((magic, version, size), (b"SKY1", 1, struct.calcsize(layout)))
        self.assertEqual(len(data), 16 + size * count)
        return list(struct.iter_unpack(layout, data[16:]))

    def name(self, offset):
        blob = (self.out / "names.bin").read_bytes()
        return blob[offset:blob.index(b"\0", offset)].decode()

    def test_stars_are_filtered_and_brightest_first(self):
        stars = self.records("stars.bin", "<ffhhI")
        self.assertEqual([self.name(s[4]) for s in stars], ["Sirius", "9Alp CMa"])  # no Sun, nothing over 6.5
        self.assertAlmostEqual(stars[0][0], 101.25, places=3)
        self.assertEqual(stars[0][2], -144)
        self.assertEqual(stars[1][3], 60)  # missing colour index defaults

    def test_deep_sky_keeps_messier_and_drops_duplicates(self):
        deep = self.records("dso.bin", "<ffhHBBHII")
        self.assertEqual([d[5] for d in deep], [45, 42])
        self.assertEqual(self.name(deep[1][7]), "Orion Nebula")
        self.assertAlmostEqual(deep[1][1], -5.3897, places=3)
        self.assertEqual(self.manifest["messier_objects"], 2)

    def test_negative_declination_below_one_degree(self):
        self.assertAlmostEqual(cat.degrees("-00:30:00"), -0.5)

    def test_lines_wrap_longitude(self):
        data = (self.out / "lines.bin").read_bytes()
        self.assertEqual(struct.unpack_from("<Hff", data, 16), (2, 350.0, 5.0))

    def test_manifest_matches_files(self):
        for filename, entry in self.manifest["files"].items():
            data = (self.out / filename).read_bytes()
            self.assertEqual((entry["bytes"], entry["sha256"]), (len(data), hashlib.sha256(data).hexdigest()))


if __name__ == "__main__":
    unittest.main()
