from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and Kaigen math headers")
class PlayInteractTests(unittest.TestCase):
    def run_probe(self, *args):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/play.inc").write_text(_fixture())
            for name in ("play_data.h", "combat.h", "play_sim.h", "player_motion.h", "play_interact.h"):
                shutil.copyfile(ROOT / "src/flyff" / name, root / name)
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                            "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("play_interact_probe.c")), "-lm",
                            "-o", str(root / "probe")], check=True)
            subprocess.run([root / "probe", *args], check=True)

    def test_click_targeting_and_loot(self):
        self.run_probe()

    def test_a_dead_avatar_lies_dead_from_the_server_hp_on_every_draw(self):
        # finding 6: with 0 HP replicated the pose is MTI_DIE1 on every draw, held at its last frame when the client first
        # sees the avatar dead (a delayed snapshot) and played from its start after a fall the feed showed, hundreds of
        # draws after that feed pass; the struck reaction runs its own clip and a swing outranks it; only HP above 0
        # from the server ends the pose (ActionMoverMsg.cpp:964-966, ActionMoverState.cpp:531-533)
        self.run_probe("death")

    def test_replicated_gold_and_item_keep_the_server_height_when_local_terrain_loads(self):
        self.run_probe("drop")

    def test_coarse_and_fine_render_frames_step_identically(self):
        # ff_play_step at 16, 80 and 160 ms render frames with W pressed at 0.83 s, off every render boundary: identical
        # steps (fractional swing frames) and animation-layer samples until each rate's press, level-1 ATK1 restarts
        # one idle step after the release, and each held W refused until the swing releases (WndWorld.cpp:8500-8557)
        self.run_probe("schedules")

    def test_combo_gates_fresh_attacks_and_reserved_skills_take_their_phases(self):
        # levels 1/2/7/8/11/12: an eligible ATK2-4 starts on the release step, a fresh ATK1 a step later through command and
        # arrival; a skill pressed mid-swing is reserved, vetoes the combo, is requested on arrival and starts once
        # accepted, on the same step at 5, 16 and 160 ms draws (ActionMoverState.cpp:802-839,
        # WndManager.cpp:6831-6846, MoverMsg.cpp:427-445, MoverMove.cpp:80-99, 168-182)
        self.run_probe("attacks")

    def test_network_presentation_follow_hit_stop_and_force_death(self):
        # auto-attack leaves the server's queued skill command alone, arrived or not; the pose holds 4 steps at a melee
        # skill hit the server never holds, then catches up; a force death flies off the killer's facing, +z or -z,
        # and stays drawn past a short fly clip until it lies in MTI_DMGDIE where it lands
        # (WndWorld.cpp:8513; ActionMoverState.cpp:478-497, 656-658; ActionMoverMsg.cpp:953-960; ActionMover.cpp:279-330)
        self.run_probe("presentation")

    def test_an_attack_keeps_its_accepted_target_for_facing_and_contact(self):
        # retarget and the struck mob moving sideways for home between start and marker: the facing set on acceptance
        # stands and contact stays on it
        self.run_probe("target")

    def test_a_command_in_reach_starts_before_held_keys_and_a_reservation_replaces_controlplayer(self):
        # a W press only ends auto-attack; the pending ATK1 starts in the next world update, then held W or Space
        # clears the command in ControlPlayer; Space leaves auto-attack on; a reserved skill is dispatched instead of
        # ControlPlayer, so the held W moves nothing that step (WndWorld.cpp:7736-7740, 8500-8538;
        # WndWorldControlPlayer.cpp:383-402)
        self.run_probe("dispatch")

    def test_a_ground_click_moves_on_the_first_world_update_after_its_message(self):
        # flat ground, a click from z 50 toward 55: the mouse message runs ControlGround, so the next update ends at
        # 50.1 with the button still held; W down at the message drops the button and the click and sends FORWARD, so
        # the held W runs on with L physically down; Space down at the message jumps and clears the point; an
        # outstanding request returns first; a jump and its landing on ordinary ground leave HP as it was
        # (WndWorld.cpp:6989-6992, 7112; WndWorldControlPlayer.cpp:76, 151-155, 299-338, 383-402, 468-498, 548-553;
        # MoverActEvent.cpp:2101-2109)
        self.run_probe("click")

    def test_a_skill_shortcut_is_a_request_that_starts_only_when_accepted(self):
        # refused mid-jump; out of reach the first world update walks to the target; in reach a wall at +0.5 m gives
        # it up, the 1 s skill timer holds it, otherwise one request goes out and nothing swings until it is accepted;
        # under ATK1 a known skill is reserved with no focus and vetoes the chain (MoverMsg.cpp:172-182, 411-419;
        # MoverMove.cpp:80-99, 168-182; DPClient.cpp:3843-3860; WndManager.cpp:6809-6846)
        self.run_probe("skills")

    def test_public_and_playable_steps_take_the_same_command_stream(self):
        # one canonical order, the world process then ControlGround (WndWorld.cpp:8500, 8530-8557): a first W press,
        # a stop, a jump and a ground click give the same mover state on every step through both consumers
        self.run_probe("consumers")


def _fixture():
    from tools.flyff.play_data import SCHEMA, _emit

    def authored(label, **fields):
        row = {key: ("fixture" if kind == "const char *" else 0)
               for kind, names in SCHEMA[label].items() for key in names.split()}
        row.update(fields)
        return row

    mob = authored("Mob", id=71, name="Authored mob", level=2, hp=100, sta=8, dex=1,
                   hr=9, er=5, atk_min=8, atk_max=15, reattack_ms=2000, xp=12,
                   scan=5, speed=.05, radius=.5, scale=1, attack_range=2,
                   npc_atk_bp=10000, pc_def_bp=10000, pc_atk_bp=10000, npc_def_bp=10000,
                   gold_min=3, gold_max=6)
    job = authored("Job", id=31, item_id=402, hp=1.2, mp=.8, fp=1.2, critical=1,
                   sword=2, knuckle=2, reach=2, speed=100, atk_min=3, atk_max=7, attack_motion="fixture-swing",
                   attack2_motion="fixture-swing2", attack3_motion="fixture-swing3", attack4_motion="fixture-swing4")
    skill = authored("Skill", id=251, level=3, rank=1, min=16, max=21,
                     fp=8, mp=1, cooldown_ms=500, cast_ms=2000, motion="fixture-skill", range=4, reach=2)
    groups = [authored("Spawn", spec=0, count=36, seconds=2, attack_count=4, xmin=20, xmax=40,
                       zmin=-50, zmax=-40)]
    levels = [authored("Level", xp=30+i, cap=25, points=3) for i in range(61)]
    rows = dict(Mob=[mob], Spawn=groups, Job=[job, dict(job, id=33, item_id=404)],
                Skill=[skill, dict(skill, id=253, level=28)],
                SkillRank=[authored("SkillRank", skill=251, rank=1, min=16, max=21, fp=8, mp=1)],
                Level=levels, Player=[authored("Player", id=55, radius=.5, speed=.1)])
    return _emit(rows, [(12, 0, -49), (14, 0, -53)])
