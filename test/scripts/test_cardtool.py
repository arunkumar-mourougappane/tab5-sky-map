import sys
import tempfile
import types
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
sys.modules.setdefault("serial", types.ModuleType("serial"))  # not needed for these
import cardtool  # noqa: E402


class SafeTarget(unittest.TestCase):
    def test_card_names_stay_inside_the_backup_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.assertEqual(cardtool.safe_target(root, "/a/b.txt"), root.resolve() / "a/b.txt")
            for name in ("/../x", "/a/../../x"):
                with self.assertRaises(RuntimeError):
                    cardtool.safe_target(root, name)


if __name__ == "__main__":
    unittest.main()
