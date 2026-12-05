import math
from pathlib import Path
import shutil
import subprocess
import struct
import tempfile
import unittest
import zlib

from tools.flyff.world import GRID, compile_world, prepare_world, selected_tile


def placed(idx, x, z):
    return {"type_id": 5, "index": idx, "modelKey": f"5:{idx}",
            "position_gltf": [x, 9, z], "scale": [2, 3, 4],
            "rotation_gltf": [0, 0, 1, 0]}


class DomainFixture:
    def __init__(self, root):
        self.root = root
        self.reads = []
        self.docs = {"side.json": [placed(17, 512, -256), placed(22, 2500, -256)]}
        self.world = {"key": "map", "sidecars": {".dyo": {"asset": "side.json"}},
                      "descriptor": {"mpu": 2, "size": [10, 10]}, "tiles": []}
        self.catalogs = {"worlds": {"registry": {"91": {"worldKey": "map"}},
                                    "worlds": [{"key": "other"}, self.world]}}
        h = [0.] * 16641
        h[1], h[2], h[129], h[130], h[131] = 10, 100, 20, 50, 3
        h[64 * 129 + 64] = 13.5
        (root / "h.f32le").write_bytes(GRID.pack(*h))
        for x in range(4):
            self.world["tiles"].append({"tile": [x, 1], "metadata": f"meta{x}",
                                        "asset": f"map/{x}/ground.gltf"})
            self.docs[f"meta{x}"] = {"tile": [x, 1], "mpu": 2, "height": "h.f32le",
                                     "objects": f"objects{x}"}
            self.docs[f"objects{x}"] = []
        self.docs["objects1"] = [placed(42, 300, -310)]

    def catalog(self, kind):
        return self.catalogs[kind]

    def json(self, ref):
        self.reads.append(ref)
        return self.docs[ref]

    def path(self, ref):
        return self.root / ref

    def key(self, ref):
        return "flyff-local/" + ref


class WorldLoaderTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.pack = DomainFixture(self.root)
        self.select = {"world_id": 91, "tile": [1, 1], "tile_radius": 2}

    def test_exact_registry_join_shards_once_and_source_transforms(self):
        world = compile_world(self.pack, self.select)
        self.assertEqual(world.focus, (384, 13.5, -384))
        self.assertEqual(self.pack.reads.count("side.json"), 1)
        self.assertEqual([p.index for p in world.tiles[(2, 1)].placements], [17])
        self.assertEqual([p.index for p in world.tiles[(1, 1)].placements], [42])
        p = world.tiles[(1, 1)].placements[0]
        self.assertEqual((p.position, p.rotation, p.scale), ((300, 9, -310), (0, 0, 1, 0), (2, 3, 4)))
        _, refs, keys = prepare_world(self.pack, {**self.select, "tile_radius": 0})
        self.assertEqual(refs, {"map/1/ground.gltf"})
        self.assertEqual(keys, {"5:42"})

    def test_focus_and_selection_boundaries(self):
        focus = [530, 12.5, -300]
        w = compile_world(self.pack, {**self.select, "focus_gltf": focus})
        self.assertEqual(w.focus, tuple(focus))
        for change in ({"world_id": 1}, {"world_key": "other"}, {"tile_radius": -1},
                       {"tile_radius": 5}, {"tile": [5, 1]}, {"tile": [True, 1]},
                       {"focus_gltf": [1000, 1, 1000]}, {"focus_gltf": [1, math.nan, 1]}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                compile_world(self.pack, {**self.select, **change})
        self.pack.world["tiles"][2]["asset"] = None
        self.assertNotIn((2, 1), compile_world(self.pack, self.select).tiles)
        with self.assertRaisesRegex(ValueError, "no renderable"):
            compile_world(self.pack, {**self.select, "tile": [2, 1]})

    def test_extra_tiles_join_the_window(self):
        # a far town's tiles join a radius-0 window: their ground and DYO movers, and no tile between
        w = compile_world(self.pack, {**self.select, "tile_radius": 0, "extra_tiles": [[3, 1]]})
        self.assertEqual(set(w.tiles), {(1, 1), (3, 1)})
        self.assertEqual([p.index for p in w.tiles[(1, 1)].placements], [42])
        self.assertEqual(selected_tile({**self.select, "tile_radius": 0, "extra_tiles": [[3, 1]]}, (3, 1)), True)
        self.assertEqual(selected_tile({**self.select, "tile_radius": 0, "extra_tiles": [[3, 1]]}, (2, 1)), False)
        self.assertEqual(set(compile_world(self.pack, {**self.select, "tile_radius": 0}).tiles), {(1, 1)})
        for extra in ([[3]], [[3, True]], "3,1", [[3, 1]] * 17):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                compile_world(self.pack, {**self.select, "tile_radius": 0, "extra_tiles": extra})

    def test_bad_join_and_height_payload(self):
        self.pack.docs["objects1"][0]["modelKey"] = "0:42"
        with self.assertRaisesRegex(ValueError, "typed ID"):
            compile_world(self.pack, self.select)
        path = self.root / "h.f32le"
        path.write_bytes(GRID.pack(math.inf, *([0.] * 16640)))
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            compile_world(self.pack, self.select)
        path.write_bytes(b"x")
        with self.assertRaisesRegex(ValueError, "129x129"):
            compile_world(self.pack, self.select)

    def test_cloud_patch_bytes_reach_the_runtime_table(self):
        def png(side, pixels):
            chunk = lambda kind, body: struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
            rows = b"".join(b"\0" + pixels[y * side:(y + 1) * side] for y in range(side))
            return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", side, side, 8, 0, 0, 0, 0)) +
                    chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
        water = bytearray(256)
        water[3 * 16 + 5] = 1
        water[0] = 2
        (self.root / "water.png").write_bytes(png(16, bytes(water)))
        self.pack.docs["meta1"]["waterTexture"] = "water.png"
        self.assertEqual(compile_world(self.pack, self.select).tiles[(1, 1)].water_texture, bytes(water))
        text, _, _ = prepare_world(self.pack, {**self.select, "tile_radius": 0})
        self.assertIn("static const u8 ff_water_0[256] = {2,0,", text)
        self.assertIn(", NULL, ff_water_0},", text)
        (self.root / "water.png").write_bytes(png(16, bytes(256)))
        text, _, _ = prepare_world(self.pack, {**self.select, "tile_radius": 0})
        self.assertNotIn("ff_water_", text)
        (self.root / "water.png").write_bytes(png(129, bytes(129 * 129)))
        with self.assertRaisesRegex(ValueError, "16x16"):
            compile_world(self.pack, self.select)

    @unittest.skipUnless(shutil.which("cc"), "a host C compiler is required for the runtime probe")
    def test_runtime_streaming_and_native_triangle_heights(self):
        self.run_probe(PROBE)

    @unittest.skipUnless(shutil.which("cc"), "a host C compiler is required for the runtime probe")
    def test_native_motion_id_loading_and_terminal_results(self):
        self.pack.docs["objects1"][0]["motion"] = True
        with self.assertRaisesRegex(ValueError, "placement motion"):
            compile_world(self.pack, self.select)
        self.pack.docs["objects1"][0]["motion"] = 0
        self.pack.docs["side.json"][0]["motion"] = 0xffffffff
        self.run_probe("#define TEST_MOTIONS\n" + PROBE)

    def run_probe(self, probe):
        text, _, keys = prepare_world(self.pack, self.select)
        # 10 x 10 lands of 128 cells at MPU 2: the extent ClipX and ClipZ keep 10 m inside (World.h:761-782)
        self.assertIn("static const f32 ff_world_extent[2] = {2560.0f, 2560.0f};", text)
        self.assertEqual(keys, {"5:17", "5:42"})
        (self.root / "private").mkdir()
        (self.root / "private/world.inc").write_text(text)
        header = Path(__file__).resolve().parents[3] / "src/flyff/world.h"
        shutil.copyfile(header, self.root / "world.h")
        (self.root / "test.c").write_text(probe)
        subprocess.run(["cc", "-std=c11", "-Werror", "test.c", "-lm", "-o", "probe"],
                       cwd=self.root, check=True, capture_output=True)
        subprocess.run([self.root / "probe"], cwd=self.root, check=True)


PROBE = r"""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
typedef float f32;
typedef unsigned char u8;
typedef int i32, b32, EcsWorld, AssetSystem, Allocator;
typedef unsigned u32;
typedef const char *CString;
typedef struct { f32 x, y, z; } v3;
typedef struct { v3 min, max; } aabb;
typedef signed char i8;
static v3 v3_add(v3 a, v3 b) { return (v3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static v3 v3_sub(v3 a, v3 b) { return (v3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static v3 v3_scale(v3 a, f32 s) { return (v3){a.x * s, a.y * s, a.z * s}; }
static f32 v3_dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static v3 v3_cross(v3 a, v3 b) { return (v3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static v3 v3_normalize(v3 a) { return v3_scale(a, 1 / sqrtf(v3_dot(a, a))); }
typedef struct { f32 x, y, z, w; } quat;
typedef struct { v3 position; quat rotation; v3 scale; } Transform;
typedef struct { int id; } FfModelInstance;
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(*(a)))
#define UNUSED(v) ((void)(v))
#define ALLOC_ARRAY(a,t,n) ((t*)calloc((n), sizeof(t)))
#define ALLOC_FREE(a,p) free(p)
#define m_floorf floorf
#define m_absf fabsf
#define quat_identity() ((quat){0,0,0,1})
#define V3_ONE ((v3){1,1,1})
static int made, removed, objects, idle_attempts, unknown_attempts;
static void ff_model_spawn_asset(EcsWorld *w, AssetSystem *s, CString key, Transform t, FfModelInstance *o) {
  assert(!o->id && t.position.x == 0 && t.position.y == 0 && t.position.z == 0);
  assert(t.scale.x == 1 && t.scale.y == 1 && t.scale.z == 1 && t.rotation.w == 1);
  o->id = ++made;
}
static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *s, u32 type, u32 id, i32 variant, Transform t, FfModelInstance *o) {
  assert(!o->id && type == 5 && variant == -1);
  assert((id == 42 && t.position.x == 300 && t.position.z == -310) ||
         (id == 17 && t.position.x == 512 && t.position.z == -256));
  assert(t.position.y == 9 && t.rotation.z == 1 && t.rotation.w == 0);
  assert(t.scale.x == 2 && t.scale.y == 3 && t.scale.z == 4);
  o->id = ++made;
  objects++;
  return true;
}
static i32 ff_model_motion_id(EcsWorld *w, AssetSystem *s, FfModelInstance *o, u32 motion) {
  assert(o->id);
  if (motion == 0xffffffffu) {
    unknown_attempts++;
    return -1;
  }
  assert(motion == 0u);
  return (++idle_attempts == 1) ? 0 : 1;
}
static i32 ff_model_play(EcsWorld *w, AssetSystem *s, FfModelInstance *o, const char *motion, b32 loop, b32 hold) {
  assert(!"authored fixtures place no mover");
  return -1;
}
static void ff_model_speed(EcsWorld *w, FfModelInstance *o, f32 speed) { assert(!"authored fixtures place no mover"); }
static void ff_model_release(EcsWorld *w, AssetSystem *s, FfModelInstance *o) {
  assert(o->id); o->id = 0; removed++;
}
#include "world.h"
int main(void) {
  FlyffWorldState s;
  v3 p = flyff_world_spawn();
  assert(p.x == 384 && p.y == 13.5f && p.z == -384);
  f32 y = -1;
  assert(flyff_world_height(257.5f, -256.5f, &y) && y == 17.5f);
  assert(flyff_world_height(256.5f, -257.5f, &y) && y == 22.5f);
  assert(flyff_world_height(258.5f, -256.5f, &y) && y == 42.5f);
  assert(flyff_world_height(259.5f, -257.5f, &y) && y == 39.0f);
  assert(!flyff_world_height(259.5f, 257.5f, &y) && y == 39.0f);
  flyff_world_init(NULL, NULL, &s);
  flyff_world_update(NULL, NULL, &s, p);
  flyff_world_update(NULL, NULL, &s, p);
  flyff_world_update(NULL, NULL, &s, p);
#ifdef TEST_MOTIONS
  assert(idle_attempts == 2 && unknown_attempts == 1);
#else
  assert(idle_attempts == 0 && unknown_attempts == 0);
#endif
  assert(made == 5 && objects == 2 && removed == 0);
  flyff_world_update(NULL, NULL, &s, (v3){900, 0, -300});
  assert(made == 6 && objects == 2 && removed == 3);
  flyff_world_update(NULL, NULL, &s, p);
  assert(made == 9 && objects == 3 && removed == 4);
#ifdef TEST_MOTIONS
  assert(idle_attempts == 3 && unknown_attempts == 1);
#endif
  flyff_world_destroy(NULL, NULL, &s);
  assert(made == removed);
}
"""
