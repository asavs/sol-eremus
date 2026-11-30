// The mob families: their stats and how each is drawn

// ---- mob families ----

typedef enum MvFamily {
  MV_FAM_PUP = 0,
  MV_FAM_MANGY,
  MV_FAM_TUSKER,
  MV_FAM_SPIDER,
  MV_FAM_DIGGER,
  MV_FAM_MINER,
  MV_FAM_MARSH,
  MV_FAM_RABBIT,
  MV_FAM_CHICKEN,
  MV_FAM_DEER,
  MV_FAM_SHEEP,
  MV_FAM_COW,
  MV_FAM_CAT,
  MV_FAM_COUNT = MV_FAMILIES,
} MvFamily;

typedef enum MvShape { MV_SHAPE_QUAD = 0, MV_SHAPE_SPIDER, MV_SHAPE_KOBOLD, MV_SHAPE_FISHFOLK, MV_SHAPE_BIRD } MvShape;

typedef struct MvFamilyDef {
  const char *name;
  i32 hp_min, hp_max; // by level, the lowest and highest spawn level
  u32 level_min, level_max;
  i32 dmg_min, dmg_max;
  f32 swing_s;
  f32 armor;
  f32 detect_yd; // 0: a critter that never attacks
  f32 run_yd_s;
  f32 respawn_s;
  f32 size; // scale of the drawn body
  u32 shape; // MvShape
  u32 coat;  // MvFigMat of the body
  u32 trim;  // MvFigMat of the belly and snout
} MvFamilyDef;

enum { MV_COAT_PUP, MV_COAT_MANGY, MV_COAT_BOAR, MV_COAT_BLACK, MV_COAT_BROWN, MV_COAT_GREEN, MV_COAT_TAN, MV_COAT_WHITE, MV_COAT_ORANGE, MV_COAT_GREY, MV_COAT_COUNT };

hz_global const MvFamilyDef mv_families[MV_FAM_COUNT] = {
    {"Pup Wolf", 42, 42, 1, 1, 2, 2, 2.0f, 15.0f, 10.0f, 6.0f, 15.0f, 0.7f, MV_SHAPE_QUAD, MV_COAT_PUP, MV_COAT_TAN},
    {"Mangy Forest Wolf", 102, 120, 5, 6, 6, 8, 1.7f, 174.0f, 18.0f, 6.0f, 60.0f, 1.0f, MV_SHAPE_QUAD, MV_COAT_MANGY, MV_COAT_GREY},
    {"Tusker", 102, 156, 5, 8, 7, 13, 2.0f, 174.0f, 18.0f, 6.0f, 60.0f, 0.9f, MV_SHAPE_QUAD, MV_COAT_BOAR, MV_COAT_TAN},
    {"Woodweb Spider", 102, 120, 5, 6, 7, 10, 2.0f, 174.0f, 18.0f, 6.0f, 60.0f, 0.8f, MV_SHAPE_SPIDER, MV_COAT_BLACK, MV_COAT_BROWN},
    {"Candlecap Digger", 102, 120, 5, 6, 7, 10, 2.0f, 174.0f, 18.0f, 6.0f, 60.0f, 0.7f, MV_SHAPE_KOBOLD, MV_COAT_BROWN, MV_COAT_TAN},
    {"Candlecap Miner", 120, 137, 6, 7, 7, 10, 2.0f, 239.0f, 18.0f, 6.0f, 60.0f, 0.75f, MV_SHAPE_KOBOLD, MV_COAT_BROWN, MV_COAT_GREY},
    {"Marshgulper", 120, 137, 6, 7, 7, 10, 2.0f, 239.0f, 18.0f, 6.0f, 60.0f, 0.85f, MV_SHAPE_FISHFOLK, MV_COAT_GREEN, MV_COAT_TAN},
    {"Rabbit", 1, 1, 1, 1, 1, 2, 2.0f, 20.0f, 0.0f, 4.0f, 60.0f, 0.35f, MV_SHAPE_QUAD, MV_COAT_TAN, MV_COAT_WHITE},
    {"Chicken", 1, 1, 1, 1, 1, 2, 2.0f, 20.0f, 0.0f, 2.0f, 60.0f, 0.4f, MV_SHAPE_BIRD, MV_COAT_WHITE, MV_COAT_ORANGE},
    {"Deer", 1, 1, 1, 5, 1, 2, 2.0f, 20.0f, 0.0f, 6.0f, 60.0f, 0.95f, MV_SHAPE_QUAD, MV_COAT_TAN, MV_COAT_WHITE},
    {"Sheep", 14, 14, 3, 3, 3, 5, 2.0f, 55.0f, 0.0f, 3.0f, 60.0f, 0.8f, MV_SHAPE_QUAD, MV_COAT_WHITE, MV_COAT_GREY},
    {"Cow", 1, 1, 5, 5, 1, 2, 2.0f, 20.0f, 0.0f, 3.0f, 60.0f, 1.2f, MV_SHAPE_QUAD, MV_COAT_WHITE, MV_COAT_BLACK},
    {"Cat", 1, 1, 1, 1, 1, 2, 2.0f, 20.0f, 0.0f, 4.0f, 60.0f, 0.4f, MV_SHAPE_QUAD, MV_COAT_ORANGE, MV_COAT_WHITE},
};

force_inline b32 mv_family_critter(u32 family) { return mv_families[family].detect_yd == 0.0f; }

typedef enum FfFigure {
  FF_FIG_AIBATT, FF_FIG_MUSHPANG, FF_FIG_BURUDENG, FF_FIG_PUKEPUKE, FF_FIG_GIGGLE_BOX,
  FF_FIG_WING_L, FF_FIG_WING_R, FF_FIG_COUNT
} FfFigure;

hz_internal FfFigure ff_mob_figure(u32 monster_id) {
  switch (monster_id) {
  case 20: return FF_FIG_AIBATT;
  case 97: return FF_FIG_MUSHPANG;
  case 26: return FF_FIG_BURUDENG;
  case 29: return FF_FIG_PUKEPUKE;
  case 401: return FF_FIG_GIGGLE_BOX;
  default: return FF_FIG_COUNT;
  }
}

hz_internal f32 ff_mob_center_y(const MvMobUnit *u) {
  switch (ff_mob_figure(u->monster_id)) {
  case FF_FIG_AIBATT: return u->state == MV_MOB_DEAD ? 0.42f : 1.04f;
  case FF_FIG_MUSHPANG: return u->state == MV_MOB_DEAD ? 0.42f : 0.83f;
  case FF_FIG_BURUDENG: return 0.40f;
  case FF_FIG_PUKEPUKE: return u->state == MV_MOB_DEAD ? 0.42f : 0.78f;
  case FF_FIG_GIGGLE_BOX: return u->state == MV_MOB_DEAD ? 0.44f : 0.63f;
  default: return 0.6f * mv_families[u->family % MV_FAMILIES].size;
  }
}

hz_internal f32 ff_mob_top_y(const MvMobUnit *u) {
  switch (ff_mob_figure(u->monster_id)) {
  case FF_FIG_AIBATT: return u->state == MV_MOB_DEAD ? 0.96f : 1.84f;
  case FF_FIG_MUSHPANG: return u->state == MV_MOB_DEAD ? 1.0f : 1.69f;
  case FF_FIG_BURUDENG: return 1.06f;
  case FF_FIG_PUKEPUKE: return u->state == MV_MOB_DEAD ? 0.96f : 1.65f;
  case FF_FIG_GIGGLE_BOX: return u->state == MV_MOB_DEAD ? 1.00f : 1.36f;
  default: return 1.25f * mv_families[u->family % MV_FAMILIES].size;
  }
}
