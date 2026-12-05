#ifndef FLYFF_WORLD_H
#define FLYFF_WORLD_H

typedef struct FlyffPlacement {
  u32 type_id, index;
  Transform transform;
  b32 has_motion;
  u32 motion;
  b32 top_pick;
  const aabb *pick_box;
} FlyffPlacement;

typedef struct FlyffTile {
  i32 x, z;
  CString ground_key;
  const f32 *height;
  const FlyffPlacement *placements;
  u32 count;
  const u8 *flags;
  const u8 *water_texture;
} FlyffTile;

#include "private/world.inc"

typedef struct FlyffTileSlot {
  const FlyffTile *tile;
  FfModelInstance ground;
  FfModelInstance *objects;
  u32 *pending;
  u32 pending_head, pending_count;
  u32 spawned, capacity;
} FlyffTileSlot;

typedef struct FlyffWorldState {
  Allocator *allocator;
  FlyffTileSlot slots[9];
} FlyffWorldState;

static b32 flyff_world_height(f32 x, f32 z, f32 *out_y) {
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); n++) {
    const FlyffTile *tile = &ff_world_tiles[n];
    f32 u = x / ff_world_mpu - tile->x * 128;
    f32 v = -z / ff_world_mpu - tile->z * 128;
    if (!(u >= 0 && u < 128 && v >= 0 && v < 128))
      continue;
    u32 i = (u32)u, j = (u32)v;
    u -= i;
    v -= j;
    const f32 *h = tile->height + j * 129 + i;
    f32 a = h[0], b = h[1], c = h[129], d = h[130];
    if (((i + j) & 1u) == 0)
      *out_y = u >= v ? a*(1-u) + b*(u-v) + d*v : a*(1-v) + d*u + c*(v-u);
    else
      *out_y = u + v <= 1 ? a*(1-u-v) + b*u + c*v : b*(1-v) + d*(u+v-1) + c*(1-u);
    return true;
  }
  return false;
}

// CWorld::GetLandHeight over CLandscape::GetHeight: the owning land's four cell corners blended bilinearly, in the
// native order (World.cpp:1033-1042; lod.cpp:1205-1224). The camera's CheckBound samples this; the mover stands on
// the cell's triangle (flyff_world_height).
static b32 flyff_tile_land_height(const FlyffTile *tile, f32 x, f32 z, f32 *out_y) {
  f32 u = x / ff_world_mpu - tile->x * 128;
  f32 v = -z / ff_world_mpu - tile->z * 128;
  if (!(u >= 0 && u < 128 && v >= 0 && v < 128)) return false;
  i32 px = (i32)u, pz = (i32)v;
  f32 dx = u - px, dz = v - pz;
  const f32 *h = tile->height + pz * 129 + px;
  f32 dy1 = h[0] * (1 - dx) * (1 - dz), dy2 = h[1] * dx * (1 - dz);
  f32 dy3 = h[129] * (1 - dx) * dz, dy4 = h[130] * dx * dz;
  *out_y = dy1 + dy2 + dy3 + dy4;
  return true;
}

static b32 flyff_world_land_height(f32 x, f32 z, f32 *out_y) {
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); n++)
    if (flyff_tile_land_height(&ff_world_tiles[n], x, z, out_y)) return true;
  return false;
}

// CWorld::ClipX and ClipZ: a moving mover stays WLD_EXTRA_WIDTH 10 m inside the world's edges (World.h:34,
// 761-782). axis 0 is x, 2 is our z, the native z negated.
static f32 flyff_world_clip(u32 axis, f32 v) {
  f32 native = axis ? -v : v, top = ff_world_extent[axis != 0] - 10.0f;
  if (native < 10.0f) native = 10.0f;
  else if (native > top) native = top;
  return axis ? -native : native;
}

// Both GetHeightAttribute paths multiply by a float reciprocal before truncating (World.cpp:1722-1734, 1745-1761).
static u32 flyff_world_attribute(f32 x, f32 z) {
  f32 inv_mpu = 1.0f / ff_world_mpu;
  f32 col = x * inv_mpu, row = -z * inv_mpu;
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); n++) {
    const FlyffTile *tile = &ff_world_tiles[n];
    i32 left = tile->x * 128, top = tile->z * 128;
    if (!(col >= left && col < left + 128 && row >= top && row < top + 128))
      continue;
    return tile->flags ? tile->flags[((i32)row - top) * 129 + ((i32)col - left)] : 0;
  }
  return 3; // NOMOVE outside the prepared window
}

// the land owning native cell (gx, gz); its 129-vertex rows hold all four corners, so the cell reads every corner,
// shared borders included, from that one land as GetLandTri2's single pLand does (World.cpp:1192-1212, 1313-1328)
static const FlyffTile *flyff_world_land(i32 gx, i32 gz) {
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); n++) {
    const FlyffTile *tile = &ff_world_tiles[n];
    i32 i = gx - tile->x * 128, j = gz - tile->z * 128;
    if (i >= 0 && i < 128 && j >= 0 && j < 128) return tile;
  }
  return NULL;
}

// GetWaterHeight(vPos) over the integer position (World.h:466; World.cpp:1763-1775; lod.cpp:1652-1655): the land's
// byWaterTexture for its 8-cell patch is WTYPE_CLOUD (landscape.h:41)
static b32 flyff_world_cloud(f32 x, f32 z) {
  i32 gx = (i32)x / (i32)ff_world_mpu, gz = (i32)-z / (i32)ff_world_mpu;
  const FlyffTile *tile = flyff_world_land(gx, gz);
  return tile && tile->water_texture && tile->water_texture[(gz % 128 / 8) * 16 + gx % 128 / 8] == 1;
}

static v3 flyff_tile_vertex(const FlyffTile *land, i32 i, i32 j) {
  f32 h = land->height[(j - land->z * 128) * 129 + i - land->x * 128];
  return (v3){(f32)(i * ff_world_mpu), h, (f32)(j * ff_world_mpu)};
}

// GetLandTri and GetLandTri2 put the face under the point first (World.cpp:1192-1246, 1313-1349).
static void flyff_tile_face(const FlyffTile *land, f32 u, f32 v, b32 second, v3 *a, v3 *b, v3 *c) {
  static const u8 order[4][6][2] = {{{0, 0}, {1, 1}, {1, 0}, {0, 0}, {0, 1}, {1, 1}},
                                    {{0, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 1}, {1, 0}},
                                    {{0, 0}, {0, 1}, {1, 0}, {1, 0}, {0, 1}, {1, 1}},
                                    {{1, 0}, {0, 1}, {1, 1}, {0, 0}, {0, 1}, {1, 0}}};
  i32 gx = (i32)u, gz = (i32)v;
  f32 fx = u - gx, fz = v - gz;
  u32 odd = (u32)(gx + gz) & 1u;
  const u8 (*o)[2] = order[odd * 2 + (odd ? !(fx + fz < 1.0f) : !(fx > fz))] + (second ? 3 : 0);
  *a = flyff_tile_vertex(land, gx + o[0][0], gz + o[0][1]);
  *b = flyff_tile_vertex(land, gx + o[1][0], gz + o[1][1]);
  *c = flyff_tile_vertex(land, gx + o[2][0], gz + o[2][1]);
}

static b32 flyff_world_cell_tris(f32 x, f32 z, v3 *tri) {
  f32 u = x / ff_world_mpu, v = z / ff_world_mpu;
  if (!(u >= 0 && v >= 0)) return false;
  const FlyffTile *land = flyff_world_land((i32)u, (i32)v);
  if (!land) return false;
  flyff_tile_face(land, u, v, false, tri, tri + 1, tri + 2);
  flyff_tile_face(land, u, v, true, tri + 3, tri + 4, tri + 5);
  return true;
}

// IsTouchRayTri: front faces only, distance in units of dir (xUtil3D.cpp:230-279)
static b32 flyff_world_ray_tri(const v3 *t, v3 origin, v3 dir, f32 *dist) {
  v3 e1 = v3_sub(t[1], t[0]), e2 = v3_sub(t[2], t[0]);
  v3 pv = v3_cross(dir, e2);
  f32 det = v3_dot(e1, pv);
  if (det < 0.0001f) return false;
  v3 tv = v3_sub(origin, t[0]);
  f32 u = v3_dot(tv, pv);
  if (u < 0 || u > det) return false;
  v3 qv = v3_cross(tv, e1);
  f32 v = v3_dot(dir, qv);
  if (v < 0 || u + v > det) return false;
  *dist = v3_dot(e2, qv) * (1.0f / det);
  return true;
}

// The terrain half of CWorld::ProcessUnderCollision in both branches
// (WorldIntersect.cpp:1183-1221, 1332-1379): under a face whose normal is
// within 112 degrees of straight down (tilted past about 68 degrees), the feet move along the 0.2 m down vector
// projected onto the face, stopped at the first neighbouring face in that direction. x and z are ours; the grid and the
// result's z are negated to and from native.
static b32 flyff_world_land_slide(f32 x, f32 z, v3 *out) {
  v3 tris[54];
  if (!flyff_world_cell_tris(x, -z, tris)) return false;
  v3 n = v3_normalize(v3_cross(v3_sub(tris[1], tris[0]), v3_sub(tris[2], tris[0])));
  if (!(v3_dot(n, (v3){0, -1, 0}) > -0.37864f)) return false;
  f32 dist = 0;
  flyff_world_ray_tri(tris, (v3){x, 0, -z}, (v3){0, -1.5f, 0}, &dist);
  v3 at = {x, dist * -1.5f, -z}, down = {0, -0.2f, 0}, inv = v3_scale(n, -1);
  v3 slide = v3_sub(down, v3_scale(inv, v3_dot(down, inv)));
  static const i8 cells[9][2] = {{0, 0}, {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
  u32 count = 0;
  for (u32 c = 0; c < 9; c++)
    if (flyff_world_cell_tris(x + cells[c][0] * ff_world_mpu, -z + cells[c][1] * ff_world_mpu, tris + count))
      count += 6;
  f32 scale = 1;
  for (u32 t = 0; t < count; t += 3) {
    if (flyff_world_ray_tri(tris + t, at, slide, &dist) && dist >= 0) {
      scale = dist;
      break;
    }
  }
  v3 p = v3_add(at, v3_scale(slide, scale));
  *out = (v3){p.x, p.y, -p.z};
  return true;
}

static v3 flyff_world_spawn(void) {
  return ff_world_start;
}

static void flyff_world_init(EcsWorld *w, Allocator *a, FlyffWorldState *s) {
  UNUSED(w);
  *s = (FlyffWorldState){.allocator = a};
  for (u32 i = 0; i < ARRAY_SIZE(ff_world_tiles); i++) {
    const FlyffTile *tile = &ff_world_tiles[i];
    FlyffTileSlot *slot = &s->slots[(tile->z % 3) * 3 + tile->x % 3];
    if (slot->capacity < tile->count)
      slot->capacity = tile->count;
  }
  for (u32 i = 0; i < ARRAY_SIZE(s->slots); i++) {
    FlyffTileSlot *slot = &s->slots[i];
    if (slot->capacity) {
      slot->objects = ALLOC_ARRAY(a, FfModelInstance, slot->capacity);
      slot->pending = ALLOC_ARRAY(a, u32, slot->capacity);
    }
  }
}

static void flyff_tile_leave(EcsWorld *w, AssetSystem *assets, FlyffTileSlot *slot) {
  if (!slot->tile)
    return;
  for (u32 i = 0; i < slot->spawned; i++)
    ff_model_release(w, assets, &slot->objects[i]);
  ff_model_release(w, assets, &slot->ground);
  slot->tile = NULL;
  slot->spawned = 0;
  slot->pending_head = slot->pending_count = 0;
}

// CMover::SetIndex (Mover.cpp L8910-8911) clears m_dwMotion to -1 and then plays MTI_STAND, so a
// DYO mover that stores no motion stands in its own MTI_STAND loop.
static i32 flyff_tile_play(EcsWorld *w, AssetSystem *assets, FfModelInstance *object, const FlyffPlacement *p) {
  if (p->type_id != FF_OT_MOVER || p->motion != 0xffffffffu) return ff_model_motion_id(w, assets, object, p->motion);
  i32 result = ff_model_play(w, assets, object, "MTI_STAND", true, false);
  if (result == 1) ff_model_speed(w, object, 1.0f);
  return result;
}

static void flyff_tile_motion(EcsWorld *w, AssetSystem *assets, FlyffTileSlot *slot, u32 j) {
  if (flyff_tile_play(w, assets, &slot->objects[j], &slot->tile->placements[j]) == 0) {
    slot->pending[(slot->pending_head + slot->pending_count) % slot->capacity] = j;
    slot->pending_count++;
  }
}

static void flyff_world_update(EcsWorld *w, AssetSystem *assets, FlyffWorldState *s, v3 focus) {
  f32 span = 128 * ff_world_mpu;
  f32 x = m_floorf(focus.x / span), z = m_floorf(-focus.z / span);
  for (u32 i = 0; i < ARRAY_SIZE(s->slots); i++) {
    FlyffTileSlot *slot = &s->slots[i];
    if (slot->tile && !(m_absf(slot->tile->x - x) <= 1 && m_absf(slot->tile->z - z) <= 1))
      flyff_tile_leave(w, assets, slot);
    for (u32 n = 0, count = slot->pending_count; n < count && n < 8; ++n) {
      u32 j = slot->pending[slot->pending_head];
      slot->pending_head = (slot->pending_head + 1) % slot->capacity;
      slot->pending_count--;
      flyff_tile_motion(w, assets, slot, j);
    }
  }
  for (u32 i = 0; i < ARRAY_SIZE(ff_world_tiles); i++) {
    const FlyffTile *tile = &ff_world_tiles[i];
    if (!(m_absf(tile->x - x) <= 1 && m_absf(tile->z - z) <= 1))
      continue;
    FlyffTileSlot *slot = &s->slots[(tile->z % 3) * 3 + tile->x % 3];
    if (slot->tile)
      continue;
    slot->tile = tile;
    slot->ground = (FfModelInstance){0};
    ff_model_spawn_asset(w, assets, tile->ground_key,
                         (Transform){.rotation = quat_identity(), .scale = V3_ONE}, &slot->ground);
  }
  u32 budget = 32;
  for (u32 ring = 0; ring < 2 && budget; ring++) {
    for (u32 i = 0; i < ARRAY_SIZE(s->slots) && budget; i++) {
      FlyffTileSlot *slot = &s->slots[i];
      if (!slot->tile || ((slot->tile->x != x || slot->tile->z != z) != ring))
        continue;
      while (slot->spawned < slot->tile->count && budget) {
        u32 j = slot->spawned++;
        const FlyffPlacement *p = &slot->tile->placements[j];
        slot->objects[j] = (FfModelInstance){0};
        if (ff_model_spawn_binding(w, assets, p->type_id, p->index, -1, p->transform, &slot->objects[j])
            && p->has_motion)
          flyff_tile_motion(w, assets, slot, j);
        budget--;
      }
    }
  }
}

static void flyff_world_destroy(EcsWorld *w, AssetSystem *assets, FlyffWorldState *s) {
  for (u32 i = 0; i < ARRAY_SIZE(s->slots); i++) {
    FlyffTileSlot *slot = &s->slots[i];
    flyff_tile_leave(w, assets, slot);
    if (slot->objects) {
      ALLOC_FREE(s->allocator, slot->pending);
      ALLOC_FREE(s->allocator, slot->objects);
    }
  }
  *s = (FlyffWorldState){0};
}

#endif
