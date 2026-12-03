#ifndef FLYFF_WORLD_H
#define FLYFF_WORLD_H

typedef struct FlyffPlacement {
  u32 type_id, index;
  Transform transform;
  b32 has_motion;
  u32 motion;
} FlyffPlacement;

typedef struct FlyffTile {
  i32 x, z;
  CString ground_key;
  const f32 *height;
  const FlyffPlacement *placements;
  u32 count;
  const u8 *flags;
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

// CWorld::GetHeightAttribute reads the vertex at the truncated cell (World.cpp:1717-1734, lod.cpp:1633-1648);
// outside the prepared window counts as NOMOVE so the mover stays on loaded ground
static u32 flyff_world_attribute(f32 x, f32 z) {
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); n++) {
    const FlyffTile *tile = &ff_world_tiles[n];
    f32 u = x / ff_world_mpu - tile->x * 128;
    f32 v = -z / ff_world_mpu - tile->z * 128;
    if (!(u >= 0 && u < 128 && v >= 0 && v < 128))
      continue;
    return tile->flags ? tile->flags[(u32)v * 129 + (u32)u] : 0;
  }
  return 3;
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
