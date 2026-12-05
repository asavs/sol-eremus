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
SPEED = 0.1
STEP = 0.016
SPEED_F32 = 0.1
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
        # 80 steps of 16 ms (timer.cpp:516-523)
        self.assertAlmostEqual(self.v["jump_land_frame"] * STEP, 1.28)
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
        self.assertAlmostEqual(self.v["terminal_dy"] / STEP, -31.25, places=4)
        self.assertEqual(self.v["terminal_frame"], terminal)
        self.assertEqual(self.v["fall_state_frame"], falling)

    def test_ground_snap_and_drop(self):
        self.assertAlmostEqual(self.v["step_up_y"], 0.2, places=5)
        self.assertAlmostEqual(self.v["step_down_y"], 0.195, places=5)

    def test_nowalk_cell_takes_back_one_axis(self):
        self.assertTrue(0.4 < self.v["nowalk_x"] < 0.5)
        self.assertGreater(self.v["nowalk_z"], 2.5)

    def test_arrival_frame_on_diagonal_click(self):
        # float steps, GetDegree's acos in whole degrees (Obj.h:287-303), and TURNMOVE void while running at the
        # same whole degree (ActionMoverMsg.cpp:253-254); the sides are compared as v15 compares them, in native z,
        # which is ours negated (MoverMsg.cpp:98-101; MoverMove.cpp:360-379), on a diagonal and on an exact-axis click
        for name, dest in (("arrival", (f32(10.0), f32(9.8))), ("arrival_axis", (f32(10.0), f32(0.0)))):
            x = z = f32(0.0)
            sx, sz = x - dest[0] > 0, f32(dest[1] - z) > 0
            angle, frames, running = 0.0, 0, False
            while True:
                dx, dz = f32(x - dest[0]), f32(z - dest[1])
                h = f32(angle * (math.pi / 180))
                if ((dx > 0) != sx or (f32(dest[1] - z) > 0) != sz) and f32(dx * math.sin(h)) + f32(dz * math.cos(h)) > 0:
                    break
                n = f32(math.sqrt(f32(dx * dx + dz * dz)))
                deg = f32(math.degrees(math.acos(f32(-dz / n))))
                if f32(-dx / n) < 0:
                    deg = f32(360 - deg)
                if not (running and int(angle) == int(deg)):
                    angle = set_angle(int(deg))
                running = True
                h = f32(angle * (math.pi / 180))
                x, z = f32(x + f32(math.sin(h)) * SPEED), f32(z + f32(math.cos(h)) * SPEED)
                frames += 1
            self.assertEqual(self.v[name + "_frames"], frames, name)
            self.assertAlmostEqual(self.v[name + "_x"], x, places=3)
            self.assertAlmostEqual(self.v[name + "_z"], z, places=3)
            self.assertEqual(self.v[name + "_moving"], 0)

    def test_arrival_on_the_destination_z_compares_in_native_z(self):
        # from (1, 0) to (0, 1), at (0.5, 1) facing +X: X has not changed side and the dot is positive; native z
        # (ours negated) has left its starting side at equality, so the mover arrives (MoverMsg.cpp:98-101;
        # MoverMove.cpp:360-379); comparing our z the same way would keep the destination
        has_dest, facing = self.v["arrival_equal_z"][0]
        self.assertAlmostEqual(facing, 1, places=5)
        self.assertEqual(has_dest, 0)

    def test_turnmove_at_the_running_whole_degree_is_void(self):
        # running at SetAngle(12) the angle is 11.997070; a click 2.1 m across and 10.1 m on asks GetDegree 11, the same whole
        # degree, so OBJMSG_TURNMOVE returns before SetAngle (ActionMoverMsg.cpp:253-254) and 11.997070 stands
        self.assertAlmostEqual(self.v["turnmove_running"], set_angle(12), places=5)
        self.assertAlmostEqual(self.v["turnmove_same_degree"], set_angle(12), places=5)

    def test_wall_probe_is_knee_high_and_stretched(self):
        # ProcessCollisionGround probes from 0.4 m above the feet with the step times COLL_TEST_DIR 6.5 and takes back
        # what the slide allows divided by 6.5 (ActionMoverCollision.cpp:135-268)
        self.assertAlmostEqual(self.v["wall_knee_y"], 2.4, places=5)
        self.assertEqual(f32(self.v["wall_probe_z"]), f32(f32(SPEED_F32) * f32(6.5)))
        z = f32(0)
        for _ in range(30):
            probe = f32(f32(SPEED_F32) * f32(6.5))
            if f32(z + probe) > 1:
                probe = f32(1 - z)
            z = f32(z + f32(probe / f32(6.5)))
        self.assertEqual(f32(self.v["wall_z_30"]), z)
        self.assertLess(z, 1)
        self.assertGreater(z, 1 - 6.5 * SPEED / 6.5)

    def test_accumulator_carries_every_frame(self):
        # one step per 16 ms however the render frames split it, up to the client's 1000 ms backlog clamp
        # (timer.cpp:489-523); MAX_SKIP_FRAME (timer.h:134) is never read
        self.assertEqual(self.v["ticks_5x200"], self.v["ticks_60x16_7"])
        self.assertEqual(self.v["ticks_5x200"], 62)
        self.assertEqual(self.v["ticks_900ms"], 56)
        self.assertEqual(self.v["ticks_2s_batches"], 125)
        self.assertEqual((self.v["ticks_hitch"], self.v["clock_after_hitch"]), (1, 0))

    def test_space_tapped_inside_a_render_frame_still_jumps(self):
        self.assertEqual((self.v["latch_idle_ticks"], self.v["latch_next_ticks"]), (0, 1))
        self.assertEqual(self.v["latch_jumped"], 1)
        # holding Space keeps jumping again on landing (WndWorldControlPlayer.cpp:199)
        self.assertEqual((self.v["held_jumps"], self.v["held_rejumps"]), (1, 1))

    def test_turn_and_jump_clear_the_destination(self):
        # LTURN/RTURN and JUMP returning 1 set fMoved/fBehavior and ClearDest (WndWorldControlPlayer.cpp:468-498, 548-553)
        self.assertEqual(self.v["dest_following"], 1)
        self.assertEqual((self.v["dest_after_turn"], self.v["turned_after_turn"]), (0, 1))
        self.assertEqual((self.v["dest_after_jump"], self.v["jumped_from_dest"]), (0, 1))
        # a mid-air turn is refused (ActionMoverMsg.cpp:404, 420), so it leaves the destination alone
        self.assertEqual(self.v["dest_kept_turn_midair"], 1)

    def test_jump_while_click_running_keeps_the_run(self):
        # ControlGround sends no STAND to a mover with a destination, OBJMSG_JUMP leaves FMOVE and its 1 clears
        # the destination; the run carries the whole jump (WndWorldControlPlayer.cpp:449-459, 548-553;
        # ActionMoverMsg.cpp:498-519)
        self.assertEqual(self.v["dest_kept_forward"], 1)
        self.assertEqual(self.v["dest_cleared_on_click_jump"], 1)
        self.assertEqual(self.v["click_jump_frames"], self.v["jump_land_frame"])
        self.assertAlmostEqual(self.v["click_jump_distance"], self.v["click_jump_frames"] * SPEED, places=3)
        self.assertGreater(self.v["click_jump_distance"], 7.9)
        self.assertEqual(self.v["click_jump_landed_moving"], 0)

    def test_refused_or_redundant_move_keeps_the_destination(self):
        self.assertEqual((self.v["dest_kept_refused_back"], self.v["dest_kept_refused_forward"]), (1, 1))
        self.assertEqual((self.v["dest_after_back"], self.v["back_move"]), (0, 2))

    def test_click_on_own_position_runs_one_step_then_arrives(self):
        # no same-spot shortcut (MoverMove.cpp:360-389): the zero offset turns to GetDegree's 90 and runs, and the
        # next step has crossed x with the destination behind
        self.assertEqual((self.v["dest_on_spot"], self.v["dest_on_spot_moving"]), (1, 1))
        self.assertEqual(self.v["dest_on_spot_angle"], 90)
        self.assertEqual(self.v["dest_on_spot_arrived"], 0)
        self.assertAlmostEqual(self.v["dest_on_spot_x"], 3.1, places=5)
        self.assertEqual(self.v["dest_on_spot_z"], 4)

    def test_turnmove_uses_getdegree_whole_degrees(self):
        # acos of the normalized dot, mirrored to -x, truncated (Obj.h:287-303, MoverMove.cpp:445-446)
        self.assertEqual(self.v["degree_diagonal"], 45)
        west = math.degrees(math.acos(f32(0.01 / math.hypot(10, 0.01))))
        self.assertEqual(self.v["degree_west"], int(f32(360 - west)))

    def test_landing_on_a_sliding_face_takes_the_slide_point(self):
        # ActionMoverCollision.cpp:331-347: a slide point replaces the position and m_bGround becomes 2, which keeps
        # gravity on (ActionMover.cpp:292), so the next frame lands and slides again
        self.assertAlmostEqual(self.v["slope_x"], 0.05, places=6)
        self.assertAlmostEqual(self.v["slope_y"], -0.15, places=6)
        self.assertAlmostEqual(self.v["slope_z"], 0.02, places=6)
        self.assertEqual(self.v["slope_ground"], 2)
        self.assertAlmostEqual(self.v["slope_x_next"], 0.10, places=6)
        self.assertEqual((self.v["flat_y"], self.v["flat_ground"]), (0, 1))
        self.assertEqual((self.v["flat_x_next"], self.v["flat_ground_next"]), (0, 1))

    def test_camera_distance_and_pitch(self):
        for name, zoom in (("start", 6), ("zoom0", 0), ("zoom7", 7)):
            with self.subTest(zoom=zoom):
                self.assertAlmostEqual(self.v[f"cam_{name}_distance"], 4 + 2 * zoom)
                self.assertAlmostEqual(self.v[f"cam_{name}_pitch"], min(-12 + 4 * zoom, 80))
        pitch, d = math.radians(12), 16
        self.assertAlmostEqual(self.v["cam_eye_y"], 0.9 + d * math.sin(pitch), places=4)
        self.assertAlmostEqual(self.v["cam_eye_z"], -d * math.cos(pitch), places=4)
        self.assertAlmostEqual(self.v["cam_target_y"], 1.3, places=5)
        # m_vOffset starts at zero (Camera.cpp:13) and eases a quarter of the way on the first frame
        self.assertAlmostEqual(self.v["cam_first_eye_z"], -d * math.cos(pitch) / 4, places=4)
        self.assertAlmostEqual(self.v["cam_ease_x"], -d * math.cos(pitch) / 4, places=4)

    def test_move_keys_give_w_and_a_priority(self):
        # else-if in ControlGround (WndWorldControlPlayer.cpp:419-498): W+S runs forward, A+D turns left
        self.assertEqual(self.v["keys_both"], [[1, 1]])
        self.assertGreater(self.v["keys_ws_moved"], 0)

    def test_camera_keys_act_after_the_camera_process(self):
        # WndWorld.cpp:8500, 8690-8796; World.cpp:926-934: a settled eye does not move on the first RIGHT step
        self.assertEqual(self.v["key_first_step_dx"], 0)
        self.assertNotEqual(self.v["key_next_step_dx"], 0)
        self.assertAlmostEqual(self.v["updown_at_limit"], 80 - 4 * 6 - 2)
        self.assertEqual(self.v["wasd_right_apart"], 0)

    def test_a_frame_of_mouse_messages_through_the_host_translation(self):
        # an authored message batch through play_input.h: + then - at the 7 maximum ends at 6.5; a 10 px right drag let
        # go in the same frame orbits 2 degrees and stays; with W held the right button is already up for the steps,
        # so the recentre before each world update turns the camera behind the mover (WndBase.cpp:1153-1156,
        # WndWorld.cpp:7346-7387, 7549-7584, 8003-8009)
        v = run_probe("play_input_probe.c", "player_motion.h", "play_input.h")
        self.assertEqual(v["wheel_max"][0][2], 6.5)
        self.assertAlmostEqual(v["drag_release"][0][0], 2, places=5)
        self.assertAlmostEqual(v["drag_release_w"][0][1], -30, places=5)

    def test_the_click_message_reads_keys_as_the_messages_before_it_left_them(self):
        # v15 acts on each message as it arrives (WndBase.cpp:1153-1156): W let go before the click is up for the
        # click's ControlGround, and W let go after it is still down there
        v = run_probe("play_input_probe.c", "player_motion.h", "play_input.h")
        self.assertEqual(v["click_w_level"][0], [0, 1])

    def test_a_held_right_button_without_motion_is_not_a_drag(self):
        # the wheel only changes zoom and the drag's pitch clamp needs a motion message (WndWorld.cpp:7346-7387, 7515-7519,
        # 7539, 7580-7584): at zoom 6 and stored pitch 56 with the right button held still, + then - leaves pitch 80
        v = run_probe("play_input_probe.c", "player_motion.h", "play_input.h")
        self.assertEqual(v["still_wheel_pitch"][0], [80, 6])

    def test_a_focus_loss_wins_over_the_key_downs_in_its_draw(self):
        # the host synthesizes the releases of a focus loss without messages, and v15 clears the movement keys of an
        # inactive window (WndWorldControlPlayer.cpp:138-149): W down in the same draw is up then and on the next draw
        v = run_probe("play_input_probe.c", "player_motion.h", "play_input.h")
        self.assertEqual(v["focus_batch"][0], [0, 0])

    def test_a_release_and_repress_in_one_draw_stays_down_on_the_next_draws(self):
        # each key message writes the level that holds until the next one (Neuz.cpp:1444, 1500): W down, then up and down
        # again in one draw, then a draw with no messages leaves W down throughout; a focus loss drops it
        v = run_probe("play_input_probe.c", "player_motion.h", "play_input.h")
        self.assertEqual(v["repress"][0], [1, 1, 1, 1])
        self.assertEqual(v["repress_focus_lost"][0], [1, 1, 1, 0])

    def test_the_quarter_metre_ledge_on_both_sides(self):
        # a downward step lands while the feet, after that step's fall, less 0.25 m reach the ground
        # (ActionMoverCollision.cpp:295-323): 5 mm inside the threshold stands on it, 5 mm past it is in the air
        fall = self.v["ledge_fall"]
        y, ground = self.v["ledge_under"][0]
        self.assertAlmostEqual(y, fall - 0.245, places=5)
        self.assertEqual(ground, 1)
        y, ground = self.v["ledge_over"][0]
        self.assertAlmostEqual(y, fall, places=6)
        self.assertEqual(ground, 0)

    def test_exactly_one_second_is_the_hitch_reset(self):
        # a frame of 1000 ms or more runs one step and drops the rest (timer.cpp:504-523); 999 ms still runs 62
        self.assertEqual(self.v["ticks_1000ms"][0], [1, 0, 62])

    def test_a_standing_turn_does_not_move(self):
        # LTURN/RTURN only change the angle (ActionMoverState.cpp:349-356): 31 steps of A or D leave X and Z at zero
        self.assertEqual(self.v["standing_turn_xz"][0], [0, 0])

    def test_space_with_a_turn_held_stops_the_turn_in_the_air(self):
        # OBJMSG_JUMP stops the turn (ActionMoverMsg.cpp:516-519) and a turn is refused mid-jump (l.419-448), so A held
        # through takeoff turns no further until landing
        self.assertEqual(self.v["turn_into_jump"][0], [0, 0])

    def test_die_is_read_only_on_a_step_with_horizontal_motion(self):
        # ProcessCollisionGround reads the cell after Z only inside its moved branch (ActionMoverCollision.cpp:135,
        # 251-274): standing on a DIE cell or jumping in place and landing reports nothing and leaves the mover on the
        # ground with no other penalty; walking forward reports it on the step whose Z crosses into the cell
        self.assertEqual(self.v["die_standing"], 0)
        died, steps, y, ground = self.v["die_jump_in_place"][0]
        self.assertEqual((died, y, ground), (0, 0, 1))
        self.assertGreater(steps, 40)
        entry, z = self.v["die_entry"][0]
        self.assertEqual(entry, 3)
        self.assertAlmostEqual(z, -0.25 + 3 * SPEED, places=5)
        # the stop is read after the process, so one more step still moves; the stationary one after reports nothing
        stopping, after, move = self.v["die_after_stop"][0]
        self.assertEqual((stopping, after, move), (1, 0, 0))

    def test_camera_arrows_drag_page_and_planes(self):
        # arrows turn 4 degrees a frame, a drag tilts 0.2 degrees a pixel below the clamp (WndWorld.cpp:7549-7584,
        # 8690-8796), PageDown bounds only its own direction (l.8777-8796), and the projection is 45 degrees,
        # near 0.49 and far 512 (World3D.cpp:50-64, 106)
        self.assertEqual(self.v["cam_arrow_yaw"][0], [4, -4])
        self.assertAlmostEqual(self.v["cam_drag_pitch_10px"], 2, places=5)
        wheeled, zoom = self.v["cam_page_down_from_wheel"][0]
        self.assertEqual(wheeled, -1.5)
        self.assertAlmostEqual(zoom, -0.9, places=5)
        near, far, fov = self.v["cam_planes"][0]
        self.assertAlmostEqual(near, 0.49, places=6)
        self.assertEqual((far, fov), (512, 45))

    def test_camera_wheel_and_key_clamps(self):
        self.assertEqual(self.v["wheel_one"], 6.5)
        self.assertEqual(self.v["wheel_max"], 7)
        self.assertEqual(self.v["wheel_min"], -1.5)
        # the host applies each wheel message in order, so +1 then -1 at 7 ends at 6.5, not the summed 7
        self.assertEqual(self.v["wheel_in_out_at_max"], 6.5)
        self.assertEqual(self.v["pageup_from_min"], 0)
        self.assertAlmostEqual(self.v["pagedown_5"], 3.0, places=5)
        self.assertEqual(self.v["pagedown_max"], 7)
        self.assertEqual(self.v["pageup_min"], 0)
        self.assertAlmostEqual(self.v["drag_rotx_10px"], 2.0, places=5)
        self.assertAlmostEqual(self.v["drag_roty_max"], 80 - 4 * 6)
        self.assertAlmostEqual(self.v["drag_pitch_max"], 80)
        self.assertEqual(self.v["drag_roty_min"], -80)

    def test_jump_back_and_landing_clips(self):
        # OBJMSG_JUMP plays JUMP1 once; SJUMP1 -> SJUMP2 holds JUMP2 until vy <= 0, SJUMP3 holds JUMP3, landing plays
        # JUMP4 once; STAND waits for a one-play clip's end, FMOVE takes RUN at once; BMOVE is MTI_BACK
        # (ActionMoverMsg.cpp:516-519; ActionMoverState.cpp:41-75, 194-262, 370-409). Codes: STAND 0, RUN 2, BACK 3,
        # JUMP1..4 11..14; the probe's landing clip lasts 21 steps.
        land = self.v["jump_land_frame"] + 2
        self.assertEqual(self.v["clips_standing"], [[0, 0, 1, 11, 2, 12, 43, 13, land, 14, land + 21, 0]])
        self.assertEqual(self.v["clips_running"], [[0, 2, 1, 11, 2, 12, 43, 13, land, 14, land + 1, 2]])
        self.assertEqual((self.v["clips_standing_loops"], self.v["clips_running_loops"]), (2, 2))
        self.assertEqual((self.v["clip_back"], self.v["clip_back_loop"]), (3, 1))

    def test_static_object_platform_is_support(self):
        # ProcessUnderCollision's object half: the highest face within 1.5 m under a point 1 m above the feet wins
        # over lower terrain (ActionMoverCollision.cpp:290-295, WorldIntersect.cpp:1233-1322, 1376-1382)
        self.assertEqual((self.v["platform_y"], self.v["platform_ground"]), (2, 1))
        self.assertEqual(self.v["platform_walk_y"], 2)
        self.assertGreater(self.v["platform_walk_x"], 0)
        self.assertGreater(self.v["off_platform_x"], 1)
        self.assertEqual(self.v["off_platform_y"], 0)

    def test_low_roof_stops_the_jump(self):
        # GetOverHeightForPlayer 1 m above the head: y = ceiling - 1.5 and vy = -0.01 (ActionMoverCollision.cpp:364-384)
        self.assertAlmostEqual(self.v["roof_top"], 3 - 1.5, places=5)
        self.assertAlmostEqual(self.v["roof_vy"], -0.01, places=6)
        self.assertEqual(self.v["roof_landed_y"], 0)

    def test_slide_off_the_prepared_terrain_is_refused(self):
        self.assertEqual((self.v["edge_slide_x"], self.v["edge_slide_y"]), (0, 0))
        self.assertEqual(self.v["edge_slide_ground"], 1)

    def test_ground_login_locks_and_a_click_turn_does_not_swing_it(self):
        # Lock sets m_fRotx = -angle and Process uses angle 0 while locked; the login update eases by the default
        # divisor 15 (WndManager.cpp:3679-3692; Camera.cpp:91-103, 243-250; Camera.h:78)
        pitch, d = math.radians(12), 16
        self.assertEqual(self.v["login_locked"], 1)
        self.assertAlmostEqual(self.v["login_offset_x"], -d * math.cos(pitch) / 15, places=4)
        self.assertAlmostEqual(self.v["login_offset_y"], d * math.sin(pitch) / 15, places=4)
        self.assertAlmostEqual(self.v["locked_settled_x"], -d * math.cos(pitch), places=4)
        self.assertEqual(self.v["locked_click_turn_moved"], 0)

    def test_wasd_recentres_after_an_orbit_unless_the_right_button_is_held(self):
        # WndWorld.cpp:8003-8009 with CameraLock on by default (HwOption.cpp:246)
        pitch, d = math.radians(12), 16
        self.assertAlmostEqual(self.v["orbit_rotx"], 290, places=4)
        self.assertEqual((self.v["recentre_held_right"], self.v["recentre_no_keys"]), (290, 290))
        self.assertEqual(self.v["recentre_rotx"], -180)
        self.assertAlmostEqual(self.v["recentred_x"], 0, places=4)
        self.assertAlmostEqual(self.v["recentred_z"], d * math.cos(pitch), places=4)

    def test_camera_obstruction_and_recovery(self):
        # CheckBound and the __CAM_FAST_RECOVER pull-out (World3D.cpp:1658-1776, Camera.cpp:393-425)
        pitch, d = math.radians(12), 16
        eye = (0, 0.9 + d * math.sin(pitch), -d * math.cos(pitch))
        full = math.hypot(eye[1] - 1.3, eye[2])
        self.assertAlmostEqual(self.v["clear_eye_z"], eye[2], places=4)
        self.assertAlmostEqual(self.v["clear_length"], full, places=4)
        self.assertAlmostEqual(self.v["blocked_eye_z"], -5, places=5)
        self.assertAlmostEqual(self.v["blocked_length"], 5 * full / -eye[2], places=4)
        self.assertAlmostEqual(self.v["recover_first"], self.v["blocked_length"] + 0.37, places=4)
        self.assertEqual(self.v["recover_steps"], math.floor((full - self.v["blocked_length"]) / 0.37) + 1)
        # terrain counts below its height + 0.6, marched in 0.1 m steps from 1 m out: a mover standing 3 m under a
        # hill's surface has the eye on the first step, 1.1 m from the look-at point
        self.assertAlmostEqual(self.v["terrain_clear_eye_y"], 5 + eye[1], places=4)
        self.assertEqual(self.v["terrain_hit_crashed"], 1)
        self.assertAlmostEqual(self.v["terrain_hit_eye_y"], 6.3 + 1.1 * (eye[1] - 1.3) / full, places=4)

    def test_pick_ray_uses_the_45_degree_projection(self):
        # GetPickRay over D3DXMatrixPerspectiveFovLH(pi/4) (vutil.cpp:591-608, World3D.cpp:50-64, 106)
        self.assertAlmostEqual(self.v["pick_centre_dot"], 1, places=5)
        self.assertAlmostEqual(self.v["pick_top_degrees"], 22.5, places=3)
        self.assertEqual(self.v["pick_top_up"], 1)
        self.assertAlmostEqual(self.v["pick_edge_degrees"],
                               math.degrees(math.atan(math.tan(math.radians(22.5)) * 16 / 9)), places=3)
        self.assertGreater(self.v["pick_edge_x"], 0)


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class PlayerAttackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        mob = authored("Mob", id=71, name="Authored mob", level=2, hp=100, sta=8, dex=1, hr=9, er=5, atk_min=8,
                       atk_max=15, reattack_ms=2000, xp=12, scan=5, speed=.05, radius=.5, scale=1, attack_range=2,
                       npc_atk_bp=10000, pc_def_bp=10000, pc_atk_bp=10000, npc_def_bp=10000, gold_min=3, gold_max=6)
        job = authored("Job", id=31, item_id=402, hp=1.2, mp=.8, fp=1.2, critical=1, sword=2, knuckle=2, reach=0,
                       atk_min=3, atk_max=7, speed=70, weapon_speed=.85, attack_motion="fixture-swing")
        skill = authored("Skill", id=251, level=3, rank=1, min=16, max=21, fp=8, mp=1, cooldown_ms=500,
                         cast_ms=2000, motion="fixture-skill", range=4, reach=2)
        groups = [authored("Spawn", spec=0, count=1, seconds=2, attack_count=4, xmin=20, xmax=40, zmin=-50, zmax=-40)]
        levels = [authored("Level", xp=30 + i, cap=25, points=3) for i in range(61)]
        rows = dict(Mob=[mob], Spawn=groups, Job=[job, dict(job, id=33, item_id=404)], Skill=[skill, dict(skill, id=253)],
                    SkillRank=[authored("SkillRank", skill=251, rank=1, min=16, max=21, fp=8, mp=1)],
                    Level=levels, Player=[authored("Player", id=55, radius=.5, speed=.1)])
        cls.v = run_probe("player_attack_probe.c", "play_sim.h", "player_motion.h", "play_data.h", "combat.h", play=_emit(rows, [(12, 0, -49), (14, 0, -53)]))

    def test_bare_melee_range_is_israngeobj_with_zero_arrival_range(self):
        # CMD_SetMeleeAttack(id) passes fRange 0 (WndWorld.cpp:6256, Mover.h:1328); IsRangeObj makes it 1 m and adds
        # 0.8 of both radii (Obj.cpp:794-816); AR_SHORT 2 m is only for yoyos (MoverMsg.cpp:439-440)
        self.assertAlmostEqual(self.v["melee_limit"], 1 + 0.8 * (0.5 + 0.5), places=2)
        self.assertEqual(self.v["attack_started"], 1)
        self.assertEqual(self.v["attack_out_of_range"], 0)

    def test_a_chained_swing_reads_its_frame_zero_marker_before_advancing(self):
        # ATK1 and ATK2 both mark key 0: ATK1 fires on its first tick and holds 5; ATK2, installed in ATK1's end-frame
        # branch at -1/0, fires on the tick it is installed and holds there (ActionMoverState.cpp:827-849, 1080-1088)
        atk1_tick, atk1_pause, atk2_tick, atk2_fired, atk2_pause, atk2_frame = self.v["chain_zero"][0]
        self.assertEqual((atk1_tick, atk1_pause), (1, 5))
        self.assertGreater(atk2_tick, atk1_tick)
        self.assertEqual((atk2_fired, atk2_pause, atk2_frame), (0, 5, 0))

    def test_attack_speed_upper_buckets_follow_the_plus_value_table(self):
        # GetAttackSpeedPlusValue's 15-17 entries 1.30, 1.38, 1.50 and the 187 cap (MoverAttack.cpp:69-85, 156-189).
        # Only bucket 15's literal shows in the output: 16 and 17 reach the final 2.0 clamp, so what those rows prove
        # is the bucket index and the clamp, not their plus values
        rows = self.v["attack_speed_bucket"]
        buckets = []
        for dex, level, speed in rows:
            a = int(f32(f32(70 + f32(0.85 * f32(4.0 * dex + level / 8.0))) - 3.0))
            buckets.append(min(17, min(a, 187) // 10))
            self.assertEqual(f32(speed), attack_speed(70, 0.85, int(dex), int(level)))
        self.assertEqual(buckets, [15, 16, 17, 17])
        self.assertLess(rows[0][2], 2)
        self.assertEqual([r[2] for r in rows[1:]], [2, 2, 2])

    def test_melee_range_keeps_the_native_expression_order_at_the_float_boundary(self):
        # pObj->IsRangeObj(this, fArrivalRange) (MoverMove.cpp:421): the target's 0.8 radius, plus (the player's 0.8
        # radius + range) (Obj.cpp:799-813); for .11/.22/0 that is 1.264000058, grouped radii give 1.263999939
        self.assertEqual(self.v["melee_boundary"], [[1.0, 0.0]])

    @staticmethod
    def parse(row):
        speed, rate, frames, slot, contact, damaged, end, n = row[:8]
        hits = [int(v) for v in row[8:8 + int(n)]]
        count = int(row[8 + int(n)])
        flat = row[9 + int(n):]
        marks = [(int(flat[2 * i]), flat[2 * i + 1]) for i in range(count)]
        return dict(speed=speed, rate=rate, frames=int(frames), slot=int(slot), contact=int(contact),
                    damaged=int(damaged), end=int(end), hits=hits, marks=marks)

    def cases(self, **match):
        def same(a, b):
            return math.isclose(a, b, rel_tol=1e-6) if isinstance(b, float) else a == b
        rows = [self.parse(r) for r in self.v["swing"]]
        return [r for r in rows if all(same(r[k], v) for k, v in match.items())]

    def test_swings_match_the_client_frame_trace(self):
        rows = self.cases()
        self.assertEqual(len(rows), 56)
        for r in rows:
            with self.subTest(**{k: r[k] for k in ("speed", "rate", "frames", "slot", "contact", "marks")}):
                self.assertEqual((r["hits"], r["end"]),
                                 swing_trace(r["speed"], r["marks"], r["frames"], r["contact"], r["slot"] > 0, r["rate"]))

    def test_sword_marker_at_speed_one_lands_on_tick_25(self):
        # 24 advances of 0.5 reach frame 12; the tick after the crossing advance consumes the marker
        self.assertEqual(swing_trace(1.0, [(12, 12)], 22, True), ([25], 25 + 5 + (21 * 2 - 24) + 1))

    def test_contact_pauses_whatever_the_damage_roll(self):
        # OnDamageMsgC answers 1 for a valid live target (ActionMoverDmg.cpp:54-60, 118-121), so a missed roll still
        # holds the frame; with no target at the marker nothing pauses
        rows = {(r["contact"], r["damaged"]): (r["hits"], r["end"])
                for r in self.cases(speed=1.0, frames=22, slot=0, rate=0.5, marks=[(12, 12.0)])}
        self.assertEqual(rows[(1, 1)], ([25], 49))
        self.assertEqual(rows[(1, 0)], ([25], 49))
        self.assertEqual(rows[(0, 0)], ([25], 44))

    def test_melee_skill_lets_go_at_65_percent_after_a_four_tick_pause(self):
        # ProcessStateMeleeSkill: release once m_fFrameCurrent >= 0.65 m_nFrameMax, pause 4 on the blow
        # (ActionMoverState.cpp:614-619, 632-657); 22 frames make the bound 14.3, first reached by advance 29
        rows = {(r["marks"][0][0], r["contact"]): (r["hits"], r["end"]) for r in self.cases(slot=1, speed=1.0)}
        self.assertEqual(rows[(9, 1)], ([19], 29 + 4 + 1))
        self.assertEqual(rows[(9, 0)], ([19], 29 + 4 + 1))
        # a marker past the release point is never consumed
        self.assertEqual(rows[(15, 1)], ([], 29 + 1))

    def test_marker_on_frame_zero_hits_on_the_first_check(self):
        # InitAnimate sets m_fFrameOld -1 (Model.h:125-134)
        r, = self.cases(marks=[(0, 0.0)])
        self.assertEqual((r["hits"], r["end"]), ([1], 1 + 5 + 43))

    def test_fractional_marker_waits_for_the_advance_that_crosses_it(self):
        # m_fFrame 12.25 on key 12: frame 12.0 has not crossed it, 12.5 has, so the marker is read one tick later
        # than a marker rounded to 12 would be
        r, = self.cases(marks=[(12, 12.25)])
        self.assertEqual(r["hits"], [26])

    def test_marker_on_the_last_key_hits_on_the_end_step_of_an_overshooting_swing(self):
        # at speed 1.37 the advance from 20.55 overshoots to the last key 21 and sets the end flag; the end step
        # releases and the reset state still reads key 21's marker (ActionMoverState.cpp:809-849, 953-954, 1080-1088)
        r, = self.cases(speed=f32(1.37), marks=[(21, 21.0)], contact=1, damaged=1)
        self.assertEqual(r["hits"], [r["end"]])
        self.assertEqual(r["damaged"], 1)

    def test_every_marker_of_a_clip_hits(self):
        r, = self.cases(marks=[(6, 6.0), (14, 14.5)])
        self.assertEqual(len(r["hits"]), 2)
        self.assertEqual(r["hits"][0], 13)

    def test_a_clip_rate_other_than_one_half_sets_the_advance(self):
        # m_fPerSlerp 0.3337 keeps 0.333 (ModelObject.cpp:579-582): 37 advances cross 12, read on tick 38; at 0.75
        # 16 advances cross it, read on tick 17
        slow, = self.cases(rate=f32(0.3337))
        fast, = self.cases(rate=0.75)
        self.assertEqual((slow["hits"], fast["hits"]), ([38], [17]))

    def test_float32_adds_at_speed_point_eight_reach_the_marker_on_advance_31(self):
        frame, advances = f32(0), 0
        while frame < 12:
            frame, advances = f32(frame + f32(0.5 * f32(0.8))), advances + 1
        self.assertEqual(advances, 31)
        self.assertEqual(math.ceil(0.4 * 30 * 60 / 0.8 / 30 - 1e-4), 30)
        self.assertEqual(swing_trace(f32(0.8), [(12, 12)], 22, False)[0], [32])

    def test_knuckle_marker_ten_and_the_hit_stop(self):
        hit, end = swing_trace(1.0, [(10, 10)], 19, True)
        self.assertEqual(hit, [21])
        self.assertEqual(end - swing_trace(1.0, [(10, 10)], 19, False)[1], 5)

    def test_player_swing_speed_comes_from_the_authored_stats(self):
        # GetAttackSpeed (MoverAttack.cpp:156-189) sets m_fAniSpeed for the swing (ActionMoverMsg.cpp:660-661)
        dex, level = self.v["stats"][0]
        speed = attack_speed(70, 0.85, int(dex), int(level))
        actions = self.v["action"]
        self.assertEqual(len(actions), 2)
        for row in actions:
            r = self.parse(row)
            with self.subTest(damaged=r["damaged"]):
                self.assertEqual(f32(r["speed"]), speed)
                self.assertEqual((r["hits"], r["end"]), swing_trace(speed, r["marks"], r["frames"], r["contact"]))


def attack_speed(job_speed, weapon_speed, dex, level):
    """CMover::GetAttackSpeed and GetAttackSpeedPlusValue in float32 (MoverAttack.cpp:69-85, 156-189)."""
    plus = [0.08, 0.16, 0.24, 0.32, 0.40, 0.48, 0.56, 0.64, 0.72, 0.80, 0.88, 0.96, 1.04, 1.12, 1.20, 1.30, 1.38, 1.50]
    inner = f32(f32(4.0 * dex) + f32(f32(level) / 8.0))
    a = int(f32(f32(f32(job_speed) + f32(f32(weapon_speed) * inner)) - 3.0))
    if 187.5 <= a:
        a = 187
    index = max(0, min(17, int(a / 10)))
    speed = f32(f32(f32(50.0 / f32(200.0 - a)) / 2.0) + f32(plus[index]))
    return min(max(speed, f32(0.1)), 2.0)


def swing_trace(speed, marks, frames, contact, skill=False, rate=0.5):
    """The active mover's attack, one client frame at a time: _ProcessStateAttack checks the end flag (a melee skill
    the 65% bound), then counts the hit-stop down or checks the marker of the key under the frame against the last
    advance, before CModel::FrameMove adds rate * speed, the rate truncated to three decimals; a basic swing that ends
    without chaining still checks that marker on its end step (ActionMoverState.cpp:614-619, 632-657, 809-849, 953-1031,
    1080-1088; Mover.cpp:3819, 3862; Bone.h:162-168; Model.cpp:13-55; Model.h:125-134; ModelObject.cpp:579-582). A
    basic contact sets m_nPause 5 (MoverActEvent.cpp:1693-1696), a skill blow 4. Returns (hit ticks, release tick).
    marks are (key, frame); a key calls contact once."""
    step = f32(f32(f32(int(f32(f32(rate) * 1000))) / 1000) * f32(speed))
    last = f32(frames - 1)
    state = dict(old=f32(-1), frame=f32(0), pause=0, fired=-1)
    hits = []

    def hit(tick):
        key = int(state["frame"])
        for k, f in marks:
            if k == key and key != state["fired"] and state["old"] < f32(f) <= state["frame"]:
                state["fired"] = key
                hits.append(tick)
                state["pause"] = 4 if skill else 5 if contact else 0
                return

    end = False
    for tick in range(1, 1000):
        if (state["frame"] >= f32(f32(last + 1) * f32(0.65))) if skill else end:
            if not skill:
                hit(tick)
            return hits, tick
        if state["pause"] > 0:
            state["pause"] -= 1
        else:
            hit(tick)
        if state["pause"]:
            continue
        state["old"], state["frame"] = state["frame"], f32(state["frame"] + step)
        if state["frame"] > last:
            end, state["frame"] = True, last
    raise AssertionError("swing never ended")


class PreparedDataTests(unittest.TestCase):
    def test_jobs_melee_with_the_zero_arrival_range(self):
        _, text = prepare_play(Authored(), Authored().selection)
        jobs = re.search(r"ff_job_specs\[\] = \{(.*?)\};", text, re.S).group(1)
        self.assertEqual(re.findall(r"\.reach=([^,]+)", jobs), ["0.0f", "0.0f", "0.0f"])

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


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class TerrainSlideTests(unittest.TestCase):
    def test_only_faces_past_the_slide_angle_slide(self):
        # MPU 4; native heights rise 12 a vertex in x (slope 3, normal.y 0.316) below grid row 64 and 4 a vertex
        # (slope 1, normal.y 0.707) above it; ProcessUnderCollision slides when normal . down > -0.37864
        heights = [(12 if j < 64 else 4) * i for j in range(129) for i in range(129)]
        world = "\n".join([
            "#define FF_OT_MOVER 5u",
            "static const i32 ff_world_mpu = 4;",
            "static const v3 ff_world_start = {0, 0, 0};",
            "static const f32 ff_world_extent[2] = {65536.0f, 65536.0f};",
            "static const f32 ff_ground_0[129 * 129] = {" + ",".join(f"{h}.0f" for h in heights) + "};",
            'static const FlyffTile ff_world_tiles[] = {{0, 0, "fixture", ff_ground_0, NULL, 0, NULL, NULL}};', ""])
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "private").mkdir()
            (root / "private/world.inc").write_text(world)
            shutil.copyfile(ROOT / "src/flyff/world.h", root / "world.h")
            (root / "probe.c").write_text(SLIDE_PROBE)
            subprocess.run([*CC, "-I", str(root), str(root / "probe.c"), "-lm", "-o", str(root / "probe")], check=True)
            out = subprocess.run([root / "probe"], check=True, capture_output=True, text=True).stdout.split()
        steep, sx, sy, sz, gentle = int(out[0]), *map(float, out[1:4]), int(out[4])
        self.assertEqual((steep, gentle), (1, 0))
        n = (-3 / math.sqrt(10), 1 / math.sqrt(10), 0)
        b = 0.2 * n[1]
        slide = (b * n[0], -0.2 + b * n[1], 0)
        x, z = 40.3, -100.7
        self.assertAlmostEqual(sx, x + slide[0], places=4)
        self.assertAlmostEqual(sy, 3 * x + slide[1], places=3)
        self.assertAlmostEqual(sz, z, places=4)
        self.assertLess(sx, x)


    def test_a_terrain_slide_ending_at_zero_height_is_no_slide(self):
        # MPU 4, native height 3 * |x - 40|: a mover falling at x 40 lands on the trough's edge, whose slide point comes
        # out at y 0, which ProcessUnderCollision reads as no slide (WorldIntersect.cpp:1356-1366, 1376-1379;
        # ActionMoverCollision.cpp:326-347), so it stands on the ground, not on a slope
        heights = [12 * abs(i - 10) for j in range(129) for i in range(129)]
        world = "\n".join([
            "#define FF_OT_MOVER 5u",
            "static const i32 ff_world_mpu = 4;",
            "static const v3 ff_world_start = {0, 0, 0};",
            "static const f32 ff_world_extent[2] = {65536.0f, 65536.0f};",
            "static const f32 ff_ground_0[129 * 129] = {" + ",".join(f"{h}.0f" for h in heights) + "};",
            'static const FlyffTile ff_world_tiles[] = {{0, 0, "fixture", ff_ground_0, NULL, 0, NULL, NULL}};', ""])
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "private").mkdir()
            (root / "private/world.inc").write_text(world)
            for name in ("world.h", "player_motion.h"):
                shutil.copyfile(ROOT / "src/flyff" / name, root / name)
            (root / "probe.c").write_text(TROUGH_PROBE)
            subprocess.run([*CC, "-I", str(root), str(root / "probe.c"), "-lm", "-o", str(root / "probe")], check=True)
            out = subprocess.run([root / "probe"], check=True, capture_output=True, text=True).stdout.split()
        fired, slide_y, x, y, z, ground = int(out[0]), *map(float, out[1:5]), int(out[5])
        self.assertEqual((fired, slide_y), (1, 0))
        self.assertEqual((x, y, z, ground), (40, 0, -102, 1))

    def test_a_cell_reads_its_corners_from_the_land_that_owns_it(self):
        # two flat lands, 0 m and 100 m, whose duplicated border vertices disagree: a cell takes every corner from
        # its own land (World.cpp:1192-1212, 1313-1328), so a point 1 m inside either side neither slides nor lifts,
        # whichever land the table lists first
        low = "static const f32 ff_ground_low[129 * 129] = {" + ",".join(["0.0f"] * 129 * 129) + "};"
        high = "static const f32 ff_ground_high[129 * 129] = {" + ",".join(["400.0f"] * 129 * 129) + "};"
        tiles = ['{0, 0, "low", ff_ground_low, NULL, 0, NULL, NULL}', '{1, 0, "high", ff_ground_high, NULL, 0, NULL, NULL}']
        for order in (tiles, tiles[::-1]):
            world = "\n".join(["#define FF_OT_MOVER 5u", "static const i32 ff_world_mpu = 4;",
                               "static const v3 ff_world_start = {0, 0, 0};",
                               "static const f32 ff_world_extent[2] = {65536.0f, 65536.0f};", low, high,
                               "static const FlyffTile ff_world_tiles[] = {" + ", ".join(order) + "};", ""])
            with tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / "private").mkdir()
                (root / "private/world.inc").write_text(world)
                shutil.copyfile(ROOT / "src/flyff/world.h", root / "world.h")
                (root / "probe.c").write_text(SEAM_PROBE)
                subprocess.run([*CC, "-I", str(root), str(root / "probe.c"), "-lm", "-o", str(root / "probe")], check=True)
                out = subprocess.run([root / "probe"], check=True, capture_output=True, text=True).stdout.split()
            self.assertEqual([float(v) for v in out], [0, 0, 400, 0], order)


SLIDE_PROBE = r"""
#include <stdio.h>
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
  v3 a = {0}, b = {0};
  b32 steep = flyff_world_land_slide(40.3f, -100.7f, &a);
  b32 gentle = flyff_world_land_slide(40.3f, -400.7f, &b);
  printf("%d %.6f %.6f %.6f %d\n", steep, a.x, a.y, a.z, gentle);
  return 0;
}
"""


TROUGH_PROBE = r"""
#include <stdio.h>
#include "lib/hzmath.h"
typedef int EcsWorld, AssetSystem, FfModelInstance;
void ff_model_release(EcsWorld *, AssetSystem *, FfModelInstance *);
i32 ff_model_motion_id(EcsWorld *, AssetSystem *, FfModelInstance *, u32);
i32 ff_model_play(EcsWorld *, AssetSystem *, FfModelInstance *, const char *, b32, b32);
void ff_model_speed(EcsWorld *, FfModelInstance *, f32);
b32 ff_model_spawn_binding(EcsWorld *, AssetSystem *, u32, u32, i32, Transform, FfModelInstance *);
b32 ff_model_spawn_asset(EcsWorld *, AssetSystem *, CString, Transform, FfModelInstance *);
#include "world.h"
#include "player_motion.h"
static b32 height(void *c, f32 x, f32 z, f32 *y) { return flyff_world_height(x, z, y); }
static b32 land_slide(void *c, f32 x, f32 z, v3 *out) { return flyff_world_land_slide(x, z, out); }
static v3 slide(void *c, v3 knee, v3 probe) { return probe; }
static u32 attribute(void *c, f32 x, f32 z) { return 0; }
int main(void) {
  // the slide point itself, then one falling step through the motion process
  v3 slid = {0};
  b32 fired = flyff_world_land_slide(40, -102, &slid);
  FfMotionWorld w = {.height = height, .land_slide = land_slide, .slide = slide, .attribute = attribute};
  FfMotion m = ff_motion_start((v3){40, .125f, -102}, 0);
  m.vy = -.125f;
  ff_motion_process(&m, .1f, &w);
  printf("%d %.6f %.6f %.6f %.6f %d\n", fired, slid.y, m.pos.x, m.pos.y, m.pos.z, m.ground);
  return 0;
}
"""


SEAM_PROBE = r"""
#include <stdio.h>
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
  // the border is x = 512; one metre inside each land: its height, then whether the slide fires there
  f32 xs[2] = {511, 513};
  for (u32 k = 0; k < 2; ++k) {
    f32 h = -1;
    v3 slid = {0};
    flyff_world_height(xs[k], -100.7f, &h);
    printf("%.3f %d ", h, flyff_world_land_slide(xs[k], -100.7f, &slid));
  }
  return 0;
}
"""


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
