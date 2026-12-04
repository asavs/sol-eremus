from pathlib import Path
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from types import SimpleNamespace

from tools.flyff.collision import bake_collision
from tools.flyff.world import Placement, Tile


ROOT = Path(__file__).resolve().parents[3]


def _world(height, nowalk=(), tiles=((1, 1),)):
    flags = [0] * (129 * 129)
    for x, z in nowalk:
        flags[z * 129 + x] = 1
    return "\n".join([
        "#define FF_OT_MOVER 5u",
        "static const i32 ff_world_mpu = 4;",
        "static const v3 ff_world_start = {0, 0, 0};",
        "static const f32 ff_world_extent[2] = {65536.0f, 65536.0f};",
        "static const f32 ff_ground_0[129 * 129] = {" + ",".join([f"{height}f"] * (129 * 129)) + "};",
        "static const u8 ff_flags_0[129 * 129] = {" + ",".join(map(str, flags)) + "};",
        "static const FlyffTile ff_world_tiles[] = {" +
        ", ".join(f'{{{x}, {z}, "fixture", ff_ground_0, NULL, 0, ff_flags_0}}' for x, z in tiles) + "};",
    ])


def _boxes(*boxes):
    """Authored boxes with both windings on every face, in the engine frame (z negated), one instance each; a box may
    carry a model bound wider than its mesh as (lo, hi, bound_lo, bound_hi)."""
    models, instances, verts, tris = [], [], [], []
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    for i, box in enumerate(boxes):
        lo, hi = tuple(map(float, box[0])), tuple(map(float, box[1]))
        blo, bhi = (tuple(map(float, box[2])), tuple(map(float, box[3]))) if len(box) > 2 else (lo, hi)
        corners = [(x, y, z) for z in (lo[2], hi[2]) for y in (lo[1], hi[1]) for x in (lo[0], hi[0])]
        faces = []
        for a, b, c, d in quads:
            faces += [(a, b, c), (a, c, d), (a, c, b), (a, d, c)]
        models.append(f"{{{8 * i}, 8, {len(faces) * i}, {len(faces)}, {{{lo[0]}f, {lo[1]}f, {lo[2]}f}}, "
                      f"{{{hi[0]}f, {hi[1]}f, {hi[2]}f}}, {{{blo[0]}f, {blo[1]}f, {blo[2]}f}}, "
                      f"{{{bhi[0]}f, {bhi[1]}f, {bhi[2]}f}}}}")
        instances.append(f"{{{i}, {{.position = {{0, 0, 0}}, .rotation = {{0, 0, 0, 1}}, .scale = {{1, 1, 1}}}}}}")
        verts += [f"{v}f" for p in corners for v in p]
        tris += [str(k) for f in faces for k in f]
    return "\n".join([
        f"#define FF_COLL_INSTANCES {len(boxes)}",
        f"static const FfCollModel ff_coll_models[{len(boxes)}] = {{{', '.join(models)}}};",
        f"static const FfCollInstance ff_coll_instances[{len(boxes)}] = {{{', '.join(instances)}}};",
        f"static const f32 ff_coll_verts[] = {{{','.join(verts)}}};",
        "static const u16 ff_coll_tris[] = {" + ",".join(tris) + "};",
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
        f"{{{hi[0]}f, {hi[1]}f, {hi[2]}f}}, {{{lo[0]}f, {lo[1]}f, {lo[2]}f}}, {{{hi[0]}f, {hi[1]}f, {hi[2]}f}}}}}};",
        "static const FfCollInstance ff_coll_instances[1] = {{0, {.position = {0, 0, 0}, .rotation = {0, 0, 0, 1}, "
        ".scale = {1, 1, 1}}}};",
        f"static const f32 ff_coll_verts[] = {{{verts}}};",
        "static const u16 ff_coll_tris[] = {" + ",".join(str(i) for t in tris for i in t) + "};",
    ])


class _AuthoredPack:
    """Authored model and collision records in the prepared pack's shape, for the collision cooker."""

    def __init__(self, root, boxes):
        self.root, self.docs = root, {}
        self.models = {"bindings": {}, "meshes": {}}
        quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
        for i, (lo, hi, blo, bhi) in enumerate(boxes):
            corners = [(x, y, z) for z in (lo[2], hi[2]) for y in (lo[1], hi[1]) for x in (lo[0], hi[0])]
            tris = [t for a, b, c, d in quads for t in ((a, b, c), (a, c, d), (a, c, b), (a, d, c))]
            blob = b"".join(struct.pack("<3f", *v) for v in corners) + b"".join(struct.pack("<3H", *t) for t in tris)
            (root / f"box{i}.bin").write_bytes(blob)
            self.docs[f"coll{i}"] = {"schema": "sol-eremus.flyff-local/model-collision/v1", "byteOrder": "little",
                                     "buffer": f"box{i}.bin", "geometry": {"buffers": {
                                         "vertices": {"fields": ["position:f32x3"], "byteStride": 12,
                                                      "byteOffset": 0, "count": 8},
                                         "triangles": {"fields": ["vbIndex:u16x3"], "byteStride": 6,
                                                       "byteOffset": 96, "count": len(tris)}}}}
            self.docs[f"geom{i}"] = {"source": f"Model/Box{i}.o3d", "bounds": [*blo, *bhi]}
            self.models["bindings"][f"0:{i}"] = {"source": f"Model/Box{i}.o3d"}
            self.models["meshes"][f"client:Model/Box{i}.o3d"] = {"collision": f"coll{i}", "geometry": f"geom{i}"}

    def catalog(self, kind):
        return self.models

    def json(self, ref):
        return self.docs[ref]

    def path(self, ref):
        return self.root / ref


def _cooked(root, *boxes):
    """Boxes of (lo, hi, model bound lo, model bound hi), engine frame, one placement each, through the cooker."""
    places = [Placement(0, i, f"0:{i}", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), (1.0, 1.0, 1.0), None)
              for i in range(len(boxes))]
    world = SimpleNamespace(tiles={(0, 0): Tile((0, 0), "tile", "tile", (), places)})
    return bake_collision(_AuthoredPack(root, boxes), world)[0]


class CookedBoundsTests(unittest.TestCase):
    def test_a_box_reversed_on_two_axes_never_blocks(self):
        # Obj_MaFlPrMarseTorch01.o3d's header box runs backwards in x and z: no line meets it (xUtil3D.cpp:127-200)
        torch = ((0, 0, -1), (1, 2, 0), (0.75, 0, 0.36), (-0.74, 2.4, -0.4))
        with tempfile.TemporaryDirectory() as tmp:
            text = _cooked(Path(tmp), torch, torch)
        self.assertIn("enum { FF_COLL_MODELS = 0, FF_COLL_INSTANCES = 0 };", text)
        self.assertIn("2 have a box reversed on two axes and do not block", text)

    def test_a_box_reversed_on_one_axis_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp, self.assertRaisesRegex(ValueError, "bad model bounds"):
            _cooked(Path(tmp), ((0, 0, -1), (1, 2, 0), (0.75, 0, -1), (-0.74, 2.4, 0)))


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
    # the default fixture land is tile (1, 1), 512 m in from the world's corner, so its walks stay clear of the 10 m
    # world edge; shift moves the arguments onto it and the waypoints back
    def route(self, world, objects, *args, shift=512):
        args = [a + shift for a in args[:4]] + list(args[4:])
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
        return [tuple(float(v) - shift for v in line.split()) for line in run.stdout.split("\n") if line]

    def test_wall_on_raised_ground_is_walked_around(self):
        # terrain at 20 m and a wall from 20 to 24 m across server x = 100..101, z = 80..120; the knee probe runs at
        # the ground's height, not a fixed 100.8 m
        wall = _box((612, 19, -632), (613, 24, -592))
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
        self.assertEqual(self.route(world, NO_OBJECTS, 100, 100, 105, 100, 0.3, shift=0), [(105.0, 100.0)])
        self.assertEqual(self.route(world, NO_OBJECTS, 8292, 8292, 8297, 8292, 0.3, shift=0), [(8297.0, 8292.0)])

    def test_a_long_walk_does_not_depend_on_where_it_is(self):
        # (100, 100) to (260, 100) is one click near the origin and 8192 m out, where each step is 0.099609375 m and
        # the walk takes more steps than its length over 0.1 m; the mover arrives on crossing (MoverMove.cpp:360-389)
        world = _world(0.0, tiles=((0, 0), (1, 0), (16, 16), (17, 16)))
        self.assertEqual(self.route(world, NO_OBJECTS, 100, 100, 260, 100, 0.3, shift=0), [(260.0, 100.0)])
        self.assertEqual(self.route(world, NO_OBJECTS, 8292, 8292, 8452, 8292, 0.3, shift=0), [(8452.0, 8292.0)])

    def test_the_mover_stays_ten_metres_inside_the_world(self):
        # ClipX keeps x at least WLD_EXTRA_WIDTH 10 m in (World.h:34, 761-782): a click at x = 5 never arrives
        world = _world(0.0, tiles=((0, 0),))
        self.assertIsNone(self.route(world, NO_OBJECTS, 12, 50, 5, 50, 0.3, shift=0))
        self.assertEqual(self.route(world, NO_OBJECTS, 14, 50, 11, 50, 0.3, shift=0), [(11.0, 50.0)])

    def test_the_mover_stays_ten_metres_inside_the_world_in_z(self):
        # ClipZ converts the bound to native z on its own (World.h:761-782): a click at native z = 5 never arrives
        world = _world(0.0, tiles=((0, 0),))
        self.assertIsNone(self.route(world, NO_OBJECTS, 50, 12, 50, 5, 0.3, shift=0))
        self.assertEqual(self.route(world, NO_OBJECTS, 50, 14, 50, 11, 0.3, shift=0), [(50.0, 11.0)])

    def under(self, objects, *at):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/collision.inc").write_text(objects)
            shutil.copyfile(ROOT / "src/flyff/collision.h", root / "collision.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("collision_under_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            hit, top = subprocess.run([root / "probe", *map(str, at)], check=True, capture_output=True,
                                      text=True).stdout.split()
        return int(hit), float(top)

    def test_support_takes_the_first_face_per_object_then_the_highest_object(self):
        # SlideVectorUnder returns an object's first front face in its list (Object3D.cpp:1983-1999), and
        # ProcessUnderCollision keeps the highest of those over every object (WorldIntersect.cpp:1282-1297). These
        # boxes list their bottom before their top, so a slab 0..0.4 supports at 0 and a slab 0.1..0.2 at 0.1; together
        # the second wins, though the first slab's top is higher
        thick = ((0, 0, -1), (1, 0.4, 0))
        thin = ((0, 0.1, -1), (1, 0.2, 0))
        self.assertEqual(self.under(_boxes(thick), 0.5, 1, -0.5), (1, 0.0))
        self.assertEqual(self.under(_boxes(thick, thin), 0.5, 1, -0.5)[0], 1)
        self.assertAlmostEqual(self.under(_boxes(thick, thin), 0.5, 1, -0.5)[1], 0.1, places=5)
        self.assertAlmostEqual(self.under(_boxes(thin, thick), 0.5, 1, -0.5)[1], 0.1, places=5)

    def over(self, objects):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/collision.inc").write_text(objects)
            shutil.copyfile(ROOT / "src/flyff/collision.h", root / "collision.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("collision_over_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            hit, t = subprocess.run([root / "probe"], check=True, capture_output=True, text=True).stdout.split()
        return int(hit), float(t)

    def test_the_ceiling_tests_one_candidate_object(self):
        # GetOverHeightForPlayer (WorldIntersect.cpp:356-400), from (0.5, 0, -0.5) up 1 m
        roof = ((0, 0.6, -1), (1, 0.8, 0))
        self.assertEqual(self.over(_boxes(roof)), (1, 0.6))
        # the first box the segment meets without holding its start is the candidate: an off-mesh hit of its bound
        # means no ceiling, though the roof listed after it would stop the head
        ghost = ((5, 5, 5), (6, 6, 6), (0, 0.3, -1), (1, 2, 0))
        self.assertEqual(self.over(_boxes(ghost, roof))[0], 0)
        # a box holding the start stays a candidate only until one that does not is met
        around = ((0, -1, -1), (1, 0.9, 0))
        self.assertEqual(self.over(_boxes(around, roof)), (1, 0.6))
        self.assertEqual(self.over(_boxes(roof, around)), (1, 0.6))
        self.assertEqual(self.over(_boxes(around)), (1, 0.9))

    def test_the_ceiling_candidate_is_the_cooked_model_box(self):
        # the cooker keeps each model's o3d header box (ModelObject.cpp:738-744) beside its collision mesh: a ghost
        # whose mesh sits off at (5..6) but whose model box spans the segment is the candidate, so the roof listed after
        # it is never tested (ModelObject.cpp:390-412; WorldIntersect.cpp:370-400); boxed by its mesh it would be
        # passed over and the head would stop at the roof
        ghost = ((5, 5, 5), (6, 6, 6), (0, 0.3, -1), (1, 2, 0))
        roof = ((0, 0.6, -1), (1, 0.8, 0), (0, 0.6, -1), (1, 0.8, 0))
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(self.over(_cooked(Path(tmp), roof)), (1, 0.6))
            self.assertEqual(self.over(_cooked(Path(tmp), ghost, roof))[0], 0)

    def test_support_walls_and_lines_test_the_cooked_model_box_first(self):
        # a collision face that spans x 0..2 under a model box ending at x 1: support from above, a camera or skill line
        # and a knee-high wall probe all meet it at x 0.5 and pass it at x 1.5, since each tests the model box before
        # the mesh (ModelObject.cpp:390-412; WorldIntersect.cpp:559-569, 785-795, 859-865, 1282-1297)
        slab = ((0, 0, -1), (2, 0.4, 0), (0, 0, -1), (1, 0.4, 0))
        with tempfile.TemporaryDirectory() as tmp:
            objects = _cooked(Path(tmp), slab)
            root = Path(tmp) / "probe"
            (root / "private").mkdir(parents=True)
            (root / "private/collision.inc").write_text(objects)
            shutil.copyfile(ROOT / "src/flyff/collision.h", root / "collision.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("collision_bound_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            out = subprocess.run([root / "probe"], check=True, capture_output=True, text=True).stdout.split()
        self.assertEqual([int(v) for v in out], [1, 1, 1, 0, 0, 0])

    def test_the_camera_line_keeps_the_nearest_of_two_objects(self):
        # a deliberate difference from retail (WorldIntersect.cpp:842-847, 864, 869-882): two narrow objects across a
        # 10 m line at t .8 and .1, the far one listed first; retail's rewritten broad-phase segment misses the near one
        # and returns .8, the port returns the nearest hit on the original segment, .1
        far = ((108, 99, 99), (108.2, 101, 101))
        near = ((101, 99, 99), (101.2, 101, 101))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/collision.inc").write_text(_boxes(far, near))
            shutil.copyfile(ROOT / "src/flyff/collision.h", root / "collision.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("collision_line_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            hit, t = subprocess.run([root / "probe", "100", "100", "100", "110", "100", "100"], check=True,
                                    capture_output=True, text=True).stdout.split()
        self.assertEqual(int(hit), 1)
        self.assertAlmostEqual(float(t), 0.1, places=5)

    def test_the_camera_samples_bilinear_land_height(self):
        # a cell with corners 0, 0, 0 and 8: CheckBound's GetLandHeight blends them to 2 at the centre where the
        # mover's triangle stands at 4 (World3D.cpp:1691-1704; World.cpp:1033-1042; lod.cpp:1205-1224), so a view
        # along the other diagonal 3 m up stays clear (3 >= 2 + 0.6) though it passes below 4 + 0.6
        heights = [0.0] * (129 * 129)
        heights[130] = 8.0
        world = "\n".join([
            "#define FF_OT_MOVER 5u",
            "static const i32 ff_world_mpu = 4;",
            "static const v3 ff_world_start = {0, 0, 0};",
            "static const f32 ff_world_extent[2] = {65536.0f, 65536.0f};",
            "static const f32 ff_ground_0[129 * 129] = {" + ",".join(f"{h}f" for h in heights) + "};",
            'static const FlyffTile ff_world_tiles[] = {{0, 0, "fixture", ff_ground_0, NULL, 0, NULL}};',
        ])
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/world.inc").write_text(world)
            (root / "private/collision.inc").write_text(NO_OBJECTS)
            for name in ("world.h", "collision.h", "player_motion.h", "motion_world.h"):
                shutil.copyfile(ROOT / "src/flyff" / name, root / name)
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-Wno-type-limits", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("camera_land_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            land, tri, hit, length = subprocess.run([root / "probe"], check=True, capture_output=True,
                                                    text=True).stdout.split()
        self.assertEqual((float(land), float(tri)), (2.0, 4.0))
        self.assertEqual(int(hit), 0)

    def test_window_edge(self):
        self.assertIsNone(self.route(_world(0.0), NO_OBJECTS, 2, 50, -3, 50, 0.3))
        self.assertEqual(self.route(_world(0.0), NO_OBJECTS, 1, 50, 1, 60, 0.3), [(1.0, 60.0)])


if __name__ == "__main__":
    unittest.main()
