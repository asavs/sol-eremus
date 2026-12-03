"""The travel pathfinder on authored grids: a river with one bridge, a cliff wall with a gap, outclassed spawn ground."""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from grid import BLOCKED, Grid  # noqa: E402
from layers import LAYERS, ScriptedProvider, subgoal  # noqa: E402
from interface import FeedSide, State  # noqa: E402
from player import Engine  # noqa: E402
from policy import RunDir  # noqa: E402


def terrain(n=100):
    """A 100 m square: a river across z 40-46 crossable only at the bridge x 70-73, a cliff wall at x 20 with a gap
    at z 80-83."""
    cost = bytearray([1]) * (n * n)
    for j in range(40, 47):
        for i in range(n):
            if not 70 <= i <= 73:
                cost[j * n + i] = BLOCKED
    for j in range(n):
        if not 80 <= j <= 83:
            cost[j * n + 20] = BLOCKED
    return Grid(0.0, 0.0, 1.0, n, n, cost)


def crosses(path, test):
    return any(test(x, z) for x, z in path)


class Paths(unittest.TestCase):
    def test_the_river_is_crossed_at_the_bridge(self):
        g = terrain()
        path = g.path((10.5 + 20, 10.5), (30.5, 90.5))
        self.assertIsNotNone(path)
        river = [(x, z) for x, z in path if 40 <= z <= 46]
        self.assertTrue(river and all(70 <= x <= 74 for x, _ in river))

    def test_the_cliff_is_passed_through_its_gap(self):
        g = terrain()
        path = g.path((10.5, 90.5), (30.5, 90.5))
        wall = [(x, z) for x, z in path if 20 <= x < 21]
        self.assertTrue(wall and all(80 <= z < 84 for _, z in wall))

    def test_waypoints_are_short_clear_legs(self):
        g = terrain()
        wps = g.waypoints(g.path((30.5, 10.5), (30.5, 90.5)))
        prev = (30.5, 10.5)
        for w in wps:
            self.assertLessEqual(((w[0] - prev[0]) ** 2 + (w[1] - prev[1]) ** 2) ** 0.5, 12.01)
            self.assertTrue(g.clear(prev, w))
            prev = w

    def test_outclassed_spawn_ground_is_walked_around(self):
        g = Grid(0.0, 0.0, 1.0, 100, 100, bytearray([1]) * 10000,
                 regions=[{"rect": [30, 0, 70, 80], "level": 20, "aggressive": True}])
        path = g.path((10.5, 40.5), (90.5, 40.5), level=5)
        self.assertFalse(crosses(path, lambda x, z: 30 <= x <= 70 and z <= 80))
        straight = g.path((10.5, 40.5), (90.5, 40.5), level=25)
        self.assertTrue(crosses(straight, lambda x, z: 30 <= x <= 70 and z <= 80))

    def test_live_hostiles_bend_the_path(self):
        g = Grid(0.0, 0.0, 1.0, 100, 100, bytearray([1]) * 10000)
        wolf = {"pos": {"x": 50, "z": 50}}
        path = g.path((10.5, 50.5), (90.5, 50.5), movers=[wolf])
        self.assertFalse(crosses(path, lambda x, z: (x - 50) ** 2 + (z - 50) ** 2 < 49))

    def test_a_goal_in_the_river_moves_to_the_nearest_bank(self):
        g = terrain()
        path = g.path((30.5, 10.5), (30.5, 43.5))
        self.assertIsNotNone(path)
        self.assertGreater(g.goal_shift_m, 0)
        self.assertLess(path[-1][1], 40)

    def test_a_start_on_blocked_ground_leaves_from_the_nearest_open_cell(self):
        g = terrain()
        path = g.path((30.5, 43.5), (30.5, 90.5))
        self.assertIsNotNone(path)
        self.assertGreater(g.start_shift_m, 0)

    def test_no_path_when_walled_in(self):
        cost = bytearray([1]) * 10000
        for i in range(100):
            cost[50 * 100 + i] = BLOCKED
        self.assertIsNone(Grid(0.0, 0.0, 1.0, 100, 100, cost).path((10.5, 10.5), (10.5, 90.5)))

    def test_save_and_load_round_trip(self):
        g = terrain()
        f = tempfile.mktemp(suffix=".grid")
        g.save(f)
        h = Grid.load(f)
        self.assertEqual((h.nx, h.nz, bytes(h.cost)), (g.nx, g.nz, bytes(g.cost)))


def snap(x, z, movers=()):
    return {"state": {"player": {"hp": 300, "hp_max": 300, "level": 5, "pos": {"x": x, "z": z}, "buffs": ["B"],
                                 "buff_remaining_ms": {"B": 3000000}},
                      "inventory": {"bag": {}}, "taskbar": {"slots": {}}, "windows": {"open": []}, "dialog": {}},
            "movers": list(movers)}


class Clock:
    t = 0.0

    def __call__(self):
        return self.t


class Travel(unittest.TestCase):
    def engine(self, feed, grid, to=(30.5, 90.5)):
        run = RunDir(tempfile.mkdtemp())
        side, prov, clock = FeedSide(feed), ScriptedProvider(), Clock()
        eng = Engine(side, run, {l: prov for l in LAYERS}, {}, clock=clock, grid=grid)
        eng.queue.load({"subgoals": [subgoal("go", "travel", {"near": [to[0], to[1], 3]}, x=to[0], z=to[1])]}, State(feed[0]))
        eng.last["planner"] = 0.0
        return eng, side, prov, clock

    def test_travel_follows_the_path_with_no_model_call(self):
        g = terrain()
        eng, side, prov, clock = self.engine([snap(30.5, 10.5)] + [snap(71.5, 30.5)] * 2, g)
        eng.tick()
        first = side.sent[0]
        self.assertEqual(first[0], "walkto")
        self.assertTrue(g.clear((30.5, 10.5), (float(first[1][0]), float(first[1][1]))))
        self.assertEqual(prov.calls["sight"], [])
        self.assertEqual([t["reason"] for t in prov.calls["decision"]], ["subgoal_start"])

    def test_a_stalled_waypoint_is_learned_and_the_path_replanned(self):
        g = terrain()
        eng, side, prov, clock = self.engine([snap(30.5, 10.5)] * 6, g)
        while not side.done:
            eng.tick()
            clock.t += 1
        self.assertGreaterEqual(eng.stats["reflex"]["route:stall_replan"], 1)
        self.assertTrue(g.learned)
        self.assertEqual(prov.calls["sight"], [])

    def test_sight_only_when_no_path_exists(self):
        cost = bytearray([1]) * 10000
        for i in range(100):
            cost[50 * 100 + i] = BLOCKED
        eng, side, prov, clock = self.engine([snap(10.5, 10.5)] * 2, Grid(0.0, 0.0, 1.0, 100, 100, cost), to=(10.5, 90.5))
        eng.tick()
        self.assertEqual([t["reason"] for t in prov.calls["sight"]], ["no_path"])

    def test_an_unreachable_goal_goes_back_to_the_planner_not_sight(self):
        cost = bytearray([BLOCKED]) * 10000
        for j in range(20):
            for i in range(20):
                cost[j * 100 + i] = 1
        eng, side, prov, clock = self.engine([snap(5.5, 5.5)] * 2, Grid(0.0, 0.0, 1.0, 100, 100, cost), to=(90.5, 90.5))
        eng.tick()
        self.assertEqual(prov.calls["sight"], [])
        self.assertIn("subgoal_failed", [t["reason"] for t in prov.calls["planner"]])

    def test_a_hostile_entering_the_corridor_replans(self):
        g = Grid(0.0, 0.0, 1.0, 100, 100, bytearray([1]) * 10000)
        wolf = {"key": "MI_LAWOLF4", "level": 17, "pos": {"x": 20, "z": 50}, "targeting": False}
        eng, side, prov, clock = self.engine([snap(10.5, 50.5), snap(10.5, 50.5, [wolf])], g, to=(90.5, 50.5))
        eng.tick()
        clock.t += 1
        eng.tick()
        self.assertEqual(eng.stats["reflex"]["route:hostile_replan"], 1)


if __name__ == "__main__":
    unittest.main()
