import copy
import hashlib
import json
import shutil
import tempfile
import unittest
from pathlib import Path

from tools.flyff import models
from tools.flyff.guide_art import CLIPS, UNLIT_SHADER, prepare_guide, stage_guide
from tools.flyff.pack import Pack
from tools.flyff.tests import rig_fixture as rig
from tools.flyff.tests import smoke_pack as smoke

MESH = "models/guide/mesh.glb"
STEM = "Mvr_Guidepang"


def guide_pack(root):
    """Authored stand-in for the sealed mascot: one skinned node set and three motion GLBs."""
    smoke.generate(root)
    (root/MESH).parent.mkdir(parents=True)
    mesh, blob = rig.scene("Upper")
    mesh["extras"] = {**mesh.get("extras", {}), "flyffO3D": {}}
    mesh["materials"][0].update(alphaMode="BLEND", extras={"flyffEffectFlags": 0, "flyffAmount": 0})
    (root/MESH).write_bytes(smoke.glb(mesh, blob))
    clips = {}
    for token in CLIPS:
        ref = f"models/guide/{token}.glb"
        (root/ref).write_bytes(smoke.glb(*rig.scene("motion")))
        clips[f"client:Model/{STEM}_{token.title()}.ani"] = {"asset": None, "decoded": None, "source": f"Model/{STEM}_{token.title()}.ani",
                                                             "bindings": [{"asset": ref, "chrSource": f"Model/{STEM}.chr"}]}
    cat = json.loads((root/"catalogs/models.json").read_bytes())
    cat["bindings"]["5:77"] = {"type": 5, "index": 77, "status": "ready", "kind": "MODELTYPE_ANIMATED_MESH", "source": None,
                               "asset": None, "scale": 1, "parts": {}, "motions": {}}
    cat["meshes"] = {f"client:Model/{STEM}.o3d": {"source": f"Model/{STEM}.o3d", "geometry": None,
                                                 "variants": [{"asset": MESH, "chrSource": f"Model/{STEM}.chr", "textureEx": 0}]}}
    cat["skeletons"] = {f"client:Model/{STEM}.chr": {"decoded": None, "source": f"Model/{STEM}.chr"}}
    cat["clips"] = clips
    (root/"catalogs/models.json").write_bytes(smoke.json_bytes(cat))
    manifest = root/"manifest.json"
    doc = json.loads(manifest.read_bytes())
    for path in root.rglob("*"):
        if path.is_file() and path.name != "manifest.json":
            data = path.read_bytes()
            doc["files"][path.relative_to(root).as_posix()] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    manifest.write_bytes(smoke.json_bytes(doc))
    return {**smoke.selection(), "guide": {"job": "vagrant"}}


class GuideTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)/"pack"
        self.selection = guide_pack(self.root)
        self.pack = Pack(self.root).verify()
        self.staged = Path(tmp.name)/"staged"

    def test_include_names_the_mesh_and_all_three_native_clips(self):
        text, refs = prepare_guide(self.pack, self.selection)
        self.assertEqual(refs, {MESH})
        self.assertIn(f'static const CString ff_guide_actor_model = "flyff-local/{MESH}";', text)
        for token in CLIPS:
            self.assertIn(f'"{token}","{STEM}_{token.title()}"', text)
        self.assertEqual(text.count("1.000000000e+00f"), 3)
        self.assertIn('static const FfGuideClipDef ff_guide_clip_defs[] = {', text)

    def test_stage_grafts_clips_by_node_name_and_cooks_unlit_opaque(self):
        stage_guide(self.pack, self.selection, self.staged)
        doc, blob = models._glb(self.staged/MESH)
        self.assertEqual([a["name"] for a in doc["animations"]], [f"{STEM}_{t.title()}" for t in CLIPS])
        self.assertEqual(len(doc["skins"]), 1)
        for animation in doc["animations"]:
            self.assertEqual({c["target"]["node"] for c in animation["channels"]}, {2})
        for material in doc["materials"]:
            self.assertEqual(material["alphaMode"], "OPAQUE")
            self.assertEqual(material["pbrMetallicRoughness"]["baseColorFactor"][3], 1)
            self.assertNotIn("alphaCutoff", material)
        sidecar = (self.staged/MESH).with_name("mesh.import.hzt").read_text()
        self.assertIn(f'shader "{UNLIT_SHADER}"', sidecar)
        self.assertEqual(sidecar.count("shader_override") > 0, True)
        self.assertEqual(self.pack.path(MESH).read_bytes()[:4], b"glTF")

    def test_name_binding_accepts_a_differently_ordered_export(self):
        motion = self.pack.catalogs["models"]["clips"][f"client:Model/{STEM}_Default.ani"]["bindings"][0]["asset"]
        doc, blob = rig.scene("motion")
        doc["skins"][0].update(joints=[1, 0])
        doc["animations"][0]["channels"][0]["target"]["node"] = 0
        data = smoke.glb(doc, blob)
        (self.root/motion).write_bytes(data)
        manifest = self.root/"manifest.json"
        rows = json.loads(manifest.read_bytes())
        rows["files"][motion] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        manifest.write_bytes(smoke.json_bytes(rows))
        self.pack.verify()
        stage_guide(self.pack, self.selection, self.staged)
        out, _ = models._glb(self.staged/MESH)
        self.assertEqual(len(out["animations"]), 3)

    def test_incompatible_or_missing_motion_is_refused(self):
        motion = self.pack.catalogs["models"]["clips"][f"client:Model/{STEM}_Appear.ani"]["bindings"][0]["asset"]
        doc, blob = rig.scene("motion")
        doc["nodes"][1]["name"] = "not_the_chr_joint"
        (self.root/motion).write_bytes(smoke.glb(doc, blob))
        manifest = self.root/"manifest.json"
        rows = json.loads(manifest.read_bytes())
        data = (self.root/motion).read_bytes()
        rows["files"][motion] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        manifest.write_bytes(smoke.json_bytes(rows))
        self.pack.verify()
        with self.assertRaisesRegex(ValueError, "joint names"):
            stage_guide(self.pack, self.selection, self.staged)
        cat = json.loads((self.root/"catalogs/models.json").read_bytes())
        cat["clips"].pop(f"client:Model/{STEM}_Disappear.ani")
        (self.root/"catalogs/models.json").write_bytes(smoke.json_bytes(cat))
        doc_json = json.loads((self.root/"manifest.json").read_bytes())
        data = (self.root/"catalogs/models.json").read_bytes()
        doc_json["files"]["catalogs/models.json"] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        (self.root/"manifest.json").write_bytes(smoke.json_bytes(doc_json))
        self.pack.verify()
        with self.assertRaisesRegex(ValueError, "missing native disappear motion"):
            prepare_guide(self.pack, self.selection)

    def test_unknown_job_is_refused(self):
        with self.assertRaisesRegex(ValueError, "unknown guide job"):
            prepare_guide(self.pack, {**self.selection, "guide": {"job": "bard"}})
