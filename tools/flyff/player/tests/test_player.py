"""The layer rule, checked against authored state feeds with no game and no model attached."""

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from interface import FeedSide, KaigenSide, State, kaigen_state  # noqa: E402
from layers import LAYERS, ScriptedProvider, SpendMeter, Tactics, TypeSafeProvider, subgoal  # noqa: E402
from player import Engine, RecordingSide, places_from  # noqa: E402
from policy import RunDir  # noqa: E402

BREAD = "II_GEN_FOO_INS_BREAD"
BUFFS = {"SI_ASS_CHEER_HASTE": 3000000, "SI_ASS_HEAL_PATIENCE": 3000000}


def snap(hp=300, x=0.0, z=0.0, buffs=None, target=None, movers=(), windows=(), dialog=None, kills=None, bag=None,
         dead=False, events=()):
    buffs = BUFFS if buffs is None else buffs
    return {"state": {"player": {"hp": hp, "hp_max": 300, "level": 5, "pos": {"x": x, "z": z}, "dead": dead,
                                 "motion": "stand", "buffs": sorted(buffs), "buff_remaining_ms": dict(buffs)},
                      "inventory": {"bag": {BREAD: 10} if bag is None else bag}, "taskbar": {"slots": {"F2": f"item:{BREAD}"}},
                      "target": target or {"kind": "none"}, "windows": {"open": ["APP_STATUS1", *windows]},
                      "dialog": {"npc": dialog}, "kills": kills or {}},
            "movers": list(movers), "events": list(events)}


def mover(key="MI_AIBATT1", i=1, level=1, x=5.0, z=0.0, hp=100, targeting=False):
    return {"key": key, "i": i, "level": level, "pos": {"x": x, "z": z}, "hp_pct": hp, "screen": [500, 400], "targeting": targeting}


class Clock:
    def __init__(self):
        self.t = 1000.0

    def __call__(self):
        return self.t


def engine(feed, plan=None, answer=None, policy=None, places=None):
    run = RunDir(tempfile.mkdtemp())
    if policy:
        run.write("policy.json", policy)
    side = FeedSide(feed)
    prov = ScriptedProvider(answer)
    clock = Clock()
    eng = Engine(side, run, {l: prov for l in LAYERS}, places or {"buff": [100, 0], "food": [0, 100]}, clock=clock)
    if plan is not None:
        eng.queue.load(plan, State(feed[0]))
        eng.last["planner"] = clock()
    return eng, side, prov, clock, run


def play(eng, side, clock, step=0.25):
    while not side.done:
        eng.tick()
        clock.t += step


HUNT = {"subgoals": [subgoal("hunt", "hunt", {"kills": {"MI_AIBATT1": 3}}, kind="MI_AIBATT1")], "obligations": ["buffs", "food"]}


class Reflexes(unittest.TestCase):
    def test_eat_fires_without_a_model_call(self):
        feed = [snap(hp=300, movers=[mover()]), snap(hp=120, movers=[mover()]), snap(hp=120, movers=[mover()])]
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertIn(("key", ["F2"]), side.sent)
        self.assertEqual(eng.stats["reflex"]["eat"], 1)
        self.assertEqual([r for t in prov.calls["decision"] for r in t["detail"]["reasons"]], ["subgoal_start"])
        self.assertEqual(prov.calls["sight"], [])

    def test_eat_waits_for_the_food_cooldown(self):
        feed = [snap(hp=100, movers=[mover()])] * 4
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock, step=1.0)
        self.assertEqual(side.sent.count(("key", ["F2"])), 2)

    def test_keep_attacking_is_a_reflex_not_a_decision(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 60}
        feed = [snap(target=t, movers=[mover(hp=60)]) for _ in range(40)]
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertGreaterEqual(eng.stats["reflex"]["keep_attacking"], 3)
        self.assertIn(("attack", ["1"]), side.sent)
        self.assertEqual(len(prov.calls["decision"]), 1)

    def test_hp_crossing_once_does_not_wake_the_decision_layer_twice_does(self):
        hi, lo = snap(hp=300, movers=[mover()]), snap(hp=100, movers=[mover()])
        eng, side, prov, clock, _ = engine([hi, lo, hi], HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertNotIn("hp_crossed_twice", [r for t in prov.calls["decision"] for r in t["detail"]["reasons"]])
        eng, side, prov, clock, _ = engine([hi, lo, hi, hi, hi, hi, hi, lo], HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertIn("hp_crossed_twice", [r for t in prov.calls["decision"] for r in t["detail"]["reasons"]])

    def test_dialog_opening_mid_walk_halts_the_walk(self):
        plan = {"subgoals": [subgoal("go", "travel", {"near": [200, 0, 3]}, x=200, z=0)]}
        feed = [snap(x=0), snap(x=10, dialog="MaFl_Is"), snap(x=10, dialog="MaFl_Is")]
        eng, side, prov, clock, _ = engine(feed, plan)
        play(eng, side, clock)
        self.assertEqual(eng.stats["reflex"]["halt_for_dialog"], 1)
        self.assertEqual(eng.queue.items[0]["key"], "close:MaFl_Is")


class Tactical(unittest.TestCase):
    def tactics(self, answers, tokens=1100, cap=4.0):
        meter = SpendMeter(path=tempfile.mkdtemp() + "/spend.json", cap_usd=cap)
        t = Tactics(meter, ask=lambda body: {"answers": answers, "usage": {"input_tokens": tokens}})
        return t, meter

    def run_with(self, tac, feed, policy=None):
        eng, side, prov, clock, run = engine(feed, HUNT, policy=policy or {"targets": ["MI_AIBATT1"]})
        eng.tactics = tac
        tac.post = lambda now, brief, pol: (tac._run(now, brief, pol), True)[1] if tac.meter.allow() else setattr(tac, "stopped", True)
        play(eng, side, clock)
        return eng, side, run

    def test_no_food_and_three_chasers_retreats_by_reflex(self):
        feed = [snap(hp=120, bag={}, movers=[mover(i=k, targeting=True) for k in (1, 2, 3)])] * 2
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertGreaterEqual(eng.stats["reflex"]["flee"], 1)
        self.assertTrue(any(a[0] == "walkto" for a in side.sent))

    def test_a_confident_retreat_is_applied(self):
        tac, _ = self.tactics({"retreat": {"noul": 0.95}, "eat": {"noul": 0.1}})
        eng, side, run = self.run_with(tac, [snap(hp=250, movers=[mover(targeting=True)])] * 3)
        self.assertGreaterEqual(eng.stats["reflex"]["tactic_retreat"], 1)

    def test_a_doubtful_answer_falls_back_to_the_reflex_rule(self):
        tac, _ = self.tactics({"retreat": {"noul": 0.3}, "eat": {"noul": 0.3}})
        eng, side, run = self.run_with(tac, [snap(hp=250, movers=[mover(targeting=True)])] * 3)
        self.assertEqual(eng.stats["reflex"]["tactic_retreat"], 0)
        self.assertEqual(eng.stats["reflex"]["tactic_eat"], 0)
        self.assertNotIn(("key", ["F2"]), side.sent)

    def test_a_confident_switch_attacks_the_named_mover(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 80}
        tac, _ = self.tactics({"switch": {"choice": "i:2", "confidence": 0.9}})
        eng, side, run = self.run_with(tac, [snap(target=t, movers=[mover(i=1, hp=80), mover(i=2, x=3, targeting=True)])] * 3)
        self.assertIn(("attack", ["2"]), side.sent)

    def test_tactics_stop_at_the_spend_cap_and_play_continues(self):
        tac, meter = self.tactics({"eat": {"noul": 0.99}}, tokens=10_000_000, cap=0.5)
        eng, side, run = self.run_with(tac, [snap(hp=250, movers=[mover()])] * 12)
        self.assertTrue(tac.stopped)
        self.assertEqual(tac.calls, 2)
        self.assertGreaterEqual(meter.total()["usd"], 0.5)
        self.assertGreater(len(side.sent), 0)
        self.assertNotIn("TYPESAFE", run.p("log.jsonl").read_text())


class Decisions(unittest.TestCase):
    def test_policy_written_by_the_decision_layer_steers_the_reflexes(self):
        feed = [snap(movers=[mover("MI_MUSHPANG1", i=2, level=3, x=3), mover(i=1, x=8)])] * 3
        answer = {"decision": lambda t, c: {"policy": dict(c["policy"], avoid=[{"kind": "MI_MUSHPANG1"}], targets=["MI_AIBATT1"])}}
        eng, side, prov, clock, _ = engine(feed, HUNT, answer=answer, policy={"targets": ["MI_MUSHPANG1"]})
        play(eng, side, clock)
        attacks = [a for a in side.sent if a[0] == "attack"]
        self.assertEqual(attacks[0], ("attack", ["2"]))
        self.assertEqual(attacks[-1], ("attack", ["1"]))

    def test_an_empty_bag_means_no_eating_and_a_core_only_side_backs_off(self):
        feed = [snap(hp=30, bag={}, movers=[mover(targeting=True)])] * 2
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        eng.side.aids = set()
        play(eng, side, clock)
        self.assertNotIn(("key", ["F2"]), side.sent)
        self.assertIn(("hold", ["s", "800"]), side.sent)

    def test_unknown_kind_wakes_decision_once(self):
        feed = [snap(movers=[mover("MI_NEW", i=3)])] * 12
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock, step=2)
        self.assertEqual([r for t in prov.calls["decision"] for r in t["detail"]["reasons"]].count("unknown_kind"), 1)

    def test_npcs_without_a_level_are_not_unknown_kinds(self):
        npc = {"key": "MaFl_Loyah", "i": 9, "level": None, "pos": {"x": 2, "z": 0}, "hp_pct": 100, "screen": [400, 300]}
        eng, side, prov, clock, _ = engine([snap(movers=[npc])] * 3, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertNotIn("unknown_kind", [r for t in prov.calls["decision"] for r in t["detail"]["reasons"]])

    def test_decision_is_not_called_every_tick(self):
        feed = [snap(movers=[mover()])] * 40
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertLessEqual(len(prov.calls["decision"]), 1)


class Sight(unittest.TestCase):
    def test_no_sight_during_plain_hunting(self):
        t = {"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 50}
        feed = [snap(target=t, movers=[mover(hp=50)])] * 20 + [snap(movers=[mover(i=2)], kills={"MI_AIBATT1": 3})]
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertEqual(prov.calls["sight"], [])

    def test_unknown_window_calls_sight(self):
        feed = [snap(), snap(windows=["APP_SOMETHING_NEW"]), snap(windows=["APP_SOMETHING_NEW"])]
        eng, side, prov, clock, _ = engine(feed, HUNT)
        play(eng, side, clock)
        self.assertEqual([t["reason"] for t in prov.calls["sight"]], ["unknown_window"])

    def test_unsolved_ui_step_calls_sight_and_its_inputs_become_a_replay(self):
        plan = {"subgoals": [subgoal("hotkey", "ui", {"taskbar": {"F3": "item:II_X"}}, replay="hotkey")]}
        feed = [snap(), snap(), {**snap(), "state": dict(snap()["state"], taskbar={"slots": {"F3": "item:II_X"}})}]
        eng, side, prov, clock, run = engine(feed, plan)
        eng.tick()
        self.assertEqual([t["reason"] for t in prov.calls["sight"]], ["unsolved_step"])
        hands = RecordingSide(side, run)
        hands.act("drag", ["300", "200", "100", "740"])
        hands.act("key", ["Escape"])
        prov.out["sight"].append({"sight": "done", "answers": prov.calls["sight"][0]["n"]})
        clock.t += 1
        side.i = 2
        eng.tick()
        saved = json.loads(run.p("replays/hotkey.json").read_text())
        self.assertEqual([i["cmd"] for i in saved["inputs"]], ["drag", "key"])

        eng2, side2, prov2, clock2, _ = engine([snap()] * 3, plan)
        eng2.run = run
        play(eng2, side2, clock2)
        self.assertEqual(prov2.calls["sight"][:1] and prov2.calls["sight"][0]["reason"], "replay_failed")
        self.assertIn(("drag", ["300", "200", "100", "740"]), side2.sent)

    def test_a_stalled_walk_detours_before_asking_anyone(self):
        plan = {"subgoals": [subgoal("go", "travel", {"near": [200, 0, 3]}, x=200, z=0)]}
        eng, side, prov, clock, _ = engine([snap(x=0)] * 4, plan)
        play(eng, side, clock, step=1.5)
        self.assertGreaterEqual(eng.stats["reflex"]["aid:detour"], 2)
        self.assertNotIn("walk_stall", [r for t in prov.calls["decision"] for r in t["detail"]["reasons"]])
        self.assertEqual(prov.calls["sight"], [])

    def test_a_goal_gets_two_sight_leases_then_goes_back_to_the_planner(self):
        plan = {"subgoals": [subgoal("a", "ui", None, replay="a")]}
        eng, side, prov, clock, _ = engine([snap()] * 8, plan)
        for _ in range(3):
            eng.tick()
            if eng.sight_owner:
                prov.out["sight"].append({"sight": "failed", "answers": eng.sight_owner["lease"]})
            clock.t += 1
        self.assertLessEqual(len(prov.calls["sight"]), 2)
        self.assertNotIn("a", [g["key"] for g in eng.queue.items])

    def test_walk_stall_asks_decision_first_then_sight(self):
        plan = {"subgoals": [subgoal("go", "travel", {"near": [200, 0, 3]}, x=200, z=0)]}
        eng, side, prov, clock, _ = engine([snap(x=0)] * 12, plan)
        play(eng, side, clock, step=1.5)
        dec = next(t["n"] for t in prov.calls["decision"] if "walk_stall" in t["detail"]["reasons"])
        self.assertEqual([t["reason"] for t in prov.calls["sight"]], ["walk_stall"])
        self.assertLess(dec, prov.calls["sight"][0]["n"])

    def test_a_stale_sight_result_does_not_release_the_next_lease(self):
        plan = {"subgoals": [subgoal("a", "ui", None, replay="a")]}
        eng, side, prov, clock, run = engine([snap()] * 3, plan)
        eng.tick()
        lease = eng.sight_owner["lease"]
        prov.out["sight"].append({"sight": "failed", "answers": lease - 1})
        clock.t += 1
        eng.tick()
        self.assertEqual(eng.sight_owner["lease"], lease)

    def test_sight_done_completes_a_ui_goal_with_no_check(self):
        plan = {"subgoals": [subgoal("a", "ui", None, replay="a"), subgoal("b", "travel", {"near": [50, 0, 3]}, x=50, z=0)]}
        eng, side, prov, clock, run = engine([snap()] * 3, plan)
        eng.tick()
        prov.out["sight"].append({"sight": "done", "answers": eng.sight_owner["lease"]})
        clock.t += 1
        eng.tick()
        self.assertEqual([g["key"] for g in eng.queue.items], ["b"])
        self.assertIsNone(eng.sight_owner)


class Planner(unittest.TestCase):
    def test_get_buffs_reinserted_when_the_buff_list_empties(self):
        feed = [snap(movers=[mover()]), snap(buffs={}, movers=[mover()]), snap(buffs={}, movers=[mover()])]
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        eng.tick()
        self.assertEqual(eng.queue.items[0]["key"], "hunt")
        planner_calls = len(prov.calls["planner"])
        clock.t += 1
        eng.tick()
        self.assertEqual(eng.queue.items[0]["key"], "get_buffs")
        self.assertEqual(eng.queue.items[1]["key"], "hunt")
        self.assertEqual(len(prov.calls["planner"]), planner_calls)
        self.assertIn("buff_expired", [r for t in prov.calls["decision"] for r in t["detail"]["reasons"]])

    def test_historical_kills_do_not_finish_a_new_hunt(self):
        feed = [snap(kills={"MI_AIBATT1": 9}, movers=[mover()])] * 3
        eng, side, prov, clock, _ = engine(feed, HUNT, policy={"targets": ["MI_AIBATT1"]})
        play(eng, side, clock)
        self.assertEqual(eng.queue.items[0]["key"], "hunt")

    def test_a_failed_obligation_is_not_reinserted_until_a_new_plan(self):
        eng, side, prov, clock, _ = engine([snap(buffs={})] * 4, HUNT)
        eng.tick()
        self.assertEqual(eng.queue.items[0]["key"], "get_buffs")
        eng.queue.fail("get_buffs")
        clock.t += 1
        eng.tick()
        self.assertEqual(eng.queue.items[0]["key"], "hunt")

    def test_an_empty_nonterminal_plan_does_not_wake_the_planner_every_tick(self):
        answer = {"planner": lambda t, c: {"plan": {"subgoals": []}}}
        eng, side, prov, clock, _ = engine([snap()] * 40, answer=answer)
        play(eng, side, clock)
        self.assertLessEqual(len(prov.calls["planner"]), 2)

    def test_get_buffs_not_inserted_without_the_obligation(self):
        plan = {"subgoals": HUNT["subgoals"]}
        eng, side, prov, clock, _ = engine([snap(buffs={})] * 2, plan)
        play(eng, side, clock)
        self.assertNotIn("get_buffs", [g["key"] for g in eng.queue.items])

    def test_restock_inserted_when_food_runs_low(self):
        eng, side, prov, clock, _ = engine([snap(bag={BREAD: 1})] * 2, HUNT)
        play(eng, side, clock)
        self.assertEqual(eng.queue.items[0]["key"], f"restock:{BREAD}")

    def test_planner_woken_at_start_and_when_queue_empties(self):
        answer = {"planner": lambda t, c: {"plan": {"subgoals": [subgoal("go", "travel", {"near": [0, 0, 3]}, x=0, z=0)],
                                                     "version": t["n"]}} if t["reason"] == "start" else {"plan": {"done": True, "subgoals": []}}}
        eng, side, prov, clock, _ = engine([snap(x=50)] * 2 + [snap(x=0)] * 4, answer=answer)
        play(eng, side, clock)
        self.assertEqual([t["reason"] for t in prov.calls["planner"]][:2], ["start", "subgoal_end"])
        self.assertEqual(eng.done, "completed")

    def test_each_death_is_counted(self):
        d, a = snap(dead=True, hp=0), snap()
        eng, side, prov, clock, _ = engine([d, d, a, a, d, d], HUNT)
        play(eng, side, clock)
        self.assertEqual(eng.stats["deaths"], 2)

    def test_death_is_counted_and_revive_goes_through_the_ui_path(self):
        eng, side, prov, clock, _ = engine([snap(dead=True, hp=0)] * 3, HUNT)
        play(eng, side, clock)
        self.assertEqual(eng.stats["deaths"], 1)
        self.assertEqual([t["reason"] for t in prov.calls["sight"]], ["unsolved_step"])


class Adapters(unittest.TestCase):
    def test_kaigen_state_maps_to_the_common_shape(self):
        r = {"player": {"pos": [10.0, 99.0, 20.0], "hp": 50, "hp_max": 100, "level": 3},
             "target": {"kind": "mover", "i": 4, "id": 20, "hp_pct": 70},
             "movers": [{"i": 4, "id": 20, "level": 1, "x": 12, "z": 21, "hp_pct": 70, "chasing": True, "screen": [-1, -1]}],
             "kills": {"20": 2}, "windows": {"open": ["APP_STATUS1"]}, "dialog": {"npc": None}, "events": [{"event": "kill"}]}
        s = State(kaigen_state(r, {"20": "MI_AIBATT1"}))
        self.assertEqual(s.pos, (10.0, 20.0))
        self.assertEqual(s.target["key"], "MI_AIBATT1")
        self.assertEqual(s.movers[0]["screen"], None)
        self.assertTrue(s.movers[0]["targeting"])
        self.assertEqual(s.kills, {"MI_AIBATT1": 2})
        self.assertAlmostEqual(s.hp_frac, 0.5)

    def test_kaigen_side_credits_total_kills_to_the_last_target(self):
        side = KaigenSide(0, names={"20": "MI_AIBATT1"})
        replies = [{"player": {"pos": {"x": 0, "z": 0}}, "target": {"kind": "mover", "i": 4, "id": 20, "hp_pct": 10},
                    "kills": 0, "taskbar": {"F2": "item:II_B"}, "events": []},
                   {"player": {"pos": {"x": 0, "z": 0}}, "target": None, "kills": 1, "events": [{"event": "kill", "count": 1}]}]
        side.send = lambda cmd, args: replies.pop(0)
        self.assertEqual(side.state().taskbar, {"F2": "item:II_B"})
        self.assertEqual(side.state().kills, {"MI_AIBATT1": 1})

    def test_typesafe_answers_assemble_into_a_valid_policy(self):
        answers = {"eat_hp": {"choice": "0.65"}, "target": {"choice": "MI_A"}, "avoid:MI_B": {"noul": 0.9},
                   "avoid:MI_A": {"noul": 0.1}, "flee": {"noul": 0.2}, "escalate": {"noul": 0.7}}
        p = TypeSafeProvider.assemble(answers, {"avoid": [{"above_level": 2}], "targets": ["MI_C"]})
        self.assertEqual(p["eat_hp"], 0.65)
        self.assertEqual(p["targets"], ["MI_A", "MI_C"])
        self.assertIn({"kind": "MI_B"}, p["avoid"])
        self.assertIn({"above_level": 2}, p["avoid"])
        self.assertTrue(p["escalate"])

    def test_replay_names_are_safe_on_windows(self):
        run = RunDir(tempfile.mkdtemp())
        run.write("replays/quest_take:QUEST_X.json", {"inputs": []})
        self.assertTrue((run.path / "replays" / "quest_take_QUEST_X.json").exists())
        self.assertTrue(run.p("replays/quest_take:QUEST_X.json").exists())

    def test_a_check_on_an_unreported_field_is_dropped_at_load(self):
        bare = {"state": {"player": {"hp": 300, "hp_max": 300, "pos": {"x": 0, "z": 0}}}}
        eng, side, prov, clock, _ = engine([bare] * 2, {"subgoals": [subgoal("hk", "ui", {"taskbar": {"F2": "item:X"}}, replay="hk")]})
        self.assertEqual(eng.queue.items[0]["until"], {})

    def test_places_from_scenarios(self):
        scen = [{"npc": {"character": "MaFl_Helper_ver12", "pos": [6971.1, 100, 3215.2]}},
                {"spawn": {"mover": "MI_AIBATT1", "level": 1, "largest_region": {"x": 6922.8, "z": 2953.8}}}]
        p = places_from(scen)
        self.assertEqual(p["buff"], [6971.1, 3215.2])
        self.assertEqual(p["spawn:MI_AIBATT1"], [6922.8, 2953.8, 1])


if __name__ == "__main__":
    unittest.main()
