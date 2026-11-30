// Hearthvale beyond the street: the forest from the tree zones, the lake and streams as water, the outlying houses, the trainers' yard and the mine

#define MV_TREE_CELL 8.0f
#define MV_TREE_SCALE 0.25f // the zone densities count small trees; ours are 25 m giants

typedef struct MvTreeSpot {
  f32 x, z, yaw, scale;
  u32 variant;
} MvTreeSpot;




// boxes (x0, x1, z0, z1) no tree stands in: the inn, the smithy and its yard, the outlying houses, the mine mouth and the lane that leads to it, the graveyard
hz_global const f32 mv_keep_out[][4] = {
  {6.0f, 80.0f, -28.0f, 28.0f}, {-52.0f, -6.0f, -26.0f, 16.0f}, {108.0f, 138.0f, -96.0f, -60.0f}, {145.0f, 172.0f, -92.0f, -60.0f}, {-66.0f, -22.0f, 262.0f, 312.0f}, {-60.0f, -36.0f, 170.0f, 262.0f},
  {MV_GRAVEYARD_X - 10.0f, MV_GRAVEYARD_X + 10.0f, MV_GRAVEYARD_Z - 10.0f, MV_GRAVEYARD_Z + 10.0f},
};
#define MV_KEEP_OUT_COUNT (sizeof(mv_keep_out) / sizeof(mv_keep_out[0]))

// trees per 100 m2 here: a clear zone wins, then the densest specific zone, then the default woodland (the last row)
hz_internal f32 mv_tree_density(f32 x, f32 z) {
  f32 best = -1.0f;
  for (u32 i = 0; i + 1 < MV_TREE_ZONE_COUNT; i++) {
    const MvTreeZoneRow *row = &mv_tree_zones[i];
    if (mv_poly_sd(mv_tree_zone_points + row->first * 2, row->count, x, z) >= 0.0f)
      continue;
    if (row->clear)
      return row->density;
    best = m_maxf(best, row->density);
  }
  return best >= 0.0f ? best : mv_tree_zones[MV_TREE_ZONE_COUNT - 1].density;
}

hz_internal b32 mv_tree_blocked(f32 x, f32 z) {
  if (mv_road_dist(x, z) < 7.0f)
    return true;
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const MvWaterRow *row = &mv_waters[w];
    if (mv_poly_sd(mv_water_points + row->first * 2, row->count, x, z) < 9.0f)
      return true;
  }
  for (u32 s = 0; s < MV_STREAM_COUNT; s++) {
    const MvStreamRow *row = &mv_streams[s];
    if (mv_polyline_dist(mv_stream_points + row->first * 2, row->count, x, z, row->width * 0.5f + 6.0f) < row->width * 0.5f + 6.0f)
      return true;
  }
  for (u32 i = 0; i < MV_KEEP_OUT_COUNT; i++)
    if (x > mv_keep_out[i][0] && x < mv_keep_out[i][1] && z > mv_keep_out[i][2] && z < mv_keep_out[i][3])
      return true;
  for (u32 i = 0; i < MV_VILLAGE_COUNT; i++)
    if (x > mv_village[i].x0 - 8.0f && x < mv_village[i].x1 + 8.0f && z > mv_village[i].z0 - 8.0f && z < mv_village[i].z1 + 8.0f)
      return true;
  return false;
}

// the same forest in every world: a jittered grid thinned by the zone densities, plus the giants along the street
hz_internal u32 mv_tree_spots(MvTreeSpot *out) {
  u32 n = 0, cells = (u32)(2.0f * MV_PLAY_HALF / MV_TREE_CELL);
  for (u32 cz = 0; cz < cells && n < MV_TREE_MAX; cz++) {
    for (u32 cx = 0; cx < cells && n < MV_TREE_MAX; cx++) {
      f32 u, v, w;
      mv_hash_pos(cz * 256u + cx + 1000u, &u, &v, &w);
      f32 x = -MV_PLAY_HALF + ((f32)cx + u) * MV_TREE_CELL, z = -MV_PLAY_HALF + ((f32)cz + v) * MV_TREE_CELL;
      if (w >= mv_tree_density(x, z) * (MV_TREE_CELL * MV_TREE_CELL / 100.0f) * MV_TREE_SCALE || mv_tree_blocked(x, z))
        continue;
      u32 h = cz * 256u + cx;
      out[n++] = (MvTreeSpot){.x = x, .z = z, .yaw = u * 6.2831853f, .scale = 0.85f + 0.02f * m_roundf(20.0f * v), .variant = (h * 2654435761u) >> 30}; // 21 sizes: a size's trees share one camera mesh
    }
  }
  for (u32 i = 0; i < MV_HERO_COUNT && n < MV_TREE_MAX; i++)
    out[n++] = (MvTreeSpot){.x = mv_hero_trees[i][0], .z = mv_hero_trees[i][1], .yaw = (f32)i, .scale = 1.01f, .variant = (u32)mv_hero_trees[i][2]}; // one of the 21 sizes
  return n;
}

#include "mv_trunk_mesh.h"

// static bodies spawned as one block
hz_internal void mv_bodies_spawn(EcsWorld *w, ColliderBody *bodies, u32 n) {
  if (!n)
    return;
  StaticBody tag = {0};
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  EcsSpawnColumn *cols = ALLOC_ARRAY(&ta.allocator, EcsSpawnColumn, 2);
  cols[0] = (EcsSpawnColumn){.component = ecs_component_ensure(w, sizeof(ColliderBody), _Alignof(ColliderBody), "ColliderBody"), .data = bodies};
  cols[1] = (EcsSpawnColumn){.component = ecs_component_ensure(w, sizeof(StaticBody), _Alignof(StaticBody), "StaticBody"), .data = &tag, .constant = true};
  ecs_spawn_block(w, &(EcsSpawnBlockDesc){.count = n, .columns = cols, .column_count = 2});
  tctx_temp_allocator_end(ta);
}

#define MV_TREE_SIZES 21u // mv_tree_spots' scales: 0.85 + 0.02 k

// both worlds: every oak's trunk and roots as the walkers meet them, the drawn mesh below head height, one cooked mesh per variant and size
hz_internal void mv_tree_bodies(EcsWorld *w, const MvTerrain *t, Allocator *alloc) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  const PhysicsMeshBlob **cooked = ALLOC_ARRAY(&ta.allocator, const PhysicsMeshBlob *, MV_TREE_VARIANTS * MV_TREE_SIZES);
  MvTreeSpot *spots = ALLOC_ARRAY(&ta.allocator, MvTreeSpot, MV_TREE_MAX);
  u32 n = mv_tree_spots(spots);
  ColliderBody *bodies = ALLOC_ARRAY(&ta.allocator, ColliderBody, n + 1u);
  u32 *idx = ALLOC_ARRAY(&ta.allocator, u32, ARRAY_SIZE(mv_trunk_idx));
  v3 *pos = ALLOC_ARRAY(&ta.allocator, v3, ARRAY_SIZE(mv_trunk_verts));
  for (u32 i = 0; i < n; i++) {
    const MvTreeSpot *sp = &spots[i];
    u32 size = (u32)m_clampf(m_roundf((sp->scale - 0.85f) / 0.02f), 0.0f, (f32)(MV_TREE_SIZES - 1u));
    u32 key = sp->variant * MV_TREE_SIZES + size;
    if (!cooked[key]) {
      u32 v0 = mv_trunk_vstart[sp->variant], vn = mv_trunk_vstart[sp->variant + 1u] - v0;
      u32 i0 = mv_trunk_istart[sp->variant], in = mv_trunk_istart[sp->variant + 1u] - i0;
      for (u32 k = 0; k < vn; k++)
        pos[k] = v3_scale(mv_trunk_verts[v0 + k], sp->scale);
      for (u32 k = 0; k < in; k++)
        idx[k] = mv_trunk_idx[i0 + k];
      cooked[key] = physics_mesh_cook(pos, vn, idx, in / 3u, false, alloc);
    }
    bodies[i] = (ColliderBody){.collider = collider_mesh(cooked[key]), .pos = {sp->x, mv_terrain_y(t, sp->x, sp->z) - 0.15f, sp->z}, .rot = quat_axis_angle(V3_UP, sp->yaw), .scale = 1.0f};
  }
  mv_bodies_spawn(w, bodies, n);
  tctx_temp_allocator_end(ta);
}

// ---------------------------------------------------------------- water

typedef struct MvLake {
  const MvTerrain *t;
  u32 water;
  f32 x0, z0, sx, sz;
} MvLake;

// the lake's rectangle (u runs south, v east: the sheet's normals face up); it runs on under the bank so the terrain draws the shoreline
hz_internal v3 mv_lake_at(f32 u, f32 v, void *ctx) {
  const MvLake *l = ctx;
  f32 x = l->x0 + v * l->sx, z = l->z0 + u * l->sz;
  const MvWaterRow *row = &mv_waters[l->water];
  f32 sd = mv_poly_sd(mv_water_points + row->first * 2, row->count, x, z);
  return (v3){x, l->t->water_y[l->water] - (sd > 7.0f ? 8.0f : 0.0f), z};
}

// signed metres to the lake's edge, negative on open water: the shader's shore band
hz_internal f32 mv_lake_shore(f32 u, f32 v, void *ctx) {
  const MvLake *l = ctx;
  const MvWaterRow *row = &mv_waters[l->water];
  return mv_poly_sd(mv_water_points + row->first * 2, row->count, l->x0 + v * l->sx, l->z0 + u * l->sz);
}

#define MV_RIVER_EXTEND 14.0f // the ribbon runs on into the lake or pond at each end, under the surface

typedef struct MvRiver {
  const MvTerrain *t;
  const f32 *pts;
  u32 n;
  f32 half, len;
} MvRiver;

hz_internal f32 mv_river_length(const f32 *pts, u32 n) {
  f32 len = 0.0f;
  for (u32 i = 0; i + 1 < n; i++) {
    f32 dx = pts[i * 2 + 2] - pts[i * 2], dz = pts[i * 2 + 3] - pts[i * 2 + 1];
    len += m_sqrtf(dx * dx + dz * dz);
  }
  return len;
}

// u runs along the stream, v across it; the surface sits a hand above the carved bed
hz_internal v3 mv_river_at(f32 u, f32 v, void *ctx) {
  const MvRiver *r = ctx;
  f32 s = u * (r->len + 2.0f * MV_RIVER_EXTEND) - MV_RIVER_EXTEND;
  u32 i = 0;
  f32 dx = 0.0f, dz = 1.0f, seg = 1.0f;
  for (; i + 1 < r->n; i++) {
    dx = r->pts[i * 2 + 2] - r->pts[i * 2];
    dz = r->pts[i * 2 + 3] - r->pts[i * 2 + 1];
    seg = m_sqrtf(dx * dx + dz * dz);
    if (s <= seg || i + 2 == r->n)
      break;
    s -= seg;
  }
  f32 k = s / m_maxf(seg, 1.0e-3f);
  f32 px = r->pts[i * 2] + dx * k, pz = r->pts[i * 2 + 1] + dz * k;
  f32 side = (0.5f - v) * 2.0f * r->half / m_maxf(seg, 1.0e-3f);
  return (v3){px - dz * side, mv_terrain_y(r->t, px, pz) + MV_STREAM_DEPTH_M, pz + dx * side};
}

// the stream's banks are its two edges: 0 there, -half on the centre line
hz_internal f32 mv_river_shore(f32 u, f32 v, void *ctx) {
  const MvRiver *r = ctx;
  (void)u;
  return -r->half * (1.0f - m_absf(2.0f * v - 1.0f));
}

typedef f32 (*MvShoreFn)(f32 u, f32 v, void *ctx);

// one upward-facing layer over surface(u, v), uv.x the signed distance to the shore: the water material shades a single top face
hz_internal void mv_water_grid(MeshBuilder *mb, PgSheetFn surface, MvShoreFn shore, void *ctx, u32 su, u32 sv) {
  PgMesh *m = mesh_builder_slot_mesh(mb, MV_SLOT_WATER);
  u32 w = su + 1u, base = m->pos.len;
  TempAllocator ta = tctx_temp_allocator_begin(m->arena);
  v3 *pts = ALLOC_ARRAY(&ta.allocator, v3, w * (sv + 1u));
  for (u32 j = 0; j <= sv; j++)
    for (u32 i = 0; i <= su; i++)
      pts[j * w + i] = surface((f32)i / (f32)su, (f32)j / (f32)sv, ctx);
  for (u32 j = 0; j <= sv; j++)
    for (u32 i = 0; i <= su; i++) {
      v3 du = v3_sub(pts[j * w + (i < su ? i + 1u : i)], pts[j * w + (i > 0 ? i - 1u : 0)]);
      v3 dv = v3_sub(pts[(j < sv ? j + 1u : j) * w + i], pts[(j > 0 ? j - 1u : 0) * w + i]);
      v3 n = v3_cross(du, dv);
      pg_mesh_push_vertex(m, pts[j * w + i], v3_lengthsq(n) > 0.0f ? v3_normalize(n) : V3_UP, (v2){shore((f32)i / (f32)su, (f32)j / (f32)sv, ctx), 0.0f});
    }
  for (u32 j = 0; j < sv; j++)
    for (u32 i = 0; i < su; i++) {
      u32 a = base + j * w + i, b = a + 1u, c = a + w, e = c + 1u;
      pg_mesh_push_tri(m, a, b, e);
      pg_mesh_push_tri(m, a, e, c);
    }
  tctx_temp_allocator_end(ta);
  pg_mesh_push_chart(m, base);
}

// 0 on the water and its wet edge, 1 on dry ground: where grass may grow
hz_internal f32 mv_dry_factor(const MvTerrain *t, f32 x, f32 z) {
  f32 dry = 1.0f;
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    if (x < t->water_box[w][0] || x > t->water_box[w][1] || z < t->water_box[w][2] || z > t->water_box[w][3])
      continue;
    const MvWaterRow *row = &mv_waters[w];
    dry = m_minf(dry, m_smoothstepf(1.4f, 2.4f, mv_poly_sd(mv_water_points + row->first * 2, row->count, x, z)));
  }
  for (u32 s = 0; s < MV_STREAM_COUNT; s++) {
    const MvStreamRow *row = &mv_streams[s];
    f32 half = row->width * 0.5f;
    dry = m_minf(dry, m_smoothstepf(half, half + 2.5f, mv_polyline_dist(mv_stream_points + row->first * 2, row->count, x, z, half + 2.5f)));
  }
  return dry;
}

// a spot under a building box
hz_internal b32 mv_under_building(f32 x, f32 z) {
  for (u32 i = 0; i < MV_KEEP_OUT_COUNT; i++)
    if (x > mv_keep_out[i][0] && x < mv_keep_out[i][1] && z > mv_keep_out[i][2] && z < mv_keep_out[i][3])
      return true;
  return false;
}

// cattail clumps on the shore: a dense fan of tapering leaves around a few stalks, each topped with its brown head, along lake edges and stream banks
hz_internal void mv_reed_clump(MvBuild *b, f32 x, f32 z, u32 seed) {
  f32 y = mv_terrain_y(b->terrain, x, z) - 0.1f;
  MeshBuilderStyle leaf = mv_st(MV_SLOT_REED), head = mv_st(MV_SLOT_CATTAIL);
  for (u32 i = 0; i < 26; i++) {
    f32 u, v, w;
    mv_hash_pos(seed * 26u + i, &u, &v, &w);
    b32 stalk = i < 4u;
    f32 r = 0.55f * m_sqrtf(w), a = u * 6.2831853f, h = stalk ? 1.4f + 0.5f * v : 0.8f + 0.9f * v;
    v3 base = {x + m_cosf(a) * r, y, z + m_sinf(a) * r};
    f32 lean = stalk ? 0.06f : 0.12f + 0.3f * w; // the outer leaves splay out of the clump
    v3 tip = v3_add(base, (v3){m_cosf(a) * lean * h, h, m_sinf(a) * lean * h});
    mesh_builder_cone_between(&b->mb, &leaf, base, tip, stalk ? 0.018f : 0.04f, 3);
    if (stalk)
      mesh_builder_cylinder_between(&b->mb, &head, v3_lerp(base, tip, 0.74f), v3_lerp(base, tip, 0.92f), 0.04f, 0.04f, 6);
  }
}

// lily pads in rafts on the still water a few metres off the shore, and stones half sunk in the mud bank
hz_internal void mv_pond_dress(MvBuild *b, u32 w) {
  const MvWaterRow *row = &mv_waters[w];
  const f32 *p = mv_water_points + row->first * 2, *bx = b->terrain->water_box[w];
  f32 surf = b->terrain->water_y[w];
  MeshBuilderStyle pad = mv_st(MV_SLOT_LILY);
  u32 seed = w * 7919u + 17u;
  for (f32 z = bx[2]; z < bx[3]; z += 3.0f) {
    for (f32 x = bx[0]; x < bx[1]; x += 3.0f) {
      f32 u, v, k;
      mv_hash_pos(seed++, &u, &v, &k);
      f32 cx = x + u * 3.0f, cz = z + v * 3.0f, sd = mv_poly_sd(p, row->count, cx, cz);
      if (sd > -1.5f || sd < -7.0f || k > 0.3f || m_absf(cx) > MV_PLAY_HALF - 8.0f || m_absf(cz) > MV_PLAY_HALF - 8.0f)
        continue;
      for (u32 i = 0; i < 8; i++) {
        f32 a, c, e;
        mv_hash_pos(seed * 8u + i, &a, &c, &e);
        f32 rad = 0.22f + 0.2f * e, px = cx + (a - 0.5f) * 1.6f, pz = cz + (c - 0.5f) * 1.6f;
        if (mv_poly_sd(p, row->count, px, pz) > -1.0f)
          continue;
        mesh_builder_cylinder(&b->mb, &pad, m4_trs((v3){px, surf + 0.015f, pz}, quat_axis_angle(V3_UP, a * 6.28f), V3_ONE),
                              &(PgCylinderDesc){.radius_top = rad, .radius_bottom = rad, .height = 0.02f, .radial_segments = 12, .theta_length = 5.7f}); // the pad's notch
      }
    }
  }
  for (u32 i = 0; i < row->count; i++) {
    v2 a = {p[2 * i], p[2 * i + 1]}, c = {p[2 * ((i + 1) % row->count)], p[2 * ((i + 1) % row->count) + 1]};
    f32 len = m_sqrtf((c.x - a.x) * (c.x - a.x) + (c.y - a.y) * (c.y - a.y));
    if (len < 1.0f)
      continue;
    f32 nx = (c.y - a.y) / len, nz = -(c.x - a.x) / len;
    for (f32 d = 1.5f; d < len; d += 2.7f) {
      f32 u, v, k;
      mv_hash_pos(seed++, &u, &v, &k);
      if (k > 0.45f)
        continue;
      f32 x = a.x + (c.x - a.x) * d / len, z = a.y + (c.y - a.y) * d / len, off = 1.2f + 2.2f * v;
      if (mv_poly_sd(p, row->count, x + nx * off, z + nz * off) < 0.0f)
        off = -off; // the outward normal depends on the polygon's winding
      x += nx * off;
      z += nz * off;
      if (m_absf(x) > MV_PLAY_HALF - 8.0f || m_absf(z) > MV_PLAY_HALF - 8.0f || mv_under_building(x, z))
        continue;
      mv_deco(b, u < 0.5f ? MVP_BOULDER_A : MVP_BOULDER_B, (v3){x, mv_terrain_y(b->terrain, x, z) - 0.08f, z}, u * 12.6f, v3_scale(V3_ONE, 0.22f + 0.3f * k));
      f32 out = (off < 0.0f ? -1.0f : 1.0f) * (4.0f + 7.0f * u), mx = x + nx * out, mz = z + nz * out;
      if (k < 0.14f && !mv_under_building(mx, mz) && m_absf(mx) < MV_PLAY_HALF - 8.0f && m_absf(mz) < MV_PLAY_HALF - 8.0f) // a lone boulder out in the meadow (target 5)
        mv_deco(b, u < 0.5f ? MVP_BOULDER_B : MVP_BOULDER_A, (v3){mx, mv_terrain_y(b->terrain, mx, mz) - 0.12f, mz}, v * 12.6f, v3_scale(V3_ONE, 0.6f + 1.4f * k));
    }
  }
}

hz_internal void mv_reeds(MvBuild *b) {
  u32 seed = 1;
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const MvWaterRow *row = &mv_waters[w];
    const f32 *p = mv_water_points + row->first * 2;
    for (u32 i = 0; i < row->count; i++) {
      v2 a = {p[2 * i], p[2 * i + 1]}, c = {p[2 * ((i + 1) % row->count)], p[2 * ((i + 1) % row->count) + 1]};
      f32 len = m_sqrtf((c.x - a.x) * (c.x - a.x) + (c.y - a.y) * (c.y - a.y));
      for (f32 d = 2.0f; d < len; d += 2.6f) {
        f32 t = d / len, x = a.x + (c.x - a.x) * t, z = a.y + (c.y - a.y) * t;
        if (m_absf(x) < MV_PLAY_HALF - 8.0f && m_absf(z) < MV_PLAY_HALF - 8.0f && !mv_under_building(x, z))
          mv_reed_clump(b, x, z, seed);
        seed++;
      }
    }
    mv_pond_dress(b, w);
  }
  for (u32 s = 0; s < MV_STREAM_COUNT; s++) {
    const MvStreamRow *row = &mv_streams[s];
    const f32 *p = mv_stream_points + row->first * 2;
    for (u32 i = 0; i + 1 < row->count; i++) {
      v2 a = {p[2 * i], p[2 * i + 1]}, c = {p[2 * i + 2], p[2 * i + 3]};
      f32 len = m_sqrtf((c.x - a.x) * (c.x - a.x) + (c.y - a.y) * (c.y - a.y));
      if (len < 1.0f)
        continue;
      f32 nx = -(c.y - a.y) / len, nz = (c.x - a.x) / len, off = row->width * 0.5f + 0.4f;
      for (f32 d = 2.0f; d < len; d += 5.0f) {
        f32 t = d / len, x = a.x + (c.x - a.x) * t, z = a.y + (c.y - a.y) * t;
        f32 side = (seed & 1u) ? 1.0f : -1.0f;
        if (m_absf(x) < MV_PLAY_HALF - 8.0f && m_absf(z) < MV_PLAY_HALF - 8.0f && !mv_under_building(x + nx * off * side, z + nz * off * side))
          mv_reed_clump(b, x + nx * off * side, z + nz * off * side, seed);
        seed++;
      }
    }
  }
}

// visual world only: a sheet per lake and per stream, drawn with the engine's water material
hz_internal void mv_water_scene(MvBuild *b) {
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const f32 *bx = b->terrain->water_box[w];
    MvLake lake = {.t = b->terrain, .water = w, .x0 = m_maxf(bx[0] + MV_BANK_REACH, -MV_PLAY_HALF), .z0 = m_maxf(bx[2] + MV_BANK_REACH, -MV_PLAY_HALF)};
    lake.sx = m_minf(bx[1] - MV_BANK_REACH, MV_PLAY_HALF) - lake.x0;
    lake.sz = m_minf(bx[3] - MV_BANK_REACH, MV_PLAY_HALF) - lake.z0;
    if (lake.sx < 1.0f || lake.sz < 1.0f)
      continue;
    mv_water_grid(&b->mb, mv_lake_at, mv_lake_shore, &lake, (u32)(lake.sz / 2.0f) + 1u, (u32)(lake.sx / 2.0f) + 1u);
  }
  for (u32 s = 0; s < MV_STREAM_COUNT; s++) {
    const MvStreamRow *row = &mv_streams[s];
    MvRiver river = {.t = b->terrain, .pts = mv_stream_points + row->first * 2, .n = row->count, .half = row->width * 0.5f};
    river.len = mv_river_length(river.pts, river.n);
    mv_water_grid(&b->mb, mv_river_at, mv_river_shore, &river, (u32)((river.len + 2.0f * MV_RIVER_EXTEND) / 2.0f) + 1u, 2);
  }
  mv_reeds(b);
}

// ---------------------------------------------------------------- buildings and props

// a fence along the ground: one span per post gap, every post standing on the terrain
hz_internal void mv_fence_ground(MvBuild *b, const MvTerrain *t, f32 ax, f32 az, f32 ex, f32 ez) {
  f32 dx = ex - ax, dz = ez - az;
  u32 n = (u32)(m_sqrtf(dx * dx + dz * dz) / 2.3f) + 1u;
  v3 p0 = {ax, mv_terrain_y(t, ax, az), az};
  for (u32 i = 1; i <= n; i++) {
    f32 s = (f32)i / (f32)n, x = ax + dx * s, z = az + dz * s;
    v3 p1 = {x, mv_terrain_y(t, x, z), z};
    mv_fence(b, p0, p1);
    p0 = p1;
  }
}

hz_internal f32 mv_ground_max(const MvTerrain *t, f32 x0, f32 x1, f32 z0, f32 z1) {
  return m_maxf(m_maxf(mv_terrain_y(t, x0, z0), mv_terrain_y(t, x1, z1)), m_maxf(mv_terrain_y(t, x0, z1), mv_terrain_y(t, x1, z0)));
}

// the trainers' target: the straw dummy on its cross-foot post, its arms across the yaw
hz_internal void mv_dummy(MvBuild *b, v3 p, f32 yaw) {
  if (b->collide) {
    mv_prop_solid(b, MVP_DUMMY, p, yaw, V3_ONE);
    return;
  }
  mv_deco(b, MVP_DUMMY, p, yaw, V3_ONE);
}

// a rack of weapons leaning on a frame
hz_internal void mv_rack(MvBuild *b, v3 p, f32 yaw) {
  f32 c = m_cosf(yaw), s = m_sinf(yaw);
  mv_box(b, MV_SLOT_PROP, (v3){p.x, p.y + 0.5f, p.z}, (v3){2.0f, 0.12f, 0.5f}, yaw);
  mv_box(b, MV_SLOT_PROP, (v3){p.x, p.y + 1.1f, p.z}, (v3){2.0f, 0.12f, 0.12f}, yaw);
  for (u32 i = 0; i < 5; i++) {
    f32 o = -0.8f + (f32)i * 0.4f;
    mv_box(b, (i & 1) ? MV_SLOT_IRON : MV_SLOT_PROP, (v3){p.x + c * o, p.y + 0.9f, p.z - s * o}, (v3){0.06f, 1.0f, 0.06f}, yaw);
  }
  mv_solid(b, (v3){p.x, p.y + 0.9f, p.z}, (v3){1.0f, 0.5f, 0.25f}, yaw);
}

// the rim round the playable square: a ridge of half-sunk faceted boulders over its slope, the front row's faces just behind where the slope stops a walker
hz_internal void mv_rim(MvBuild *b) {
  u32 per_side = (u32)(2.0f * MV_PLAY_HALF / 6.0f);
  for (u32 side = 0; side < 4u; side++) {
    f32 yaw = 1.5707963f * (f32)side, c = m_cosf(yaw), s = m_sinf(yaw); // north, east, south, west
    for (u32 k = 0; k <= per_side; k++) {
      for (u32 row = 0; row < 2u; row++) { // the front row on the slope, a taller one behind it
        f32 u, v, w;
        mv_hash_pos(7000u + side * 1000u + k * 2u + row, &u, &v, &w);
        f32 rx = 4.5f + 2.5f * u, ry = (row ? 9.0f : 6.0f) + 5.0f * v, rz = 4.5f + 2.0f * w; // radii: along, up, across
        f32 ox = -MV_PLAY_HALF + ((f32)k + (row ? 0.5f : 0.0f)) * 6.0f + (v - 0.5f) * 2.0f;
        f32 front = MV_PLAY_HALF - MV_RIM_RUN + 1.9f + (row ? 4.0f : 0.0f), oz = front + rz * 0.85f;
        f32 base = mv_terrain_y(b->terrain, c * ox + s * front, -s * ox + c * front);
        quat q = quat_mul(quat_axis_angle(V3_UP, yaw + (u - 0.5f) * 0.8f), quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, -0.15f * w));
        MeshBuilderStyle st = mv_st((k + row) % 3u == 1u ? MV_TEX_STONE : MV_SLOT_ROCK);
        mesh_builder_sphere(&b->mb, &st, m4_trs((v3){c * ox + s * oz, base + ry * 0.25f, -s * ox + c * oz}, q, (v3){rx, ry, rz}), 7, 5);
      }
    }
  }
}

// the rock face over the mine: a mound of stone, a timber-framed mouth cut into it, a cart on rails
hz_internal void mv_mine(MvBuild *b, f32 x, f32 z, f32 yaw) {
  f32 y = mv_terrain_y(b->terrain, x, z), c = m_cosf(yaw), s = m_sinf(yaw);
  MeshBuilderStyle rock = mv_st(MV_SLOT_ROCK);
  // the escarpment: tall rock columns leaning back, uneven in height, depth and tilt, the mouth cut under a lintel of two of them; boulders at the foot
  for (u32 k = 0; k < 15; k++) {
    f32 u, v, w;
    mv_hash_pos(500u + k, &u, &v, &w);
    f32 width = 3.4f + 1.6f * u, ox = -19.0f + (f32)k * 2.7f + (v - 0.5f) * 1.0f;
    f32 reach = 1.0f - m_absf(ox) / 22.0f, h = 6.0f + 9.0f * reach * (0.55f + 0.45f * w);
    f32 oz = 5.6f + 2.4f * v + 2.5f * (1.0f - reach), yw = (u - 0.5f) * 0.5f;
    f32 base = m_absf(ox) < 3.4f ? 3.9f : -1.0f; // the two columns over the door start above the lintel
    f32 ch = h - base;
    quat q = quat_mul(quat_axis_angle(V3_UP, yaw + yw), quat_mul(quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, -0.14f - 0.1f * w), quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, (v - 0.5f) * 0.18f)));
    MeshBuilderStyle st = mv_st(k % 3u == 1u ? MV_TEX_STONE : MV_SLOT_ROCK);
    mesh_builder_box(&b->mb, &st, m4_trs((v3){x + c * ox + s * oz, y + base + ch * 0.5f, z - s * ox + c * oz}, q, V3_ONE), (v3){width, ch, 4.4f + 1.4f * w});
  }
  for (u32 k = 0; k < 9; k++) {
    f32 u, v, w;
    mv_hash_pos(560u + k, &u, &v, &w);
    f32 ox = -15.0f + (f32)k * 3.8f + (u - 0.5f) * 1.6f;
    if (m_absf(ox) < 3.6f)
      continue;
    mesh_builder_sphere(&b->mb, &rock, m4_trs((v3){x + c * ox + s * (3.6f + 1.6f * v), y + 0.3f, z - s * ox + c * (3.6f + 1.6f * v)}, quat_axis_angle(V3_UP, u * 6.0f), (v3){1.6f + 1.4f * w, 1.1f + 0.9f * u, 1.5f + 1.2f * v}), 8, 6);
  }
  mv_box(b, MV_SLOT_PROP, (v3){x + c * 1.7f, y + 1.7f, z - s * 1.7f}, (v3){0.5f, 3.4f, 0.5f}, yaw);
  mv_box(b, MV_SLOT_PROP, (v3){x - c * 1.7f, y + 1.7f, z + s * 1.7f}, (v3){0.5f, 3.4f, 0.5f}, yaw);
  mv_box(b, MV_SLOT_PROP, (v3){x, y + 3.5f, z}, (v3){4.2f, 0.5f, 0.6f}, yaw);
  mv_box(b, MV_SLOT_IRON, (v3){x + s * 0.9f, y + 1.7f, z + c * 0.9f}, (v3){2.9f, 3.2f, 0.2f}, yaw);
  mv_lantern(b, (v3){x + c * 2.4f, y + 3.0f, z - s * 2.4f});
  for (u32 i = 0; i < 6; i++) {
    f32 d = 1.5f + (f32)i * 1.1f;
    mv_box(b, MV_SLOT_PROP, (v3){x - s * d, y + 0.08f, z - c * d}, (v3){2.0f, 0.1f, 0.18f}, yaw);
    mv_box(b, MV_SLOT_IRON, (v3){x - s * d - c * 0.6f, y + 0.16f, z - c * d + s * 0.6f}, (v3){0.06f, 0.08f, 1.2f}, yaw);
    mv_box(b, MV_SLOT_IRON, (v3){x - s * d + c * 0.6f, y + 0.16f, z - c * d - s * 0.6f}, (v3){0.06f, 0.08f, 1.2f}, yaw);
  }
  mv_box(b, MV_SLOT_PROP, (v3){x - s * 5.0f, y + 0.75f, z - c * 5.0f}, (v3){1.4f, 0.8f, 1.0f}, yaw);
  mv_box(b, MV_SLOT_ROCK, (v3){x - s * 5.0f, y + 1.25f, z - c * 5.0f}, (v3){1.2f, 0.3f, 0.8f}, yaw);
  mv_solid(b, (v3){x - s * 5.0f, y + 0.75f, z - c * 5.0f}, (v3){0.7f, 0.5f, 0.5f}, yaw);
  mv_solid(b, (v3){x + s * 9.5f, y + 6.0f, z + c * 9.5f}, (v3){17.0f, 6.5f, 4.0f}, yaw);
}

// everything past the street that is not the forest
hz_internal void mv_world_scene(MvBuild *b) {
  const MvTerrain *t = b->terrain;
  // the skinner's house and the fisher's house on the lake's west shore
  MvHouse skinner = mv_skinner_def;
  skinner.y0 = mv_ground_max(t, skinner.x0, skinner.x1, skinner.z0, skinner.z1) + 0.25f;
  skinner.eave = skinner.y0 + 5.55f;
  if (b->collide)
    mv_house_collide(b, MVP_FARMHOUSE, skinner.x0, skinner.x1, skinner.z0, skinner.z1, skinner.door_side, 11.5f);
  else
    mv_house_flue(b, MVP_FARMHOUSE, skinner.x0, skinner.x1, skinner.z0, skinner.z1, skinner.door_side, 11.5f);
  MvHouse fisher = mv_fisher_def;
  fisher.y0 = mv_ground_max(t, fisher.x0, fisher.x1, fisher.z0, fisher.z1) + 0.25f;
  fisher.eave = fisher.y0 + 4.2f;
  if (b->collide)
    mv_house_collide(b, MVP_COTTAGE, fisher.x0, fisher.x1, fisher.z0, fisher.z1, fisher.door_side, 9.0f);
  else
    mv_house_flue(b, MVP_COTTAGE, fisher.x0, fisher.x1, fisher.z0, fisher.z1, fisher.door_side, 9.0f);
  f32 sy = skinner.y0 - 0.25f;
  for (u32 i = 0; i < 4; i++)
    mv_box(b, MV_SLOT_HAY, (v3){137.0f, sy + 0.25f + (f32)(i / 2) * 0.5f, -80.0f + (f32)(i % 2) * 1.1f}, (v3){1.0f, 0.5f, 1.0f}, 0.2f * (f32)i);
  mv_fence_ground(b, t, 136.0f, -90.0f, 136.0f, -70.0f);
  mv_barrel(b, (v3){134.2f, sy, -84.0f}, 1.0f);
  mv_barrel(b, (v3){134.4f, sy, -85.1f}, 1.0f);
  mv_lamp_post(b, (v3){122.0f, sy, -63.5f}, 1.5707963f);
  // the trainers' yard south of the smithy: fenced on three sides, dummies and a weapon rack
  f32 yy = mv_terrain_y(t, -41.0f, -1.0f);
  mv_fence_ground(b, t, -44.8f, -9.1f, -44.8f, 6.4f);
  mv_fence_ground(b, t, -44.8f, 6.4f, -37.5f, 6.4f);
  mv_fence_ground(b, t, -44.8f, -9.1f, -37.5f, -9.1f);
  mv_dummy(b, (v3){-42.0f, yy, -5.0f}, 1.5707963f + 0.4f); // facing east, toward the yard's open side
  mv_dummy(b, (v3){-42.0f, yy, 0.0f}, 1.5707963f + 0.1f);
  mv_dummy(b, (v3){-42.0f, yy, 4.0f}, 1.5707963f - 0.3f);
  mv_rack(b, (v3){-39.0f, yy, 5.2f}, 0.0f);
  // the mine on its hillside among the kobolds
  mv_mine(b, -48.0f, 287.0f, 0.5f);
  if (!b->collide)
    mv_rim(b);
  // the farm field north-west of the street: haystacks and a fence
  for (u32 i = 0; i < 9; i++) {
    f32 u, v, w;
    mv_hash_pos(900u + i, &u, &v, &w);
    mv_hay(b, (v3){-60.0f + u * 110.0f, mv_terrain_y(t, -60.0f + u * 110.0f, 60.0f + v * 40.0f), 60.0f + v * 40.0f}, w * 6.0f);
  }
  mv_house_collide(b, MVP_BARN, mv_barn_box[0], mv_barn_box[1], mv_barn_box[2], mv_barn_box[3], 4, 11.0f);
  mv_fence_ground(b, t, -68.0f, 50.0f, 55.0f, 50.0f);
  mv_fence_ground(b, t, -68.0f, 109.0f, 55.0f, 109.0f);
  if (!b->collide)
    mv_water_scene(b);
}
