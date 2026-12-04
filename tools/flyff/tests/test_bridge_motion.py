"""Authored Flaris-style placement/triangle cooker → production solo and town stride movement queries."""

from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tools.flyff.collision import bake_collision
from tools.flyff.tests.test_route import ROOT, _AuthoredPack, _world
from tools.flyff.world import Placement, Tile


def bake(root):
    bounds = ((-2, 0, -2), (2, 0.5, 2))
    slope = ((-1, -8, -2), (1, 8, 2))
    pack = _AuthoredPack(root, [bounds * 2, slope * 2, bounds * 2])
    # Separate outward-facing deck and underside; no artificial back faces.
    def faces(i, vertices, tris):
        path = root / f"box{i}.bin"
        path.write_bytes(b"".join(struct.pack("<3f", *v) for v in vertices) +
                         b"".join(struct.pack("<3H", *t) for t in tris))
        vb = pack.docs[f"coll{i}"]["geometry"]["buffers"]
        vb["vertices"]["count"] = len(vertices)
        vb["triangles"].update(byteOffset=len(vertices) * 12, count=len(tris))

    deck = [(x, y, z) for y in (0, .5) for z in (-2, 2) for x in (-2, 2)]
    faces(0, deck, [(0, 1, 3), (0, 3, 2), (4, 7, 5), (4, 6, 7)])
    faces(1, [(-1, -8, -2), (1, 8, -2), (1, 8, 2), (-1, -8, 2)], [(0, 2, 1), (0, 3, 2)])
    pack.models["meshes"]["client:Model/Box2.o3d"]["collision"] = None
    pack.models["bindings"]["2:0"] = pack.models["bindings"]["0:0"]
    places = [Placement(typ, idx, f"{typ}:{idx}", (x, y, -532), (0, 0, 0, 1), (1, sy, 1), None)
              for typ, idx, x, y, sy in ((0, 0, 532, 3, 1), (0, 1, 542, 4, 2),
                                        (2, 0, 552, 3, 1), (0, 2, 560, 3, 1), (0, 1, 572, 4, 1))]
    return bake_collision(pack, SimpleNamespace(mpu=4, tiles={(1, 1): Tile((1, 1), "", "", (), places)}))[0]


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(), "requires cc and Kaigen headers")
class BridgeMotionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/collision.inc").write_text(bake(root))
            (root / "private/world.inc").write_text(_world(0.0))
            for h in ("world.h", "collision.h", "motion_world.h", "player_motion.h"):
                shutil.copyfile(ROOT / "src/flyff" / h, root / h)
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                            "-Wno-unused-parameter", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("bridge_motion_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            lines = subprocess.check_output([root / "probe"], text=True).splitlines()
        cls.v = {}
        for row in lines:
            key, *fields = row.split()
            cls.v.setdefault(key, []).append(tuple(map(float, fields)))

    def test_deck_standing_jumping_and_landing(self):
        for state in ("land", "stand"):
            self.assertEqual(self.v[state], [(3.5, 1)] * 2)
        # SJUMP1: v=.2, gravity=.005/frame. Sum for the 39 positive increments; strict falling landing on step 80.
        for apex, ticks, y, ground in self.v["deck_jump"]:
            self.assertAlmostEqual(apex, 3.5 + sum(.2 - .005*n for n in range(1, 40)), places=4)
            self.assertEqual((ticks, y, ground), (80, 3.5, 1))

    def test_walk_off_and_reland_on_terrain(self):
        self.assertEqual(self.v["walk_off"], [(1, 1, 0, 1)] * 2)

    def test_running_jump_from_the_terrain_lands_on_the_bridge(self):
        crossing = next(n for n in range(40, 80) if .2*n - .0025*n*(n+1) < 3.5)
        self.assertEqual(self.v["jump_onto"], [(crossing, 3.5, 1)] * 2)

    def test_jump_from_below_hits_the_underside_not_the_deck(self):
        # ActionMoverCollision.cpp:364-384: head 1.5 m above feet; on contact stop rise at -0.01.
        self.assertEqual(self.v["underside"], [(3 - 1.5, -.01, 0, 1)] * 2)

    def test_client_and_server_slide_in_their_own_coordinate_space(self):
        # Object3D.cpp:1926-1939 vs 2001-2021. Local n=(-8,1,0)/sqrt(65); scaling Y by 2 changes the client's
        # stand test to 2/sqrt(65) > .19080. The server projects -.2 locally then scales the resulting vector.
        self.assertEqual(self.v["slope"][0], (0, 4, 1))
        dx, y, ground = self.v["slope"][1]
        self.assertAlmostEqual(dx, -.2*8/65, delta=.00004)
        self.assertAlmostEqual(y, 4 - 2*.2*64/65, places=5)
        self.assertEqual(ground, 2)
        # ProcessUnderCollision: on equal heights the solo client keeps the object, the server keeps the terrain.
        self.assertEqual(self.v["tie"], [(1,), (0,)])

    def test_only_server_clamps_a_slide_to_lower_terrain(self):
        client, server = self.v["clamp"]
        self.assertAlmostEqual(client[0], 4 - .01*64/65, places=5)
        self.assertEqual(server, (3.999,))

    def test_ordinary_outdoor_controls_and_collisionless_models_are_not_supports(self):
        # Obj.cpp:937-954; WorldIntersect.cpp:1110-1144,1249-1282; ModelObject.cpp:390-394.
        for case in ("excluded0", "excluded1"):
            self.assertEqual(self.v[case], [(0, 1)] * 2)
