typedef struct MvFieldMob {
  u32 id, family;
  v2 position;
} MvFieldMob;

hz_internal void mv_ff_spawn(u32 k, v2 *xz, u32 *monster_id, u32 *family, b32 *aggressive) {
  static const MvFieldMob meadow[] = {
    {20, MV_FAM_PUP, {-4.3f,-61.0f}}, {20, MV_FAM_PUP, {-8.0f,-56.8f}},
    {20, MV_FAM_PUP, {0.8f,-56.0f}}, {97, MV_FAM_TUSKER, {-0.5f,-51.3f}},
    {20, MV_FAM_PUP, {-10.1f,-51.6f}}, {97, MV_FAM_TUSKER, {-6.7f,-47.2f}},
    {26, MV_FAM_SPIDER, {3.2f,-45.0f}}, {97, MV_FAM_TUSKER, {6.7f,-51.1f}},
    {26, MV_FAM_SPIDER, {11.2f,-45.9f}}, {29, MV_FAM_DIGGER, {17.8f,-43.3f}},
    {29, MV_FAM_DIGGER, {18.7f,-48.2f}}, {37, MV_FAM_MANGY, {26.5f,-45.8f}},
    {37, MV_FAM_MANGY, {30.1f,-48.8f}}, {37, MV_FAM_MANGY, {32.0f,-40.1f}},
  };
  *aggressive = false;
  const u32 meadow_count = sizeof(meadow) / sizeof(meadow[0]);
  if (k < meadow_count) {
    *xz = meadow[k].position;
    *monster_id = meadow[k].id;
    *family = meadow[k].family;
    *aggressive = k == meadow_count - 1u;
    return;
  }
  const u32 patch = k - meadow_count;
  if (patch < 35u) {
    *xz = (v2){84.0f + 3.3f * (f32)(patch % 7u) + 0.8f * m_sinf((f32)patch),
               -53.0f + 4.2f * (f32)(patch / 7u) + 1.4f * m_cosf(2.0f * (f32)patch)};
    *monster_id = 401u;
    *family = MV_FAM_MINER;
    *aggressive = patch % 5u == 0u;
    return;
  }
  const MvSpawnRow *s = &mv_spawns[k];
  *xz = (v2){s->x, s->z};
  f32 d = v2_length(v2_sub(*xz, (v2){-4.0f,-66.0f}));
  if (d < 82.0f) {
    *monster_id = s->cluster % 2u ? 20u : 97u;
    *family = *monster_id == 20u ? MV_FAM_PUP : MV_FAM_TUSKER;
  } else if (d < 145.0f) {
    *monster_id = s->cluster % 2u ? 26u : 29u;
    *family = *monster_id == 26u ? MV_FAM_SPIDER : MV_FAM_DIGGER;
  } else {
    *monster_id = d > 260.0f && !s->index ? 39u : 37u;
    *family = MV_FAM_MANGY;
    *aggressive = !s->index;
  }
}
