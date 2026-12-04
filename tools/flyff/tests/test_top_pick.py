import hashlib
from pathlib import Path
import tempfile
import unittest

from tools.flyff.tests.test_world_loader import DomainFixture, placed
from tools.flyff.world import prepare_world


REGISTRY = """\
"other" 5
{
    "Test step" 17 0 "" 0 0 0 1.0 0 0 0 1
}
"objects" 3
{
    "props"
    {
        "Test step" 17 0 "" 0 0 1 1.0 0 0 0 0 // not the render flag
        "Test rail" OI_RAIL 0 "" 1 1 0 1.0 1 1 0 1
    }
}
"""


class StaticTopPickTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.pack = DomainFixture(self.root)
        self.pack.tables = {("server", "define.h"): {"data": {"symbols": {"OT_OBJ": 3, "OT_MOVER": 5}}}}
        self.bindings = {"3:17": {"index": 17, "type": 3, "name": "Test step", "symbol": "17"},
                         "3:18": {"index": 18, "type": 3, "name": "Test rail", "symbol": "OI_RAIL"},
                         "5:17": {"topPick": True}}
        self.pack.catalogs["models"] = {"bindings": self.bindings}
        self.pack.docs["objects1"] = [dict(placed(i, 300, -310), type_id=3, modelKey=f"3:{i}") for i in (17, 18)]
        self.selection = {"world_id": 91, "tile": [1, 1], "tile_radius": 2, "gameplay": {}}
        self.path = self.root / "private.inc"
        self.write_registry(REGISTRY)

    def write_registry(self, text):
        blob = text.encode("utf-16")
        self.path.write_bytes(blob)
        self.pack.docs["catalogs/inventory.json"] = {"records": [
            {"source": "server", "path": "mdlObj.inc", "input": {"sha256": "0" * 64}},
            {"source": "client", "path": "Resource/MdlObj.inc", "input": {"sha256": hashlib.sha256(blob).hexdigest()}}
        ]}

    def assert_bits(self, text, expected):
        for key, flag in expected.items():
            marker = "  {" + key.replace(":", "u, ") + "u, "
            row, = [s for s in text.splitlines() if s.startswith(marker)]
            self.assertTrue(row.endswith(f", 0, 0u, {flag}}},"), row)

    def test_verified_row_and_type_not_neighbouring_columns_or_render_flag(self):
        text, _, _ = prepare_world(self.pack, self.selection, model_registry=self.path)
        self.assert_bits(text, {"3:17": 1, "3:18": 0, "5:17": 0})
        self.assertEqual(self.pack.reads.count("catalogs/inventory.json"), 1)

    def test_hash_precedes_decoding_and_server_is_not_a_substitute(self):
        bad = b"\xff\xfe\xff"
        self.path.write_bytes(bad)
        self.pack.docs["catalogs/inventory.json"]["records"][0]["input"]["sha256"] = hashlib.sha256(bad).hexdigest()
        with self.assertRaisesRegex(ValueError, "client mdlObj.inc SHA-256"):
            prepare_world(self.pack, self.selection, model_registry=self.path)

    def test_registry_requires_unique_and_matching_row(self):
        for change in ({"name": "wrong"}, {"symbol": "18"}, {"index": 23}, {"ambiguous": True}):
            with self.subTest(change=change):
                old = self.bindings["3:17"]
                self.bindings["3:17"] = {**old, **change}
                with self.assertRaisesRegex(ValueError, "binding"):
                    prepare_world(self.pack, self.selection, model_registry=self.path)
                self.bindings["3:17"] = old
        self.write_registry(REGISTRY + REGISTRY)
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            prepare_world(self.pack, self.selection, model_registry=self.path)

    def test_registry_rejects_bad_flag_short_row_and_ambiguous_inventory(self):
        for row in ('"Test step" 17 0 "" 0 0 2 1.0 0 0 0 0', '"Test step" 17 0 "" 0 0'):
            with self.subTest(row=row):
                self.write_registry('"objects" 3\n{\n' + row + '\n}\n')
                with self.assertRaisesRegex(ValueError, "mdlObj.inc"):
                    prepare_world(self.pack, self.selection, model_registry=self.path)
        self.write_registry(REGISTRY)
        records = self.pack.docs["catalogs/inventory.json"]["records"]
        records.append({**records[1], "path": "mdlObj.inc"})
        with self.assertRaisesRegex(ValueError, "one hashed client"):
            prepare_world(self.pack, self.selection, model_registry=self.path)

    def test_native_flags_skip_registry_and_out_of_range_is_rejected(self):
        self.bindings["3:17"]["topPick"] = 0
        self.bindings["3:18"]["topPick"] = True
        text, _, _ = prepare_world(self.pack, self.selection, model_registry=self.root / "absent")
        self.assert_bits(text, {"3:17": 0, "3:18": 1, "5:17": 0})
        self.assertNotIn("catalogs/inventory.json", self.pack.reads)
        for flag in (2, -1, "0", None):
            with self.subTest(flag=flag), self.assertRaisesRegex(ValueError, "topPick"):
                self.bindings["3:17"]["topPick"] = flag
                prepare_world(self.pack, self.selection, model_registry=self.path)

    def test_missing_flag_fails_playable_not_preview_or_unselected_tiles(self):
        with self.assertRaisesRegex(ValueError, "FLYFF_MODEL_REGISTRY"):
            prepare_world(self.pack, self.selection)
        preview = {k: v for k, v in self.selection.items() if k != "gameplay"}
        text, _, _ = prepare_world(self.pack, preview)
        self.assert_bits(text, {"3:17": 0, "3:18": 0, "5:17": 0})
        text, _, _ = prepare_world(self.pack, {**self.selection, "tile": [2, 1], "tile_radius": 0})
        self.assert_bits(text, {"5:17": 0})

    def test_ship_destinations_not_silently_treated_as_land(self):
        self.pack.tables["server", "define.h"]["data"]["symbols"]["OT_SHIP"] = 7
        self.pack.docs["objects1"] = [dict(placed(17, 300, -310), type_id=7, modelKey="7:17")]
        with self.assertRaisesRegex(ValueError, "ship-relative ground picking"):
            prepare_world(self.pack, self.selection)
