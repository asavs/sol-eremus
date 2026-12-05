from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.flyff.play_data import SCHEMA, _emit


ROOT = Path(__file__).resolve().parents[3]


def authored(label, **fields):
    row = {key: ("fixture" if kind == "const char *" else 0)
           for kind, names in SCHEMA[label].items() for key in names.split()}
    row.update(fields)
    return row


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and Kaigen math headers")
class PlaySimTests(unittest.TestCase):
    def run_probe(self, *args):
        mob = authored("Mob", id=71, name="Authored mob", level=2, hp=100, sta=8, dex=1,
                       hr=9, er=5, atk_min=8, atk_max=15, reattack_ms=2000, xp=12,
                       scan=5, speed=.05, radius=.5, scale=1, attack_range=2,
                       npc_atk_bp=10000, pc_def_bp=10000, pc_atk_bp=10000, npc_def_bp=10000,
                       gold_min=3,gold_max=6)
        job = authored("Job", id=31, item_id=402, hp=1.2, mp=.8, fp=1.2, critical=1,
                       sword=2, knuckle=2, reach=2, atk_min=3, atk_max=7, attack_motion="fixture-swing")
        skill = authored("Skill", id=251, level=3, rank=1, min=16, max=21,
                         fp=8, mp=1, cooldown_ms=500, cast_ms=2000, motion="fixture-skill", range=4, reach=2)
        groups = [authored("Spawn", spec=0, count=36, seconds=2, attack_count=4, xmin=20, xmax=40,
                           zmin=-50, zmax=-40)]
        levels = [authored("Level", xp=30+i, cap=25, points=3) for i in range(61)]
        rows = dict(Mob=[mob], Spawn=groups, Job=[job, dict(job, id=33, item_id=404)],
                    Skill=[skill,dict(skill, id=253, level=28)], Level=levels,
                    SkillRank=[authored("SkillRank", skill=251, rank=1, min=16, max=21, fp=8, mp=1)],
                    Player=[authored("Player", id=55, radius=.5, speed=.1)])
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/"private").mkdir()
            (root/"private/play.inc").write_text(_emit(rows, [(12,0,-49),(14,0,-53)]))
            for name in ("play_sim.h", "player_motion.h", "play_data.h", "combat.h"):
                shutil.copyfile(ROOT/"src/flyff"/name,root/name)
            subprocess.run(["cc","-std=c11","-O2","-Wall","-Wextra","-Werror","-Wno-unused-parameter","-Wno-unused-function",
                            "-isystem",str(ROOT/"hz/src"),"-I",str(root),
                            str(Path(__file__).with_name("play_sim_probe.c")),"-lm","-o",str(root/"probe")],check=True)
            subprocess.run([root/"probe",*args],check=True)

    def test_local_encounter(self):
        self.run_probe()

    def test_remote_corpse_follows_the_server_phases_until_its_ghost_empties(self):
        # finding 7: a watched kill plays MTI_DIE1 from its start with one death cue; the corpse outlives the local clip
        # through CORPSE and DISAPPEAR; an observer joining mid-corpse or mid-disappear sees it lying at the clip's last
        # frame (ANILOOP_CONT); the slot clears only when the ghost goes EMPTY or leaves relevance
        # (ActionMoverMsg.cpp:964-974, ActionMoverState.cpp:531-579)
        self.run_probe("mirror")
