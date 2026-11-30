import copy
import hashlib
import json
import struct
import tempfile
import unittest
from pathlib import Path

from tools.flyff import models
from tools.flyff.pack import Pack
from tools.flyff.tests import rig_fixture as rig
from tools.flyff.tests import smoke_pack as smoke


class ModelCookTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "pack"
        self.dest = self.root.parent / "staged"
        self.selection = rig.generate(self.root)
        self.pack = Pack(self.root).verify()

    def replace(self, ref, data):
        (self.root/ref).write_bytes(data)
        manifest = self.root/"manifest.json"
        doc = json.loads(manifest.read_bytes())
        doc["files"][ref] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        manifest.write_bytes(smoke.json_bytes(doc))
        self.pack.verify()

    def test_typed_ids_do_not_collapse_namespaces_or_missing_models(self):
        for key in ("01:1", "1:01", "1:-1", "1:", "1:4294967296", "5:１", True, 1234):
            with self.subTest(key=key), self.assertRaises(ValueError):
                models.typed_key(key)
        cat = self.pack.catalogs["models"]
        rows = cat["bindings"]
        rows["4:92001"] = dict(rows[smoke.MODEL_KEY], type=4, asset=None, status="non-mesh")
        rows["5:92001"] = dict(rows[smoke.MODEL_KEY], type=5, ambiguous=True, status="incomplete")
        rows[smoke.MODEL_KEY]["textureVariants"] = {"3": smoke.MODEL}
        self.replace("catalogs/models.json", smoke.json_bytes(cat))
        c, refs = models.prepare_models(self.pack, ("4:92001", "5:92001", smoke.MODEL_KEY, "1:42"), {})
        self.assertEqual(refs, {smoke.MODEL})
        for row in ('{0u,92001u,"ready",0u,2u}', '{1u,42u,"missing",2u,0u}',
                    '{4u,92001u,"non-mesh",2u,0u}', '{5u,92001u,"ambiguous",2u,0u}',
                    '{3,NULL,"flyff-local/models/marker.glb"'):
            self.assertIn(row, c)
        self.assertNotIn('{0,NULL,"flyff-local/models/marker.glb"', c)

    def test_joint_transfer_keeps_skin_order_material_and_actual_keyframes(self):
        source, _ = models._glb(self.pack.path(rig.MOTION))
        self.assertEqual(source["animations"][0]["channels"][0]["target"]["node"], 1)
        original = {ref: self.pack.path(ref).read_bytes() for ref in rig.PARTS.values()}
        c, refs = models.prepare_models(self.pack, (), self.selection)
        self.assertEqual(refs, set(rig.PARTS.values()))
        self.assertIn('"MTI_FIXTURE",11u,1,"exact_alias","Model/MotionFromAnotherBasename.ani"', c)
        models.stage_models(self.pack, (), self.selection, self.dest)
        self.assertFalse((self.dest/rig.MOTION).exists())
        for ref in refs:
            old, _ = models._glb(self.pack.path(ref))
            doc, data = models._glb(self.dest/ref)
            anim, = doc["animations"]
            self.assertEqual(doc["skins"], old["skins"])
            self.assertEqual(doc["materials"][0]["pbrMetallicRoughness"], old["materials"][0]["pbrMetallicRoughness"])
            self.assertIn(str(Path("flyff-local", ref).with_suffix("")/(anim["name"]+".hza")), c)
            self.assertEqual(anim["channels"][0]["target"], {"node": 2, "path": "translation"})
            view = doc["bufferViews"][doc["accessors"][anim["samplers"][0]["output"]]["bufferView"]]
            self.assertAlmostEqual(struct.unpack_from("<9f", data, view["byteOffset"])[3], 0.6)
            self.assertEqual(self.pack.path(ref).read_bytes(), original[ref])

    def test_incompatible_joint_data_fails_even_with_identical_chr_filename(self):
        base, blob = rig.scene("motion")
        for defect in ("order", "name", "parent", "local bind", "inverse bind", "target"):
            doc, data = copy.deepcopy(base), bytearray(blob)
            if defect == "order":
                doc["skins"][0]["joints"].reverse()
            elif defect == "name":
                doc["nodes"][1]["name"] = "different"
            elif defect == "parent":
                doc["nodes"][0].pop("children")
            elif defect == "local bind":
                doc["nodes"][1]["translation"] = [0,1,0]
            elif defect == "inverse bind":
                struct.pack_into("<f", data, 12, 2)
            else:
                doc["animations"][0]["channels"][0]["target"]["node"] = 42
            self.replace(rig.MOTION, smoke.glb(doc, data))
            with self.subTest(defect=defect), self.assertRaises(ValueError):
                models.stage_models(self.pack, (), self.selection, self.dest)

    def test_no_single_mesh_inference_from_null_or_source_alias(self):
        for change in ({"parts": ["AbsentSlot"]}, {"motions": ["MTI_Absent"]},
                       {"parts": [{"binding": "4:95001", "slot": "Upper"}]}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                models.prepare_models(self.pack, (), {**self.selection, **change})
        ref = rig.PARTS["Lower"]
        doc, data = rig.scene("Lower")
        doc["nodes"][1]["name"] = "wrong-even-at-rest"
        self.replace(ref, smoke.glb(doc, data))
        with self.assertRaisesRegex(ValueError, "part CHR mismatch"):
            models.stage_models(self.pack, (), {**self.selection, "motions": []}, self.dest)

    def test_numeric_mti_must_be_unambiguous_in_entire_binding(self):
        doc = self.pack.catalogs["models"]
        motions = doc["bindings"][rig.PLAYER]["motions"]
        for other_ref, want in [(rig.MOTION, True), (None, False)]:
            motions["ALIAS"] = {**motions[rig.TOKEN], "asset": other_ref}
            self.replace("catalogs/models.json", smoke.json_bytes(doc))
            plan = models._plan(self.pack, (), self.selection)
            self.assertEqual([(t, i, unique) for t, i, _, _, _, unique in plan.motions],
                             [(rig.TOKEN, 11, want)]*2)

    def test_unplaced_explicit_mover_cooks_without_a_spawn(self):
        cat = self.pack.catalogs["models"]
        cat["bindings"]["5:20"] = {**cat["bindings"][rig.PLAYER], "index": 20, "modular": False, "parts": {},
                                   "asset": rig.PARTS["Upper"], "symbol": "MI_FIXTURE_MOVER"}
        self.replace("catalogs/models.json", smoke.json_bytes(cat))
        selection = {"model_motions": {"5:20": [rig.TOKEN]}}
        placements = {smoke.MODEL_KEY}
        c, refs = models.prepare_models(self.pack, placements, selection)
        self.assertEqual(placements, {smoke.MODEL_KEY})
        self.assertEqual(refs, {smoke.MODEL, rig.PARTS["Upper"]})
        self.assertIn('{5u,20u,"ready"', c)
        self.assertIn("static const b32 ff_has_player = 0;", c)
        models.stage_models(self.pack, placements, selection, self.dest)
        doc, _ = models._glb(self.dest/rig.PARTS["Upper"])
        self.assertEqual(len(doc["animations"]), 1)
        with self.assertRaisesRegex(ValueError, "unknown binding: 5:99"):
            models.prepare_models(self.pack, placements, {"model_motions": {"5:99": [rig.TOKEN]}})
