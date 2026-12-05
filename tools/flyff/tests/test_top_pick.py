import hashlib
from pathlib import Path
import struct
import tempfile
import unittest

from tools.flyff.tests import rig_fixture, smoke_pack
from tools.flyff.tests.test_world_loader import DomainFixture, placed
from tools.flyff.world import US15_CLIENT_DYNA, prepare_world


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
                         "5:17": {"topPick": False}}
        for b in (self.bindings["3:17"], self.bindings["3:18"]):
            b.update(source="Model/Test.o3d", asset="test.glb")
        (self.root / "test.glb").write_bytes(smoke_pack.glb(*smoke_pack.mesh(False)))
        self.pack.catalogs["models"] = {"bindings": self.bindings}
        self.pack.catalogs["models"]["meshes"] = {"client:Model/Test.o3d": {
            "geometry": "geo.json", "variants": [{"asset": "test.glb"}]}}
        self.geo = {"schema": "sol-eremus.flyff-local/model-geometry/v1", "sourceRoot": "client",
                    "basis": "right-handed Y-up, source units; reflected Z, reversed triangle winding",
                    "source": "Model/Test.o3d", "byteOrder": "little", "bounds": [-2, -1, -13, 8, 3, 4],
                    "lods": [{"level": 0, "objects": [{"type": 0}]}]}
        self.pack.docs["geo.json"] = self.geo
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
            self.assertTrue(row.endswith(f", 0, 0u, {flag}, " + ("&ff_top_box_0}," if flag else "NULL},")), row)

    def test_verified_row_and_type_not_neighbouring_columns_or_render_flag(self):
        text, _, _ = prepare_world(self.pack, self.selection, model_registry=self.path)
        self.assert_bits(text, {"3:17": 1, "3:18": 0, "5:17": 0})
        self.assertIn("aabb ff_top_box_0 = {.min={-2.0f,-1.0f,-13.0f}, .max={8.0f,3.0f,4.0f}};", text)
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

    def test_nonstatic_flags_are_proven_not_ignored(self):
        self.pack.docs["objects1"] = []
        self.bindings["5:17"]["topPick"] = True
        with self.assertRaisesRegex(ValueError, "unsupported pickable non-static"):
            prepare_world(self.pack, self.selection)
        del self.bindings["5:17"]["topPick"]
        self.bindings["5:17"]["type"] = 5
        records = self.pack.docs["catalogs/inventory.json"]["records"]
        records.append({"path": "mdlDyna.inc", "source": "client", "input": {"sha256": US15_CLIENT_DYNA}})
        text, _, _ = prepare_world(self.pack, self.selection)
        self.assert_bits(text, {"5:17": 0})
        records[-1]["input"]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "audited US15 client"):
            prepare_world(self.pack, self.selection)

    def test_rejects_collapsed_pick_boxes_not_mirrored_or_unpicked_props(self):
        self.bindings["3:17"]["topPick"] = 1
        self.bindings["3:18"]["topPick"] = 0
        first, other = self.pack.docs["objects1"]
        for value in (0., -0., 1e-50):
            first["scale"] = [1., value, 1.]
            with self.assertRaisesRegex(ValueError, "singular top-pick"):
                prepare_world(self.pack, self.selection)
        first["scale"], other["scale"] = [-1., 2., 1.], [0., 0., 0.]
        text, _, _ = prepare_world(self.pack, self.selection)
        self.assert_bits(text, {"3:17": 1, "3:18": 0})
        first["rotation_gltf"] = [0., 0., 0., 0.]
        with self.assertRaisesRegex(ValueError, "unit quaternion"):
            prepare_world(self.pack, self.selection)
        first["rotation_gltf"] = [0., 0., 0., 1.]
        self.geo["bounds"][2] = 30
        with self.assertRaisesRegex(ValueError, "inverted"):
            prepare_world(self.pack, self.selection)
        del self.pack.catalogs["models"]["meshes"]["client:Model/Test.o3d"]["geometry"]
        with self.assertRaisesRegex(ValueError, "original client geometry"):
            prepare_world(self.pack, self.selection)

    def test_skin_must_match_native_physique_on_each_indexed_vertex(self):
        self.bindings["3:17"]["topPick"], self.bindings["3:18"]["topPick"] = True, False
        doc, blob = rig_fixture.scene("Upper")
        doc["nodes"][0]["extras"] = {"sourceObjectID": 31}
        (self.root / "test.glb").write_bytes(smoke_pack.glb(doc, blob))
        pos = blob[:36]
        geom = pos + struct.pack("<3H3H3i", 0, 1, 2, 2, 1, 0, 1, 1, 1)
        self.geo["buffer"] = "geometry.bin"
        (self.root / "geometry.bin").write_bytes(geom)
        streams = {k: {"byteOffset": off, "count": count, "byteStride": stride} for k, off, count, stride in
                   (("vertices", 0, 3, 12), ("triangles", 36, 1, 6), ("vertexToSource", 42, 3, 2),
                    ("sourcePhysiqueJoint", 48, 3, 4))}
        self.geo["lods"][0]["objects"] = [{"type": 1, "objectId": 31, "draws": [{"firstIndex": 0, "triangles": 1}],
                                            "buffers": streams}]
        text, _, _ = prepare_world(self.pack, self.selection)
        self.assert_bits(text, {"3:17": 1})
        (self.root / "geometry.bin").write_bytes(geom[:-4] + struct.pack("<i", 0))
        with self.assertRaisesRegex(ValueError, "native single-joint"):
            prepare_world(self.pack, self.selection)
        (self.root / "geometry.bin").write_bytes(geom)

        def stream(name):
            return doc["bufferViews"][doc["accessors"][doc["meshes"][0]["primitives"][0]["attributes"][name]]
                                      ["bufferView"]]["byteOffset"]

        # MaSaPrWharf01's 2-link render blend: v15 picks by its physique joint, the blend's first
        struct.pack_into("<2f", blob, stream("WEIGHTS_0"), 0.75, 0.25)
        (self.root / "test.glb").write_bytes(smoke_pack.glb(doc, blob))
        text, _, _ = prepare_world(self.pack, self.selection)
        self.assert_bits(text, {"3:17": 1})
        struct.pack_into("<2H", blob, stream("JOINTS_0"), 0, 1)
        (self.root / "test.glb").write_bytes(smoke_pack.glb(doc, blob))
        with self.assertRaisesRegex(ValueError, "native single-joint"):
            prepare_world(self.pack, self.selection)
        struct.pack_into("<2H", blob, stream("JOINTS_0"), 1, 2)
        (self.root / "test.glb").write_bytes(smoke_pack.glb(doc, blob))
        with self.assertRaisesRegex(ValueError, "native single-joint"):
            prepare_world(self.pack, self.selection)
