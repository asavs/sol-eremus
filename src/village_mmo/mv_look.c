// A person's seeded appearance from the four-byte MvLook: class, sex and a hash give skin, hair, vest, sleeves and trousers, identical for near, mid and far figures

typedef enum MvCloth { CL_BLUE, CL_PURPLE, CL_RED, CL_GREEN, CL_TEAL, CL_ORANGE, CL_WHITE, CL_BLACK, CL_BROWN, CL_TAN, CL_GREY, CL_PANTS, CL_NAVY, CL_ROSE, CL_COUNT } MvCloth;

#define MV_SKIN_COUNT 4u
#define MV_HAIR_COUNT 6u

// each cloth's linear colour, and the four skin tones
hz_global const ColorF32 mv_cloth_col[CL_COUNT] = {
    {0.12f, 0.17f, 0.42f, 1}, {0.06f, 0.09f, 0.26f, 1}, {0.38f, 0.26f, 0.14f, 1}, {0.22f, 0.45f, 0.30f, 1}, {0.62f, 0.50f, 0.34f, 1},
    {0.80f, 0.72f, 0.58f, 1}, {0.88f, 0.86f, 0.80f, 1}, {0.10f, 0.08f, 0.07f, 1}, {0.38f, 0.26f, 0.14f, 1}, {0.62f, 0.50f, 0.34f, 1},
    {0.45f, 0.45f, 0.46f, 1}, {0.26f, 0.22f, 0.18f, 1}, {0.06f, 0.09f, 0.26f, 1}, {0.12f, 0.17f, 0.42f, 1}};
hz_global const ColorF32 mv_skin_col[MV_SKIN_COUNT] = {{0.82f, 0.60f, 0.46f, 1}, {0.93f, 0.74f, 0.61f, 1}, {0.60f, 0.42f, 0.30f, 1}, {0.34f, 0.22f, 0.16f, 1}};

typedef struct MvAppearance {
  u8 skin, hair, vest, sleeve, legs, female, long_hair;
  f32 height;
} MvAppearance;

// vest, sleeves, trousers: the first four of each class are its own colour (warrior blue and brown, mage purple), the rest are the village's other cloth
hz_global const u8 mv_palettes[MV_CLASS_COUNT][8][3] = {
    {{CL_BLUE, CL_BROWN, CL_PANTS}, {CL_BLUE, CL_BROWN, CL_BLACK}, {CL_BLUE, CL_TAN, CL_PANTS}, {CL_BLUE, CL_BROWN, CL_GREY},
     {CL_RED, CL_TAN, CL_BLACK}, {CL_GREEN, CL_BROWN, CL_PANTS}, {CL_GREY, CL_WHITE, CL_PANTS}, {CL_ORANGE, CL_BROWN, CL_NAVY}},
    {{CL_PURPLE, CL_PURPLE, CL_PURPLE}, {CL_PURPLE, CL_PURPLE, CL_NAVY}, {CL_PURPLE, CL_ROSE, CL_PURPLE}, {CL_PURPLE, CL_PURPLE, CL_PURPLE},
     {CL_ROSE, CL_ROSE, CL_ROSE}, {CL_TEAL, CL_TEAL, CL_NAVY}, {CL_NAVY, CL_NAVY, CL_NAVY}, {CL_WHITE, CL_WHITE, CL_TAN}},
};

hz_internal MvAppearance mv_appearance(const MvLook *l) {
  u32 m = mv_look_hash(l) * 2246822519u + 5u;
  m ^= m >> 16, m *= 0x7feb352du, m ^= m >> 15, m *= 0x846ca68bu, m ^= m >> 16;
  u32 cls = mv_look_class(l) % MV_CLASS_COUNT;
  b32 female = (l->v >> 2) & 1u;
  const u8 *pal = mv_palettes[cls][(m >> 5) & 7u];
  return (MvAppearance){.skin = (u8)(m & 3u), .hair = (u8)((m >> 2) % MV_HAIR_COUNT), .vest = pal[0], .sleeve = pal[1], .legs = pal[2], .female = (u8)female,
                        .long_hair = (u8)(female && ((m >> 12) & 3u) != 0u), .height = (female ? 0.94f : 1.0f) * (0.95f + (f32)((m >> 8) & 15u) * (0.1f / 15.0f))};
}

// a player wears the painted hero body when near: its procedural figure is that body's warrior shape in the hero's blue and brown, so crossing the skinned border never changes its clothes
hz_internal MvAppearance mv_player_appearance(const MvLook *l, u32 *class_id) {
  MvAppearance ap = mv_appearance(l);
  ap.vest = CL_BLUE, ap.sleeve = CL_BROWN, ap.legs = CL_PANTS;
  *class_id = MV_WARRIOR;
  return ap;
}
