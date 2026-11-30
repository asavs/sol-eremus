import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest import mock

from tools.flyff import guide_npcs
from tools.flyff.tests.test_world_loader import DomainFixture


ROOT = Path(__file__).resolve().parents[3]


class GuideFixture(DomainFixture):
    def __init__(self, root):
        super().__init__(root)
        npc = {"type_id": 5, "index": 212, "modelKey": "5:212", "position": [300, 9, 310],
               "position_gltf": [300, 9, -310], "rotation_gltf": [0, 0, 0, 1], "scale": [1, 1, 1],
               "kind": "object", "mover": {"character_key": "MaFl_Banker"}}
        self.docs["side.json"].append(npc)
        self.catalogs["media"] = {"images": {
            "client:Icon/icon_Applet.dds": {"asset": "icon.png", "uiAsset": "icon_ui.png", "size": [32, 32]},
            "client:Char/char_Banker.tga": {"asset": "portrait.png", "size": [200, 240]},
        }, "uiCatalog": "catalogs/ui.json"}
        self.docs["catalogs/ui.json"] = {
            "primary": "p",
            "layouts": {"p": {"windows": {
                "APP_VENDOR_REVISION": {"id": 591, "parentId": None, "size": [448, 464],
                                        "title": {"textId": "IDS_STORE"},
                                        "style": {"decodedFlags": ["WBS_CAPTION", "WBS_MOVE", "WBS_SOUND"]}},
                "APP_COMMON_BANK": {"id": 396, "parentId": None, "size": [528, 256],
                                    "title": {"textId": "IDS_BANK"},
                                    "style": {"decodedFlags": ["WBS_CAPTION", "WBS_MOVE", "WBS_SOUND"]}},
            }}},
            "stringTables": {"client:resData.txt.txt": {"values": {"IDS_STORE": "Private Shop",
                                                                  "IDS_BANK": "Bank"}}},
        }
        self.tables = {
            ("client", "defineText.h"): {"category": "definitions", "status": "parsed",
                                         "data": {"symbols": {"TID_MMI_DIALOG": 7000, "TID_MMI_BANKING": 7009}}},
            ("server", "define.h"): {"category": "definitions", "status": "parsed",
                                     "data": {"symbols": {"OT_MOVER": 5}}},
            ("client", "character.inc"): {"category": "characters", "status": "parsed", "data": {"records": [
                {"blockPath": ["MaFl_Banker"], "op": "AddMenu", "fields": {"menu": "MMI_BANKING"}},
                {"blockPath": ["MaFl_Banker"], "op": "SetImage", "fields": {"assetOrText": "IDS_IMG"}},
                {"blockPath": ["MaFl_Banker"], "op": "SetName", "fields": {"text": "IDS_NAME"}},
            ]}},
            ("client", "character.txt.txt"): {"category": "locale", "status": "parsed",
                                              "data": {"strings": {"IDS_NAME": "Banker", "IDS_IMG": "char_Banker.tga"}}},
            ("client", "Client/Guide.inc"): {"category": "helpDeclarations", "status": "parsed", "data": {"tokens": []}},
            ("client", "Client/Guide.txt.txt"): {"category": "locale", "status": "parsed",
                                               "data": {"strings": {"IDS_GUIDE": "fixture"}}},
        }

    def catalog(self, kind):
        return self.catalogs[kind]


class AuthoredGuideTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.pack = GuideFixture(Path(tmp.name))
        self.selection = {"world_id": 91, "tile": [1, 1], "tile_radius": 1}
        self.steps = [(28, 12, 7, 591, "GUIDE_EVENT_STORE", "S1", "store"),
                      (29, 13, 7, 396, "GUIDE_EVENT_BANK", "S2", "bank")]

    def prepare(self):
        with mock.patch.object(guide_npcs, "_steps", return_value=self.steps):
            return guide_npcs.prepare_guide_npcs(self.pack, self.selection)

    def test_nearest_bank_mover_and_native_menu_identity(self):
        text, refs, gates = self.prepare()
        self.assertEqual(gates, (28, 29))
        self.assertIn('591u,"Private Shop"', text)
        self.assertIn('"Banker","flyff-local/portrait.png",200,240,"Bank",9u,396u,20.0f', text)
        self.assertEqual(refs, {"icon_ui.png", "portrait.png"})

    def test_gate_drift_and_missing_npc_fail_loudly(self):
        self.steps[0] = (28, 12, 7, 592, "GUIDE_EVENT_STORE", "S1", "store")
        with self.assertRaisesRegex(ValueError, "no longer gates"):
            self.prepare()
        self.steps[0] = (28, 12, 7, 591, "GUIDE_EVENT_STORE", "S1", "store")
        self.selection.update(tile=[0, 1], tile_radius=0)
        with self.assertRaisesRegex(ValueError, "no bank NPC"):
            self.prepare()

    def test_character_without_bank_menu_is_not_a_bank(self):
        self.pack.tables["client", "character.inc"]["data"]["records"][0]["fields"]["menu"] = "MMI_TRADE"
        with self.assertRaisesRegex(ValueError, "no character declares"):
            self.prepare()

    @unittest.skipUnless(shutil.which("cc"), "requires a C compiler")
    def test_approach_then_native_range_opens_the_bank(self):
        text, _, _ = self.prepare()
        work = Path(tempfile.mkdtemp(dir=self.pack.root, prefix="probe"))
        (work / "private").mkdir()
        (work / "private/guide_npcs.inc").write_text(text)
        shutil.copyfile(ROOT / "src/flyff/guide_npcs.h", work / "guide_npcs.h")
        (work / "models.h").write_text("typedef struct { void *draws; u32 count; } FfModelInstance;\n")
        (work / "world.h").write_text(
            "typedef struct { u32 type_id, index; Transform transform; } FlyffPlacement;\n"
            "typedef struct { i32 x, z; CString ground_key; const f32 *height;"
            " const FlyffPlacement *placements; u32 count; } FlyffTile;\n"
            "typedef struct { const FlyffTile *tile; FfModelInstance ground; FfModelInstance *objects;"
            " u32 *pending, pending_head, pending_count, spawned, capacity; } FlyffTileSlot;\n"
            "typedef struct { void *allocator; FlyffTileSlot slots[9]; } FlyffWorldState;\n")
        subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-I", str(work),
                        "-isystem", str(ROOT / "hz/src"), str(Path(__file__).with_name("guide_npcs_probe.c")),
                        "-lm", "-o", str(work / "probe")], check=True)
        subprocess.run([work / "probe"], check=True)


@unittest.skipUnless((ROOT / "assets/flyff-local/manifest.json").is_file(),
                     "needs the private converted pack")
class PrivateGuideTests(unittest.TestCase):
    def test_selected_window_binds_juria_and_the_private_shop(self):
        from tools.flyff.pack import Pack
        selection = json.loads((ROOT / "assets/flyff-selection.local.json").read_text())
        text, _, gates = guide_npcs.prepare_guide_npcs(Pack(ROOT / "assets/flyff-local").verify(), selection)
        self.assertEqual(gates, (28, 29))
        self.assertIn('591u,"Private Shop"', text)
        self.assertIn('"Juria"', text)
        self.assertIn('"Bank",9u,396u,20.0f', text)
