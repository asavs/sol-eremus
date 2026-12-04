import base64
from pathlib import Path
import tempfile
import unittest
import zlib

from tools.flyff.migrate_roster import migrate


# Authored test character emitted by the unmodified v4 writer, not an image of current C structures.
V4 = zlib.decompress(base64.b64decode(
    "eNpzcwsKZmFgYFggwMDACKRDroS9lN21oxXEZgbijwxLGagDFtgzMHg7MTBoHGRgOGBPrC5RhoEDjANo93Nm6pvJ"
    "hMS+BMTPgJgNSQ5kJTAZMPAjYXR9RkCsDMTsUH4tw9AAH7iGhjuZGYYqWADN0xMcYCLxDKNgJALx0SAYkYBxNAhG"
    "JEgFYjFo/DNC2wuSo2l6UNkxXMpk1mHiD7Zh4o9qhhOjxf4ooDpo4IXQ9/fMqggzEfqAnsgAaFQZFw=="
))
FIXTURE = Path(__file__).resolve().parents[1] / "net_tests/fixtures/roster-v4-import.hzt"


class MigrateRoster(unittest.TestCase):
    def test_v4_import_and_refusal(self):
        with tempfile.TemporaryDirectory() as root:
            old = Path(root) / "roster.bin"
            dest = Path(root) / "roster.hzt"
            old.write_bytes(V4)
            migrate(old, dest)
            self.assertEqual(dest.read_bytes(), FIXTURE.read_bytes())
            with self.assertRaises(ValueError):
                migrate(old, dest)
            self.assertEqual(old.read_bytes(), V4)
            self.assertEqual(dest.read_bytes(), FIXTURE.read_bytes())
            dest.unlink()
            for broken in (V4[:12], V4[:-1], V4[:4] + b"\x06" + V4[5:], V4[:-1] + b"\xff"):
                old.write_bytes(broken)
                with self.assertRaises(ValueError):
                    migrate(old, dest)
                self.assertEqual(old.read_bytes(), broken)
                self.assertFalse(dest.exists())
