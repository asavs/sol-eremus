#ifndef FLYFF_NAVIGATION_H
#define FLYFF_NAVIGATION_H

#include "lib/hzmath.h"

static b32 ff_nav_finite(v3 p) {
  return m_isfinitef(p.x) && m_isfinitef(p.y) && m_isfinitef(p.z);
}

static f64 ff_nav_crossing(f64 p, f64 d, i32 cell) {
  return d == 0 ? DBL_MAX : (cell + (d > 0) - p) / d;
}

typedef struct { f32 distance; v3 normal, point; } FfSurfaceHit;

// World.h:726-750 excludes the last vertex row/column, not the last metre.
static const FlyffTile *ff_pick_land(const FlyffWorldState *field, u32 slots, f32 x, f32 z) {
  f32 inv = 1.0f / ff_world_mpu;
  if (!(x >= 0 && x * inv < ff_world_extent[0] / ff_world_mpu - 1 &&
        z <= 0 && -z * inv < ff_world_extent[1] / ff_world_mpu - 1)) return NULL;
  f32 span = 128 * ff_world_mpu;
  i32 i = (i32)(x / span), j = (i32)(-z / span);
  for (u32 k = 0; k < ARRAY_SIZE(field->slots); ++k) {
    const FlyffTile *tile = field->slots[k].tile;
    if ((slots & (1u << k)) && tile && tile->height && tile->x == i && tile->z == j) return tile;
  }
  return NULL;
}

// The marker takes GetLandTri at the winning point, not the marching triangle (World3D.cpp:2446-2453).
static b32 flyff_pick_land_normal(const FlyffWorldState *field, v3 point, v3 *normal) {
  const FlyffTile *tile = ff_pick_land(field, ~0u, point.x, point.z);
  if (!tile) return false;
  v3 a, b, c;
  flyff_tile_face(tile, point.x / ff_world_mpu, -point.z / ff_world_mpu, false, &a, &b, &c);
  v3 n = v3_normalize(v3_cross(v3_sub(b, a), v3_sub(c, a)));
  *normal = (v3){n.x, n.y, -n.z};
  return true;
}

static v3 ff_pick_land_vertex(const FlyffWorldState *field, f32 x, f32 z) {
  const FlyffTile *tile = ff_pick_land(field, ~0u, x, z);
  v3 p = {x, 0, z};
  if (tile) flyff_tile_land_height(tile, x, z, &p.y);
  return p;
}

// World3D.cpp:2332-2422: half-far limits march centres; intersections compare unnormalised step parameters to full far.
static b32 flyff_ground_click(const FlyffWorldState *field, u32 visible_slots, v3 origin, v3 pick_ray,
                              f32 far_plane, FfSurfaceHit *hit) {
  if (!field || !visible_slots || !hit || !ff_nav_finite(origin) || !ff_nav_finite(pick_ray) ||
      !m_isfinitef(far_plane) || far_plane <= 0) return false;
  v3 step = v3_scale(pick_ray, 2.0f * ff_world_mpu), cur = origin;
  f32 length = v3_length(step), best = far_plane;
  if (!(length > 0.000001f && m_isfinitef(length))) return false;
  do {
    v3 prev = cur;
    cur = v3_add(cur, step);
    if (prev.x == cur.x && prev.y == cur.y && prev.z == cur.z) break;
    if (!ff_pick_land(field, visible_slots, cur.x, cur.z)) continue;
    for (i32 dz = -ff_world_mpu; dz <= ff_world_mpu; dz += ff_world_mpu) {
      for (i32 dx = -ff_world_mpu; dx <= ff_world_mpu; dx += ff_world_mpu) {
        f32 x = (i32)(cur.x - dx), z = -(i32)(-cur.z - dz);
        v3 a = ff_pick_land_vertex(field, x, z), b = ff_pick_land_vertex(field, x + ff_world_mpu, z);
        v3 c = ff_pick_land_vertex(field, x, z - ff_world_mpu), d = ff_pick_land_vertex(field, b.x, c.z);
        f32 t = ray_triangle_dist(origin, step, a, b, c);
        if (t < 0) {
          a = b; b = d;
          t = ray_triangle_dist(origin, step, a, b, c);
        }
        if (!(t >= 0 && t < best)) continue;
        if (v3_dot(v3_cross(v3_sub(b, a), v3_sub(c, a)), step) > 0) break;
        best = t;
      }
    }
  } while (v3_distance(origin, cur) < far_plane * 0.5f);
  if (best == far_plane) return false;
  v3 point = ray_at(origin, step, best);
  *hit = (FfSurfaceHit){v3_distance(origin, point), V3_UP, point};
  flyff_pick_land_normal(field, point, &hit->normal);
  return true;
}

static b32 ff_nav_has_tile(i32 x, i32 z) {
  for (u32 k = 0; k < ARRAY_SIZE(ff_world_tiles); k++)
    if (ff_world_tiles[k].x == x && ff_world_tiles[k].z == z) return true;
  return false;
}

static b32 flyff_ground_step(v3 *from, v3 destination, f32 max_step) {
  if (!from || !ff_nav_finite(*from) || !ff_nav_finite(destination) ||
      !m_isfinitef(max_step) || max_step <= 0) return false;
  f32 initial_y;
  if (!flyff_world_height(from->x, from->z, &initial_y)) return false;
  f64 vx = (f64)destination.x - from->x, vz = (f64)destination.z - from->z;
  f64 distance = m_sqrt(vx*vx + vz*vz);
  if (distance == 0) return false;
  f64 limit = m_min(1, max_step / distance), span = ff_world_mpu * 128;
  f64 x = from->x / span, z = -from->z / span, dx = vx / span, dz = -vz / span;
  i32 i = (i32)m_floor(x), j = (i32)m_floor(z);
  b32 blocked = false;
  if (!ff_nav_has_tile(i, j)) return false;
  while (true) {
    f64 tx = ff_nav_crossing(x, dx, i), tz = ff_nav_crossing(z, dz, j);
    f64 crossing = m_min(tx, tz);
    if (crossing > limit) break;
    i32 ni = i + (tx <= tz ? (dx > 0 ? 1 : -1) : 0);
    i32 nj = j + (tz <= tx ? (dz > 0 ? 1 : -1) : 0);
    if (!ff_nav_has_tile(ni, nj) ||
        (tx == tz && !ff_nav_has_tile(ni, j) && !ff_nav_has_tile(i, nj))) {
      limit = crossing;
      blocked = true;
      break;
    }
    i = ni;
    j = nj;
  }
  f64 lo = 0, hi = limit;
  v3 result = *from;
  for (u32 n = 0; n < 56; n++) {
    f64 t = n == 0 ? hi : (lo + hi) * 0.5;
    v3 p = {(f32)(from->x + vx*t), 0, (f32)(from->z + vz*t)};
    b32 escaped = blocked && ((m_floor(p.x / span) - i)*dx > 0 ||
                              (m_floor(-p.z / span) - j)*dz > 0);
    if (!escaped && flyff_world_height(p.x, p.z, &p.y)) {
      result = p;
      if (n == 0 || t == lo) break;
      lo = t;
    } else {
      if (n != 0 && t == hi) break;
      hi = t;
    }
  }
  if (result.x == from->x && result.z == from->z) return false;
  *from = result;
  return true;
}

#endif
