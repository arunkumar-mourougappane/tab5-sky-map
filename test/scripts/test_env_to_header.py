"""Run with: python3 -m unittest discover -s test/scripts"""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import env_to_header as gen  # noqa: E402


class EnvToHeader(unittest.TestCase):
    def test_numbered_access_points_and_quotes(self):
        values = gen.parse_env('WIFI_SSID="home"\nWIFI_PASSWORD=abcdefgh\n# x\nWIFI_SSID_3=open\n')
        self.assertEqual(gen.access_points(values), [("home", "abcdefgh"), ("open", "")])

    def test_password_may_contain_equals_and_hash(self):
        values = gen.parse_env("WIFI_SSID=a\nWIFI_PASSWORD=p=ss#word\n")
        self.assertEqual(gen.access_points(values), [("a", "p=ss#word")])

    def test_c_string_escapes(self):
        self.assertEqual(gen.c_string('a"b\\c?1'), '"a\\042b\\134c\\0771"')

    def test_bad_lengths_fail_without_echoing_the_value(self):
        for values in ({"WIFI_SSID": "s" * 33}, {"WIFI_SSID": "a", "WIFI_PASSWORD": "short"}):
            with self.assertRaises(SystemExit) as caught:
                gen.access_points(values)
            self.assertNotIn("short", str(caught.exception).split("must")[0])
            self.assertNotIn("sss", str(caught.exception))

    def test_generate_without_env_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "include").mkdir()
            gen.generate(tmp)
            self.assertIn("kWifiSeedCount = 0", (Path(tmp) / "include" / "wifi_seed.h").read_text())


if __name__ == "__main__":
    unittest.main()
