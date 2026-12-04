#ifndef FLYFF_NAVIGATION_H
#define FLYFF_NAVIGATION_H

#include "lib/hzmath.h"

static b32 ff_nav_finite(v3 p) {
  return m_isfinitef(p.x) && m_isfinitef(p.y) && m_isfinitef(p.z);
}

static b32 ff_nav_slab(f64 p, f64 d, f64 *entry, f64 *exit) {
  if (d == 0) return p >= 0 && p <= 128;
  f64 a = -p / d, b = (128 - p) / d;
  *entry = m_max(*entry, m_min(a, b));
  *exit = m_min(*exit, m_max(a, b));
  return *entry <= *exit;
}

static f64 ff_nav_crossing(f64 p, f64 d, i32 cell) {
  return d == 0 ? DBL_MAX : (cell + (d > 0) - p) / d;
}

typedef struct { f32 distance; v3 normal; } FfSurfaceHit;

static b32 flyff_world_pick(v3 origin, v3 unit_ray, f32 max_t, FfSurfaceHit *hit) {
  if (!hit || !ff_nav_finite(origin) || !ff_nav_finite(unit_ray) || !m_isfinitef(max_t) || max_t < 0)
    return false;
  const f64 mpu = ff_world_mpu, dx = unit_ray.x / mpu, dz = -unit_ray.z / mpu;
  f32 best = max_t;
  b32 found = false;
  for (u32 k = 0; k < ARRAY_SIZE(ff_world_tiles); k++) {
    const FlyffTile *tile = &ff_world_tiles[k];
    f64 ox = origin.x / mpu - tile->x * 128, oz = -origin.z / mpu - tile->z * 128;
    f64 entry = 0, exit = best;
    if (!ff_nav_slab(ox, dx, &entry, &exit) || !ff_nav_slab(oz, dz, &entry, &exit)) continue;
    i32 i = (i32)m_clamp(ox + entry * dx, 0, 127);
    i32 j = (i32)m_clamp(oz + entry * dz, 0, 127);
    while (i >= 0 && i < 128 && j >= 0 && j < 128) {
      const f32 *h = &tile->height[j * 129 + i];
      f32 x = (tile->x * 128 + i) * ff_world_mpu, z = -(tile->z * 128 + j) * ff_world_mpu;
      v3 a = {x, h[0], z}, b = {x + ff_world_mpu, h[1], z};
      v3 c = {x, h[129], z - ff_world_mpu}, d = {b.x, h[130], c.z};
      b32 odd = (i + j) & 1;
      f32 t0 = ray_triangle_dist(origin, unit_ray, a, b, odd ? c : d);
      f32 t1 = ray_triangle_dist(origin, unit_ray, odd ? b : a, d, c);
      f32 t = t0 < 0 ? t1 : (t1 < 0 ? t0 : m_minf(t0, t1));
      if (t >= 0 && t <= best) {
        best = t;
        v3 e1 = t == t0 ? v3_sub(b, a) : v3_sub(d, odd ? b : a);
        v3 e2 = t == t0 ? v3_sub(odd ? c : d, a) : v3_sub(c, odd ? b : a);
        *hit = (FfSurfaceHit){t, v3_normalize(v3_cross(e1, e2))};
        found = true;
        break;
      }
      f64 tx = ff_nav_crossing(ox, dx, i), tz = ff_nav_crossing(oz, dz, j);
      if (m_min(tx, tz) >= exit) break;
      if (tx <= tz) i += dx > 0 ? 1 : -1;
      if (tz <= tx) j += dz > 0 ? 1 : -1;
    }
  }
  return found;
}

// ControlGround's click on the land: ClientPointToVector marches the visible terrain only to half the far plane on the
// client (World3D.cpp:2337-2369, 2421-2447; WndWorldControlPlayer.cpp:313-334)
static b32 flyff_ground_click(v3 origin, v3 unit_ray, f32 far_plane, FfSurfaceHit *hit) {
  return flyff_world_pick(origin, unit_ray, far_plane * 0.5f, hit);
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
