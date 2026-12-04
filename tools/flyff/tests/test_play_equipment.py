from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.flyff.play_equipment import prepare_equipment
from tools.flyff.tests.rig_fixture import scene
from tools.flyff.tests.smoke_pack import glb


ROOT = Path(__file__).resolve().parents[3]


class EquipmentFixture:
    def __init__(self, directory):
        self.root = directory
        self.selection = {"player": "9:7", "parts": ["Body"], "gameplay": {"sword": "blade", "knuckle": "fist",
                                                                         "movers": ["MI_TEST"]}}
        cols = ["dwItemKind1", "dwItemKind3", "dwParts", "bPartFile", "dwAbilityMax"]
        records = []
        self.models = {"bindings": {}, "meshes": {}, "skeletons": {"client:rig": {
            "sourceRoot": "client", "source": "rig", "decoded": "chr"}}}
        self.docs = {}
        self.drops = {"drops": {"monsters": {"MI_TEST": {"symbol": "MI_TEST", "items": [
            {"item": {"id": 101, "symbol": "blade"}}], "questItems": [{"item": {"id": 102, "symbol": "fist"}}], "kinds": []},
            "MI_OTHER": {"symbol": "MI_OTHER", "items": [{"item": {"id": 103, "symbol": "II_GOLD_SEED1"}}],
                         "questItems": [], "kinds": []}}}}
        for n, symbol in enumerate(["blade", "fist", *(f"II_GOLD_SEED{i}" for i in range(1, 5))], start=101):
            key = {"domain": "item", "symbol": symbol, "id": n}
            kind = "IK3_SWD" if symbol == "blade" else "IK3_KNUCKLEHAMMER"
            values = ["IK1_WEAPON", kind, "PARTS_RWEAPON", 0, 0] if n < 103 else [
                "IK1_GOLD", "IK3_GOLD", None, 0, (n - 102)*39]
            records.append({"key": key, "references": {"dwID": key}, "values": values})
            ref = f"{symbol}.glb"
            self.models["bindings"][f"8:{n}"] = {"type": 8, "index": n, "symbol": symbol, "scale": 2,
                                                "asset": ref, "kind": "MODELTYPE_MESH", "status": "ready"}
            self.models["meshes"]["client:" + symbol] = {"sourceRoot": "client", "source": symbol,
                                                        "geometry": symbol, "variants": [{"asset": ref}]}
            self.docs[symbol] = {"source": symbol, "bounds": [-1, 0, -1, 1, 2, 1]}
        items = {"data": {"columns": cols, "records": records}}
        movers = {"columns": ["dwLevel"], "records": [
            {"key": {"domain": "mover", "symbol": symbol, "id": n}, "references": {}, "values": [1]}
            for n, symbol in enumerate(["MI_TEST", "MI_OTHER"], start=1)]}
        def parsed(category, data):
            return {"category": category, "status": "parsed", "data": data}
        self.tables = {("server", "propItem.txt"): parsed("items", items["data"]), ("client", "propItem.txt"): items,
                       ("server", "define.h"): {"data": {"symbols": {"OT_ITEM": 8}}},
                       ("server", "propMover.txt"): parsed("movers", movers),
                       ("server", "propDropEvent.inc"): parsed("eventDrops", {"tokens": []}),
                       ("server", "except.txt"): parsed("regionalExceptions", {"records": []})}
        self.models["bindings"]["9:7"] = {"chrSource": "rig", "parts": {"Body": {
            "asset": "carrier.glb", "chrSource": "rig", "motionBinding": "9:7"}}}
        native = [0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 2, 3, 4, 1]
        gltf = [0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 2, 3, -4, 1]
        names = ["TEST0 R ForeArm", "TEST0 R Hand"]
        self.docs["chr"] = {"schema": "flyff-chr-source-v1", "basis": "native D3D LH row vectors",
                            "data": {"sha256": "fixture-hash", "bones": [{"name": name} for name in names],
                                     "attachments": {"rightHand": native, "knuckle": native}}}
        doc, data = scene("Upper")
        for j, name in zip(doc["skins"][0]["joints"], names, strict=True):
            doc["nodes"][j]["name"] = name
        doc["extras"] = {"flyffRig": {"skeleton": {"sha256": "fixture-hash",
                         "attachmentMatricesColumnMajor": {"rightHand": gltf, "knuckle": gltf}}}}
        (directory/"carrier.glb").write_bytes(glb(doc, data))

    def json(self, ref):
        return self.docs[ref]

    def catalog(self, name):
        assert name in ("models", "tables")
        return self.models if name == "models" else self.drops

    def key(self, ref):
        return "flyff-local/" + ref

    def path(self, ref):
        return self.root / ref


class EquipmentTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.pack = EquipmentFixture(self.folder)

    def test_native_active_hand_and_tier_model_keys(self):
        text, keys = prepare_equipment(self.pack, self.pack.selection)
        self.assertEqual(keys, {f"8:{n}" for n in range(101, 107)})
        self.assertIn('{101u,"TEST0 R Hand"', text)
        self.assertIn('{102u,"TEST0 R ForeArm"', text)
        self.assertIn("{103u,39u,2.0f,2.0f}", text)
        self.assertIn("{106u,4294967295u,2.0f,2.0f}", text)
        ground = text.split("ff_ground_items[] = {")[1].split("};")[0]
        self.assertEqual(ground.split(), ["{101u,2.0f,2.0f},", "{102u,2.0f,2.0f},"])

    def test_wrong_kind_is_not_a_sword(self):
        self.pack.selection["gameplay"]["sword"] = "fist"
        with self.assertRaisesRegex(ValueError, "active-hand sword"):
            prepare_equipment(self.pack, self.pack.selection)

    def test_socket_not_guessed_when_chr_or_glb_disagrees(self):
        chr_data = self.pack.docs["chr"]["data"]
        chr_data["sha256"] = "other"
        with self.assertRaisesRegex(ValueError, "attachment matrices disagree"):
            prepare_equipment(self.pack, self.pack.selection)
        chr_data["sha256"] = "fixture-hash"
        chr_data["bones"][1]["name"] = "TEST0 L Hand"
        with self.assertRaisesRegex(ValueError, "CHR joint"):
            prepare_equipment(self.pack, self.pack.selection)

    @unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                         "requires the SDK math headers and a C compiler")
    def test_c_attachment_swap_and_gold_brackets(self):
        text, _ = prepare_equipment(self.pack, self.pack.selection)
        private = self.folder / "private"
        private.mkdir()
        (private / "equipment.inc").write_text(text)
        shutil.copyfile(ROOT / "src/flyff/play_equipment.h", self.folder / "play_equipment.h")
        (self.folder / "models.h").touch()
        transform = self.folder / "ecs/transform/ecs_transform.h"
        transform.parent.mkdir(parents=True)
        transform.touch()
        exe = self.folder / "probe"
        subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-I", str(self.folder),
                        "-isystem", str(ROOT / "hz/src"), str(Path(__file__).with_name("equipment_probe.c")),
                        "-lm", "-o", str(exe)], check=True)
        subprocess.run([exe], check=True)
