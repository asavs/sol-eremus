// The game's fallback frame art, baked once on the CPU until the painted pieces load (mv_hud_art.c): the bronze portrait ring, the minimap ring and the zone plate

#define MV_UI_RING 192u
#define MV_UI_MINI 256u
#define MV_UI_PLATE_W 256u
#define MV_UI_PLATE_H 48u

typedef struct MvUiTex {
  GpuTexture ring, mini, plate;
} MvUiTex;

hz_internal f32 mv_ui_cover(f32 d) {
  return 1.0f - m_smoothstepf(-0.7f, 0.7f, d);
}

// straight-alpha over
hz_internal void mv_ui_over(u8 *px, u32 w, u32 x, u32 y, f32 r, f32 g, f32 b, f32 a) {
  u8 *p = px + (y * w + x) * 4;
  f32 da = (f32)p[3] / 255.0f, oa = a + da * (1.0f - a);
  if (oa <= 0.0f)
    return;
  p[0] = (u8)m_clampf(((f32)p[0] * da * (1.0f - a) + r * a) / oa, 0.0f, 255.0f);
  p[1] = (u8)m_clampf(((f32)p[1] * da * (1.0f - a) + g * a) / oa, 0.0f, 255.0f);
  p[2] = (u8)m_clampf(((f32)p[2] * da * (1.0f - a) + b * a) / oa, 0.0f, 255.0f);
  p[3] = (u8)(255.0f * oa);
}

// the bronze of the frames: lit from the top left, dark at both edges of the band (t 0..1 across it)
hz_internal v3 mv_ui_bronze(f32 t, f32 nx, f32 ny) {
  f32 lit = m_maxf(-(nx * 0.7f + ny * 0.7f), 0.0f);
  f32 bevel = m_sinf(t * 3.14159265f);
  f32 k = 0.45f + 0.75f * bevel * (0.55f + 0.7f * lit);
  return (v3){m_minf(214.0f * k, 255.0f), m_minf(166.0f * k, 255.0f), m_minf(78.0f * k, 255.0f)};
}

// a ring of `r0`..`r1` around (cx, cy) in bronze
hz_internal void mv_ui_ring(u8 *px, u32 w, f32 cx, f32 cy, f32 r0, f32 r1) {
  for (u32 y = 0; y < w; y++)
    for (u32 x = 0; x < w; x++) {
      f32 dx = (f32)x + 0.5f - cx, dy = (f32)y + 0.5f - cy, d = m_sqrtf(dx * dx + dy * dy);
      f32 cov = m_minf(mv_ui_cover(r0 - d), mv_ui_cover(d - r1));
      if (cov <= 0.0f)
        continue;
      f32 t = m_saturatef((d - r0) / (r1 - r0));
      v3 c = mv_ui_bronze(t, dx / m_maxf(d, 0.001f), dy / m_maxf(d, 0.001f));
      mv_ui_over(px, w, x, y, c.x, c.y, c.z, cov);
    }
}

hz_internal GpuTexture mv_ui_ring_bake(Allocator *al) {
  u32 n = MV_UI_RING;
  u8 *px = ALLOC_ARRAY(al, u8, n * n * 4);
  f32 c = (f32)n * 0.5f;
  mv_ui_ring(px, n, c, c, 76.0f, 95.0f);
  f32 bx = 146.0f, by = 148.0f;
  for (u32 y = 0; y < n; y++)
    for (u32 x = 0; x < n; x++) {
      f32 dx = (f32)x + 0.5f - bx, dy = (f32)y + 0.5f - by, d = m_sqrtf(dx * dx + dy * dy);
      f32 fill = mv_ui_cover(d - 23.0f);
      if (fill > 0.0f)
        mv_ui_over(px, n, x, y, 26.0f, 20.0f, 14.0f, fill);
    }
  mv_ui_ring(px, n, bx, by, 23.0f, 31.0f);
  GpuTextureDesc td = {.data = px, .size = n * n * 4, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = n, .height = n, .is_srgb = true};
  return gpu_make_texture(&td);
}

hz_internal GpuTexture mv_ui_mini_bake(Allocator *al) {
  u32 n = MV_UI_MINI;
  u8 *px = ALLOC_ARRAY(al, u8, n * n * 4);
  mv_ui_ring(px, n, (f32)n * 0.5f, (f32)n * 0.5f, 111.0f, 127.0f);
  GpuTextureDesc td = {.data = px, .size = n * n * 4, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = n, .height = n, .is_srgb = true};
  return gpu_make_texture(&td);
}

hz_internal GpuTexture mv_ui_plate_bake(Allocator *al) {
  u32 w = MV_UI_PLATE_W, h = MV_UI_PLATE_H;
  u8 *px = ALLOC_ARRAY(al, u8, w * h * 4);
  for (u32 y = 0; y < h; y++)
    for (u32 x = 0; x < w; x++) {
      f32 px_ = (f32)x + 0.5f, py = (f32)y + 0.5f;
      f32 qx = m_absf(px_ - (f32)w * 0.5f) - ((f32)w * 0.5f - 8.0f), qy = m_absf(py - (f32)h * 0.5f) - ((f32)h * 0.5f - 8.0f);
      f32 d = m_sqrtf(m_maxf(qx, 0.0f) * m_maxf(qx, 0.0f) + m_maxf(qy, 0.0f) * m_maxf(qy, 0.0f)) + m_minf(m_maxf(qx, qy), 0.0f) - 8.0f;
      f32 cov = mv_ui_cover(d);
      if (cov <= 0.0f)
        continue;
      f32 t = m_saturatef(-d / 5.0f);
      if (t < 1.0f) {
        v3 c = mv_ui_bronze(t, 0.0f, -1.0f);
        mv_ui_over(px, w, x, y, c.x, c.y, c.z, cov);
      } else {
        f32 g = 0.8f + 0.4f * (1.0f - py / (f32)h);
        mv_ui_over(px, w, x, y, 40.0f * g, 32.0f * g, 24.0f * g, cov);
      }
    }
  GpuTextureDesc td = {.data = px, .size = w * h * 4, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = w, .height = h, .is_srgb = true};
  return gpu_make_texture(&td);
}


hz_internal MvUiTex mv_ui_art_bake(Allocator *al) {
  return (MvUiTex){.ring = mv_ui_ring_bake(al), .mini = mv_ui_mini_bake(al), .plate = mv_ui_plate_bake(al)};
}
