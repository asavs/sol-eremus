"""v15 player movement, camera and melee timing against the client's own frame rules.

The probes run the runtime's fixed-step code headlessly; the expected values are computed here from the v15
recurrences (NukeZero/Flyff-v15 937ca24) with float32 rounding where the client accumulates in float.
"""

import math
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib
from pathlib import Path

from tools.flyff.play_data import _emit, prepare_play
from tools.flyff.tests.test_play_data import Authored
from tools.flyff.tests.test_play_sim import authored
from tools.flyff.tests.test_world_loader import DomainFixture
from tools.flyff.world import GRID, prepare_world


ROOT = Path(__file__).resolve().parents[3]
SPEED = 6.0 / 60
CC = ["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
      "-Wno-unused-function", "-isystem", str(ROOT / "hz/src")]


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def set_angle(degrees):
    """CObj::SetAngle (Obj.cpp:664)."""
    return f32((360.0 / 65536) * (int(degrees * (65536 / 360.0)) & 65535))


def run_probe(source, *headers, play=None):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for name in headers:
            shutil.copyfile(ROOT / "src/flyff" / name, root / name)
        if play is not None:
            (root / "private").mkdir()
            (root / "private/play.inc").write_text(play)
        subprocess.run([*CC, "-I", str(root), str(Path(__file__).with_name(source)), "-lm", "-o", str(root / "probe")],
                       check=True)
        out = subprocess.run([root / "probe"], check=True, capture_output=True, text=True).stdout
    values = {}
    for line in out.splitlines():
        key, *rest = line.split()
        values.setdefault(key, []).append([float(v) for v in rest])
    return {k: v[0][0] if len(v) == 1 and len(v[0]) == 1 else v for k, v in values.items()}


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class PlayerMotionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.v = run_probe("player_motion_probe.c", "player_motion.h")

    def test_standing_jump_apex_and_air_time(self):
        # SJUMP1 sets 0.2 m/frame; gravity 0.005 m/frame² while off the ground; a falling jump lands below the ground
        y, vy, state, frame, apex, apex_frame = f32(0), f32(0.2), "rise", 0, 0.0, 0
        while True:
            frame += 1
            if frame > 1 and state == "rise" and vy <= 0:
                state = "fall"
            vy = max(f32(vy - f32(0.005)), -0.5)
            y = f32(y + vy)
            if y > apex:
                apex, apex_frame = y, frame
            if state == "fall" and y < 0:
                break
        exact_landing = next(n for n in range(1, 200) if 0.2 * n - 0.0025 * n * (n + 1) < 0)
        self.assertAlmostEqual(self.v["jump_apex"], apex, places=5)
        self.assertAlmostEqual(apex, 3.9, places=4)
        self.assertEqual(self.v["jump_apex_frame"], apex_frame)
        self.assertEqual(self.v["jump_land_frame"], frame)
        self.assertEqual(frame, exact_landing)
        self.assertAlmostEqual(self.v["jump_land_frame"] / 60, 80 / 60)
        self.assertEqual(self.v["jump_state_after_landing"], 0)

    def test_run_walk_and_back_distance_over_60_frames(self):
        self.assertAlmostEqual(self.v["run_60"], 60 * SPEED, places=4)
        self.assertAlmostEqual(self.v["walk_60"], 60 * SPEED / 4, places=4)
        self.assertAlmostEqual(self.v["back_60"], -60 * SPEED / 5, places=4)
        self.assertAlmostEqual(self.v["back_walk_60"], -60 * SPEED / 5, places=4)

    def test_turn_degrees_over_30_frames(self):
        left = right = 0.0
        for _ in range(30):
            left = set_angle(f32(left + 4))
            right = set_angle(f32(right - 4))
        self.assertAlmostEqual(self.v["turn_left_30"], left, places=3)
        self.assertAlmostEqual(self.v["turn_right_30"], right, places=3)
        self.assertAlmostEqual(left, 120, delta=0.05)

    def test_airborne_keeps_takeoff_move_and_refuses_turns(self):
        self.assertAlmostEqual(self.v["air_distance"], self.v["air_frames"] * SPEED, places=3)
        self.assertEqual(self.v["air_angle_change"], 0)

    def test_terminal_fall_speed(self):
        vy, terminal, falling = f32(0), 0, 0
        for frame in range(1, 201):
            vy = max(f32(vy - f32(0.005)), -0.5)
            terminal = terminal or (frame if vy <= -0.5 else 0)
            falling = falling or (frame if vy < -0.1 else 0)
        self.assertEqual(self.v["terminal_vy"], -0.5)
        self.assertEqual(self.v["terminal_dy"] * 60, -30)
        self.assertEqual(self.v["terminal_frame"], terminal)
        self.assertEqual(self.v["fall_state_frame"], falling)

    def test_ground_snap_and_drop(self):
        self.assertAlmostEqual(self.v["step_up_y"], 0.2, places=5)
        self.assertAlmostEqual(self.v["step_down_y"], 0.195, places=5)

    def test_nowalk_cell_takes_back_one_axis(self):
        self.assertTrue(0.4 < self.v["nowalk_x"] < 0.5)
        self.assertGreater(self.v["nowalk_z"], 2.5)

    def test_arrival_frame_on_diagonal_click(self):
        dest = (10.0, 9.8)
        x = z = 0.0
        sx, sz = x - dest[0] > 0, z - dest[1] > 0
        angle, frames = 0.0, 0
        while True:
            dx, dz = x - dest[0], z - dest[1]
            h = math.radians(angle)
            if ((dx > 0) != sx or (dz > 0) != sz) and dx * math.sin(h) + dz * math.cos(h) > 0:
                break
            deg = math.degrees(math.atan2(-dx, -dz))
            angle = set_angle(int(deg + 360 if deg < 0 else deg))
            h = math.radians(angle)
            x, z = x + math.sin(h) * SPEED, z + math.cos(h) * SPEED
            frames += 1
        self.assertEqual(self.v["arrival_frames"], frames)
        self.assertAlmostEqual(self.v["arrival_x"], x, places=3)
        self.assertAlmostEqual(self.v["arrival_z"], z, places=3)
        self.assertEqual(self.v["arrival_moving"], 0)

    def test_camera_distance_and_pitch(self):
        for name, zoom in (("start", 6), ("zoom0", 0), ("zoom7", 7)):
            with self.subTest(zoom=zoom):
                self.assertAlmostEqual(self.v[f"cam_{name}_distance"], 4 + 2 * zoom)
                self.assertAlmostEqual(self.v[f"cam_{name}_pitch"], min(-12 + 4 * zoom, 80))
        pitch, d = math.radians(12), 16
        self.assertAlmostEqual(self.v["cam_eye_y"], 0.9 + d * math.sin(pitch), places=4)
        self.assertAlmostEqual(self.v["cam_eye_z"], -d * math.cos(pitch), places=4)
        self.assertAlmostEqual(self.v["cam_target_y"], 1.3, places=5)
        self.assertAlmostEqual(self.v["cam_ease_x"], -d * math.cos(pitch) / 4, places=4)

    def test_camera_wheel_and_key_clamps(self):
        self.assertEqual(self.v["wheel_one"], 6.5)
        self.assertEqual(self.v["wheel_max"], 7)
        self.assertEqual(self.v["wheel_min"], -1.5)
        self.assertEqual(self.v["pageup_from_min"], 0)
        self.assertAlmostEqual(self.v["pagedown_5"], 3.0, places=5)
        self.assertEqual(self.v["pagedown_max"], 7)
        self.assertEqual(self.v["pageup_min"], 0)
        self.assertAlmostEqual(self.v["drag_rotx_10px"], 2.0, places=5)
        self.assertAlmostEqual(self.v["drag_roty_max"], 80 - 4 * 6)
        self.assertAlmostEqual(self.v["drag_pitch_max"], 80)
        self.assertEqual(self.v["drag_roty_min"], -80)


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class PlayerAttackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        mob = authored("Mob", id=71, name="Authored mob", level=2, hp=100, sta=8, dex=1, hr=9, er=5, atk_min=8,
                       atk_max=15, reattack_ms=2000, xp=12, scan=5, speed=3, radius=.5, scale=1, attack_range=2,
                       npc_atk_bp=10000, pc_def_bp=10000, pc_atk_bp=10000, npc_def_bp=10000, gold_min=3, gold_max=6)
        job = authored("Job", id=31, item_id=402, hp=1.2, mp=.8, fp=1.2, critical=1, weapon=2, reach=0,
                       atk_min=3, atk_max=7, speed=70, weapon_speed=.85, attack_motion="fixture-swing")
        skill = authored("Skill", id=251, level=3, rank=1, min=16, max=21, fp=8, mp=1, cooldown_ms=500,
                         cast_ms=2000, motion="fixture-skill", range=4, reach=2)
        groups = [authored("Spawn", spec=0, count=1, seconds=2, attack_count=4, xmin=20, xmax=40, zmin=-50, zmax=-40)]
        levels = [authored("Level", xp=30 + i, cap=25, points=3) for i in range(61)]
        rows = dict(Mob=[mob], Spawn=groups, Job=[job, dict(job, id=33, item_id=404)], Skill=[skill, dict(skill, id=253)],
                    Level=levels, Player=[authored("Player", id=55, radius=.5, speed=6)])
        cls.v = run_probe("player_attack_probe.c", "play_sim.h", play=_emit(rows, [(12, 0, -49), (14, 0, -53)]))

    def test_bare_melee_range_is_israngeobj_with_zero_arrival_range(self):
        # CMD_SetMeleeAttack(id) passes fRange 0 (WndWorld.cpp:6256, Mover.h:1328); IsRangeObj makes it 1 m and adds
        # 0.8 of both radii (Obj.cpp:794-816); AR_SHORT 2 m is only for yoyos (MoverMsg.cpp:439-440)
        self.assertAlmostEqual(self.v["melee_limit"], 1 + 0.8 * (0.5 + 0.5), places=2)
        self.assertEqual(self.v["attack_started"], 1)
        self.assertEqual(self.v["attack_out_of_range"], 0)

    def test_hit_and_end_frames_follow_the_motion_clock(self):
        def frames(speed):
            clock, n, hit, end = 0.0, 0, 0, 0
            while not end:
                n += 1
                clock = f32(clock + f32(0.5 * speed))
                hit = hit or (n if clock >= 0.3 * 30 - 1e-4 else 0)
                end = n if clock > 0.7 * 30 + 1e-4 else 0
            return hit, end
        for (speed, hit), (_, end) in zip(self.v["hit_frames"], self.v["end_frames"]):
            with self.subTest(speed=speed):
                self.assertEqual((hit, end), frames(f32(speed)))

    def test_attack_speed_scales_the_swing(self):
        # GetAttackSpeed (MoverAttack.cpp:156-189) sets m_fAniSpeed for the swing (ActionMoverMsg.cpp:660-661)
        speed = self.v["attack_speed"]
        self.assertAlmostEqual(self.v["attack_hit"], math.ceil(0.3 * 60 / speed - 1e-4) / 60, places=5)
        self.assertAlmostEqual(self.v["attack_end"], (math.floor(0.7 * 60 / speed + 1e-4) + 1) / 60, places=5)


class PreparedDataTests(unittest.TestCase):
    def test_jobs_melee_with_the_zero_arrival_range(self):
        _, text = prepare_play(Authored(), Authored().selection)
        jobs = re.search(r"ff_job_specs\[\] = \{(.*?)\};", text, re.S).group(1)
        self.assertEqual(re.findall(r"\.reach=([^,]+)", jobs), ["0.0f", "0.0f"])

    def test_attribute_layer_is_emitted_beside_heights(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            pack = DomainFixture(root)
            flags = bytearray(129 * 129)
            flags[5 * 129 + 7] = 3
            flags[6 * 129 + 8] = 1
            raw = b"".join(b"\x00" + bytes(flags[j * 129:(j + 1) * 129]) for j in range(129))

            def chunk(kind, body):
                return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

            (root / "flags.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 129, 129, 8, 0, 0, 0, 0))
                                             + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
            pack.docs["meta1"]["flags"] = "flags.png"
            text, _, _ = prepare_world(pack, {"world_id": 91, "tile": [1, 1], "tile_radius": 2})
            (root / "private").mkdir()
            (root / "private/world.inc").write_text(text)
            shutil.copyfile(ROOT / "src/flyff/world.h", root / "world.h")
            (root / "probe.c").write_text(ATTRIBUTE_PROBE)
            if shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file():
                subprocess.run([*CC, "-I", str(root), str(root / "probe.c"), "-lm", "-o", str(root / "probe")], check=True)
                subprocess.run([root / "probe"], check=True)
        body = re.search(r"static const u8 (ff_flags_\d+)\[129 \* 129\] = \{(.*?)\};", text, re.S)
        values = [int(v) for v in body.group(2).replace("\n", "").split(",") if v]
        self.assertEqual((values[5 * 129 + 7], values[6 * 129 + 8], sum(values)), (3, 1, 4))


ATTRIBUTE_PROBE = r"""
#include "lib/hzmath.h"
typedef int EcsWorld, AssetSystem, FfModelInstance;
void ff_model_release(EcsWorld *, AssetSystem *, FfModelInstance *);
i32 ff_model_motion_id(EcsWorld *, AssetSystem *, FfModelInstance *, u32);
i32 ff_model_play(EcsWorld *, AssetSystem *, FfModelInstance *, const char *, b32, b32);
void ff_model_speed(EcsWorld *, FfModelInstance *, f32);
b32 ff_model_spawn_binding(EcsWorld *, AssetSystem *, u32, u32, i32, Transform, FfModelInstance *);
b32 ff_model_spawn_asset(EcsWorld *, AssetSystem *, CString, Transform, FfModelInstance *);
#include "world.h"
int main(void) {
  f32 m = ff_world_mpu;
  return !(flyff_world_attribute((128 + 7.5f) * m, -(128 + 5.5f) * m) == 3 &&
           flyff_world_attribute((128 + 8.5f) * m, -(128 + 6.5f) * m) == 1 &&
           flyff_world_attribute((128 + 9.5f) * m, -(128 + 6.5f) * m) == 0 &&
           flyff_world_attribute(5.5f * m, -(128 + 5.5f) * m) == 0 &&
           flyff_world_attribute(-5.0f, 5.0f) == 3);
}
"""

if __name__ == "__main__":
    unittest.main()
