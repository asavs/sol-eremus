import copy
import hashlib
import json
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from tools.flyff import models
from tools.flyff.pack import Pack
from tools.flyff.tests import rig_fixture as rig
from tools.flyff.tests import smoke_pack as smoke


def with_affine_parents(doc):
    nodes = doc["nodes"]
    skin = doc["skins"][0]
    root, tip = skin["joints"]
    outer, inner = len(nodes), len(nodes) + 1
    names = {str(i): f"authored_helper_{i}" for i in range(2)}
    nodes.extend({"name": names[str(i)], "extras": {"sourceJointIndex": i, "role": "affineParent"},
                  "children": [j]} for i, j in enumerate((root, tip)))
    nodes[root]["children"] = [inner]
    skin["skeleton"] = outer
    doc["scenes"][0]["nodes"].remove(root)
    doc["scenes"][0]["nodes"].append(outer)
    doc["extras"] = {"flyffRig": {"skeleton": {"affineParents": names}}}
    if "animations" in doc:
        for h in (outer, inner):
            doc["animations"][0]["channels"].append({"sampler": 0, "target": {"node": h, "path": "translation"}})
    return doc


class ModelCookTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "pack"
        self.dest = self.root.parent / "staged"
        self.selection = rig.generate(self.root)
        self.pack = Pack(self.root).verify()

    @unittest.skipUnless(shutil.which("cc"), "a host C compiler is required for the playback probe")
    def test_playback_mode_restart_pending_and_synchronized_parts(self):
        header = Path(__file__).resolve().parents[3] / "src/flyff/models.h"
        work = self.root.parent/"playback"
        work.mkdir()
        shutil.copyfile(header, work/"models.h")
        include = work/"ecs/renderer/ecs_renderer.h"
        include.parent.mkdir(parents=True)
        include.write_text("typedef struct { float min[3], max[3]; } aabb;\n")
        (work/"private").mkdir()
        (work/"private/models.inc").write_text("""
            static const FfMotionDef ff_motion_defs[] = {
                {"strike",0,1,NULL,NULL,"clip-a",1,1.0f,0.25f},
                {"strike",0,1,NULL,NULL,"clip-b",1,1.0f,0.25f}};
            static const FfDrawDef ff_draw_defs[] = {{-1,"a","mesh",0,1},{-1,"b","mesh",1,1}};
            static const aabb pick_box = {{-3,-1,-2},{1,3,5}};
            static const FfBindingDef ff_binding_defs[] = {{5,44,"ready",0,2,&pick_box},{0}};
            static const int ff_has_player=0, ff_player_type=0, ff_player_index=0;
        """)
        probe = Path(__file__).with_name("model_playback_probe.c")
        subprocess.run(["cc", "-std=c11", "-Werror", "-I", work, probe, "-o", work/"probe"], check=True)
        subprocess.run([work/"probe"], check=True)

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
        for row in ('{0u,92001u,"ready",0u,2u,NULL}', '{1u,42u,"missing",2u,0u,NULL}',
                    '{4u,92001u,"non-mesh",2u,0u,NULL}', '{5u,92001u,"ambiguous",2u,0u,NULL}',
                    '{3,NULL,"flyff-local/models/marker.glb"'):
            self.assertIn(row, c)
        self.assertNotIn('{0,NULL,"flyff-local/models/marker.glb"', c)

    def test_playable_pick_bounds_single_mesh_and_union_of_loaded_parts(self):
        cat = self.pack.catalog("models")
        item = {**cat["bindings"][smoke.MODEL_KEY], "type": 4}
        cat["bindings"]["4:92001"] = item
        geometry = {}
        for name, mesh in cat["meshes"].items():
            source = name.removeprefix("client:")
            box = {"Model/FixtureUpper.o3d": [-3, 1, -7, 2, 5, 3],
                   "Model/FixtureLower.o3d": [-1, -2, 0, 6, 2, 8],
                   item["source"]: [-9, -8, -6, 1, 3, 7]}[source]
            ref = mesh["geometry"] = name + ".json"
            geometry[ref] = {"schema": "sol-eremus.flyff-local/model-geometry/v1", "sourceRoot": "client",
                             "basis": "right-handed Y-up, source units; reflected Z, reversed triangle winding",
                             "source": source, "bounds": box}
        pack = SimpleNamespace(catalog=lambda k: cat, json=geometry.__getitem__, key=self.pack.key, path=self.pack.path,
                               tables={("server", "define.h"): {"data": {"symbols": {"OT_ITEM": 4, "OT_MOVER": 5}}}})
        selection = {**self.selection, "gameplay": {}}
        plan = models._plan(pack, {"4:92001"}, selection, pick_boxes=True)
        self.assertEqual(plan.pick_boxes[(5, 95001)], (-3, -2, -7, 6, 5, 8))
        self.assertEqual(plan.pick_boxes[(4, 92001)], (-9, -8, -6, 1, 3, 7))
        c, _ = models.prepare_models(pack, {"4:92001"}, selection)
        self.assertIn('"ready",0u,1u,&ff_interaction_box_4_92001}', c)
        self.assertIn('"ready",1u,2u,&ff_interaction_box_5_95001}', c)
        mesh = cat["meshes"]["client:" + item["source"]]
        geo = geometry[mesh["geometry"]]
        for change in ({"sourceRoot": "server"}, {"source": "wrong"}, {"basis": "unreflected"},
                       {"bounds": [1, 1, 1, 0, 0, 0]}, {"bounds": [float("nan")] * 6}):
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, "interaction bounds"):
                geometry[mesh["geometry"]] = {**geo, **change}
                models.prepare_models(pack, {"4:92001"}, selection)
        del mesh["geometry"]
        with self.assertRaisesRegex(ValueError, "missing verified client O3D"):
            models.prepare_models(pack, {"4:92001"}, selection)
        c, _ = models.prepare_models(pack, {"4:92001"}, self.selection)
        self.assertNotIn("ff_interaction_box", c)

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

    def test_affine_channels_map_by_declared_helper_index_and_exact_hierarchy(self):
        mesh, data = rig.scene("Upper")
        with_affine_parents(mesh)
        signature = models._rig(mesh, data)
        clip, binary = rig.scene("motion")
        with_affine_parents(clip)
        staged = copy.deepcopy(mesh)
        models._attach(staged, bytearray(data), signature, clip, binary, "selection")
        channels = staged["animations"][0]["channels"]
        self.assertEqual([staged["nodes"][c["target"]["node"]]["name"] for c in channels],
                         ["fixture_tip", "authored_helper_0", "authored_helper_1"])
        self.assertEqual(staged["skins"], mesh["skins"])
        self.assertEqual(staged["meshes"], mesh["meshes"])
        for defect in ["index", "name", "parent", "metadata", "unknown", "local"]:
            bad = copy.deepcopy(clip)
            if defect == "index":
                bad["nodes"][2]["extras"]["sourceJointIndex"] = 1
            elif defect == "name":
                bad["nodes"][2]["name"] = "unrelated"
                bad["extras"]["flyffRig"]["skeleton"]["affineParents"]["0"] = "unrelated"
            elif defect == "parent":
                bad["nodes"][0]["children"].clear()
            elif defect == "metadata":
                bad["extras"]["flyffRig"]["skeleton"]["affineParents"]["0"] = "wrong"
            elif defect == "local":
                bad["nodes"][2]["scale"] = [1, 2, 0.5]
            else:
                bad["nodes"].append({"name": "lookalike"})
                bad["animations"][0]["channels"][-1]["target"]["node"] = len(bad["nodes"])-1
            with self.subTest(defect=defect), self.assertRaises(ValueError):
                models._attach(copy.deepcopy(mesh), bytearray(data), signature, bad, binary, "rejected")

    def test_private_helper_palette_extends_original_order_and_uses_child_inverse_bind(self):
        doc, data = rig.scene("Upper")
        with_affine_parents(doc)
        skin = doc["skins"][0]
        weighted = list(skin["joints"])
        influences = copy.deepcopy(doc["meshes"])
        matrix = doc["accessors"][skin["inverseBindMatrices"]]
        offset = doc["bufferViews"][matrix["bufferView"]]["byteOffset"]
        offset += matrix.get("byteOffset", 0)
        struct.pack_into("<f", data, offset + 12*4, -7)
        doc["nodes"][weighted[0]]["translation"] = [2,3,4]
        doc["nodes"][weighted[0]]["rotation"] = [0,0,1,0]
        original = bytes(data)
        models._promote_helpers(doc, data, models._rig(doc, data))
        self.assertEqual(skin["joints"], [*weighted, 3, 4])
        self.assertEqual(doc["meshes"], influences)
        self.assertEqual(data[:len(original)], original)
        acc = doc["accessors"][skin["inverseBindMatrices"]]
        self.assertEqual(acc["count"], 4)
        start = doc["bufferViews"][acc["bufferView"]]["byteOffset"]
        self.assertEqual(data[start:start+128], original[offset:offset+128])
        self.assertEqual(struct.unpack_from("<16f", data, start+128),
                         (-1,0,0,0, 0,-1,0,0, 0,0,1,0, 9,3,4,1))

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
            self.assertEqual([(t, i, unique) for t, i, _, _, _, unique, _ in plan.motions],
                             [(rig.TOKEN, 11, want)]*2)

    def test_selected_clip_duration_and_earliest_actual_hit_marker(self):
        doc, data = rig.scene("motion")
        self.assertEqual(models._motion_times(doc, data), (1.0, -1.0))
        row = {"name": doc["animations"][0]["name"], "durationSeconds": 1.0, "sourceFrameCount": 31,
               "sourceFramesPerTick": 0.4567, "attributes": [
            {"flags": 2, "seconds": 0.1, "index": 3, "frame": 3.0}, {"flags": 3, "seconds": 0.625, "index": 18,
            "frame": 18.75}, {"flags": 1, "seconds": 0.45, "index": 13, "frame": 13.5}]}
        doc["extras"] = {"flyffRig": {"schema": "flyff-rig-events-v1", "clips": [row]}}
        self.replace(rig.MOTION, smoke.glb(doc, data))
        c, _ = models.prepare_models(self.pack, (), self.selection)
        self.assertEqual(c.count("1.000000000e+00f,4.500000000e-01f"), 2)
        # the runtime clock: the clip's own rate and frame count, and every hit key with its float frame in key order
        self.assertEqual(c.count("4.567000000e-01f,31,ff_motion_marks+0,2u"), 2)
        self.assertIn("{13,1.350000000e+01f},\n  {18,1.875000000e+01f},", c)
        del row["attributes"][2]["frame"]
        with self.assertRaisesRegex(ValueError, "without its key"):
            models._motion_clock(doc, data)
        del row["sourceFrameCount"]
        with self.assertRaisesRegex(ValueError, "frame count and rate"):
            models._motion_clock(doc, data)
        row["sourceFrameCount"] = 31
        row["attributes"] = [{"flags": 2, "seconds": 0.25}]
        self.assertEqual(models._motion_times(doc, data), (1.0, -1.0))
        row["attributes"] = [{"flags": 1, "seconds": 1.1}]
        with self.assertRaisesRegex(ValueError, "marker outside"):
            models._motion_times(doc, data)
        row["durationSeconds"] = 50
        with self.assertRaisesRegex(ValueError, "does not match"):
            models._motion_times(doc, data)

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

    def test_native_opacity_uses_only_ordinary_o3d_draw_state(self):
        base, _ = rig.scene("Upper")
        base["extras"] = {"flyffO3D": {}}
        material = base["materials"][0]
        material.update(alphaMode="BLEND", alphaCutoff=0.42, doubleSided=True)
        pbr = material["pbrMetallicRoughness"]
        pbr["baseColorFactor"] = [0.2, 0.4, 0.6, 0]
        pbr["baseColorTexture"] = {"index": 0}
        for bits, amount, mode, a, cutoff in [(0, 0, "OPAQUE", 1, None), (4, 19, "OPAQUE", 1, None),
                                               (2, 255, "MASK", 1, 176/255), (6, 63, "BLEND", 63/255, None),
                                               (2, 0, "BLEND", 0, None)]:
            with self.subTest(bits=bits, amount=amount):
                doc = copy.deepcopy(base)
                mat = doc["materials"][0]
                mat["extras"] = {"flyffEffectFlags": bits, "flyffAmount": amount}
                models._native_opacity(doc, None)
                self.assertEqual(mat["alphaMode"], mode)
                self.assertEqual(mat.get("alphaCutoff"), cutoff)
                self.assertEqual(mat["pbrMetallicRoughness"], {**pbr, "baseColorFactor": [0.2,0.4,0.6,a]})
                self.assertTrue(mat["doubleSided"])
        for extras in ({}, {"flyffAmount": 0}, {"flyffEffectFlags": 0}, {"flyffEffectFlags": 8, "flyffAmount": 0}):
            doc = copy.deepcopy(base)
            doc["materials"][0]["extras"] = extras
            before = copy.deepcopy(doc)
            models._native_opacity(doc, None)
            self.assertEqual(doc, before)
        doc = copy.deepcopy(base)
        doc["materials"][0]["extras"] = {"flyffEffectFlags": 0, "flyffAmount": 0}
        doc["extras"].clear()
        before = copy.deepcopy(doc)
        models._native_opacity(doc, None)
        self.assertEqual(doc, before)
        doc["extras"]["flyffO3D"] = {}
        rigid = {"mesh": 0, "extras": {"sourceObjectID": 7}}
        doc["nodes"].append(rigid)
        desc = {"lods": [{"level": 0, "objects": [{"objectId": 7, "typeFlags": 0x80000000}]}]}
        before = copy.deepcopy(doc)
        models._native_opacity(doc, desc)
        self.assertEqual(doc, before)
        desc["lods"][0]["objects"][0]["typeFlags"] = 0
        models._native_opacity(doc, desc)
        self.assertEqual(doc["materials"][0]["alphaMode"], "OPAQUE")
