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

