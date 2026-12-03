from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]


def _world(height, nowalk=(), tiles=((0, 0),)):
    flags = [0] * (129 * 129)
    for x, z in nowalk:
        flags[z * 129 + x] = 1
    return "\n".join([
        "#define FF_OT_MOVER 5u",
        "static const i32 ff_world_mpu = 4;",
        "static const v3 ff_world_start = {0, 0, 0};",
        "static const f32 ff_ground_0[129 * 129] = {" + ",".join([f"{height}f"] * (129 * 129)) + "};",
        "static const u8 ff_flags_0[129 * 129] = {" + ",".join(map(str, flags)) + "};",
        "static const FlyffTile ff_world_tiles[] = {" +
        ", ".join(f'{{{x}, {z}, "fixture", ff_ground_0, NULL, 0, ff_flags_0}}' for x, z in tiles) + "};",
    ])


def _box(lo, hi):
    """An authored box with both windings on every face, in the engine frame (z negated)."""
    lo, hi = tuple(map(float, lo)), tuple(map(float, hi))
    corners = [(x, y, z) for z in (lo[2], hi[2]) for y in (lo[1], hi[1]) for x in (lo[0], hi[0])]
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    tris = []
    for a, b, c, d in quads:
        tris += [(a, b, c), (a, c, d), (a, c, b), (a, d, c)]
    verts = ",".join(f"{v}f" for p in corners for v in p)
    return "\n".join([
        "#define FF_COLL_INSTANCES 1",
        f"static const FfCollModel ff_coll_models[1] = {{{{0, 8, 0, {len(tris)}, {{{lo[0]}f, {lo[1]}f, {lo[2]}f}}, "
        f"{{{hi[0]}f, {hi[1]}f, {hi[2]}f}}}}}};",
        "static const FfCollInstance ff_coll_instances[1] = {{0, {.position = {0, 0, 0}, .rotation = {0, 0, 0, 1}, "
        ".scale = {1, 1, 1}}}};",
        f"static const f32 ff_coll_verts[] = {{{verts}}};",
        "static const u16 ff_coll_tris[] = {" + ",".join(str(i) for t in tris for i in t) + "};",
    ])


NO_OBJECTS = "\n".join([
    "#define FF_COLL_INSTANCES 0",
    "static const FfCollModel ff_coll_models[1];",
    "static const FfCollInstance ff_coll_instances[1];",
    "static const f32 ff_coll_verts[3];",
    "static const u16 ff_coll_tris[3];",
])


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class RouteTests(unittest.TestCase):
    def route(self, world, objects, *args):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/world.inc").write_text(world)
            (root / "private/collision.inc").write_text(objects)
            for name in ("world.h", "collision.h", "player_motion.h", "motion_world.h"):
                shutil.copyfile(ROOT / "src/flyff" / name, root / name)
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-Wno-type-limits", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(ROOT / "tools/flyff/parity/route.c"), "-lm", "-o", str(root / "route")], check=True)
            run = subprocess.run([str(root / "route"), *map(str, args)], capture_output=True, text=True,
                                 env=dict(os.environ, ROUTE_CLEARANCE="0"))
        if run.returncode:
            return None
        return [tuple(map(float, line.split())) for line in run.stdout.split("\n") if line]

    def test_wall_on_raised_ground_is_walked_around(self):
        # terrain at 20 m and a wall from 20 to 24 m across server x = 100..101, z = 80..120; the knee probe runs at
        # the ground's height, not a fixed 100.8 m
        wall = _box((100, 19, -120), (101, 24, -80))
        path = self.route(_world(20.0), wall, 95, 100, 106, 100, 0.3)
        self.assertIsNotNone(path)
        self.assertGreater(len(path), 1)
        self.assertTrue(any(z <= 80 or z >= 120 for _, z in path), path)
        self.assertEqual(self.route(_world(20.0), NO_OBJECTS, 95, 100, 106, 100, 0.3), [(106.0, 100.0)])

    def test_diagonal_blocked_by_its_x_only_cell(self):
        # the X axis is added and checked before Z, so a diagonal through a NOWALK cell's corner is taken back
        # (ActionMoverCollision.cpp:235-266)
        self.assertEqual(self.route(_world(0.0), NO_OBJECTS, 2, 2, 6, 6, 0.3), [(6.0, 6.0)])
        path = self.route(_world(0.0, nowalk=[(1, 0)]), NO_OBJECTS, 2, 2, 6, 6, 0.3)
        self.assertIsNotNone(path)
        self.assertGreater(len(path), 1)

    def test_a_walk_does_not_depend_on_where_it_is(self):
        # empty level terrain: (100, 100) to (105, 100) and the same walk 8192 m further out in both axes, where a
        # 0.1 m step is 0.099609375 m in float, are both one straight click
        world = _world(0.0, tiles=((0, 0), (16, 16)))
        self.assertEqual(self.route(world, NO_OBJECTS, 100, 100, 105, 100, 0.3), [(105.0, 100.0)])
        self.assertEqual(self.route(world, NO_OBJECTS, 8292, 8292, 8297, 8292, 0.3), [(8297.0, 8292.0)])

    def test_window_edge(self):
        self.assertIsNone(self.route(_world(0.0), NO_OBJECTS, 2, 50, -3, 50, 0.3))
        self.assertEqual(self.route(_world(0.0), NO_OBJECTS, 1, 50, 1, 60, 0.3), [(1.0, 60.0)])


if __name__ == "__main__":
    unittest.main()
