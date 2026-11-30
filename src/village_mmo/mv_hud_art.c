typedef struct MvRadarContact {
  EcsEntity entity;
  v2 xz;
  b32 aggro;
} MvRadarContact;

typedef struct MvHudArt {
  GpuTexture icons[10];
  GpuTexture compass;
  MvRadarContact contact[96];
  u32 contacts;
} MvHudArt;

typedef struct MvHudSeal {
  v3 ink;
  u32 count, facets;
  v2 shape[24], facet[12];
} MvHudSeal;

hz_global const MvHudSeal mv_hud_seals[] = {
  {{137, 245, 255}, 8, 3, {{3,18},{12,14},{28,3},{24,13},{14,21},{6,26},{10,19},{3,21}}, {{12,16},{28,3},{16,18}}},
  {{148, 222, 255}, 13, 4, {{4,25},{10,19},{7,16},{8,14},{13,17},{24,5},{29,3},{28,9},{16,20},{19,24},{17,25},{13,22},{7,28}}, {{14,18},{28,4},{25,10},{16,20}}},
  {{255, 194, 81}, 11, 4, {{4,25},{13,13},{8,13},{24,4},{20,13},{28,10},{14,25},{16,19},{8,28},{11,22},{4,27}}, {{14,15},{24,5},{18,16},{10,24}}},
  {{185, 161, 255}, 13, 4, {{3,24},{13,12},{8,14},{20,4},{16,13},{26,6},{22,14},{29,11},{17,25},{20,18},{7,29},{12,20},{3,26}}, {{13,17},{25,7},{19,17},{9,25}}},
  {{255, 143, 78}, 16, 7, {{3,21},{8,17},{4,10},{12,13},{14,3},{18,12},{25,6},{22,14},{30,15},{23,20},{26,26},{19,23},{16,30},{13,23},{6,27},{10,21}}, {{9,17},{15,13},{16,9},{18,16},{24,16},{18,20},{14,22}}},
  {{255, 213, 124}, 13, 5, {{4,16},{16,8},{28,15},{28,25},{16,30},{4,24},{4,17},{16,23},{26,17},{16,21},{4,15},{6,8},{18,4}}, {{7,15},{8,10},{18,6},{25,11},{16,17}}},
  {{255, 153, 166}, 16, 4, {{5,6},{10,5},{12,16},{25,15},{27,18},{25,20},{24,28},{21,28},{21,21},{13,22},{11,29},{8,29},{9,21},{7,19},{5,11},{4,8}}, {{7,7},{9,6},{12,17},{9,18}}},
  {{145, 231, 204}, 20, 5, {{5,13},{7,12},{11,17},{7,7},{9,6},{14,14},{12,4},{15,3},{18,14},{18,4},{21,5},{21,15},{24,8},{27,9},{24,22},{21,28},{15,30},{10,24},{6,19},{4,16}}, {{8,15},{15,21},{22,16},{19,23},{14,25}}},
  {{255, 213, 102}, 10, 5, {{16,2},{20,12},{30,13},{22,20},{24,30},{16,24},{7,29},{9,19},{2,13},{12,12}}, {{16,4},{18,14},{27,14},{18,18},{16,22}}},
  {{130, 222, 254}, 10, 4, {{16,2},{27,9},{26,20},{16,30},{6,20},{5,9},{16,2},{11,11},{16,24},{21,11}}, {{7,10},{15,5},{11,12},{15,24}}}
};

hz_internal b32 mv_seal_inside(const v2 *p, u32 n, f32 x, f32 y) {
  b32 inside = false;
  for (u32 i = 0, j = n - 1u; i < n; j = i++)
    if ((p[i].y > y) != (p[j].y > y) && x < p[i].x + (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y))
      inside = !inside;
  return inside;
}

hz_internal void mv_hud_art_init(MvHudArt *h, AssetSystem *assets) {
  UNUSED(assets);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  u32 n = 64;
  u8 *px = ALLOC_ARRAY(&ta.allocator, u8, 192u * 192u * 4u);
  for (u32 k = 0; k < ARRAY_SIZE(mv_hud_seals); k++) {
    const MvHudSeal *seal = &mv_hud_seals[k];
    for (u32 j = 0; j < n; j++)
      for (u32 i = 0; i < n; i++) {
        f32 x = ((f32)i + 0.5f) * 0.5f, y = ((f32)j + 0.5f) * 0.5f;
        f32 light = m_saturatef(1.0f - v2_length((v2){x - 17.0f, y - 9.0f}) / 33.0f);
        v3 color = v3_lerp((v3){12, 26, 44}, seal->ink, 0.09f + light * 0.22f);
        f32 a = m_atan2f(y - 16.0f, x - 16.0f);
        color = v3_scale(color, 0.91f + 0.14f * m_saturatef(m_cosf(a * 9.0f)));
        if (mv_seal_inside(seal->shape, seal->count, x - 0.8f, y - 1.5f))
          color = (v3){12, 21, 33};
        if (mv_seal_inside(seal->shape, seal->count, x, y))
          color = v3_lerp(seal->ink, (v3){255, 255, 245}, 0.25f + 0.32f * (1.0f - y / 32.0f));
        if (mv_seal_inside(seal->facet, seal->facets, x, y))
          color = v3_scale(seal->ink, 0.72f);
        u8 *p = px + (j * n + i) * 4;
        p[0] = (u8)color.x; p[1] = (u8)color.y; p[2] = (u8)color.z; p[3] = 255;
      }
    h->icons[k] = gpu_make_texture(&(GpuTextureDesc){.data = px, .size = n*n*4u, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = n, .height = n, .is_srgb = true});
  }
  n = 192;
  for (u32 j = 0; j < n; j++)
    for (u32 i = 0; i < n; i++) {
      f32 x = ((f32)i + 0.5f) / 96.0f - 1.0f, y = ((f32)j + 0.5f) / 96.0f - 1.0f;
      f32 r = m_sqrtf(x*x + y*y), ang = m_atan2f(x, y);
      f32 line = m_minf(m_minf(m_absf(r - 0.37f), m_absf(r - 0.70f)), m_minf(m_absf(x), m_absf(y)));
      v3 c = v3_lerp((v3){16, 46, 58}, (v3){54, 103, 102}, m_saturatef(1.0f - r + 0.15f * x - 0.24f * y));
      c = v3_lerp(c, (v3){118, 171, 164}, 0.36f * (1.0f - m_smoothstepf(0.0f, 0.011f, line)));
      if (r > 0.84f) c = (v3){25, 51, 70};
      if (r > 0.86f && r < 0.94f && m_cosf(ang * 32.0f) > (m_cosf(ang * 8.0f) > 0.96f ? 0.86f : 0.97f)) c = (v3){184, 207, 202};
      if (r > 0.95f) c = v3_lerp((v3){69, 106, 122}, (v3){212, 231, 222}, m_saturatef(0.6f - y * 0.45f));
      u8 *p = px + (j * n + i) * 4;
      p[0] = (u8)c.x; p[1] = (u8)c.y; p[2] = (u8)c.z; p[3] = (u8)(255.0f * (1.0f - m_smoothstepf(0.985f, 1.0f, r)));
    }
  h->compass = gpu_make_texture(&(GpuTextureDesc){.data = px, .size = n*n*4u, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = n, .height = n, .is_srgb = true});
  tctx_temp_allocator_end(ta);
}
