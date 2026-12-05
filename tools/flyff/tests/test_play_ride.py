from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.flyff.play_equipment import prepare_rides
from tools.flyff.tests.test_play_equipment import ROOT, EquipmentFixture

RIDES = (("II_RID_RID_STI_MAGIC", "IK3_STICK", "MTI_FSTAND1_A", 31, 201),
         ("II_RID_RID_BOR_HOVER", "IK3_BOARD", "MTI_FSTAND1_B", 61, 202))
ACTIONS = (("FSTAND1", 0), ("FRUNNING1", 7), ("FLTURN1", 3), ("FRTURN1", 5))


class RideFixture(EquipmentFixture):
    def __init__(self, directory):
        super().__init__(directory)
        items = self.tables["server", "propItem.txt"]["data"]
        items["columns"] = [*items["columns"], "dwUseMotion"]
        for record in items["records"]:
            record["values"] = [*record["values"], None]
        player = self.models["bindings"]["9:7"]
        player["symbol"] = "MI_TEST_PLAYER"
        player["motions"] = {"MTI_STAND": {"id": 0, "asset": "stand.glb", "source": "stand.ani"}}
        for symbol, kind, base, first, n in RIDES:
            key = {"domain": "item", "symbol": symbol, "id": n}
            items["records"].append({"key": key, "values": ["IK1_RIDE", kind, "PARTS_RIDE", 0, 0, base],
                                     "references": {"dwID": key, "dwUseMotion": {"domain": "motionSlot",
                                                                                 "symbol": base, "id": first}}})
            self.models["bindings"][f"8:{n}"] = {"type": 8, "index": n, "symbol": symbol, "scale": 1,
                                                "asset": f"{symbol}.glb", "kind": "MODELTYPE_MESH", "status": "ready"}
            for action, offset in ACTIONS:
                player["motions"][f"MTI_{action}_{base[-1]}"] = {"id": first + offset, "asset": "m.glb", "source": "m.ani"}
        self.tables["client", "defineNeuz.h"] = {"category": "definitions", "status": "parsed", "data": {
            "symbols": {f"MTA_{action}": offset for action, offset in ACTIONS}}}
        self.selection["motions"] = ["MTI_STAND"]


class RideTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.pack = RideFixture(self.folder)

    def test_rider_clips_and_ride_meshes_from_use_motion(self):
        selection, text, keys = prepare_rides(self.pack, self.pack.selection)
        self.assertEqual(keys, {"8:201", "8:202"})
        self.assertEqual(selection["motions"], ["MTI_STAND", *(f"MTI_{a}_{f}" for f in "AB" for a, _ in ACTIONS)])
        self.assertEqual(self.pack.selection["motions"], ["MTI_STAND"])
        self.assertIn("ff_ride_type = 8u;", text)
        self.assertIn('ff_broom_root = "TEST0 R ForeArm";', text)
        self.assertIn('{201u,1,"MTI_FSTAND1_A","MTI_FRUNNING1_A","MTI_FLTURN1_A","MTI_FRTURN1_A"}', text)
        self.assertIn('{202u,0,"MTI_FSTAND1_B","MTI_FRUNNING1_B","MTI_FLTURN1_B","MTI_FRTURN1_B"}', text)

    def test_clip_not_guessed_from_its_name(self):
        self.pack.models["bindings"]["9:7"]["motions"]["MTI_FLTURN1_B"]["id"] = 66
        with self.assertRaisesRegex(ValueError, "mounted motion slot for MTI_FLTURN1_B"):
            prepare_rides(self.pack, self.pack.selection)

    def test_ride_kind_and_part_must_match(self):
        record = self.pack.tables["server", "propItem.txt"]["data"]["records"][-1]
        record["values"][1] = "IK3_STICK"
        with self.assertRaisesRegex(ValueError, "II_RID_RID_BOR_HOVER: inconsistent ride type"):
            prepare_rides(self.pack, self.pack.selection)

    def test_ride_mesh_must_be_rigid(self):
        self.pack.models["bindings"]["8:201"]["status"] = "missing"
        with self.assertRaisesRegex(ValueError, "rigid OT_ITEM render binding for II_RID_RID_STI_MAGIC"):
            prepare_rides(self.pack, self.pack.selection)

    @unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                         "requires the SDK math headers and a C compiler")
    def test_c_pose_pitch_and_mount(self):
        _, text, _ = prepare_rides(self.pack, self.pack.selection)
        private = self.folder / "private"
        private.mkdir()
        (private / "rides.inc").write_text(text)
        shutil.copyfile(ROOT / "src/flyff/play_ride.h", self.folder / "play_ride.h")
        (self.folder / "models.h").touch()
        transform = self.folder / "ecs/transform/ecs_transform.h"
        transform.parent.mkdir(parents=True)
        transform.touch()
        exe = self.folder / "probe"
        subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-I", str(self.folder),
                        "-isystem", str(ROOT / "hz/src"), str(Path(__file__).with_name("ride_probe.c")),
                        "-lm", "-o", str(exe)], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    unittest.main()
