// Hearthvale's painted surfaces: the families of mv_paint.glsl baked once at 256 px, their materials, and the terrain's road mask.
#include "procgen/pg_bake.h"
#include "shaders/mv_paint.h"

// the engine's render-target pool holds nine 256 px bakes: eight families, the rest are tinted flat materials
typedef enum MvTex {
  MV_TEX_ROAD, MV_TEX_GRASS, MV_TEX_PLASTER, MV_TEX_TIMBER, MV_TEX_SHINGLE, MV_TEX_FLOOR, MV_TEX_LEAF, MV_TEX_STONE,
  MV_TEX_COUNT
} MvTex;
hz_global const u32 mv_tex_family[MV_TEX_COUNT] = {0, 1, 2, 3, 4, 5, 8, 9};

#define MV_BAKE_SIZE 256
#define MV_MASK_RES 1024
#define MV_MASK_SPAN (2.0f * MV_PLAY_HALF)

typedef struct MvArt {
  PgBakeState bake;
  PgBakedMaterial baked[MV_TEX_COUNT];
  HzHandleT(RendererMaterial) mat[MV_TEX_COUNT];
  HzHandleT(RendererMaterial) glass, fire, iron;
  GpuTexture mask, minimap;
  u8 *mask_px; // the mask on the CPU: the ground a footstep lands on (mv_audio.c)
  GpuPipeline pipe;
  u32 next;
  f32 glass_k;
  b32 started, ready;
} MvArt;

// R the road surface, B its worn shoulder and the lakes' mud banks, G the forest floor, A the cobbled village core
hz_internal u8 *mv_mask_pixels(Allocator *al) {
  u8 *px = ALLOC_ARRAY(al, u8, MV_MASK_RES * MV_MASK_RES * 4);
  f32 cell = MV_MASK_SPAN / (f32)MV_MASK_RES;
  for (u32 j = 0; j < MV_MASK_RES; j++) {
    for (u32 i = 0; i < MV_MASK_RES; i++) {
      f32 x = -MV_PLAY_HALF + ((f32)i + 0.5f) * cell, z = -MV_PLAY_HALF + ((f32)j + 0.5f) * cell;
      f32 rad = m_sqrtf(x * x + z * z);
      u8 *p = px + (j * MV_MASK_RES + i) * 4;
      p[1] = (u8)(255.0f * 0.85f * m_smoothstepf(95.0f, 150.0f, rad));
      p[3] = (u8)(255.0f * (1.0f - m_smoothstepf(10.0f, 26.0f, rad)));
    }
  }
  for (u32 ri = 0; ri < MV_ROAD_COUNT; ri++) {
    const MvRoadRow *road = &mv_roads[ri];
    f32 half = road->width * 0.5f, reach = half + 5.0f;
    for (u32 s = 0; s + 1 < road->count; s++) {
      const f32 *a = mv_road_points + (road->first + s) * 2, *b = a + 2;
      f32 minx = m_minf(a[0], b[0]) - reach, maxx = m_maxf(a[0], b[0]) + reach;
      f32 minz = m_minf(a[1], b[1]) - reach, maxz = m_maxf(a[1], b[1]) + reach;
      i32 i0 = (i32)m_floorf((minx + MV_PLAY_HALF) / cell), i1 = (i32)m_floorf((maxx + MV_PLAY_HALF) / cell);
      i32 j0 = (i32)m_floorf((minz + MV_PLAY_HALF) / cell), j1 = (i32)m_floorf((maxz + MV_PLAY_HALF) / cell);
      i0 = i0 < 0 ? 0 : i0; j0 = j0 < 0 ? 0 : j0;
      i1 = i1 >= (i32)MV_MASK_RES ? (i32)MV_MASK_RES - 1 : i1; j1 = j1 >= (i32)MV_MASK_RES ? (i32)MV_MASK_RES - 1 : j1;
      for (i32 j = j0; j <= j1; j++) {
        for (i32 i = i0; i <= i1; i++) {
          f32 x = -MV_PLAY_HALF + ((f32)i + 0.5f) * cell, z = -MV_PLAY_HALF + ((f32)j + 0.5f) * cell;
          f32 d = mv_seg_dist(x, z, a[0], a[1], b[0], b[1]);
          u8 *p = px + ((u32)j * MV_MASK_RES + (u32)i) * 4;
          u8 core = (u8)(255.0f * (1.0f - m_smoothstepf(half - 0.9f, half + 0.5f, d)));
          u8 shoulder = (u8)(255.0f * (1.0f - m_smoothstepf(half, half + 4.5f, d)));
          p[0] = p[0] > core ? p[0] : core;
          p[2] = p[2] > shoulder ? p[2] : shoulder;
          u8 clear = (u8)(255.0f - 255.0f * (1.0f - m_smoothstepf(half, half + 3.0f, d)));
          p[1] = p[1] < clear ? p[1] : clear;
        }
      }
    }
  }
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const MvWaterRow *row = &mv_waters[w];
    const f32 *pts = mv_water_points + row->first * 2;
    f32 minx = 1.0e9f, maxx = -1.0e9f, minz = 1.0e9f, maxz = -1.0e9f;
    for (u32 k = 0; k < row->count; k++) {
      minx = m_minf(minx, pts[k * 2]); maxx = m_maxf(maxx, pts[k * 2]);
      minz = m_minf(minz, pts[k * 2 + 1]); maxz = m_maxf(maxz, pts[k * 2 + 1]);
    }
    i32 i0 = (i32)m_floorf((minx - 5.0f + MV_PLAY_HALF) / cell), i1 = (i32)m_floorf((maxx + 5.0f + MV_PLAY_HALF) / cell);
    i32 j0 = (i32)m_floorf((minz - 5.0f + MV_PLAY_HALF) / cell), j1 = (i32)m_floorf((maxz + 5.0f + MV_PLAY_HALF) / cell);
    i0 = i0 < 0 ? 0 : i0; j0 = j0 < 0 ? 0 : j0;
    i1 = i1 >= (i32)MV_MASK_RES ? (i32)MV_MASK_RES - 1 : i1; j1 = j1 >= (i32)MV_MASK_RES ? (i32)MV_MASK_RES - 1 : j1;
    for (i32 j = j0; j <= j1; j++) {
      for (i32 i = i0; i <= i1; i++) {
        f32 x = -MV_PLAY_HALF + ((f32)i + 0.5f) * cell, z = -MV_PLAY_HALF + ((f32)j + 0.5f) * cell;
        u8 *p = px + ((u32)j * MV_MASK_RES + (u32)i) * 4;
        u8 mud = (u8)(255.0f * (1.0f - m_smoothstepf(1.4f, 2.4f, mv_poly_sd(pts, row->count, x, z))));
        p[2] = p[2] > mud ? p[2] : mud;
      }
    }
  }
  return px;
}

hz_internal GpuTexture mv_mask_texture(u8 *px) {
  GpuTextureDesc td = {.data = px, .size = MV_MASK_RES * MV_MASK_RES * 4, .data_type = GPU_TEXTURE_DATA_RGBA8,
                       .width = MV_MASK_RES, .height = MV_MASK_RES, .is_srgb = false};
  return gpu_make_texture(&td);
}

hz_internal f32 mv_vnoise(f32 x, f32 z); // mv_build.c


// the whole play area on a 512 px painted chart: meadow, forest crowns, earth paths, the village core, the blue roofs
hz_internal GpuTexture mv_minimap_bake(Allocator *al, const u8 *mask) {
  u32 n = 512;
  u8 *px = ALLOC_ARRAY(al, u8, n * n * 4);
  for (u32 j = 0; j < n; j++)
    for (u32 i = 0; i < n; i++) {
      const u8 *m = mask + ((j * MV_MASK_RES / n) * MV_MASK_RES + i * MV_MASK_RES / n) * 4;
      f32 x = -MV_PLAY_HALF + ((f32)i + 0.5f) * MV_MASK_SPAN / (f32)n, z = -MV_PLAY_HALF + ((f32)j + 0.5f) * MV_MASK_SPAN / (f32)n;
      f32 mot = mv_vnoise(x * 0.03f, z * 0.03f), fine = mv_vnoise(x * 0.11f + 17.0f, z * 0.11f - 5.0f);
      v3 c = v3_lerp((v3){0.26f, 0.34f, 0.14f}, (v3){0.40f, 0.46f, 0.20f}, mot * 0.7f + fine * 0.3f); // meadow
      f32 f = (f32)m[1] / 255.0f;
      f32 crown = m_smoothstepf(0.45f, 0.6f, fine) * f; // the forest as clustered crowns, lit on their tops
      c = v3_lerp(c, v3_lerp((v3){0.10f, 0.17f, 0.08f}, (v3){0.22f, 0.32f, 0.12f}, crown), m_smoothstepf(0.2f, 0.7f, f));
      f32 core = (f32)m[3] / 255.0f, rd = m_maxf((f32)m[0] / 255.0f, m_smoothstepf(0.45f, 0.65f, core));
      v3 earth = v3_lerp((v3){0.46f, 0.34f, 0.20f}, (v3){0.62f, 0.49f, 0.31f}, fine);
      c = v3_lerp(c, earth, rd);
      f32 edge = rd * (1.0f - rd) * 4.0f;
      c = v3_scale(c, 1.0f - 0.25f * edge); // a darker rim along every path
      b32 bld = (x > 19.0f && x < 71.0f && z > -14.0f && z < 14.0f) || (x > -38.0f && x < -14.0f && z > -13.0f && z < 4.0f);
      if (bld)
        c = (v3){0.20f, 0.24f, 0.42f}; // the blue roofs
      u8 *p = px + (j * n + i) * 4;
      p[0] = (u8)(255.0f * m_clampf(c.x, 0.0f, 1.0f)); p[1] = (u8)(255.0f * m_clampf(c.y, 0.0f, 1.0f)); p[2] = (u8)(255.0f * m_clampf(c.z, 0.0f, 1.0f)); p[3] = 255;
    }
  GpuTextureDesc td = {.data = px, .size = n * n * 4, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = n, .height = n, .is_srgb = true};
  return gpu_make_texture(&td);
}

hz_internal HzHandleT(RendererMaterial) mv_art_material(RendererState *r, const PgBakedMaterial *b, f32 smooth) {
  HzHandleT(RendererMaterial) m = renderer_create_material_instance(r, renderer_default_material(r));
  material_set_color4(r, m, "color", (ColorF32){1, 1, 1, 1});
  material_set_float(r, m, "smoothness", smooth);
  material_set_texture(r, m, "albedo", b->albedo);
  material_set_texture(r, m, "orm_map", b->orm);
  return m;
}

hz_internal HzHandleT(RendererMaterial) mv_flat_material(RendererState *r, ColorF32 c, f32 smooth, f32 metal) {
  HzHandleT(RendererMaterial) m = renderer_create_material_instance(r, renderer_default_material(r));
  material_set_color4(r, m, "color", c);
  material_set_float(r, m, "smoothness", smooth);
  material_set_float(r, m, "metallic", metal);
  return m;
}

hz_internal HzHandleT(RendererMaterial) mv_glow_material(RendererState *r, ColorF32 c) {
  HzHandleT(RendererMaterial) m = mv_flat_material(r, c, 0.3f, 0.0f);
  material_set_color4(r, m, "emission_color", c);
  material_set_float(r, m, "emission_intensity", 0.0f);
  return m;
}

// bakes everything on the first frames the pipelines are ready; returns art->ready
hz_internal b32 mv_art_update(MvArt *art, RendererState *r, Allocator *al) {
  if (art->ready)
    return true;
  if (!art->started) {
    pg_bake_state_init(&art->bake);
    art->started = true;
  }
  if (!pg_bake_state_ready(&art->bake))
    return false;
  if (art->next == 0) {
    GpuPipelineDesc *pd = shader_mv_paint_pipeline_desc();
    pg_bake_finalize_material_pipeline(pd);
    art->pipe = gpu_make_pipeline(pd);
  }
    if (art->next < MV_TEX_COUNT) { // one family a frame: the render targets' descriptors are freed at frame end
    u32 i = art->next++;
    ShaderMvPaintParams p = {.seed = 101u + i * 17u, .family = mv_tex_family[i], .tint = i == MV_TEX_SHINGLE ? 0.5f : 0.0f};
    art->baked[i] = pg_bake_material(&art->bake, &(PgBakeDesc){.name = "mv_paint", .pipeline = art->pipe, .fs_uniforms = &p,
                                                               .fs_uniforms_size = sizeof(p), .size = MV_BAKE_SIZE,
                                                               .world_size_m = 4.0f, .relief_m = 0.002f});
    art->mat[i] = mv_art_material(r, &art->baked[i], i == MV_TEX_SHINGLE ? 0.04f : 0.04f);
    return false;
  }
  art->glass = mv_glow_material(r, (ColorF32){0.95f, 0.70f, 0.30f, 1.0f});
  material_set_color4(r, art->glass, "color", (ColorF32){0.06f, 0.08f, 0.12f, 1.0f});
  art->fire = mv_glow_material(r, (ColorF32){1.0f, 0.45f, 0.10f, 1.0f});
  material_set_float(r, art->fire, "emission_intensity", 600.0f);
  art->iron = mv_flat_material(r, (ColorF32){0.10f, 0.10f, 0.11f, 1.0f}, 0.35f, 0.8f);
  u8 *mask_px = mv_mask_pixels(al);
  art->mask = mv_mask_texture(mask_px);
  art->mask_px = mask_px;
  art->minimap = mv_minimap_bake(al, mask_px);
  art->ready = true;
  return true;
}

// window glow follows the daylight: brightest at dusk where the exposure is high, dimmer at night
hz_internal void mv_art_daylight(MvArt *art, RendererState *r, f32 daylight) {
  f32 k = 700.0f + 19300.0f * daylight; // cd/m2: lit lanterns and windows read against a sunlit wall by day, and do not blind by night
  if (!art->ready || m_absf(k - art->glass_k) < 2.0f)
    return;
  art->glass_k = k;
  material_set_float(r, art->glass, "emission_intensity", k);
}
