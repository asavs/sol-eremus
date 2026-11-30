// The ground: one heightmap from the coarse height grid, shared by the visual terrain, both worlds' colliders and every Y a mob or NPC stands at

#define MV_TERRACE_FLAT_M (95.0f * MV_YD) // the village terrace: Y 0 within 95 yd of the crossroads
#define MV_TERRACE_BLEND_M 60.0f
#define MV_COLLIDER_STEP 0.002f // metres a collider height step; i16 covers +-65 m about the centre
#define MV_LAYER_VIEW 4u        // the physics category of the drawn triangles (mv_view.c): only the camera's and the name plates' queries see it

hz_internal f32 mv_seg_dist(f32 px, f32 pz, f32 ax, f32 az, f32 bx, f32 bz) {
  f32 dx = bx - ax, dz = bz - az;
  f32 t = m_clampf(((px - ax) * dx + (pz - az) * dz) / m_maxf(dx * dx + dz * dz, 1.0e-4f), 0.0f, 1.0f);
  f32 ex = px - (ax + dx * t), ez = pz - (az + dz * t);
  return m_sqrtf(ex * ex + ez * ez);
}

// outlying buildings stand on levelled pads: x0, x1, z0, z1
#define MV_PAD_COUNT 2u
hz_global const f32 mv_pads[MV_PAD_COUNT][4] = {{112.3f, 134.6f, -90.7f, -64.8f}, {147.5f, 167.5f, -87.0f, -63.8f}};
#define MV_PAD_BLEND_M 9.0f

typedef struct MvTerrain {
  f32 *heights; // [res * res]: row z, column x, world Y
  u32 res;
  f32 origin;   // world x and z of vertex (0, 0)
  f32 size;     // side, metres
  f32 min_y, max_y;
  f32 centre_y; // the collider's height zero
  f32 pad_y[MV_PAD_COUNT]; // the ground level each building pad is levelled to
  f32 water_y[MV_WATER_COUNT]; // each water body's surface
  f32 water_box[MV_WATER_COUNT][4]; // x0, x1, z0, z1 of the outline plus the bank's reach
} MvTerrain;

#define MV_BANK_REACH 45.0f
#define MV_STREAM_CARVE_M 0.9f
#define MV_STREAM_DEPTH_M 0.45f // water over the stream bed

hz_internal f32 mv_grid_at(i32 ix, i32 iz) {
  ix = ix < 0 ? 0 : ix >= MV_GRID_N ? MV_GRID_N - 1 : ix;
  iz = iz < 0 ? 0 : iz >= MV_GRID_N ? MV_GRID_N - 1 : iz;
  return mv_grid_heights[iz * MV_GRID_N + ix];
}

force_inline f32 mv_catmull(f32 a, f32 b, f32 c, f32 d, f32 t) {
  return 0.5f * ((2.0f * b) + (-a + c) * t + (2.0f * a - 5.0f * b + 4.0f * c - d) * t * t + (-a + 3.0f * b - 3.0f * c + d) * t * t * t);
}

// metres to the nearest segment of a polyline, 1e9 when none is within `reach`
hz_internal f32 mv_polyline_dist(const f32 *pts, u32 n, f32 x, f32 z, f32 reach) {
  f32 best = 1.0e9f;
  for (u32 i = 0; i + 1 < n; i++) {
    const f32 *a = pts + i * 2, *b = a + 2;
    if (x < m_minf(a[0], b[0]) - reach || x > m_maxf(a[0], b[0]) + reach || z < m_minf(a[1], b[1]) - reach || z > m_maxf(a[1], b[1]) + reach)
      continue;
    best = m_minf(best, mv_seg_dist(x, z, a[0], a[1], b[0], b[1]));
  }
  return best;
}

// metres to the outline of a closed polygon: negative inside
hz_internal f32 mv_poly_sd(const f32 *pts, u32 n, f32 x, f32 z) {
  f32 best = 1.0e9f;
  b32 in = false;
  for (u32 i = 0, j = n - 1u; i < n; j = i++) {
    const f32 *a = pts + j * 2, *b = pts + i * 2;
    best = m_minf(best, mv_seg_dist(x, z, a[0], a[1], b[0], b[1]));
    if (((b[1] > z) != (a[1] > z)) && (x < (a[0] - b[0]) * (z - b[1]) / (a[1] - b[1]) + b[0]))
      in = !in;
  }
  return in ? -best : best;
}

// the 40 m height grid, smoothed bicubically, then the flat village terrace
hz_internal f32 mv_height_ground(f32 x, f32 z) {
  f32 gx = (x + MV_GRID_HALF) / MV_GRID_CELL, gz = (z + MV_GRID_HALF) / MV_GRID_CELL;
  i32 ix = (i32)m_floorf(gx), iz = (i32)m_floorf(gz);
  f32 tx = gx - (f32)ix, tz = gz - (f32)iz;
  f32 r0 = mv_catmull(mv_grid_at(ix - 1, iz - 1), mv_grid_at(ix, iz - 1), mv_grid_at(ix + 1, iz - 1), mv_grid_at(ix + 2, iz - 1), tx);
  f32 r1 = mv_catmull(mv_grid_at(ix - 1, iz), mv_grid_at(ix, iz), mv_grid_at(ix + 1, iz), mv_grid_at(ix + 2, iz), tx);
  f32 r2 = mv_catmull(mv_grid_at(ix - 1, iz + 1), mv_grid_at(ix, iz + 1), mv_grid_at(ix + 1, iz + 1), mv_grid_at(ix + 2, iz + 1), tx);
  f32 r3 = mv_catmull(mv_grid_at(ix - 1, iz + 2), mv_grid_at(ix, iz + 2), mv_grid_at(ix + 1, iz + 2), mv_grid_at(ix + 2, iz + 2), tx);
  f32 h = mv_catmull(r0, r1, r2, r3, tz);
  f32 r = m_sqrtf(x * x + z * z);
  return h * m_smoothstepf(MV_TERRACE_FLAT_M, MV_TERRACE_FLAT_M + MV_TERRACE_BLEND_M, r);
}

// the ground with the streams cut in and every lake a bowl with a bank around it
hz_internal f32 mv_height_source(const MvTerrain *t, f32 x, f32 z) {
  f32 h = mv_height_ground(x, z);
  for (u32 p = 0; p < MV_PAD_COUNT; p++) {
    const f32 *r = mv_pads[p];
    f32 dx = m_maxf(m_maxf(r[0] - x, x - r[1]), 0.0f), dz = m_maxf(m_maxf(r[2] - z, z - r[3]), 0.0f);
    f32 w = 1.0f - m_smoothstepf(0.0f, MV_PAD_BLEND_M, m_sqrtf(dx * dx + dz * dz));
    if (w > 0.0f)
      h = m_lerpf(h, t->pad_y[p], w);
  }
  for (u32 s = 0; s < MV_STREAM_COUNT; s++) {
    const MvStreamRow *row = &mv_streams[s];
    f32 half = row->width * 0.5f;
    f32 d = mv_polyline_dist(mv_stream_points + row->first * 2, row->count, x, z, half + 4.0f);
    h -= MV_STREAM_CARVE_M * (1.0f - m_smoothstepf(half, half + 4.0f, d));
  }
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const f32 *bx = t->water_box[w];
    if (x < bx[0] || x > bx[1] || z < bx[2] || z > bx[3])
      continue;
    const MvWaterRow *row = &mv_waters[w];
    f32 sd = mv_poly_sd(mv_water_points + row->first * 2, row->count, x, z), surf = t->water_y[w];
    if (sd < 0.0f) {
      h = surf - 0.05f - row->depth * m_smoothstepf(0.0f, 12.0f, -sd);
    } else if (sd < MV_BANK_REACH) {
      f32 bank = surf + 0.4f * (1.0f - m_smoothstepf(10.0f, MV_BANK_REACH, sd));
      h = m_lerpf(surf - 0.05f, m_maxf(h, bank), m_smoothstepf(0.0f, 10.0f, sd));
    }
  }
  return h + MV_RIM_HEIGHT * m_smoothstepf(MV_PLAY_HALF - MV_RIM_RUN, MV_PLAY_HALF, m_maxf(m_absf(x), m_absf(z))); // the rim
}

// main lane, once: the heightmap, in this process's arena
hz_internal MvTerrain *mv_terrain_create(Allocator *a) {
  MvTerrain *t = ALLOC(a, MvTerrain);
  t->res = MV_HEIGHTMAP_RES;
  t->size = 2.0f * MV_PLAY_HALF;
  t->origin = -MV_PLAY_HALF;
  t->heights = ALLOC_ARRAY_NO_ZERO(a, f32, (u64)t->res * t->res);
  f32 step = t->size / (f32)(t->res - 1u);
  for (u32 p = 0; p < MV_PAD_COUNT; p++)
    t->pad_y[p] = mv_height_ground(0.5f * (mv_pads[p][0] + mv_pads[p][1]), 0.5f * (mv_pads[p][2] + mv_pads[p][3]));
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const MvWaterRow *row = &mv_waters[w];
    const f32 *p = mv_water_points + row->first * 2;
    f32 lo = 1.0e9f;
    t->water_box[w][0] = t->water_box[w][2] = 1.0e9f;
    t->water_box[w][1] = t->water_box[w][3] = -1.0e9f;
    for (u32 i = 0; i < row->count; i++) {
      lo = m_minf(lo, mv_height_ground(p[i * 2], p[i * 2 + 1]));
      t->water_box[w][0] = m_minf(t->water_box[w][0], p[i * 2] - MV_BANK_REACH);
      t->water_box[w][1] = m_maxf(t->water_box[w][1], p[i * 2] + MV_BANK_REACH);
      t->water_box[w][2] = m_minf(t->water_box[w][2], p[i * 2 + 1] - MV_BANK_REACH);
      t->water_box[w][3] = m_maxf(t->water_box[w][3], p[i * 2 + 1] + MV_BANK_REACH);
    }
    t->water_y[w] = row->surface > -900.0f ? row->surface : lo - 0.2f;
  }
  t->min_y = 1.0e30f;
  t->max_y = -1.0e30f;
  for (u32 j = 0; j < t->res; j++)
    for (u32 i = 0; i < t->res; i++) {
      f32 h = mv_height_source(t, t->origin + (f32)i * step, t->origin + (f32)j * step);
      t->heights[(u64)j * t->res + i] = h;
      t->min_y = h < t->min_y ? h : t->min_y;
      t->max_y = h > t->max_y ? h : t->max_y;
    }
  t->centre_y = m_roundf(0.5f * (t->min_y + t->max_y));
  assert_msg(t->max_y - t->centre_y < 65.0f && t->centre_y - t->min_y < 65.0f, "mv_terrain: the heights exceed the collider's range");
  return t;
}

// bilinear Y at world x, z (clamped to the square)
hz_internal f32 mv_terrain_y(const MvTerrain *t, f32 x, f32 z) {
  f32 step = t->size / (f32)(t->res - 1u);
  f32 fx = m_clampf((x - t->origin) / step, 0.0f, (f32)(t->res - 1u) - 0.001f);
  f32 fz = m_clampf((z - t->origin) / step, 0.0f, (f32)(t->res - 1u) - 0.001f);
  u32 ix = (u32)fx, iz = (u32)fz;
  f32 tx = fx - (f32)ix, tz = fz - (f32)iz;
  const f32 *h = t->heights + (u64)iz * t->res + ix;
  f32 a = m_lerpf(h[0], h[1], tx), b = m_lerpf(h[t->res], h[t->res + 1u], tx);
  return m_lerpf(a, b, tz);
}

// every lane at once, rows split across them by the engine: the visual terrain reads the same heights
hz_internal void mv_terrain_generate(void *ctx, u32 row, f32 *heights, const TerrainHeightfield *dep) {
  UNUSED(dep);
  const MvTerrain *t = ctx;
  mem_cpy(heights, t->heights + (u64)row * t->res, sizeof(f32) * t->res);
}

// main lane: a static collider of the heightmap in `w`, from the same heights on every world so server and client agree
hz_internal void mv_terrain_collider(EcsWorld *w, const MvTerrain *t) {
  u32 cells = t->res - 1u;
  ArenaAllocator *arena = arena_create(MB(48), MB(1));
  Allocator a = make_arena_allocator(arena);
  i16 *q = ALLOC_ARRAY_NO_ZERO(&a, i16, (u64)t->res * t->res);
  for (u64 k = 0; k < (u64)t->res * t->res; k++)
    q[k] = (i16)m_roundf((t->heights[k] - t->centre_y) / MV_COLLIDER_STEP);
  u32 words = (cells * cells + 63u) / 64u;
  u64 *parity = ALLOC_ARRAY_NO_ZERO(&a, u64, words);
  for (u32 k = 0; k < words; k++)
    parity[k] = ~0ull;
  f32 spacing = t->size / (f32)cells;
  Collider col = collider_terrain_build(q, (i32)cells, (i32)cells, (v3){spacing, MV_COLLIDER_STEP, spacing}, parity, NULL, NULL, arena);
  EcsEntity e = ecs_entity_create(w);
  ecs_component_set(w, e, ColliderBody,
                    {.collider = col, .pos = {t->origin, t->centre_y, t->origin}, .rot = quat_identity(), .scale = 1.0f, .filter = {.category = 1u | MV_LAYER_VIEW, .mask = 0xFFFFFFFFu}});
  ecs_component_add(w, e, StaticBody);
}
