"""The loop and the skill library against authored state feeds, with no game and no model attached."""

import json
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import player  # noqa: E402
from goals import subgoal  # noqa: E402
from interface import FeedSide, KaigenSide, State, kaigen_state  # noqa: E402
from player import Engine, places_from  # noqa: E402
from policy import RunDir  # noqa: E402
from skills.tactics import SpendMeter, Tactics  # noqa: E402

BREAD = "II_GEN_FOO_INS_BREAD"
BUFFS = {"SI_ASS_CHEER_HASTE": 3000000, "SI_ASS_HEAL_PATIENCE": 3000000}


def snap(hp=300, x=0.0, z=0.0, buffs=None, target=None, movers=(), windows=(), dialog=None, kills=None, bag=None,
         dead=False, taskbar=None):
    buffs = BUFFS if buffs is None else buffs
    return {"state": {"player": {"hp": hp, "hp_max": 300, "level": 5, "pos": {"x": x, "z": z}, "dead": dead,
                                 "motion": "stand", "buffs": sorted(buffs), "buff_remaining_ms": dict(buffs)},
                      "inventory": {"bag": {BREAD: 10} if bag is None else bag},
                      "taskbar": {"slots": taskbar or {"F2": f"item:{BREAD}"}},
                      "target": target or {"kind": "none"}, "windows": {"open": ["APP_STATUS1", *windows]},
                      "dialog": {"npc": dialog}, "kills": kills or {}},
            "movers": list(movers)}


def mover(key="MI_AIBATT1", i=1, level=1, x=5.0, z=0.0, hp=100, targeting=False):
    return {"key": key, "i": i, "level": level, "pos": {"x": x, "z": z}, "hp_pct": hp, "screen": [500, 400], "targeting": targeting}


class Clock:
    def __init__(self):
        self.t = 1000.0

    def __call__(self):
        return self.t


def engine(feed, plan=None, policy=None, tactics=None):
    run = RunDir(tempfile.mkdtemp())
    if policy:
        run.bump("policy.json", policy, "test")
    side, clock = FeedSide(feed), Clock()
    eng = Engine(side, run, {"buff": [100, 0], "food": [0, 100]}, clock=clock, tactics=tactics)
    if plan is not None:
        run.bump("plan.json", plan, "test")
    return eng, side, clock, run


def play(eng, side, clock, step=0.25):
    while not side.done:
        eng.tick()
        clock.t += step


def needs(run):
    return [n["reason"] for n in run.lines("needs.jsonl")]


HUNT = {"subgoals": [subgoal("hunt", "hunt", {"kills": {"MI_AIBATT1": 3}}, kind="MI_AIBATT1")], "obligations": ["buffs", "food"]}


class Reflexes(unittest.TestCase):
    def test_eat_fires_below_eat_hp_and_waits_for_the_cooldown(self):
        eng, side, clock, run = engine([snap(hp=100, movers=[mover()])] * 4, HUNT, {"targets": ["MI_AIBATT1"]})
        play(eng, side, clock, step=1.0)
        self.assertEqual(side.sent.count(("key", ["F2"])), 2)
        self.assertEqual(needs(run), [])

    def test_keep_attacking_reissues_the_attack(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 60}
        eng, side, clock, run = engine([snap(target=t, movers=[mover(hp=60)])] * 40, HUNT, {"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertGreaterEqual(eng.stats["skills"]["keep_attacking"], 3)
        self.assertIn(("attack", ["1"]), side.sent)

    def test_no_food_and_three_chasers_retreats(self):
        feed = [snap(hp=120, bag={}, movers=[mover(i=k, targeting=True) for k in (1, 2, 3)])] * 2
        eng, side, clock, run = engine(feed, HUNT, {"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertGreaterEqual(eng.stats["skills"]["flee"], 1)
        self.assertTrue(any(a[0] == "walkto" for a in side.sent))

    def test_an_empty_bag_means_no_eating_and_a_core_only_side_backs_off(self):
        eng, side, clock, run = engine([snap(hp=30, bag={}, movers=[mover(targeting=True)])] * 2, HUNT, {"targets": ["MI_AIBATT1"]})
        side.aids = set()
        play(eng, side, clock)
        self.assertNotIn(("key", ["F2"]), side.sent)
        self.assertIn(("hold", ["s", "800"]), side.sent)

    def test_dialog_opening_mid_walk_halts_the_walk(self):
        plan = {"subgoals": [subgoal("go", "travel", {"near": [200, 0, 3]}, x=200, z=0)]}
        eng, side, clock, run = engine([snap(x=0), snap(x=10, dialog="MaFl_Is"), snap(x=10, dialog="MaFl_Is")], plan)
        play(eng, side, clock)
        self.assertEqual(eng.stats["skills"]["halt_for_dialog"], 1)
        self.assertEqual(eng.queue.items[0]["key"], "close:MaFl_Is")

    def test_each_death_is_counted_and_revive_is_a_ui_step(self):
        d, a = snap(dead=True, hp=0), snap()
        eng, side, clock, run = engine([d, d, a, a, d, d], HUNT)
        play(eng, side, clock)
        self.assertEqual(eng.stats["deaths"], 2)
        self.assertIn("unsolved_step", needs(run))


class Policy(unittest.TestCase):
    def test_a_policy_the_brain_writes_steers_the_hunt(self):
        feed = [snap(movers=[mover("MI_MUSHPANG1", i=2, level=3, x=3), mover(i=1, x=8)])] * 6
        eng, side, clock, run = engine(feed, HUNT, {"targets": ["MI_MUSHPANG1"]})
        eng.tick()
        clock.t += 3
        run.bump("policy.json", dict(run.read("policy.json"), avoid=[{"kind": "MI_MUSHPANG1"}], targets=["MI_AIBATT1"]), "brain")
        play(eng, side, clock, step=3)
        attacks = [a for a in side.sent if a[0] == "attack"]
        self.assertEqual(attacks[0], ("attack", ["2"]))
        self.assertEqual(attacks[-1], ("attack", ["1"]))

    def test_historical_kills_do_not_finish_a_new_hunt(self):
        eng, side, clock, run = engine([snap(kills={"MI_AIBATT1": 9}, movers=[mover()])] * 3, HUNT, {"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertEqual(eng.queue.items[0]["key"], "hunt")


class Obligations(unittest.TestCase):
    def test_get_buffs_reinserted_when_the_buff_list_empties(self):
        feed = [snap(movers=[mover()]), snap(buffs={}, movers=[mover()]), snap(buffs={}, movers=[mover()])]
        eng, side, clock, run = engine(feed, HUNT, {"targets": ["MI_AIBATT1"]})
        eng.tick()
        self.assertEqual(eng.queue.items[0]["key"], "hunt")
        clock.t += 1
        eng.tick()
        self.assertEqual([g["key"] for g in eng.queue.items], ["get_buffs", "hunt"])

    def test_get_buffs_not_inserted_without_the_obligation(self):
        eng, side, clock, run = engine([snap(buffs={})] * 2, {"subgoals": HUNT["subgoals"]})
        play(eng, side, clock)
        self.assertNotIn("get_buffs", [g["key"] for g in eng.queue.items])

    def test_restock_inserted_when_food_runs_low(self):
        eng, side, clock, run = engine([snap(bag={BREAD: 1})] * 2, HUNT)
        play(eng, side, clock)
        self.assertEqual(eng.queue.items[0]["key"], f"restock:{BREAD}")

    def test_a_failed_obligation_is_not_reinserted_until_a_new_plan(self):
        eng, side, clock, run = engine([snap(buffs={})] * 4, HUNT)
        eng.tick()
        eng.queue.fail("get_buffs")
        clock.t += 1
        eng.tick()
        self.assertEqual(eng.queue.items[0]["key"], "hunt")


class Brain(unittest.TestCase):
    def test_plain_hunting_needs_nothing_from_the_brain(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 50}
        feed = [snap(target=t, movers=[mover(hp=50)])] * 20 + [snap(movers=[mover(i=2)], kills={"MI_AIBATT1": 3})]
        eng, side, clock, run = engine(feed, {"subgoals": HUNT["subgoals"] + [subgoal("go", "travel", {"near": [50, 0, 3]}, x=50, z=0)]},
                                       {"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertEqual(needs(run), [])

    def test_an_empty_queue_and_an_unknown_window_are_needs_posted_once(self):
        eng, side, clock, run = engine([snap(windows=["APP_NEW"])] * 6)
        play(eng, side, clock)
        self.assertEqual(needs(run), ["unknown_window"])
        player.main(["resume", str(run.path)])
        side.i = 0
        play(eng, side, clock)
        self.assertEqual(needs(run), ["unknown_window", "queue_empty"])

    def test_hands_record_a_replay_that_plays_next_time(self):
        plan = {"subgoals": [subgoal("hotkey", "ui", {"taskbar": {"F3": "item:II_X"}}, replay="hotkey")]}
        eng, side, clock, run = engine([snap()] * 3, plan)
        eng.tick()
        self.assertEqual(needs(run), ["unsolved_step"])
        player.main(["hands", str(run.path), "take"])
        lease = run.read("owner.json")["lease"]
        real, player.make_side = player.make_side, lambda a: side
        try:
            player.main(["act", str(run.path), "--lease", str(lease), "drag", "300", "200", "100", "740"])
            player.main(["act", str(run.path), "--lease", str(lease), "key", "Escape"])
        finally:
            player.make_side = real
        player.main(["hands", str(run.path), "give", "--save", "hotkey"])
        saved = json.loads(run.p("replays/hotkey.json").read_text())
        self.assertEqual([i["cmd"] for i in saved["inputs"]], ["drag", "key"])
        eng2, side2, clock2, run2 = engine([snap()] * 2, plan)
        (run2.path / "replays").mkdir(exist_ok=True)
        run2.p("replays/hotkey.json").write_text(json.dumps(saved))
        play(eng2, side2, clock2)
        self.assertIn(("drag", ["300", "200", "100", "740"]), side2.sent)

    def test_the_loop_sends_nothing_but_food_while_the_brain_holds_the_hands(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 60}
        eng, side, clock, run = engine([snap(target=t, movers=[mover(hp=60)])] * 3 + [snap(hp=50, target=t, movers=[mover(hp=60)])],
                                       HUNT, {"targets": ["MI_AIBATT1"]})
        player.main(["hands", str(run.path), "take"])
        play(eng, side, clock)
        self.assertEqual(side.sent, [("key", ["F2"])])

    def test_a_broken_skill_edit_keeps_the_last_good_version_and_becomes_a_need(self):
        eng, side, clock, run = engine([snap()] * 4, HUNT)
        path = player.HERE / "skills" / "ui.py"
        good = path.read_text()
        before = eng.skills.ui
        try:
            path.write_text(good + "\n)\n")
            eng.skills.stamp, eng.skills.checked = {}, -1e9
            eng.tick()
            self.assertIn("skill_import_failed", needs(run))
            self.assertIs(eng.skills.ui, before)
        finally:
            path.write_text(good)
        eng.skills.stamp, eng.skills.checked = {}, -1e9
        clock.t += 5
        eng.tick()
        self.assertIsNone(eng.skills.error)


class Tactical(unittest.TestCase):
    def tactics(self, answers, tokens=1100, cap=4.0):
        meter = SpendMeter(path=tempfile.mkdtemp() + "/spend.json", cap_usd=cap)
        t = Tactics(meter, ask=lambda body: {"answers": answers, "usage": {"input_tokens": tokens}})
        t.post = lambda now, brief, pol: (t._run(now, brief, pol), True)[1] if t.meter.allow() else setattr(t, "stopped", True)
        return t, meter

    def test_a_confident_retreat_is_applied(self):
        tac, _ = self.tactics({"retreat": {"noul": 0.95}, "eat": {"noul": 0.1}})
        eng, side, clock, run = engine([snap(hp=250, movers=[mover(targeting=True)])] * 3, HUNT, {"targets": ["MI_AIBATT1"]}, tactics=tac)
        play(eng, side, clock)
        self.assertGreaterEqual(eng.stats["skills"]["tactic_retreat"], 1)

    def test_a_doubtful_answer_falls_back_to_the_rule(self):
        tac, _ = self.tactics({"retreat": {"noul": 0.3}, "eat": {"noul": 0.3}})
        eng, side, clock, run = engine([snap(hp=250, movers=[mover(targeting=True)])] * 3, HUNT, {"targets": ["MI_AIBATT1"]}, tactics=tac)
        play(eng, side, clock)
        self.assertEqual(eng.stats["skills"]["tactic_retreat"], 0)
        self.assertNotIn(("key", ["F2"]), side.sent)

    def test_a_confident_switch_attacks_the_named_mover(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 80}
        tac, _ = self.tactics({"switch": {"choice": "i:2", "confidence": 0.9}})
        eng, side, clock, run = engine([snap(target=t, movers=[mover(i=1, hp=80), mover(i=2, x=3, targeting=True)])] * 3, HUNT,
                                       {"targets": ["MI_AIBATT1"]}, tactics=tac)
        play(eng, side, clock)
        self.assertIn(("attack", ["2"]), side.sent)

    def test_tactics_stop_at_the_spend_cap_and_play_continues(self):
        tac, meter = self.tactics({"eat": {"noul": 0.99}}, tokens=10_000_000, cap=0.5)
        eng, side, clock, run = engine([snap(hp=250, movers=[mover()])] * 12, HUNT, {"targets": ["MI_AIBATT1"]}, tactics=tac)
        play(eng, side, clock)
        self.assertTrue(tac.stopped)
        self.assertEqual(tac.calls, 2)
        self.assertGreater(len(side.sent), 0)
        self.assertNotIn("TYPESAFE", run.p("log.jsonl").read_text())


class Adapters(unittest.TestCase):
    def test_kaigen_state_maps_to_the_common_shape(self):
        r = {"player": {"pos": {"x": 10.0, "y": 99.0, "z": 20.0}, "hp": 50, "hp_max": 100, "level": 3},
             "target": {"kind": "mover", "i": 4, "id": 20, "hp_pct": 70},
             "movers": [{"i": 4, "id": 20, "level": 1, "x": 12, "z": 21, "hp_pct": 70, "chasing": True, "screen": [-1, -1]}],
             "kills": 2, "windows": {"open": ["APP_STATUS1"]}, "dialog": {"npc": None}, "events": []}
        s = State(kaigen_state(r, {"20": "MI_AIBATT1"}))
        self.assertEqual(s.pos, (10.0, 20.0))
        self.assertEqual(s.target["key"], "MI_AIBATT1")
        self.assertIsNone(s.movers[0]["screen"])
        self.assertAlmostEqual(s.hp_frac, 0.5)

    def test_kaigen_side_credits_total_kills_to_the_last_target(self):
        side = KaigenSide(0, names={"20": "MI_AIBATT1"})
        replies = [{"player": {"pos": {"x": 0, "z": 0}}, "target": {"kind": "mover", "i": 4, "id": 20, "hp_pct": 10},
                    "kills": 0, "taskbar": {"F2": "item:II_B"}, "events": []},
                   {"player": {"pos": {"x": 0, "z": 0}}, "target": None, "kills": 1, "events": [{"event": "kill", "count": 1}]}]
        side.send = lambda cmd, args: replies.pop(0)
        self.assertEqual(side.state().taskbar, {"F2": "item:II_B"})
        self.assertEqual(side.state().kills, {"MI_AIBATT1": 1})

    def test_replay_names_are_safe_on_windows(self):
        run = RunDir(tempfile.mkdtemp())
        run.write("replays/quest_take:QUEST_X.json", {"inputs": []})
        self.assertTrue((run.path / "replays" / "quest_take_QUEST_X.json").exists())

    def test_places_from_scenarios(self):
        p = places_from([{"npc": {"character": "MaFl_Helper_ver12", "pos": [6971.1, 100, 3215.2]}},
                         {"spawn": {"mover": "MI_AIBATT1", "level": 1, "largest_region": {"x": 6922.8, "z": 2953.8}}}])
        self.assertEqual(p["buff"], [6971.1, 3215.2])
        self.assertEqual(p["spawn:MI_AIBATT1"], [6922.8, 2953.8, 1])


if __name__ == "__main__":
    unittest.main()
