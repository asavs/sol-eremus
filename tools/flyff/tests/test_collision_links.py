"""Discriminating cooked link-map contacts, Flyff-v15@937ca24."""
from pathlib import Path
import math
import shutil
import struct
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tools.flyff.collision import _link_bucket, bake_collision
from tools.flyff.tests.test_route import ROOT, _AuthoredPack, _cooked
from tools.flyff.world import Placement, Tile


def _fixture(root, ray, nodes):
    boxes, places, shapes = [], [], []
    for i, (kind, x, z, width) in enumerate(nodes):
        u, v = ray[0] - x, z - ray[1]
        lo, hi = (u-width/2, 3, v-1), (u+width/2, 4.25, v+1)
        if kind == "miss":
            lo, hi = (lo[0], 6, lo[2]), (hi[0], 7, hi[2])
        # a header box reversed on x and z, as Obj_MaFlPrMarseTorch01.o3d's is, over an ordinary solid plate
        boxes.append((lo, hi, (hi[0], lo[1], hi[2]), (lo[0], hi[1], lo[2])) if kind == "reversed" else (lo, hi, lo, hi))
        places.append(Placement(0, 100+i, f"0:{100+i}", (x, 0, -z), (0, 0, 0, 1), (1, 1, 1), None))
        # The two supports are exactly tied at y=4; only C is steep and only C has an underside.
        kind = "solid" if kind == "reversed" else kind
        ramp = kind == "ramp"
        size = 1/32 if ramp else .5
        verts = [(u+dx, 4 + (8*dx if ramp else 0), v+dz) for dx, dz in
                 ((-size, -.5), (size, -.5), (size, .5), (-size, .5))]
        tris = [(0, 2, 1), (0, 3, 2)]
        if ramp:
            verts.extend((a, 3, c) for a, _, c in verts[:4])
            tris.extend([(4, 5, 6), (4, 6, 7)])
        shapes.append((verts, tris))
    pack = _AuthoredPack(root, boxes)
    for i, (node, (verts, tris)) in enumerate(zip(nodes, shapes)):
        kind = "solid" if node[0] == "reversed" else node[0]
        pack.models["bindings"][f"0:{100+i}"] = pack.models["bindings"][f"0:{i}"]
        if kind == "sfx":
            pack.models["bindings"][f"0:{100+i}"] = {"kind": "MODELTYPE_SFX", "source": None, "status": "non-mesh"}
        if kind == "empty":
            pack.models["meshes"][f"client:Model/Box{i}.o3d"]["collision"] = None
        if kind not in ("solid", "ramp"):
            continue
        (root / f"box{i}.bin").write_bytes(b"".join(struct.pack("<3f", *v) for v in verts) +
                                          b"".join(struct.pack("<3H", *t) for t in tris))
        streams = pack.docs[f"coll{i}"]["geometry"]["buffers"]
        streams["vertices"]["count"] = len(verts)
        streams["triangles"].update(byteOffset=len(verts)*12, count=len(tris))
    world = SimpleNamespace(mpu=4, tiles={(0, 0): Tile((0, 0), "", "", (), places)})
    return bake_collision(pack, world)[0]


class LinkWidthTests(unittest.TestCase):
    def test_transformed_native_diagonal_not_eight_corner_aabb(self):
        p = Placement(0, 100, "0:100", (35, 0, -35), (0, math.sin(math.pi/16), 0, math.cos(math.pi/16)),
                      (2, 1, 1), None)
        # Transformed native (4.4,0,-1.4) spans <4 on X/Z; the eight-corner X extent is >4.
        bounds = (-1.1, 0, -.7, 1.1, 1, .7)
        self.assertEqual(_link_bucket(p, bounds, 4), (0, 8, 8))
        self.assertEqual(_link_bucket(p, bounds, 2), (1, 8, 8))


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(), "requires cc and Kaigen headers")
class LinkOrderTests(unittest.TestCase):
    def contacts(self, ray, *nodes, probe="collision_link_probe.c"):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/collision.inc").write_text(_fixture(root, ray, nodes))
            shutil.copyfile(ROOT / "src/flyff/collision.h", root / "collision.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                            "-Wno-unused-parameter", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name(probe)), "-lm", "-o", str(root / "probe")],
                           check=True)
            out = subprocess.check_output([root / "probe", *map(str, ray)], text=True).splitlines()
            return [tuple(map(float, line.split())) for line in out]

    def test_after_head_insertion_controls_support_and_ceiling(self):
        # A misses both probes. A,B,C would stand on B and pass through its open bottom; A,C,B slides and stops.
        result = self.contacts((33, 33), ("miss", 33, 33, 3), ("solid", 33, 33, 3), ("ramp", 33, 33, 3))
        self.assertEqual(result, [(4, 1, .5)] * 3)

    def test_collisionless_head_exists_only_in_neuz(self):
        # WorldFile.cpp:909–928 vs lod.cpp:1368–1384: client visits empty,C,B; server visits B,C.
        result = self.contacts((33, 33), ("empty", 33, 33, 3), ("solid", 33, 33, 3), ("ramp", 33, 33, 3))
        self.assertEqual(result, [(4, 1, .5), (4, 0, -1), (4, 0, -1)])

    def test_static_object_with_effect_model_is_a_non_hitting_client_head(self):
        result = self.contacts((33, 33), ("sfx", 33, 33, 3), ("solid", 33, 33, 3), ("ramp", 33, 33, 3))
        self.assertEqual(result, [(4, 1, .5), (4, 0, -1), (4, 0, -1)])

    def test_reversed_box_misses_on_the_client_and_hits_on_the_server(self):
        # Neuz's IsTouchAABB_Line meets no box reversed on two axes (xUtil3D.cpp:127-202); WORLDSERVER's
        # IntrSegment3Box3_Test takes absolute half-extents (WORLDSERVER/VersionCommon.h:22-26, Obj.cpp:152,
        # xUtil3D.cpp:305-398). The reversed head keeps its link place: the server's drop stops on its plate at 4, the
        # client's passes to the next node, whose first listed face met is its box's bottom at 6
        # (WorldIntersect.cpp:283-320; Object3D.cpp:2042-2054), and only the server's line from 5 m meets the plate
        result = self.contacts((33, 33), ("reversed", 33, 33, 3), ("miss", 33, 33, 3), probe="collision_side_probe.c")
        self.assertEqual(result, [(1, 6, 0, -1), (1, 6, 0, -1), (1, 4, 1, .2)])
        # behind an ordinary head the reversed node is never reached by either drop
        result = self.contacts((33, 33), ("miss", 33, 33, 3), ("reversed", 33, 33, 3), probe="collision_side_probe.c")
        self.assertEqual(result, [(1, 6, 0, -1), (1, 6, 0, -1), (1, 6, 1, .2)])

    def test_single_reversed_z_box_meets_as_native_neuz(self):
        # The cooked header is reflected: native Z min +1, max -1 is engine lo.z +1, hi.z -1. Neuz's CalcOutCode
        # (xUtil3D.cpp:80-115) puts native z > -1 past the maximum and z <= -1 before the minimum, so only a segment
        # crossing native -1, engine +1, is clipped onto a face inside X/Y (xUtil3D.cpp:127-202). The predictor meets
        # boxes as Neuz does; the server's sorted box meets both
        box = ((-1, -1, -1), (1, 1, 1), (-1, -1, 1), (1, 1, -1))
        self.assertEqual(self.gate(box, (0, 0, 2), (0, 0, 0)), (1, 1, 1))
        self.assertEqual(self.gate(box, (0, 0, 0), (0, 0, -2)), (0, 0, 1))
        self.assertEqual(self.gate(box, (0, 0, 3), (0, 0, 2)), (0, 0, 0))
        # reversed on X and Z, as the torch is: no clipped face is inside the other axes
        torch = ((-1, -1, -1), (1, 1, 1), (1, -1, 1), (-1, 1, -1))
        self.assertEqual(self.gate(torch, (0, 2, 0), (0, -2, 0)), (0, 0, 1))
        self.assertEqual(self.gate(torch, (0, 0, 2), (0, 0, -2)), (0, 0, 1))

    def gate(self, box, a, b):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/collision.inc").write_text(_cooked(root, box))
            shutil.copyfile(ROOT / "src/flyff/collision.h", root / "collision.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                            "-Wno-unused-parameter", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("collision_gate_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            out = subprocess.check_output([root / "probe", *map(str, (*a, *b))], text=True)
            return tuple(map(int, out.split()))

    def test_reversed_box_keeps_its_link_node_in_the_cooker(self):
        with tempfile.TemporaryDirectory() as tmp:
            text = _fixture(Path(tmp), (33, 33), [("reversed", 33, 33, 3), ("solid", 33, 33, 3)])
        self.assertIn("enum { FF_COLL_MODELS = 2, FF_COLL_INSTANCES = 2 };", text)
        self.assertIn("{-1.5f,4.25f,-1.0f}", text)

    def test_cross_bucket_z_before_x_even_against_insertion_order(self):
        # Native Z=35 picks rows 8,9 at level zero; C at (9,8) comes before B at (8,9).
        result = self.contacts((35, 35), ("solid", 35, 36, 3), ("ramp", 36, 35, 3))
        self.assertEqual(result, [(4, 1, .5)] * 3)

    def test_levels_and_half_cell_edges(self):
        # A bound exactly one MPU wide advances to level 1; the level-0 C is visited first.
        result = self.contacts((35, 35), ("solid", 35, 35, 4), ("ramp", 35, 35, 3))
        self.assertEqual(result, [(4, 1, .5)] * 3)
        # (int)34.75 - 32 == 2: search left, not right. C's mesh overlaps, but its anchor is in unvisited bucket 9.
        result = self.contacts((34.75, 35), ("ramp", 36, 35, 3), ("solid", 34, 35, 3))
        self.assertEqual(result, [(4, 0, -1)] * 3)
