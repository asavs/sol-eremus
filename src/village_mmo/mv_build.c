// Hearthvale's static world: the inn slice (buildings, props, trees) merged per material, plus the colliders of both worlds.
#include "gameplay/mesh_builder/mesh_builder.h"
#include "lib/random.h"
#include "shaders/mv_water_material.h"
#include "generated/embed/embed_mv_water_gbuffer_variant.h"
#include "generated/embed/embed_mv_water_gbuffer_taau_variant.h"
#include "mv_buildings.h"

#define MV_TREE_VARIANTS 4
#define MV_TREE_MAX 3072

typedef enum MvSlot {
  MV_SLOT_GLASS = MV_TEX_COUNT, MV_SLOT_FIRE, MV_SLOT_IRON, MV_SLOT_PROP, MV_SLOT_BARK, MV_SLOT_CLOTH, MV_SLOT_CREAM, MV_SLOT_HAY, MV_SLOT_WATER, MV_SLOT_ROCK, MV_SLOT_REED, MV_SLOT_CATTAIL, MV_SLOT_LILY, MV_SLOT_COUNT
} MvSlot;

#define MV_SCENE_PARTS 128
#define MV_LANTERNS 32u

typedef enum MvPropId { MVP_HOUSE, MVP_FARMHOUSE, MVP_COTTAGE, MVP_OAK0, MVP_OAK1, MVP_OAK2, MVP_OAK3, MVP_FERN, MVP_BUSH, MVP_FORGE, MVP_BARN, MVP_K_WALL, MVP_K_WINDOW, MVP_K_DOOR, MVP_K_PLINTH, MVP_K_POST, MVP_K_GABLE, MVP_K_DORMER, MVP_K_ROOF, MVP_K_CHIMNEY, MVP_I_BAR, MVP_I_BARCORNER, MVP_I_BARREL, MVP_I_BARRELRACK, MVP_I_BENCH, MVP_I_BOOKS, MVP_I_BOTTLE, MVP_I_BOTTLECRATE, MVP_I_CHAIR, MVP_I_CHANDELIER, MVP_I_CRATE, MVP_I_DOOR, MVP_I_FIREPLACE, MVP_I_HALFWALL, MVP_I_JUG, MVP_I_LANTERN, MVP_I_MUG, MVP_I_PLATE, MVP_I_POST, MVP_I_POTRACK, MVP_I_RUG, MVP_I_SACK, MVP_I_SHELF, MVP_I_STAIRS, MVP_I_STOOL, MVP_I_TABLE, MVP_K_DOORWAY, MVP_K_LEAF_L, MVP_K_LEAF_R, MVP_DUMMY, MVP_BOULDER_A, MVP_BOULDER_B, MVP_LAMP, MVP_BOOTH, MVP_FENCE, MVP_SIGN, MVP_COTTAGE_RED, MVP_HAY_CART, MVP_GUARD_BOOTH, MVP_COUNT } MvPropId;

// a box in a model's own space
typedef struct MvBox3 {
  v3 lo, hi;
} MvBox3;

// each model's x, y (height) and z extent in metres as cooked: the scale that fits a footprint
hz_global const v3 mv_prop_size[MVP_COUNT] = {{7.7f, 12.0f, 7.9f}, {12.0f, 10.6f, 8.4f}, {6.6f, 10.0f, 8.9f}, {18.5f, 24.0f, 21.0f}, {16.5f, 22.0f, 16.8f}, {17.0f, 26.0f, 13.2f}, {8.8f, 13.0f, 4.3f}, {2.4f, 1.0f, 2.4f}, {2.6f, 2.5f, 2.6f}, {22.9f, 14.82f, 17.4f}, {12.0f, 10.0f, 10.9f}, {3.0f, 2.8f, 0.75f}, {2.93f, 2.71f, 0.75f}, {2.8f, 2.57f, 0.8f}, {3.2f, 2.19f, 0.88f}, {0.76f, 2.93f, 0.97f}, {3.8f, 3.2f, 0.74f}, {2.74f, 2.77f, 2.25f}, {3.06f, 2.09f, 3.2f}, {1.83f, 3.0f, 1.86f}, {2.6f, 1.36f, 0.9f}, {1.8f, 1.29f, 1.64f}, {0.88f, 0.95f, 0.88f}, {1.32f, 1.5f, 1.26f}, {1.7f, 0.64f, 0.72f}, {0.32f, 0.26f, 0.32f}, {0.1f, 0.3f, 0.1f}, {0.7f, 0.5f, 0.7f}, {0.7f, 1.1f, 0.82f}, {1.6f, 1.45f, 1.66f}, {1.06f, 0.75f, 1.06f}, {1.96f, 2.3f, 0.52f}, {2.4f, 2.44f, 1.12f}, {2.0f, 1.11f, 0.46f}, {0.22f, 0.32f, 0.22f}, {0.4f, 0.5f, 0.18f}, {0.16f, 0.14f, 0.12f}, {0.3f, 0.16f, 0.38f}, {2.04f, 3.0f, 0.94f}, {1.0f, 1.07f, 0.8f}, {2.6f, 0.25f, 1.52f}, {0.54f, 0.6f, 0.48f}, {1.78f, 2.0f, 0.46f}, {2.9f, 3.1f, 2.22f}, {0.54f, 0.5f, 0.54f}, {2.0f, 0.73f, 0.94f}, {2.8f, 2.57f, 0.8f}, {0.62f, 2.06f, 0.48f}, {0.62f, 2.06f, 0.5f}, {1.6f, 1.9f, 0.94f}, {1.8f, 1.408f, 1.588f}, {1.5f, 1.338f, 1.474f}, {1.05f, 3.6f, 1.99f}, {2.4f, 2.9f, 1.86f}, {2.3f, 1.4f, 0.34f}, {2.04f, 2.4f, 0.63f}, {7.0f, 6.84f, 5.97f}, {0.494f, 0.438f, 1.0f}, {0.988f, 0.975f, 0.85f}};

// a model or kit piece the street furniture records in the visual pass (mv_props.c spawns it): the prop, where, turned, and its scale
typedef struct MvDeco {
  v3 pos, scale;
  f32 yaw;
  u32 prop;
} MvDeco;
#define MV_DECOS 4096

typedef struct MvScene {
  HzHandleT(RendererInstanceBatch) batch[MV_SCENE_PARTS];
  u32 slot_of[MV_SCENE_PARTS];
  u32 count;
  HzHandleT(RendererMaterial) mat[MV_SLOT_COUNT];
  // the forest: one tree mesh per variant (bark, leaves) drawn at every spot of that variant
  v3 chimney[16];  // flue tops the smoke loops start on
  u32 chimney_n;
  v3 lantern[MV_LANTERNS]; // where the lantern props hang
  u32 lantern_n;
  MvDeco deco[MV_DECOS]; // the street furniture's pieces
  u32 deco_n;
  v4 stack[16]; // the houses' chimney stacks for the kit piece: x, z, base y, height
  u32 stack_n;
  EcsEntity hearth_light; // the inn fire's point light, flickered every frame
  b32 built;
} MvScene;

typedef struct MvBuild {
  MeshBuilder mb;
  MvObb *furn; // collide pass only
  u32 furn_n;
  ArenaAllocator *scratch; // reset after every extruded wall
  Allocator alloc;         // the persistent arena the finish result lives in
  const MvTerrain *terrain;
  b32 collide;
  v3 chimney[16];
  u32 chimney_n;
  v3 lantern[MV_LANTERNS];
  u32 lantern_n;
  v4 stack[16];
  u32 stack_n;
  MvDeco deco[MV_DECOS];
  u32 deco_n;
} MvBuild;

// a wall's frame: local +X along the wall, +Z outward, the inner face at z = 0
typedef struct MvFrame {
  v3 origin;
  f32 yaw, len, thick;
} MvFrame;

typedef struct MvHole {
  f32 x0, y0, x1, y1;
  b32 door;
} MvHole;


hz_internal v3 mv_local(const MvFrame *f, f32 x, f32 y, f32 z) {
  f32 c = m_cosf(f->yaw), s = m_sinf(f->yaw);
  return (v3){f->origin.x + c * x + s * z, f->origin.y + y, f->origin.z - s * x + c * z};
}

hz_internal MeshBuilderStyle mv_st(u32 slot) { return (MeshBuilderStyle){.slot = slot}; }

hz_internal void mv_box(MvBuild *b, u32 slot, v3 c, v3 size, f32 yaw) {
  MeshBuilderStyle st = mv_st(slot);
  mesh_builder_box(&b->mb, &st, m4_trs(c, quat_axis_angle(V3_UP, yaw), V3_ONE), size);
}

hz_internal void mv_furn_add(MvBuild *b, v3 c, quat rot, v3 half) {
  if (b->furn && b->furn_n < MV_FURN_MAX)
    b->furn[b->furn_n++] = (MvObb){.c = c, .half = half, .rot = rot};
}

hz_internal void mv_solid(MvBuild *b, v3 c, v3 half, f32 yaw) {
  if (b->collide)
    mesh_builder_collider_box(&b->mb, c, quat_axis_angle(V3_UP, yaw), half);
}

// a cylinder (a barrel)
hz_internal void mv_solid_cylinder(MvBuild *b, v3 c, f32 radius, f32 height) {
  if (!b->collide)
    return;
  mesh_builder_collider_cylinder(&b->mb, c, quat_identity(), radius, radius, height, 8);
  mv_furn_add(b, c, quat_identity(), (v3){radius, height * 0.5f, radius});
}

// what a person can touch of each model: its geometry below 3 m, x and z bounds over those heights, y from the ground
hz_global const MvBox3 mv_prop_foot[MVP_COUNT] = {
  {{-3.819f, 0.0f, -3.233f}, {3.436f, 3.0f, 3.221f}}, // house_timber
  {{-5.902f, 0.0f, -3.827f}, {5.8f, 3.0f, 4.206f}}, // farmhouse
  {{-3.136f, 0.0f, -4.429f}, {3.136f, 3.0f, 4.425f}}, // cottage
  {{-9.239f, 0.0f, -10.473f}, {7.94f, 3.0f, 8.873f}}, // oak_left
  {{-3.979f, 0.0f, -6.12f}, {6.713f, 3.0f, 5.823f}}, // oak_mid
  {{-0.955f, 0.0f, -4.488f}, {6.836f, 3.0f, 4.735f}}, // oak_right
  {{-1.575f, 0.0f, -2.085f}, {1.902f, 3.0f, 2.075f}}, // oak_young
  {{-0.953f, 0.0f, -1.193f}, {0.987f, 0.991f, 0.939f}}, // fern
  {{-1.266f, 0.0f, -1.258f}, {1.3f, 2.532f, 1.289f}}, // bush
  {{-10.47f, 0.0f, -8.0f}, {10.5f, 3.0f, 8.36f}}, // forge: the smithy's walls, front posts and raised floor
  {{-5.759f, 0.0f, -5.378f}, {5.683f, 3.0f, 5.231f}}, // barn
  {{-1.499f, 0.0f, -0.373f}, {1.497f, 2.797f, 0.371f}}, // kit_wall
  {{-1.448f, 0.0f, -0.369f}, {1.47f, 2.697f, 0.369f}}, // kit_window
  {{-1.399f, 0.0f, -0.395f}, {1.399f, 2.561f, 0.397f}}, // kit_door
  {{-1.599f, 0.0f, -0.44f}, {1.596f, 2.185f, 0.44f}}, // kit_plinth
  {{-0.38f, 0.0f, -0.482f}, {0.38f, 2.93f, 0.482f}}, // kit_post
  {{-1.87f, 0.0f, -0.37f}, {1.87f, 3.0f, 0.37f}}, // kit_gable
  {{-1.347f, 0.0f, -1.122f}, {1.336f, 2.767f, 1.119f}}, // kit_dormer
  {{-1.504f, 0.0f, -1.554f}, {1.526f, 2.09f, 1.59f}}, // kit_roof
  {{-0.901f, 0.0f, -0.915f}, {0.913f, 3.0f, 0.912f}}, // kit_chimney
  {{-1.3f, 0.0f, -0.451f}, {1.298f, 1.364f, 0.45f}}, // inn_bar
  {{-0.9f, 0.0f, -0.823f}, {0.886f, 1.286f, 0.795f}}, // inn_barcorner
  {{-0.431f, 0.0f, -0.433f}, {0.432f, 0.95f, 0.432f}}, // inn_barrel
  {{-0.657f, 0.0f, -0.633f}, {0.659f, 1.5f, 0.632f}}, // inn_barrelrack
  {{-0.85f, 0.0f, -0.34f}, {0.845f, 0.637f, 0.356f}}, // inn_bench
  {{-0.159f, 0.0f, -0.147f}, {0.145f, 0.258f, 0.163f}}, // inn_books
  {{-0.054f, 0.0f, -0.05f}, {0.054f, 0.3f, 0.05f}}, // inn_bottle
  {{-0.35f, 0.0f, -0.349f}, {0.349f, 0.503f, 0.344f}}, // inn_bottlecrate
  {{-0.339f, 0.0f, -0.396f}, {0.338f, 1.1f, 0.394f}}, // inn_chair
  {{-0.8f, 0.0f, -0.832f}, {0.8f, 1.447f, 0.832f}}, // inn_chandelier
  {{-0.532f, 0.0f, -0.528f}, {0.53f, 0.75f, 0.53f}}, // inn_crate
  {{-0.975f, 0.0f, -0.264f}, {0.972f, 2.3f, 0.253f}}, // inn_door
  {{-1.185f, 0.0f, -0.56f}, {1.197f, 2.442f, 0.56f}}, // inn_fireplace
  {{-1.0f, 0.0f, -0.232f}, {1.0f, 1.106f, 0.232f}}, // inn_halfwall
  {{-0.096f, 0.0f, -0.098f}, {0.1f, 0.32f, 0.097f}}, // inn_jug
  {{-0.2f, 0.0f, -0.09f}, {0.195f, 0.5f, 0.087f}}, // inn_lantern
  {{-0.068f, 0.0f, -0.055f}, {0.075f, 0.14f, 0.047f}}, // inn_mug
  {{-0.149f, 0.0f, -0.079f}, {0.133f, 0.162f, 0.184f}}, // inn_plate
  {{-1.024f, 0.0f, -0.469f}, {1.025f, 3.0f, 0.471f}}, // inn_post
  {{-0.491f, 0.0f, -0.402f}, {0.49f, 1.066f, 0.356f}}, // inn_potrack
  {{-1.3f, 0.0f, -0.583f}, {1.298f, 0.246f, 0.723f}}, // inn_rug
  {{-0.261f, 0.0f, -0.232f}, {0.267f, 0.6f, 0.232f}}, // inn_sack
  {{-0.89f, 0.0f, -0.226f}, {0.891f, 2.0f, 0.225f}}, // inn_shelf
  {{-1.451f, 0.0f, -1.111f}, {1.451f, 3.0f, 1.111f}}, // inn_stairs
  {{-0.254f, 0.0f, -0.255f}, {0.256f, 0.5f, 0.255f}}, // inn_stool
  {{-0.999f, 0.0f, -0.467f}, {0.999f, 0.728f, 0.466f}}, // inn_table
  {{-1.4f, 0.0f, -0.399f}, {1.399f, 2.561f, 0.398f}}, // kit_doorway
  {{0.0f, 0.098f, -0.134f}, {0.62f, 2.154f, 0.341f}}, // kit_door_leaf_l
  {{-0.62f, 0.098f, -0.108f}, {0.0f, 2.154f, 0.387f}}, // kit_door_leaf_r
  {{-0.799f, 0.0f, -0.472f}, {0.799f, 1.9f, 0.472f}}, // training_dummy
  {{-0.9f, 0.0f, -0.794f}, {0.9f, 1.408f, 0.794f}}, // rock_boulder_a
  {{-0.75f, 0.0f, -0.737f}, {0.75f, 1.338f, 0.737f}}, // rock_boulder_b
  {{-0.35f, 0.0f, -0.45f}, {0.15f, 3.0f, 0.15f}}, // lamp_post: the plinth and post
  {{-1.2f, 0.0f, -0.9f}, {1.2f, 2.9f, 0.95f}}, // baker_booth
  {{-1.0f, 0.0f, -0.15f}, {1.0f, 1.3f, 0.15f}}, // fence_section
  {{-0.3f, 0.0f, -0.3f}, {0.3f, 2.4f, 0.3f}}, // signpost: the base and post
  {{-3.3f, 0.0f, -2.8f}, {3.3f, 3.0f, 2.8f}}, // red_cottage: its walls
  {{-0.24f, 0.0f, -0.48f}, {0.24f, 0.438f, 0.48f}}, // hay_cart: its bed and bales
  {{-0.47f, 0.0f, -0.4f}, {0.47f, 0.36f, 0.4f}},    // guard_booth: the counter and the posts' plinths
};

// a model's box placed like its entity (T*R*S): world centre and half extents
hz_internal void mv_box_world(MvBox3 bx, v3 pos, quat rot, v3 scale, v3 *centre, v3 *half) {
  v3 mid = {(bx.lo.x + bx.hi.x) * 0.5f * scale.x, (bx.lo.y + bx.hi.y) * 0.5f * scale.y, (bx.lo.z + bx.hi.z) * 0.5f * scale.z};
  *centre = v3_add(pos, quat_rotate(rot, mid));
  *half = (v3){(bx.hi.x - bx.lo.x) * 0.5f * scale.x, (bx.hi.y - bx.lo.y) * 0.5f * scale.y, (bx.hi.z - bx.lo.z) * 0.5f * scale.z};
}

// the props people stand beside, never on: the inn's furniture (not its stairs or rugs), the yard's dummies, the dressing, booths, fences, lamps and signs
hz_internal b32 mv_id_furniture(u32 id) {
  return (id >= MVP_I_BAR && id <= MVP_I_TABLE && id != MVP_I_STAIRS && id != MVP_I_RUG) || id == MVP_DUMMY || id == MVP_BOULDER_A || id == MVP_BOULDER_B || id == MVP_LAMP ||
         id == MVP_BOOTH || id == MVP_FENCE || id == MVP_SIGN || id == MVP_HAY_CART || id == MVP_GUARD_BOOTH;
}

// a collider fitted to a model as the visual pass places it: its geometry below 3 m
hz_internal void mv_prop_solid_q(MvBuild *b, u32 id, v3 pos, quat rot, v3 scale) {
  if (!b->collide)
    return;
  v3 c, h;
  mv_box_world(mv_prop_foot[id], pos, rot, scale, &c, &h);
  mesh_builder_collider_box(&b->mb, c, rot, h);
  if (mv_id_furniture(id))
    mv_furn_add(b, c, rot, h);
}

hz_internal void mv_prop_solid(MvBuild *b, u32 id, v3 pos, f32 yaw, v3 scale) { mv_prop_solid_q(b, id, pos, quat_axis_angle(V3_UP, yaw), scale); }

// the smithy's colliders in model space, measured on forge.glb: its floor in three plank bands (0.72, 0.80, 0.90), the back
// wall, the side walls, the hearth and the counters and barrel stacks along its open front, so people stand on its boards, not on a box over the room
hz_global const MvBox3 mv_forge_parts[] = {
  {{-11.45f, 0.0f, -8.7f}, {-4.6f, 0.72f, 8.7f}}, {{-4.6f, 0.0f, -8.7f}, {3.8f, 0.80f, 8.7f}}, {{3.8f, 0.0f, -8.7f}, {11.45f, 0.90f, 8.7f}},
  {{-11.45f, 0.0f, -8.7f}, {11.45f, 3.0f, -6.6f}},                                                                      // back wall
  {{-11.45f, 0.0f, -6.6f}, {-9.4f, 3.0f, 8.7f}}, {{9.4f, 0.0f, -6.6f}, {11.45f, 3.0f, 8.7f}},                            // side walls
  {{-4.6f, 0.0f, -0.6f}, {3.4f, 3.0f, 3.8f}},                                                                           // the hearth
  {{-9.4f, 0.72f, 3.8f}, {-4.2f, 1.4f, 5.2f}}, {{4.4f, 0.9f, 4.2f}, {9.4f, 1.4f, 5.2f}},                                  // the counters, on their plank bands
  {{-9.4f, 0.72f, 5.2f}, {-6.0f, 1.4f, 6.6f}}, {{-9.4f, 0.72f, 6.6f}, {-8.4f, 1.4f, 8.0f}}, {{9.2f, 0.9f, 5.8f}, {9.4f, 1.4f, 8.0f}}, // barrel stacks
};
// the guard's open booth in model space (guard_booth.glb): the counter at the front, the two back posts and the two front ones; the guard stands between
hz_global const MvBox3 mv_guard_booth_parts[] = {
  {{-0.47f, 0.0f, -0.13f}, {0.49f, 0.32f, 0.33f}},
  {{-0.45f, 0.0f, -0.42f}, {-0.29f, 0.98f, -0.22f}}, {{0.31f, 0.0f, -0.42f}, {0.47f, 0.98f, -0.22f}},
  {{-0.45f, 0.0f, 0.2f}, {-0.33f, 0.98f, 0.44f}}, {{0.35f, 0.0f, 0.2f}, {0.47f, 0.98f, 0.36f}},
};

// a model's measured collider parts, placed as the visual pass places the model; parts from `furn_from` on are furniture
hz_internal void mv_prop_parts(MvBuild *b, const MvBox3 *parts, u32 n, u32 furn_from, v3 pos, f32 yaw, v3 scale) {
  if (!b->collide)
    return;
  quat rot = quat_axis_angle(V3_UP, yaw);
  for (u32 i = 0; i < n; i++) {
    v3 c, h;
    mv_box_world(parts[i], pos, rot, scale, &c, &h);
    mesh_builder_collider_box(&b->mb, c, rot, h);
    if (i >= furn_from)
      mv_furn_add(b, c, rot, h);
  }
}
#define MV_FORGE_FURN_FROM 7u // the counters and barrel stacks

// where a model of `id` stands to fill a footprint, its front toward the door's side (1 west, 2 east, 3 north, 4 south) and `height` metres tall; the visual and the collider place it alike
typedef struct MvPlace {
  v3 pos, scale;
  f32 yaw;
} MvPlace;

hz_internal MvPlace mv_house_place(const MvTerrain *t, u32 id, f32 x0, f32 x1, f32 z0, f32 z1, u32 door_side, f32 height) {
  f32 y = m_maxf(m_maxf(mv_terrain_y(t, x0, z0), mv_terrain_y(t, x1, z1)), m_maxf(mv_terrain_y(t, x0, z1), mv_terrain_y(t, x1, z0)));
  b32 along_z = door_side <= 2; // the door's wall runs along z: the model's front is that wall
  f32 front = along_z ? z1 - z0 : x1 - x0, depth = along_z ? x1 - x0 : z1 - z0;
  v3 sz = mv_prop_size[id];
  f32 s = m_minf(m_minf(front / sz.x, depth / sz.z), height / sz.y); // uniform, the largest that fits the footprint and the height: a model is never stretched
  f32 yaw = door_side == 1 ? -1.5707963f : door_side == 2 ? 1.5707963f : door_side == 3 ? 3.1415927f : 0.0f;
  return (MvPlace){.pos = {(x0 + x1) * 0.5f, y + 0.25f, (z0 + z1) * 0.5f}, .yaw = yaw, .scale = {s, s, s}};
}

// the smithy model's fire bed on its hearth (model space, measured on the delivered glb), placed with the smithy
#define MV_SMITHY_HEARTH ((v3){0.05f, 1.4f, 3.42f})
hz_internal MvPlace mv_house_place(const MvTerrain *t, u32 id, f32 x0, f32 x1, f32 z0, f32 z1, u32 door_side, f32 height);
hz_internal v3 mv_smithy_hearth(const MvTerrain *t);

// a house model's flue top in model space, measured on the delivered glb: its chimney smoke starts there
hz_internal b32 mv_prop_flue(u32 id, v3 *top) {
  switch (id) {
  case MVP_HOUSE: *top = (v3){2.98f, 12.0f, 0.27f}; return true;
  case MVP_FARMHOUSE: *top = (v3){-5.33f, 10.62f, 0.3f}; return true;
  case MVP_COTTAGE: *top = (v3){0.17f, 10.0f, -2.98f}; return true;
  case MVP_COTTAGE_RED: *top = (v3){0.02f, 6.84f, 2.75f}; return true;
  case MVP_FORGE: *top = (v3){-3.83f, 14.82f, 1.84f}; return true;
  default: return false;
  }
}

// the visual pass: a placed model with a chimney records where its smoke rises, a little over the flue
hz_internal void mv_flue_record(MvBuild *b, u32 id, v3 pos, f32 yaw, v3 scale) {
  v3 top;
  if (b->collide || b->chimney_n >= 16u || !mv_prop_flue(id, &top))
    return;
  v3 local = {top.x * scale.x, top.y * scale.y + 0.3f, top.z * scale.z};
  b->chimney[b->chimney_n++] = v3_add(pos, quat_rotate(quat_axis_angle(V3_UP, yaw), local));
}

hz_internal void mv_house_flue(MvBuild *b, u32 id, f32 x0, f32 x1, f32 z0, f32 z1, u32 door_side, f32 height) {
  MvPlace pl = mv_house_place(b->terrain, id, x0, x1, z0, z1, door_side, height);
  mv_flue_record(b, id, pl.pos, pl.yaw, pl.scale);
}

// the inn's kit chimney on its ridge (mv_props_inn): the piece's base, at 1.9 times the kit's size
hz_internal v3 mv_inn_chimney(const MvHouse *h) {
  f32 wspan = (h->z1 - h->z0) / (f32)h->wings, ridge_y = h->eave + wspan * 0.5f * m_tanf(h->pitch_deg * 0.0174532925f);
  return (v3){h->x1 - 3.5f, ridge_y - 1.8f, h->z0 + 0.5f * wspan};
}
#define MV_INN_CHIMNEY_SCALE 1.9f

// a house in the collide pass: what stands below 3 m (the camera sees its drawn triangles, mv_view.c)
hz_internal void mv_house_collide(MvBuild *b, u32 id, f32 x0, f32 x1, f32 z0, f32 z1, u32 door_side, f32 height) {
  MvPlace pl = mv_house_place(b->terrain, id, x0, x1, z0, z1, door_side, height);
  if (id == MVP_FORGE)
    mv_prop_parts(b, mv_forge_parts, (u32)(sizeof(mv_forge_parts) / sizeof(mv_forge_parts[0])), MV_FORGE_FURN_FROM, pl.pos, pl.yaw, pl.scale);
  else
    mv_prop_solid(b, id, pl.pos, pl.yaw, pl.scale);
}

// where a placement list goes: spawned as entities (the visual pass, w set) or fitted as colliders (the collide pass, b set)
typedef struct MvSink {
  EcsWorld *w;
  struct MvProps *p;
  MvBuild *b;
} MvSink;

// the models a person bumps into in the inn: everything standing on the floor at body height (not the rugs, the chandeliers overhead or what sits on a table)
hz_internal b32 mv_id_solid(u32 id) {
  return id == MVP_I_BARREL || id == MVP_I_BAR || id == MVP_I_BARCORNER || id == MVP_I_FIREPLACE || id == MVP_I_TABLE || id == MVP_I_SHELF ||
         id == MVP_I_CHAIR || id == MVP_I_STOOL || id == MVP_I_BENCH || id == MVP_I_CRATE || id == MVP_I_SACK || id == MVP_I_BARRELRACK || id == MVP_I_BOTTLECRATE ||
         id == MVP_I_HALFWALL || id == MVP_I_POST || id == MVP_I_POTRACK;
}

hz_internal void mv_sink_spawn(MvSink *sk, u32 id, v3 pos, f32 yaw, v3 scale); // mv_props.c
hz_internal void mv_inn_interior_place(MvSink *sk); // mv_props.c

hz_internal void mv_sink_put(MvSink *sk, u32 id, v3 pos, f32 yaw, v3 scale) {
  if (sk->w)
    mv_sink_spawn(sk, id, pos, yaw, scale);
  else if (id == MVP_I_BARREL)
    mv_solid_cylinder(sk->b, (v3){pos.x, pos.y + 0.475f * scale.y, pos.z}, 0.435f * scale.x, 0.95f * scale.y);
  else if (mv_id_solid(id))
    mv_prop_solid(sk->b, id, pos, yaw, scale);
}


// a box in a wall's frame, turned rz about the wall's normal
hz_internal void mv_wbox(MvBuild *b, const MvFrame *f, u32 slot, f32 lx, f32 ly, f32 lz, v3 size, f32 rz) {
  m4 m = m4_mul(m4_trs(f->origin, quat_axis_angle(V3_UP, f->yaw), V3_ONE),
                m4_trs((v3){lx, ly, lz}, quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, rz), V3_ONE));
  MeshBuilderStyle st = mv_st(slot);
  mesh_builder_box(&b->mb, &st, m, size);
}

// a box in a wall's frame with a free rotation
hz_internal void mv_fquat(MvBuild *b, const MvFrame *f, u32 slot, v3 lp, quat q, v3 size) {
  m4 m = m4_mul(m4_trs(f->origin, quat_axis_angle(V3_UP, f->yaw), V3_ONE), m4_trs(lp, q, V3_ONE));
  MeshBuilderStyle st = mv_st(slot);
  mesh_builder_box(&b->mb, &st, m, size);
}

// height of a wall's top edge at x: flat, or a row of gables peaking at apex
hz_internal f32 mv_wall_top(f32 x, f32 len, f32 h, f32 apex, u32 gables) {
  if (!gables)
    return h;
  f32 gw = len / (f32)gables, t = (x - gw * m_floorf(x / gw)) / gw;
  t = x >= len ? 1.0f : t;
  return h + (apex - h) * (1.0f - m_absf(2.0f * t - 1.0f));
}

#define MV_BASE 1.2f
#define MV_INN_HALL_Y 0.35f                                               // the inn hall's floor top
#define MV_INN_UPPER_Y (0.27f + MV_BASE + (6.13f - MV_BASE) * 0.5f + 0.15f) // the upper floor: the decks' top

// a plaster wall over a stone base with real openings, framed in timber, diamond-paned windows
hz_internal void mv_wall(MvBuild *b, const MvFrame *f, f32 h, u32 gables, f32 apex, u32 floors, const MvHole *holes, u32 hole_count, b32 stone, b32 plain) {
  ArenaAllocator *sc = b->scratch;
  arena_reset(sc);
  Allocator sa = make_arena_allocator(sc);
  v2 *outline = ALLOC_ARRAY(&sa, v2, 4 + 2 * gables + 2 + 4 * hole_count);
  u32 n = 0;
  outline[n++] = (v2){0.0f, 0.0f};
  for (u32 i = 0; i < hole_count; i++) { // a door reaches the sill: a notch in the outline (a hole touching the edge would not cut), in rising x
    if (holes[i].y0 > 0.001f)
      continue;
    outline[n++] = (v2){holes[i].x0, 0.0f};
    outline[n++] = (v2){holes[i].x0, holes[i].y1};
    outline[n++] = (v2){holes[i].x1, holes[i].y1};
    outline[n++] = (v2){holes[i].x1, 0.0f};
  }
  outline[n++] = (v2){f->len, 0.0f};
  outline[n++] = (v2){f->len, h};
  for (u32 g = gables; g > 0; g--) {
    f32 gw = f->len / (f32)gables;
    outline[n++] = (v2){((f32)g - 0.5f) * gw, apex};
    if (g > 1)
      outline[n++] = (v2){((f32)g - 1.0f) * gw, h};
  }
  outline[n++] = (v2){0.0f, h};
  PgPoly *polys = ALLOC_ARRAY(&sa, PgPoly, hole_count ? hole_count : 1);
  u32 np = 0;
  for (u32 i = 0; i < hole_count; i++) {
    if (holes[i].y0 <= 0.001f)
      continue;
    v2 *p = ALLOC_ARRAY(&sa, v2, 4);
    p[0] = (v2){holes[i].x0, holes[i].y0};
    p[1] = (v2){holes[i].x1, holes[i].y0};
    p[2] = (v2){holes[i].x1, holes[i].y1};
    p[3] = (v2){holes[i].x0, holes[i].y1};
    polys[np++] = (PgPoly){p, 4};
  }
  PgMesh m;
  pg_mesh_begin(&m, sc, 16384, 65536);
  pg_extrude(&m, &(PgExtrudeDesc){.outline = {outline, n}, .holes = polys, .hole_count = np, .depth = f->thick, .bevel = 0.0f});
  MeshBuilderStyle st = mv_st(MV_TEX_PLASTER);
  mesh_builder_add_pg(&b->mb, &st, m4_trs(f->origin, quat_axis_angle(V3_UP, f->yaw), V3_ONE), &m);
  // a cream skin on the inner face: the room is lit warm by its own lights, so its walls are not the street's lavender
  pg_mesh_begin(&m, sc, 16384, 65536);
  pg_extrude(&m, &(PgExtrudeDesc){.outline = {outline, n}, .holes = polys, .hole_count = np, .depth = 0.02f, .bevel = 0.0f});
  MeshBuilderStyle cream = mv_st(MV_SLOT_CREAM);
  quat wq = quat_axis_angle(V3_UP, f->yaw);
  mesh_builder_add_pg(&b->mb, &cream, m4_trs(v3_add(f->origin, quat_rotate(wq, (v3){0.0f, 0.0f, -0.02f})), wq, V3_ONE), &m);
  if (plain)
    return;
  f32 t = f->thick;
  for (u32 i = 0; i < hole_count; i++) {
    const MvHole *o = &holes[i];
    f32 w = o->x1 - o->x0, hh = o->y1 - o->y0, cx = (o->x0 + o->x1) * 0.5f, cy = (o->y0 + o->y1) * 0.5f;
    f32 fw = 0.16f;
    mv_wbox(b, f, MV_TEX_TIMBER, cx, o->y1 + fw * 0.5f, t, (v3){w + fw * 2.0f, fw, 0.2f}, 0.0f);
    mv_wbox(b, f, MV_TEX_TIMBER, o->x0 - fw * 0.5f, cy, t, (v3){fw, hh + fw, 0.2f}, 0.0f);
    mv_wbox(b, f, MV_TEX_TIMBER, o->x1 + fw * 0.5f, cy, t, (v3){fw, hh + fw, 0.2f}, 0.0f);
    if (!o->door) {
      mv_wbox(b, f, MV_TEX_TIMBER, cx, o->y0 - fw * 0.5f, t + 0.06f, (v3){w + fw * 3.0f, fw * 1.2f, 0.3f}, 0.0f);
      mv_wbox(b, f, MV_SLOT_GLASS, cx, cy, t * 0.92f, (v3){w, hh, 0.06f}, 0.0f);
      mv_wbox(b, f, MV_TEX_TIMBER, cx, cy, t * 0.95f, (v3){0.06f, hh, 0.1f}, 0.0f);
      mv_wbox(b, f, MV_TEX_TIMBER, cx, cy, t * 0.95f, (v3){w, 0.06f, 0.1f}, 0.0f);
      f32 hw = w * 0.5f, hhh = hh * 0.5f, len = m_sqrtf(hw * hw + hhh * hhh), a = m_atan2f(hhh, hw);
      mv_wbox(b, f, MV_TEX_TIMBER, cx - hw * 0.5f, cy + hhh * 0.5f, t * 0.95f, (v3){len, 0.05f, 0.09f}, a);
      mv_wbox(b, f, MV_TEX_TIMBER, cx + hw * 0.5f, cy + hhh * 0.5f, t * 0.95f, (v3){len, 0.05f, 0.09f}, -a);
      mv_wbox(b, f, MV_TEX_TIMBER, cx + hw * 0.5f, cy - hhh * 0.5f, t * 0.95f, (v3){len, 0.05f, 0.09f}, a);
      mv_wbox(b, f, MV_TEX_TIMBER, cx - hw * 0.5f, cy - hhh * 0.5f, t * 0.95f, (v3){len, 0.05f, 0.09f}, -a);
    }
  }
  if (stone)
    mv_wbox(b, f, MV_TEX_STONE, f->len * 0.5f, MV_BASE * 0.5f, t + 0.02f, (v3){f->len + 0.1f, MV_BASE, 0.16f}, 0.0f);
  f32 post = 0.26f, st_h = (h - MV_BASE) / (f32)floors;
  u32 bays = (u32)m_floorf(f->len / 3.6f);
  bays = bays < 1 ? 1 : bays;
  f32 step = f->len / (f32)bays;
  for (u32 i = 0; i <= bays; i++) {
    f32 x = (f32)i * step;
    f32 top = mv_wall_top(x, f->len, h, apex, gables);
    mv_wbox(b, f, MV_TEX_TIMBER, x, (top + MV_BASE) * 0.5f, t, (v3){post, top - MV_BASE, 0.22f}, 0.0f);
    if (i < bays) {
      f32 xm = x + step * 0.5f;
      for (u32 k = 0; k < floors; k++) {
        f32 y0 = MV_BASE + (f32)k * st_h;
        mv_wbox(b, f, MV_TEX_TIMBER, xm, y0 + st_h * 0.62f, t, (v3){step - post, 0.18f, 0.2f}, 0.0f);
        if ((i + k) % 2 == 0) {
          f32 rise = st_h * 0.5f;
          mv_wbox(b, f, MV_TEX_TIMBER, xm, y0 + 0.1f + rise * 0.5f, t + 0.02f, (v3){m_sqrtf(step * step + rise * rise), 0.15f, 0.15f}, m_atan2f(rise, step));
        }
      }
    }
  }
  for (u32 k = 0; k <= floors; k++) {
    f32 y = k == floors ? h - 0.1f : MV_BASE + (f32)k * st_h;
    f32 over = k > 0 && k < floors ? 0.3f : 0.0f;
    mv_wbox(b, f, MV_TEX_TIMBER, f->len * 0.5f, y, t + over * 0.5f, (v3){f->len, 0.3f, 0.26f + over}, 0.0f);
  }
  for (u32 g = 0; g < gables; g++) {
    f32 gw = f->len / (f32)gables, hl = gw * 0.5f, x0 = (f32)g * gw, rise = apex - h, ang = m_atan2f(rise, hl), ln = m_sqrtf(hl * hl + rise * rise);
    mv_wbox(b, f, MV_TEX_TIMBER, x0 + hl * 0.5f, h + rise * 0.5f, t + 0.02f, (v3){ln, 0.22f, 0.22f}, ang);
    mv_wbox(b, f, MV_TEX_TIMBER, x0 + hl * 1.5f, h + rise * 0.5f, t + 0.02f, (v3){ln, 0.22f, 0.22f}, -ang);
    mv_wbox(b, f, MV_TEX_TIMBER, x0 + hl, h + rise * 0.55f, t, (v3){0.22f, rise * 1.1f, 0.2f}, 0.0f);
  }
}

// windows on every storey in bays along a wall of length len, skipping the door on the ground floor
hz_internal u32 mv_wall_holes(MvHole *out, const MvHouse *h, f32 len, f32 hh, b32 has_door, f32 door_at) {
  u32 n = 0;
  if (has_door)
    out[n++] = (MvHole){door_at - h->door_w * 0.5f, 0.0f, door_at + h->door_w * 0.5f, h->door_h, true};
  f32 st = (hh - MV_BASE) / (f32)h->floors;
  u32 bays = (u32)m_floorf(len / 3.8f);
  for (u32 i = 0; i < bays; i++) {
    f32 cx = ((f32)i + 0.5f) * len / (f32)bays;
    b32 near_door = has_door && m_absf(cx - door_at) < h->door_w * 0.5f + 1.3f;
    for (u32 k = 0; k < h->floors; k++) {
      if (near_door && k == 0)
        continue;
      f32 y = MV_BASE + (f32)k * st + 0.45f;
      out[n++] = (MvHole){cx - 0.65f, y, cx + 0.65f, y + m_minf(1.45f, st - 0.7f), false};
    }
  }
  return n;
}

// one roof slab from a ridge line out to an eave edge, shingles curled up at an outer eave
hz_internal void mv_slab(MvBuild *b, b32 ridge_x, f32 along_c, f32 u_ridge, f32 u_edge, f32 ridge_y, f32 pitch, f32 length, b32 curl) {
  f32 s = u_edge > u_ridge ? 1.0f : -1.0f, d = m_absf(u_edge - u_ridge), cp = m_cosf(pitch), tp = m_tanf(pitch);
  f32 ls = d / cp + 0.1f, uc = (u_ridge + u_edge) * 0.5f, yc = ridge_y - d * 0.5f * tp - 0.17f / cp;
  f32 a = ridge_x ? s * pitch : -s * pitch;
  quat q = ridge_x ? quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, a) : quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, a);
  MeshBuilderStyle st = mv_st(MV_TEX_SHINGLE);
  v3 c = ridge_x ? (v3){along_c, yc, uc} : (v3){uc, yc, along_c};
  mesh_builder_box(&b->mb, &st, m4_trs(c, q, V3_ONE), ridge_x ? (v3){length, 0.34f, ls} : (v3){ls, 0.34f, length});
  if (!curl)
    return;
  f32 pc = pitch - 0.5f, ue = u_edge + s * (0.5f * m_cosf(pc)), ye = ridge_y - d * tp - 0.5f * m_sinf(pc) - 0.17f;
  a = ridge_x ? s * pc : -s * pc;
  q = ridge_x ? quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, a) : quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, a);
  c = ridge_x ? (v3){along_c, ye, ue} : (v3){ue, ye, along_c};
  mesh_builder_box(&b->mb, &st, m4_trs(c, q, V3_ONE), ridge_x ? (v3){length, 0.3f, 1.1f} : (v3){1.1f, 0.3f, length});
}

// a dormer with a diamond-paned window on a roof slope; s is the slope's side, d the distance of its front from the ridge
hz_internal void mv_dormer(MvBuild *b, b32 ridge_x, f32 along_c, f32 u_ridge, f32 s, f32 d, f32 ridge_y, f32 tp) {
  f32 uf = u_ridge + s * d, yb = ridge_y - d * tp - 0.4f, w = 2.0f, hgt = 2.4f, dep = 2.8f;
  f32 uc = uf - s * dep * 0.5f;
  v3 pc = ridge_x ? (v3){along_c, yb + hgt * 0.5f, uc} : (v3){uc, yb + hgt * 0.5f, along_c};
  v3 sz = ridge_x ? (v3){w, hgt, dep} : (v3){dep, hgt, w};
  mv_box(b, MV_TEX_PLASTER, pc, sz, 0.0f);
  f32 gu = uf + s * 0.03f;
  v3 gc = ridge_x ? (v3){along_c, yb + 1.25f, gu} : (v3){gu, yb + 1.25f, along_c};
  v3 gs = ridge_x ? (v3){1.0f, 1.2f, 0.06f} : (v3){0.06f, 1.2f, 1.0f};
  mv_box(b, MV_SLOT_GLASS, gc, gs, 0.0f);
  v3 fc = ridge_x ? (v3){along_c, yb + 1.25f, uf + s * 0.05f} : (v3){uf + s * 0.05f, yb + 1.25f, along_c};
  mv_box(b, MV_TEX_TIMBER, fc, ridge_x ? (v3){1.2f, 0.1f, 0.1f} : (v3){0.1f, 0.1f, 1.2f}, 0.0f);
  mv_box(b, MV_TEX_TIMBER, fc, ridge_x ? (v3){0.08f, 1.3f, 0.1f} : (v3){0.1f, 1.3f, 0.08f}, 0.0f);
  f32 top = yb + hgt;
  for (u32 k = 0; k < 2; k++) {
    f32 o = k == 0 ? -0.62f : 0.62f, a = 0.85f;
    v3 c = ridge_x ? (v3){along_c + o, top + 0.45f, uc - s * 0.3f} : (v3){uc - s * 0.3f, top + 0.45f, along_c + o};
    MeshBuilderStyle st = mv_st(MV_TEX_SHINGLE);
    if (ridge_x) // the dormer ridge runs along Z, its slabs tilt about Z
      mesh_builder_box(&b->mb, &st, m4_trs(c, quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, k == 0 ? a : -a), V3_ONE), (v3){1.6f, 0.2f, dep + 0.7f});
    else
      mesh_builder_box(&b->mb, &st, m4_trs(c, quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, k == 0 ? -a : a), V3_ONE), (v3){dep + 0.7f, 0.2f, 1.6f});
  }
}

// a lean-to over a door: a sloped shingle roof on two posts
hz_internal void mv_leanto(MvBuild *b, const MvFrame *f, f32 at, f32 w, f32 dh) {
  f32 depth = 2.8f, a = 0.38f;
  mv_fquat(b, f, MV_TEX_SHINGLE, (v3){at, dh + 1.0f, f->thick + depth * 0.5f - 0.2f}, quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, a), (v3){w + 1.2f, 0.22f, depth / m_cosf(a)});
  for (u32 i = 0; i < 2; i++) {
    f32 x = at + (i ? 1.0f : -1.0f) * (w * 0.5f + 0.4f);
    mv_wbox(b, f, MV_TEX_TIMBER, x, (dh + 0.25f) * 0.5f, f->thick + depth - 0.3f, (v3){0.2f, dh + 0.25f, 0.2f}, 0.0f);
  }
}

hz_internal void mv_house(MvBuild *b, const MvHouse *h) {
  f32 t = 0.5f, hh = h->eave - h->y0;
  f32 lx = h->x1 - h->x0, lz = h->z1 - h->z0;
  f32 span = h->ridge_x ? lz : lx, along = h->ridge_x ? lx : lz;
  u32 wings = h->wings ? h->wings : 1;
  f32 wspan = span / (f32)wings, half = wspan * 0.5f, pitch = h->pitch_deg * 0.0174532925f, tp = m_tanf(pitch);
  f32 ridge_y = h->eave + half * tp, apex = hh + half * tp - 0.45f;
  // foundation: a stone ring under the walls
  f32 fcx = (h->x0 + h->x1) * 0.5f, fcz = (h->z0 + h->z1) * 0.5f, fy = h->y0 - 0.15f;
  mv_box(b, MV_TEX_STONE, (v3){fcx, fy, h->z0 - 0.2f}, (v3){lx + 0.8f, 0.8f, 1.0f}, 0.0f);
  mv_box(b, MV_TEX_STONE, (v3){fcx, fy, h->z1 + 0.2f}, (v3){lx + 0.8f, 0.8f, 1.0f}, 0.0f);
  mv_box(b, MV_TEX_STONE, (v3){h->x0 - 0.2f, fy, fcz}, (v3){1.0f, 0.8f, lz}, 0.0f);
  mv_box(b, MV_TEX_STONE, (v3){h->x1 + 0.2f, fy, fcz}, (v3){1.0f, 0.8f, lz}, 0.0f);
  mv_box(b, MV_TEX_FLOOR, (v3){fcx, h->y0 + 0.02f, fcz}, (v3){lx, 0.12f, lz}, 0.0f);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  MvHole *holes = ALLOC_ARRAY(&ta.allocator, MvHole, 48);
  for (u32 i = 0; i < 4; i++) {
    MvFrame frame;
    u32 gables;
    u32 side = i + 1;
    switch (i) {
    case 0: frame = (MvFrame){{h->x0 + t, h->y0, h->z0}, -1.5707963f, lz, t}; gables = h->ridge_x ? wings : 0; break;
    case 1: frame = (MvFrame){{h->x1 - t, h->y0, h->z1}, 1.5707963f, lz, t}; gables = h->ridge_x ? wings : 0; break;
    case 2: frame = (MvFrame){{h->x1, h->y0, h->z0 + t}, 3.1415927f, lx, t}; gables = h->ridge_x ? 0 : wings; break;
    default: frame = (MvFrame){{h->x0, h->y0, h->z1 - t}, 0.0f, lx, t}; gables = h->ridge_x ? 0 : wings; break;
    }
    const MvFrame *f = &frame;
    b32 door = h->door_side == side;
    if (side == 2 && h->open_east) {
      holes[0] = (MvHole){0.6f, 0.0f, f->len - 0.6f, hh - 1.3f, true};
      mv_wall(b, f, hh, gables, apex, h->floors, holes, 1, false, false);
      for (u32 k = 0; k < 4; k++)
        mv_wbox(b, f, MV_TEX_TIMBER, 0.3f + (f32)k * (f->len - 0.6f) / 3.0f, (hh - 1.3f) * 0.5f, t, (v3){0.45f, hh - 1.3f, 0.45f}, 0.0f);
      continue;
    }
    u32 n = mv_wall_holes(holes, h, f->len, hh, door, h->door_at);
    mv_wall(b, f, hh, gables, apex, h->floors, holes, n, true, h->plain);
    if (door && !h->plain)
      mv_leanto(b, &frame, h->door_at, h->door_w, h->door_h);
    if (b->collide) {
      f32 ctr = door ? h->door_at : -1.0f, gap = door ? h->door_w * 0.5f : 0.0f;
      for (u32 k = 0; k < (door ? 2u : 1u); k++) {
        f32 s0 = k == 0 ? 0.0f : ctr + gap, s1 = (k == 0 && door) ? ctr - gap : f->len;
        if (s1 - s0 < 0.1f)
          continue;
        v3 c = mv_local(f, (s0 + s1) * 0.5f, hh * 0.5f, (t + h->kit_out) * 0.5f);
        v3 half3 = (v3){(s1 - s0) * 0.5f, hh * 0.5f, (t + h->kit_out) * 0.5f};
        mv_solid(b, c, half3, f->yaw);
      }
    }
  }
  tctx_temp_allocator_end(ta);
  // the roof: one pair of steep slabs per wing, heavy eaves, dormers on the outer slopes
  f32 u0 = h->ridge_x ? h->z0 : h->x0, ac = h->ridge_x ? fcx : fcz, ov = 1.7f, gov = 1.0f;
  for (u32 w = 0; w < wings && !h->plain; w++) { // a kit building's roof is the kit pieces
    f32 ur = u0 + ((f32)w + 0.5f) * wspan, length = along + gov * 2.0f;
    b32 outer_lo = w == 0, outer_hi = w + 1 == wings;
    mv_slab(b, h->ridge_x, ac, ur, ur - half - (outer_lo ? ov : 0.15f), ridge_y, pitch, length, outer_lo);
    mv_slab(b, h->ridge_x, ac, ur, ur + half + (outer_hi ? ov : 0.15f), ridge_y, pitch, length, outer_hi);
    v3 rc = h->ridge_x ? (v3){ac, ridge_y + 0.05f, ur} : (v3){ur, ridge_y + 0.05f, ac};
    mv_box(b, MV_TEX_TIMBER, rc, h->ridge_x ? (v3){length, 0.3f, 0.5f} : (v3){0.5f, 0.3f, length}, 0.0f);
    u32 dorm = (u32)m_floorf(along / 8.0f);
    for (u32 k = 0; h->floors > 1 && k < dorm; k++) {
      f32 pos = (h->ridge_x ? h->x0 : h->z0) + ((f32)k + 0.5f) * along / (f32)dorm;
      if (outer_lo && !h->plain)
        mv_dormer(b, h->ridge_x, pos, ur, -1.0f, half * 0.62f, ridge_y, tp);
      if (outer_hi && !h->plain)
        mv_dormer(b, h->ridge_x, pos, ur, 1.0f, half * 0.62f, ridge_y, tp);
    }
  }
  // the ground floor's ceiling deck and its dark beams
  if (h->floors > 1 && !h->own_deck) {
    f32 dy = h->y0 + MV_BASE + (hh - MV_BASE) / (f32)h->floors;
    mv_box(b, MV_SLOT_PROP, (v3){fcx, dy, fcz}, (v3){lx - 0.6f, 0.3f, lz - 0.6f}, 0.0f);
    u32 beams = (u32)(lx / 3.0f);
    for (u32 i = 1; i < beams; i++)
      mv_box(b, MV_TEX_TIMBER, (v3){h->x0 + (f32)i * lx / (f32)beams, dy - 0.3f, fcz}, (v3){0.3f, 0.3f, lz - 0.6f}, 0.0f);
  }
  if (h->chimney && !h->plain && !b->collide && b->chimney_n < 16u) { // a plain house has no stack of its own: its model's flue records the smoke
    f32 ca = h->ridge_x ? (h->chimney == 1 ? h->x1 + 1.0f : h->x0 - 1.0f) : (h->chimney == 1 ? h->z1 + 1.0f : h->z0 - 1.0f);
    f32 cu = u0 + span * 0.5f;
    v3 c = h->ridge_x ? (v3){ca, 0.0f, cu} : (v3){cu, 0.0f, ca};
    b->chimney[b->chimney_n++] = (v3){c.x, ridge_y + 2.2f, c.z};
  }
  if (h->chimney && !h->plain) {
    b32 far_end = h->chimney == 1;
    f32 ca = h->ridge_x ? (far_end ? h->x1 + 1.0f : h->x0 - 1.0f) : (far_end ? h->z1 + 1.0f : h->z0 - 1.0f);
    f32 cu = u0 + span * 0.5f;
    v3 c = h->ridge_x ? (v3){ca, 0.0f, cu} : (v3){cu, 0.0f, ca};
    f32 top = ridge_y + 1.6f;
    if (!b->collide && b->stack_n < 16u)
      b->stack[b->stack_n++] = (v4){c.x, c.z, h->y0, top + 0.4f - h->y0};
    mv_solid(b, (v3){c.x, 2.0f, c.z}, (v3){0.85f, 2.0f, 0.85f}, 0.0f);
  }
}

// ---------------------------------------------------------------- props

hz_internal void mv_deco(MvBuild *b, u32 prop, v3 pos, f32 yaw, v3 scale) {
  mv_flue_record(b, prop, pos, yaw, scale);
  if (b->deco_n < MV_DECOS)
    b->deco[b->deco_n++] = (MvDeco){.pos = pos, .scale = scale, .yaw = yaw, .prop = prop};
  else
    log_error("mv_deco: more than % pieces of street furniture", fmt_u32(MV_DECOS));
}

hz_internal void mv_barrel(MvBuild *b, v3 p, f32 s) {
  if (b->collide) { // the barrel's own size
    mv_solid_cylinder(b, (v3){p.x, p.y + 0.475f * s, p.z}, 0.435f * s, 0.95f * s);
    return;
  }
  mv_deco(b, MVP_I_BARREL, p, 0.0f, (v3){s, s, s});
}

hz_internal void mv_table(MvBuild *b, v3 p, f32 w, f32 d) {
  mv_box(b, MV_SLOT_PROP, (v3){p.x, p.y + 0.78f, p.z}, (v3){w, 0.1f, d}, 0.0f);
  f32 lx = w * 0.5f - 0.15f, lz = d * 0.5f - 0.15f;
  for (u32 i = 0; i < 4; i++)
    mv_box(b, MV_SLOT_PROP, (v3){p.x + ((i & 1) ? lx : -lx), p.y + 0.37f, p.z + ((i & 2) ? lz : -lz)}, (v3){0.12f, 0.74f, 0.12f}, 0.0f);
  mv_solid(b, (v3){p.x, p.y + 0.4f, p.z}, (v3){w * 0.5f, 0.4f, d * 0.5f}, 0.0f);
}

hz_internal void mv_chair(MvBuild *b, v3 p, f32 yaw) {
  f32 c = m_cosf(yaw), s = m_sinf(yaw);
  mv_box(b, MV_SLOT_PROP, (v3){p.x, p.y + 0.46f, p.z}, (v3){0.5f, 0.08f, 0.5f}, yaw);
  mv_box(b, MV_SLOT_PROP, (v3){p.x + s * 0.23f, p.y + 0.9f, p.z + c * 0.23f}, (v3){0.5f, 0.8f, 0.07f}, yaw);
  for (u32 i = 0; i < 4; i++) {
    f32 ox = (i & 1) ? 0.2f : -0.2f, oz = (i & 2) ? 0.2f : -0.2f;
    mv_box(b, MV_SLOT_PROP, (v3){p.x + c * ox + s * oz, p.y + 0.22f, p.z - s * ox + c * oz}, (v3){0.07f, 0.44f, 0.07f}, yaw);
  }
}

// the plaza's dressing (the targets): two low mossy boulders at its rim
#define MV_PLAZA_BOULDERS 2u
typedef struct MvBoulderSpot {
  v3 pos;
  f32 yaw;
  u32 prop;
} MvBoulderSpot;
hz_global const MvBoulderSpot mv_plaza_boulders[MV_PLAZA_BOULDERS] = {{{11.0f, 0.0f, 7.2f}, 0.6f, MVP_BOULDER_A}, {{11.4f, 0.0f, 1.5f}, 2.3f, MVP_BOULDER_B}};
#define MV_BOULDER_SCALE ((v3){0.85f, 0.85f, 0.85f}) // uniform: a squashed rock reads as a stretched model

// the targets' dressing round the plaza: barrels, crates and stone blocks by the smithy fence, a table and benches on the street verge
typedef struct MvDressSpot {
  u32 prop;
  f32 x, z, yaw, scale, up; // up: metres above the ground (a crate stacked on a crate)
} MvDressSpot;
#define MV_PLAZA_DRESS 14u
hz_global const MvDressSpot mv_plaza_dressing[MV_PLAZA_DRESS] = {
    {MVP_I_BARREL, -17.9f, 3.1f, 0.0f, 1.15f, 0.0f},   {MVP_I_BARREL, -17.4f, 2.0f, 0.7f, 1.15f, 0.0f},  {MVP_I_BARREL, -18.4f, 2.4f, 1.9f, 1.1f, 0.0f},
    {MVP_BOULDER_B, -17.2f, 0.4f, 1.1f, 0.42f, -0.1f}, {MVP_BOULDER_A, -17.6f, -0.9f, 2.6f, 0.36f, -0.08f},
    {MVP_I_CRATE, -17.6f, -10.6f, 0.3f, 1.0f, 0.0f},   {MVP_I_CRATE, -17.9f, -11.7f, -0.2f, 1.0f, 0.0f}, {MVP_I_CRATE, -17.7f, -11.1f, 0.5f, 0.9f, 0.75f},
    {MVP_I_SACK, -17.1f, -9.6f, 0.9f, 1.1f, 0.0f},
    {MVP_I_TABLE, -6.0f, 15.5f, 0.0f, 1.3f, 0.0f},     {MVP_I_BENCH, -6.0f, 14.55f, 0.0f, 1.15f, 0.0f},  {MVP_I_BENCH, -6.0f, 16.45f, 3.1416f, 1.15f, 0.0f},
    {MVP_COTTAGE_RED, -14.0f, 27.5f, 2.2f, 1.0f, 0.0f}, // the red-roofed cottage across the street, its door toward the plaza
    {MVP_HAY_CART, 15.6f, -10.6f, 0.0f, 3.2f, 0.0f},    // the hay wagon before the inn's west front, side-on to the plaza
};

// the road verges: small half-buried stones along the cart roads beyond the village, every few metres on either side
hz_internal void mv_road_stones(MvBuild *b) {
  if (b->collide)
    return;
  for (u32 ri = 0; ri < MV_ROAD_COUNT; ri++) {
    const MvRoadRow *road = &mv_roads[ri];
    for (u32 s = 0; s + 1 < road->count; s++) {
      const f32 *pa = mv_road_points + (road->first + s) * 2, *pb = pa + 2;
      f32 dx = pb[0] - pa[0], dz = pb[1] - pa[1], len = m_sqrtf(dx * dx + dz * dz);
      if (len < 0.5f)
        continue;
      f32 ux = dx / len, uz = dz / len;
      for (f32 at = 2.0f; at < len; at += 5.5f) {
        u32 h = (u32)((pa[0] + ux * at) * 131.0f + (pa[1] + uz * at) * 977.0f) * 2654435761u;
        f32 x = pa[0] + ux * at, z = pa[1] + uz * at;
        if ((h & 7u) > 2u || x * x + z * z < 52.0f * 52.0f)
          continue;
        f32 side = (h & 8u) ? 1.0f : -1.0f, off = road->width * 0.5f - 0.3f + (f32)(h >> 8 & 255u) * 0.0025f;
        x += -uz * side * off;
        z += ux * side * off;
        f32 k = 0.2f + (f32)(h >> 16 & 255u) * 0.0009f;
        mv_deco(b, (h & 16u) ? MVP_BOULDER_A : MVP_BOULDER_B, (v3){x, mv_terrain_y(b->terrain, x, z) - 0.06f, z}, (f32)(h >> 24) * 0.0246f, v3_scale(V3_ONE, k));
      }
    }
  }
}

hz_internal void mv_plaza_dress(MvBuild *b) {
  for (u32 i = 0; i < MV_PLAZA_DRESS; i++) {
    const MvDressSpot *k = &mv_plaza_dressing[i];
    v3 p = {k->x, mv_terrain_y(b->terrain, k->x, k->z) + k->up, k->z};
    if (b->collide && k->up == 0.0f && (k->prop == MVP_I_BARREL || mv_id_solid(k->prop) || k->prop >= MVP_BOULDER_A))
      mv_prop_solid(b, k->prop, p, k->yaw, v3_scale(V3_ONE, k->scale));
    else if (!b->collide)
      mv_deco(b, k->prop, p, k->yaw, v3_scale(V3_ONE, k->scale));
  }
  for (u32 i = 0; i < MV_PLAZA_BOULDERS; i++) {
    const MvBoulderSpot *k = &mv_plaza_boulders[i];
    v3 p = {k->pos.x, mv_terrain_y(b->terrain, k->pos.x, k->pos.z) - 0.3f, k->pos.z};
    if (b->collide)
      mv_prop_solid(b, k->prop, p, k->yaw, MV_BOULDER_SCALE);
    else
      mv_deco(b, k->prop, p, k->yaw, MV_BOULDER_SCALE);
  }
}

// a straight fence from `a` to `e`
hz_internal void mv_fence(MvBuild *b, v3 a, v3 e) {
  v3 d = v3_sub(e, a);
  f32 len = m_sqrtf(d.x * d.x + d.z * d.z);
  f32 yaw = m_atan2f(d.x, d.z);
  if (b->collide) { // the kit post's thickness and height, along the straight line the posts stand on
    quat q = quat_mul(quat_axis_angle(V3_UP, yaw), quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, -m_atan2f(d.y, len)));
    v3 c = {(a.x + e.x) * 0.5f, (a.y + e.y) * 0.5f + 0.585f, (a.z + e.z) * 0.5f}, h = {0.11f, 0.585f, m_sqrtf(len * len + d.y * d.y) * 0.5f};
    mesh_builder_collider_box(&b->mb, c, q, h);
    mv_furn_add(b, c, q, h);
    return;
  }
  u32 bays = (u32)m_maxf(1.0f, m_roundf(len / 2.0f)); // the fence bay end to end at its own 2 m post spacing, one uniform scale fitting the run
  f32 sc = len / (f32)bays / 2.0f;
  for (u32 i = 0; i < bays; i++) {
    f32 t = ((f32)i + 0.5f) / (f32)bays;
    mv_deco(b, MVP_FENCE, (v3){a.x + d.x * t, a.y + d.y * t, a.z + d.z * t}, yaw - 1.5707963f, v3_scale(V3_ONE, sc));
  }
}

// a lantern: the visual pass records where mv_props.c hangs the prop
hz_internal void mv_lantern(MvBuild *b, v3 p) {
  if (!b->collide && b->lantern_n < MV_LANTERNS)
    b->lantern[b->lantern_n++] = p;
}

// a lamp post standing on p, its lantern arm reaching along the yaw (pi/2 is east)
hz_internal void mv_lamp_post(MvBuild *b, v3 p, f32 yaw) {
  quat q = quat_axis_angle(V3_UP, yaw);
  if (!b->collide) { // the lamp post: its post axis (model -0.1, -0.15) stands on p
    v3 axis = quat_rotate(q, (v3){-0.1f, 0.0f, -0.15f});
    mv_deco(b, MVP_LAMP, (v3){p.x - axis.x, p.y, p.z - axis.z}, yaw, V3_ONE);
  }
  mv_solid(b, (v3){p.x, p.y + 1.9f, p.z}, (v3){0.12f, 1.9f, 0.12f}, 0.0f);
}

hz_internal void mv_hash_pos(u32 i, f32 *u, f32 *v, f32 *w) {
  Mulberry32_State rng;
  mulberry32_seed(&rng, i * 2654435761u + 17u);
  *u = (f32)(mulberry32_next(&rng) & 0xffffu) / 65535.0f;
  *v = (f32)(mulberry32_next(&rng) & 0xffffu) / 65535.0f;
  *w = (f32)(mulberry32_next(&rng) & 0xffffu) / 65535.0f;
}

hz_internal void mv_hay(MvBuild *b, v3 p, f32 yaw) {
  if (b->collide) { // three sacks in a row and one on top
    f32 s = m_sinf(yaw), c = m_cosf(yaw);
    for (u32 i = 0; i < 3; i++) {
      f32 o = ((f32)i - 1.0f) * 0.7f;
      mv_prop_solid(b, MVP_I_SACK, (v3){p.x + c * o, p.y, p.z - s * o}, yaw + 1.5707963f, (v3){1.15f, 1.15f, 1.15f});
    }
    mv_prop_solid(b, MVP_I_SACK, (v3){p.x, p.y + 0.55f, p.z}, yaw, (v3){1.15f, 1.15f, 1.15f});
    return;
  }
  f32 s = m_sinf(yaw), c = m_cosf(yaw); // a bale: stacked sacks in a row (the hay's own mesh is the sack)
  for (u32 i = 0; i < 3; i++) {
    f32 o = ((f32)i - 1.0f) * 0.7f;
    mv_deco(b, MVP_I_SACK, (v3){p.x + c * o, p.y, p.z - s * o}, yaw + 1.5707963f, (v3){1.15f, 1.15f, 1.15f});
  }
  mv_deco(b, MVP_I_SACK, (v3){p.x, p.y + 0.55f, p.z}, yaw, (v3){1.15f, 1.15f, 1.15f});
}

hz_internal void mv_signpost(MvBuild *b, v3 p, f32 yaw) {
  if (!b->collide)
    mv_deco(b, MVP_SIGN, p, yaw, V3_ONE);
  mv_solid(b, (v3){p.x, p.y + 1.2f, p.z}, (v3){0.1f, 1.2f, 0.1f}, yaw);
}

hz_internal void mv_mailbox(MvBuild *b, v3 p) {
  if (b->collide)
    return;
  mv_deco(b, MVP_K_POST, p, 0.0f, v3_scale(V3_ONE, 0.3f));
  mv_deco(b, MVP_I_CRATE, (v3){p.x, p.y + 0.88f, p.z}, 0.0f, v3_scale(V3_ONE, 0.4f));
}

hz_internal void mv_crate(MvBuild *b, v3 p, f32 yaw) {
  if (b->collide) {
    mv_prop_solid(b, MVP_I_CRATE, p, yaw, v3_scale(V3_ONE, 0.95f));
    return;
  }
  mv_deco(b, MVP_I_CRATE, p, yaw, v3_scale(V3_ONE, 0.95f));
}

#define MV_BOOTH_SCALE 1.15f       // the booth to the stall's 2.8 m front
#define MV_GUARD_BOOTH_SCALE 3.1f  // the guard's open booth to a 3 m front

// a market stall: `prop` the booth (the baker's closed stall or the guard's open counter) at `scale`
hz_internal void mv_stall(MvBuild *b, v3 p, f32 yaw, u32 prop, f32 scale) {
  if (b->collide) { // the booth: counter, posts and roof in one model at one scale; the open guard booth keeps room behind its counter
    if (prop == MVP_GUARD_BOOTH)
      mv_prop_parts(b, mv_guard_booth_parts, (u32)(sizeof(mv_guard_booth_parts) / sizeof(mv_guard_booth_parts[0])), 0u, p, yaw, v3_scale(V3_ONE, scale));
    else
      mv_prop_solid(b, prop, p, yaw, v3_scale(V3_ONE, scale));
    return;
  }
  mv_deco(b, prop, p, yaw, v3_scale(V3_ONE, scale));
}

hz_internal f32 mv_road_dist(f32 x, f32 z) {
  f32 best = 1.0e9f;
  for (u32 ri = 0; ri < MV_ROAD_COUNT; ri++) {
    const MvRoadRow *road = &mv_roads[ri];
    for (u32 s = 0; s + 1 < road->count; s++) {
      const f32 *a = mv_road_points + (road->first + s) * 2, *e = a + 2;
      f32 d = mv_seg_dist(x, z, a[0], a[1], e[0], e[1]) - road->width * 0.5f;
      best = d < best ? d : best;
    }
  }
  return best;
}

// ---------------------------------------------------------------- the scene

hz_global const f32 mv_hero_trees[][3] = {{-23.0f, -23.5f, 0.0f}, {21.0f, -17.0f, 1.0f}, {-17.0f, 18.0f, 2.0f}, {13.0f, 33.0f, 3.0f}, {-32.0f, 30.0f, 0.0f}, {-24.0f, 13.0f, 1.0f}, {-57.0f, -15.0f, 2.0f}, {-61.0f, 2.0f, 3.0f}, {-56.0f, 17.0f, 0.0f}, {-6.0f, -20.0f, 1.0f}, {3.0f, -22.0f, 2.0f}, {-99.0f, 24.0f, 0.0f}}; // the smithy's stands clear of its yard (no dead-end pocket from spawn); three crown the sky behind the smithy two more dapple the plaza, as the targets do; the last is the old oak over the forest road (target 3)
#define MV_HERO_COUNT (sizeof(mv_hero_trees) / sizeof(mv_hero_trees[0]))

hz_global const u32 mv_village_prop[MV_VILLAGE_COUNT] = {MVP_HOUSE, MVP_FARMHOUSE, MVP_HOUSE, MVP_COTTAGE, MVP_FARMHOUSE};

hz_internal v3 mv_smithy_hearth(const MvTerrain *t) {
  MvPlace pl = mv_house_place(t, MVP_FORGE, mv_smithy_def.x0, mv_smithy_def.x1, mv_smithy_def.z0, mv_smithy_def.z1, 2, 14.9f);
  return v3_add(pl.pos, quat_rotate(quat_axis_angle(V3_UP, pl.yaw), v3_scale(MV_SMITHY_HEARTH, pl.scale.x)));
}

// the tables of the inn hall (mv_props.c places them; the colliders follow)
hz_global const v2 mv_inn_tables[10] = {{24.5f, 4.5f}, {30.5f, 4.5f}, {24.5f, 9.8f}, {30.5f, 9.8f}, {25.0f, -3.0f}, {31.0f, -3.4f}, {26.0f, -10.6f}, {32.0f, -10.6f}, {45.5f, 5.6f}, {50.2f, 5.6f}};

#include "mv_world.c"

hz_internal void mv_build_scene(MvBuild *b) {
  // the inn: ridge along X, the door on the west front facing the street
  MvHouse inn = mv_inn_def;
  inn.plain = true; // the facade has no ground-level chimney: the colliders follow it
  mv_house(b, &inn);
  if (!b->collide && b->chimney_n < 16u)
    b->chimney[b->chimney_n++] = v3_add(mv_inn_chimney(&inn), (v3){0.0f, mv_prop_size[MVP_K_CHIMNEY].y * MV_INN_CHIMNEY_SCALE + 0.3f, 0.0f});
  MvHouse kitchen = {.x0 = 57.6f, .x1 = 70.4f, .z0 = -8.25f, .z1 = 8.25f, .y0 = 0.27f, .eave = 4.6f, .pitch_deg = 52.0f, .wings = 2, .ridge_x = true,
                     .door_side = 3, .door_at = 5.0f, .door_w = 1.6f, .door_h = 2.6f, .floors = 1, .chimney = 1};
  mv_house(b, &kitchen);
  MvHouse smithy = mv_smithy_def;
  if (b->collide)
    mv_house_collide(b, MVP_FORGE, smithy.x0, smithy.x1, smithy.z0, smithy.z1, 2, 14.9f);
  else
    mv_house_flue(b, MVP_FORGE, smithy.x0, smithy.x1, smithy.z0, smithy.z1, 2, 14.9f);
  for (u32 i = 0; i < MV_VILLAGE_COUNT; i++) {
    MvHouse hs = mv_village[i];
    if (b->collide) {
      mv_house_collide(b, mv_village_prop[i], hs.x0, hs.x1, hs.z0, hs.z1, hs.door_side, 12.0f);
      continue;
    }
    mv_house_flue(b, mv_village_prop[i], hs.x0, hs.x1, hs.z0, hs.z1, hs.door_side, 12.0f);
  }
  // the inn's interior: dark beams, a plank floor, a bar, a barrel stack, stairs, rugs, chandeliers
  f32 fy = 0.27f, dy = fy + MV_BASE + (6.13f - MV_BASE) * 0.5f;
  // the upper floor: the ceiling decks are its floor, a landing at the stair head, the stairwell open over the stair and east of it
  mv_box(b, MV_SLOT_CREAM, (v3){26.4f, dy, 0.0f}, (v3){13.4f, 0.3f, 26.4f}, 0.0f);
  mv_box(b, MV_SLOT_CREAM, (v3){40.5f, dy, -2.2f}, (v3){15.0f, 0.3f, 22.0f}, 0.0f);
  mv_box(b, MV_SLOT_CREAM, (v3){50.5f, dy, 0.0f}, (v3){4.0f, 0.3f, 26.4f}, 0.0f);
  mv_box(b, MV_SLOT_CREAM, (v3){35.89f, dy, 11.0f}, (v3){5.58f, 0.3f, 4.4f}, 0.0f);
  mv_box(b, MV_TEX_FLOOR, (v3){26.4f, dy + 0.155f, 0.0f}, (v3){13.4f, 0.02f, 26.4f}, 0.0f); // the upper floor's planks over the plaster ceiling
  mv_box(b, MV_TEX_FLOOR, (v3){40.5f, dy + 0.155f, -2.2f}, (v3){15.0f, 0.02f, 22.0f}, 0.0f);
  mv_box(b, MV_TEX_FLOOR, (v3){50.5f, dy + 0.155f, 0.0f}, (v3){4.0f, 0.02f, 26.4f}, 0.0f);
  mv_box(b, MV_TEX_FLOOR, (v3){35.89f, dy + 0.155f, 11.0f}, (v3){5.58f, 0.02f, 4.4f}, 0.0f);
  mv_box(b, MV_SLOT_CREAM, (v3){36.1f, 6.4f + 0.15f, 0.0f}, (v3){33.8f, 0.3f, 27.4f}, 0.0f); // the upper storey's ceiling at the eaves: the kit roof above it is the outside's
  for (u32 s = 0; s < 2u; s++) { // the kit roof's eave rows reach 1.3 m in and down to 4.97 m along the long walls: a plaster soffit on the roof's slope hides them and leaves the head room under it
    f32 sz = s ? 1.0f : -1.0f, run = 1.3f, rise = 6.4f - 4.97f, len = m_sqrtf(run * run + rise * rise), th = 0.3f;
    quat q = quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, sz * m_atan2f(rise, run));
    v3 c = v3_add((v3){36.1f, 0.5f * (6.4f + 4.97f), sz * (13.2f - 0.5f * run)}, quat_rotate(q, (v3){0.0f, 0.5f * th, 0.0f}));
    MeshBuilderStyle st = mv_st(MV_SLOT_CREAM);
    mesh_builder_box(&b->mb, &st, m4_trs(c, q, V3_ONE), (v3){32.8f, th, len});
    if (b->collide)
      mesh_builder_collider_box(&b->mb, c, q, (v3){16.4f, 0.5f * th, 0.5f * len});
  }
  mv_box(b, MV_TEX_TIMBER, (v3){36.1f, 6.2f, 0.0f}, (v3){32.8f, 0.4f, 1.6f}, 0.0f); // and the valley's tiles, 6.22 m over the middle, behind a beam
  mv_solid(b, (v3){26.4f, dy, 0.0f}, (v3){6.7f, 0.15f, 13.2f}, 0.0f);
  mv_solid(b, (v3){40.5f, dy, -2.2f}, (v3){7.5f, 0.15f, 11.0f}, 0.0f);
  mv_solid(b, (v3){50.5f, dy, 0.0f}, (v3){2.0f, 0.15f, 13.2f}, 0.0f);
  mv_solid(b, (v3){35.89f, dy, 11.0f}, (v3){2.79f, 0.15f, 2.2f}, 0.0f);
  if (b->collide) { // the stair (mv_props.c places the stair model at x 41, z 11.8): a ramp on its nosings from the hall floor at x 43.6 to the landing's top at x 38.68
    v3 lo = {43.6f, 0.35f, 11.8f}, hi = {38.68f, dy + 0.15f, 11.8f};
    f32 run = lo.x - hi.x, rise = hi.y - lo.y, len = m_sqrtf(run * run + rise * rise), ang = m_atan2f(rise, run);
    quat q = quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, -ang);
    v3 mid = v3_scale(v3_add(lo, hi), 0.5f);
    mesh_builder_collider_box(&b->mb, v3_add(mid, quat_rotate(q, (v3){0.0f, -0.1f, 0.0f})), q, (v3){len * 0.5f, 0.1f, 1.35f});
  }
  for (u32 i = 0; i < 6; i++)
    mv_box(b, MV_TEX_TIMBER, (v3){22.0f + (f32)i * 5.6f, dy - 0.3f, 0.0f}, (v3){0.36f, 0.3f, 26.4f}, 0.0f);
  for (u32 i = 0; i < 3; i++)
    mv_box(b, MV_TEX_TIMBER, (v3){36.0f, dy - 0.2f, -6.6f + (f32)i * 6.6f}, (v3){32.0f, 0.4f, 0.5f}, 0.0f);
  for (u32 i = 0; i < 4; i++)
    mv_box(b, MV_TEX_TIMBER, (v3){22.0f + (f32)i * 10.0f, 2.0f, -12.9f}, (v3){0.4f, 3.4f, 0.4f}, 0.0f);
  mv_box(b, MV_SLOT_PROP, (v3){36.0f, fy + 0.8f, -13.0f}, (v3){32.6f, 1.6f, 0.14f}, 0.0f);
  mv_box(b, MV_SLOT_PROP, (v3){36.0f, fy + 0.8f, 13.0f}, (v3){32.6f, 1.6f, 0.14f}, 0.0f);
  mv_box(b, MV_SLOT_PROP, (v3){52.4f, fy + 0.8f, 0.0f}, (v3){0.14f, 1.6f, 26.0f}, 0.0f);
  mv_box(b, MV_SLOT_FIRE, (v3){39.0f, fy + 0.34f, -12.15f}, (v3){1.7f, 0.1f, 0.5f}, 0.0f);
  for (u32 i = 0; i < 3; i++)
    mv_box(b, MV_SLOT_BARK, (v3){38.4f + (f32)i * 0.6f, fy + 0.46f, -12.15f + (f32)(i % 2) * 0.12f}, (v3){0.22f, 0.22f, 1.5f}, 1.2f + 0.5f * (f32)i);
  if (b->collide)
    mv_inn_interior_place(&(MvSink){.b = b});
  for (u32 i = 0; i < 4; i++)
    mv_box(b, MV_TEX_TIMBER, (v3){20.0f, fy + 1.9f, -7.0f + (f32)i * 6.4f}, (v3){0.5f, 3.6f, 0.4f}, 0.0f);
  for (u32 i = 0; i < 9; i++) { // wall studs every 3.8 m on the south and east walls, a storey rail round the whole hall
    if (i < 5)
      mv_box(b, MV_TEX_TIMBER, (v3){22.0f + (f32)i * 7.5f, fy + 1.9f, 13.1f}, (v3){0.4f, 3.6f, 0.34f}, 0.0f);
    if (i < 4)
      mv_box(b, MV_TEX_TIMBER, (v3){52.5f, fy + 1.9f, -9.0f + (f32)i * 6.0f}, (v3){0.34f, 3.6f, 0.4f}, 0.0f);
  }
  mv_box(b, MV_TEX_TIMBER, (v3){36.0f, fy + 2.7f, -13.1f}, (v3){32.6f, 0.26f, 0.3f}, 0.0f);
  mv_box(b, MV_TEX_TIMBER, (v3){36.0f, fy + 2.7f, 13.1f}, (v3){32.6f, 0.26f, 0.3f}, 0.0f);
  mv_box(b, MV_TEX_TIMBER, (v3){52.5f, fy + 2.7f, 0.0f}, (v3){0.3f, 0.26f, 26.0f}, 0.0f);
  mv_box(b, MV_TEX_TIMBER, (v3){19.9f, fy + 2.7f, 0.0f}, (v3){0.3f, 0.26f, 26.0f}, 0.0f);
  // the smithy yard: forge, anvils (the forge brings its own)
  mv_solid(b, (v3){-33.0f, 1.7f, -8.0f}, (v3){1.2f, 0.8f, 1.2f}, 0.0f);
  mv_plaza_dress(b);
  mv_road_stones(b);
  // the street: lamp posts, fences, a cart, barrels
  mv_lamp_post(b, (v3){14.5f, 0.0f, -6.0f}, -1.5707963f); // the inn's pair hang their lanterns over the street
  mv_lamp_post(b, (v3){14.5f, 0.0f, 9.0f}, -1.5707963f);
  mv_lamp_post(b, (v3){-9.0f, 0.0f, -14.0f}, 1.5707963f);
  mv_fence(b, (v3){-14.0f, 0.0f, 12.0f}, (v3){10.0f, 0.0f, 14.0f});
  mv_fence(b, (v3){-14.0f, 0.0f, 22.0f}, (v3){10.0f, 0.0f, 26.0f});
  mv_fence(b, (v3){14.0f, 0.0f, 14.0f}, (v3){14.0f, 0.0f, 40.0f});
  mv_fence(b, (v3){-12.0f, 0.0f, -22.0f}, (v3){-4.0f, 0.0f, -34.0f});
  mv_stall(b, (v3){8.0f, 0.0f, 17.0f}, 0.2f, MVP_BOOTH, MV_BOOTH_SCALE);
  mv_stall(b, (v3){-8.0f, 0.0f, -8.0f}, -0.3f, MVP_GUARD_BOOTH, MV_GUARD_BOOTH_SCALE); // the guard stands in it behind the counter
  for (u32 i = 0; i < 3; i++) mv_crate(b, (v3){19.0f + (f32)i * 0.9f, 0.0f, 3.5f}, 0.2f * (f32)i);
  mv_crate(b, (v3){19.4f, 0.8f, 3.6f}, 0.5f);
  mv_crate(b, (v3){-6.0f, 0.0f, 24.0f}, 0.4f);
  mv_lantern(b, (v3){2.29f, 1.55f, -30.8f});
  for (u32 i = 0; i < 5; i++) mv_lantern(b, (v3){-14.0f + (f32)i * 6.0f, 1.12f, 12.0f + (f32)i * 0.5f});
  for (u32 i = 0; i < 4; i++) {
    f32 lz = (i & 1) ? 13.55f : -13.55f, lx = 24.0f + (f32)(i >> 1) * 22.0f;
    mv_box(b, MV_SLOT_IRON, (v3){lx, 3.3f, lz * 0.985f}, (v3){0.08f, 0.08f, 0.45f}, 0.0f);
    mv_lantern(b, (v3){lx, 3.0f, lz * 1.0f + ((i & 1) ? 0.15f : -0.15f)});
  }
  mv_mailbox(b, (v3){17.56f, 0.0f, -11.6f});
  mv_signpost(b, (v3){2.29f, 0.0f, -31.18f}, 0.3f);
  mv_signpost(b, (v3){-1.65f, 0.0f, 31.46f}, 2.9f);
  mv_lamp_post(b, (v3){-5.0f, 0.0f, 22.0f}, 1.5707963f);
  mv_lamp_post(b, (v3){4.0f, 0.0f, -24.0f}, 1.5707963f);
  mv_hay(b, (v3){19.5f, 0.0f, 6.5f}, 0.3f);
  mv_hay(b, (v3){19.8f, 0.6f, 6.6f}, 0.5f);
  mv_hay(b, (v3){-11.0f, 0.0f, 16.0f}, 1.2f);
  mv_barrel(b, (v3){-12.5f, 0.0f, 16.5f}, 1.0f);
  mv_fence(b, (v3){-16.0f, 0.0f, -8.0f}, (v3){-16.0f, 0.0f, 8.0f});
  mv_fence(b, (v3){17.0f, 0.0f, -14.0f}, (v3){17.0f, 0.0f, -10.4f}); // the inn door at z -7.8 stays open
  mv_fence(b, (v3){17.0f, 0.0f, -5.2f}, (v3){17.0f, 0.0f, -4.0f});
  for (u32 i = 0; i < 4; i++)
    mv_barrel(b, (v3){17.0f + (f32)(i % 2) * 1.1f, 0.0f, 7.0f + (f32)(i / 2) * 1.1f}, 1.0f);
  if (!b->collide) { // the plaza table with a bench along each side
    f32 ps = m_sinf(0.4f), pc = m_cosf(0.4f);
    mv_deco(b, MVP_I_TABLE, (v3){10.0f, 0.0f, -9.0f}, 0.4f, v3_scale(V3_ONE, 1.3f));
    mv_deco(b, MVP_I_BENCH, (v3){10.0f + ps * 0.95f, 0.0f, -9.0f + pc * 0.95f}, 0.4f, v3_scale(V3_ONE, 1.2f));
    mv_deco(b, MVP_I_BENCH, (v3){10.0f - ps * 0.95f, 0.0f, -9.0f - pc * 0.95f}, 0.4f + 3.1415927f, v3_scale(V3_ONE, 1.2f));
  }
  if (b->collide) {
    f32 ps = m_sinf(0.4f), pc = m_cosf(0.4f);
    mv_prop_solid(b, MVP_I_TABLE, (v3){10.0f, 0.0f, -9.0f}, 0.4f, v3_scale(V3_ONE, 1.3f));
    mv_prop_solid(b, MVP_I_BENCH, (v3){10.0f + ps * 0.95f, 0.0f, -9.0f + pc * 0.95f}, 0.4f, v3_scale(V3_ONE, 1.2f));
    mv_prop_solid(b, MVP_I_BENCH, (v3){10.0f - ps * 0.95f, 0.0f, -9.0f - pc * 0.95f}, 0.4f + 3.1415927f, v3_scale(V3_ONE, 1.2f));
  }
  for (u32 i = 0; i < 4; i++) {
    f32 a = 0.4f;
    f32 ox = (i & 1) ? 1.1f : -1.1f, oz = (i & 2) ? 0.7f : -0.7f;
    MeshBuilderStyle st = mv_st(MV_SLOT_PROP);
    mesh_builder_cylinder(&b->mb, &st, m4_trs((v3){10.0f + m_cosf(a) * ox + m_sinf(a) * oz, 0.55f, -9.0f - m_sinf(a) * ox + m_cosf(a) * oz},
                                              quat_mul(quat_axis_angle(V3_UP, a), quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, 1.5707963f)), V3_ONE),
                          &(PgCylinderDesc){.radius_top = 0.55f, .radius_bottom = 0.55f, .height = 0.14f, .radial_segments = 10});
  }
  // the lake, the outlying buildings (the forest's trunks are mesh bodies, mv_tree_bodies)
  mv_world_scene(b);
}

// value noise in [0, 1] on a lattice of 1 unit, smoothly interpolated
hz_internal f32 mv_lattice(i32 i, i32 j) {
  u32 h = (u32)i * 374761393u + (u32)j * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return (f32)((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
}

hz_internal f32 mv_vnoise(f32 x, f32 z) {
  f32 fx = m_floorf(x), fz = m_floorf(z), u = x - fx, v = z - fz;
  i32 i = (i32)fx, j = (i32)fz;
  u = u * u * (3.0f - 2.0f * u);
  v = v * v * (3.0f - 2.0f * v);
  return m_lerpf(m_lerpf(mv_lattice(i, j), mv_lattice(i + 1, j), u), m_lerpf(mv_lattice(i, j + 1), mv_lattice(i + 1, j + 1), u), v);
}

// where grass may grow: not on the roads, thin in the forest, none under the buildings (R, same chart as the road mask); the trunks' falloff is rasterized here, the pixels by mv_density_rows on every lane
typedef struct MvDensityJob {
  u8 *px;
  f32 *edge; // 1 at a trunk or a wall, falling to 0 over a few metres: where tufts gather
  const MvTerrain *terrain;
} MvDensityJob;

hz_internal MvDensityJob mv_density_begin(Allocator *al, const MvTerrain *t) {
  MvDensityJob job = {.px = mv_mask_pixels(al), .edge = ALLOC_ARRAY(al, f32, MV_MASK_RES * MV_MASK_RES), .terrain = t};
  f32 cell = MV_MASK_SPAN / (f32)MV_MASK_RES;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  MvTreeSpot *spots = ALLOC_ARRAY(&ta.allocator, MvTreeSpot, MV_TREE_MAX);
  u32 trees = mv_tree_spots(spots);
  for (u32 k = 0; k < trees; k++) {
    i32 ci = (i32)((spots[k].x + MV_PLAY_HALF) / cell), cj = (i32)((spots[k].z + MV_PLAY_HALF) / cell), r = (i32)(7.0f / cell);
    for (i32 dj = -r; dj <= r; dj++)
      for (i32 di = -r; di <= r; di++) {
        i32 i = ci + di, j = cj + dj;
        f32 v = 1.0f - m_sqrtf((f32)(di * di + dj * dj)) * cell / 7.0f;
        if (i >= 0 && j >= 0 && i < (i32)MV_MASK_RES && j < (i32)MV_MASK_RES && v > job.edge[j * MV_MASK_RES + i])
          job.edge[j * MV_MASK_RES + i] = v;
      }
  }
  tctx_temp_allocator_end(ta);
  return job;
}

// rows [j0, j1) of the density mask: each lane takes its range, the rows are independent
hz_internal void mv_density_rows(const MvDensityJob *job, u32 j0, u32 j1) {
  f32 cell = MV_MASK_SPAN / (f32)MV_MASK_RES;
  for (u32 j = j0; j < j1; j++)
    for (u32 i = 0; i < MV_MASK_RES; i++) {
      u8 *p = job->px + (j * MV_MASK_RES + i) * 4;
      f32 x = -MV_PLAY_HALF + ((f32)i + 0.5f) * cell, z = -MV_PLAY_HALF + ((f32)j + 0.5f) * cell;
      f32 road = (f32)p[0] / 255.0f, worn = (f32)p[2] / 255.0f, forest = (f32)p[1] / 255.0f;
      f32 patch = mv_vnoise(x * 0.21f, z * 0.21f), fine = mv_vnoise(x * 0.8f + 17.0f, z * 0.8f), ragged = road + (fine - 0.5f) * 0.8f;
      f32 wall = 0.0f;
      for (u32 hi = 0; hi < MV_VILLAGE_COUNT; hi++) {
        f32 dx = m_maxf(m_maxf(mv_village[hi].x0 - x, x - mv_village[hi].x1), 0.0f), dz = m_maxf(m_maxf(mv_village[hi].z0 - z, z - mv_village[hi].z1), 0.0f);
        wall = m_maxf(wall, 1.0f - m_sqrtf(dx * dx + dz * dz) / 4.0f);
      }
      f32 gather = m_maxf(job->edge[j * MV_MASK_RES + i], wall);
      f32 tufts = m_smoothstepf(0.3f - 0.22f * gather, 0.62f - 0.2f * gather, patch) * (0.4f + 0.6f * fine) * (0.5f + 0.9f * gather); // clumps: dense by trunks and walls, sparse in the open
      f32 lone = m_smoothstepf(0.64f, 0.8f, mv_vnoise(x * 0.62f + 5.0f, z * 0.62f - 9.0f)) * (0.55f + 0.45f * fine);
      tufts = m_lerpf(0.5f + 0.5f * lone, tufts, m_smoothstepf(0.05f, 0.5f, gather)); // the open meadow: an even dense cover, lone tall tufts
      f32 rim = 1.0f - m_smoothstepf(MV_PLAY_HALF - MV_RIM_RUN, MV_PLAY_HALF - MV_RIM_RUN + 1.5f, m_maxf(m_absf(x), m_absf(z))); // none up the rim's face
      f32 d = m_minf((1.0f - m_smoothstepf(0.0f, 0.7f, ragged)) * (1.0f - 0.45f * worn) * (1.0f - 0.6f * forest) * mv_dry_factor(job->terrain, x, z) * tufts * rim, 1.0f);
      f32 yard = (1.0f - m_smoothstepf(9.0f, 13.0f, m_absf(x + 38.0f) + (fine - 0.5f) * 3.0f)) * (1.0f - m_smoothstepf(10.0f, 14.0f, m_absf(z) + (fine - 0.5f) * 3.0f));
      d *= 1.0f - 0.55f * yard; // the training yard is kept as a short lawn, a few tufts by its fence
      b32 under = (x > 17.5f && x < 71.5f && z > -15.0f && z < 15.0f) || (x > -39.0f && x < -13.0f && z > -14.5f && z < 5.0f);
      for (u32 hi = 0; hi < MV_VILLAGE_COUNT; hi++)
        under = under || (x > mv_village[hi].x0 - 1.5f && x < mv_village[hi].x1 + 1.5f && z > mv_village[hi].z0 - 1.5f && z < mv_village[hi].z1 + 1.5f);
      f32 plaza = m_smoothstepf(0.5f, 0.7f, (f32)p[3] / 255.0f + (mv_vnoise(x * 0.33f + 31.0f, z * 0.33f) - 0.5f) * 0.32f + (fine - 0.5f) * 0.08f); // the village core is bare packed earth, ragged at its rim
      f32 ring = 0.0f; // grass gathers thick round the plaza's boulders
      for (u32 k = 0; k < MV_PLAZA_BOULDERS; k++) {
        f32 bx = x - mv_plaza_boulders[k].pos.x, bz = z - mv_plaza_boulders[k].pos.z;
        ring = m_maxf(ring, 1.0f - m_smoothstepf(0.9f, 2.0f + 0.7f * fine, m_sqrtf(bx * bx + bz * bz)));
      }
      plaza *= (1.0f - ring) * (1.0f - 0.95f * m_smoothstepf(0.58f, 0.74f, mv_vnoise(x * 0.16f + 7.0f, z * 0.16f - 3.0f))); // the meadow reaches into the earth in tongues
      f32 band = (1.0f - m_smoothstepf(-11.0f, -8.6f, x + (fine - 0.5f) * 2.4f)) * m_smoothstepf(-17.0f, -16.2f, x) * (1.0f - m_smoothstepf(8.5f, 10.5f, m_absf(z))); // the lawn verge before the smithy fence: short, a few flowers
      plaza *= 1.0f - band;
      f32 tuft = m_smoothstepf(0.8f, 0.9f, mv_vnoise(x * 0.9f + 3.0f, z * 0.9f + 11.0f)) * plaza; // lone tufts on the packed earth
      p[0] = (u8)(255.0f * (under ? 0.0f : m_maxf(m_maxf(d * (1.0f - plaza), ring * (0.55f + 0.4f * fine)), m_maxf(tuft * 0.3f, band * (0.2f + 0.45f * m_smoothstepf(0.55f, 0.8f, fine))))));
      p[1] = (u8)(255.0f * (1.0f - plaza));
      p[2] = (u8)((f32)p[0] * m_smoothstepf(0.12f, 0.4f, (f32)p[0] / 255.0f) * m_maxf(m_maxf(band * 0.45f, ring * 0.8f), 0.22f + 0.6f * m_smoothstepf(0.62f, 0.78f, mv_vnoise(x * 0.35f - 4.0f, z * 0.35f + 6.0f)))); // where wildflowers gather, only in the grass: the verges, round the boulders, small drifts in any meadow
      p[3] = 255;
    }
}

// both worlds: the colliders only
hz_internal void mv_build_colliders(EcsWorld *w, ArenaAllocator *arena, const MvTerrain *t) {
  ArenaAllocator *tmp = arena_create(MB(768), MB(16));
  Allocator ta = make_arena_allocator(tmp);
  MvBuild *b = ALLOC(&ta, MvBuild);
  b->scratch = arena_create(MB(8), MB(1));
  b->alloc = make_arena_allocator(arena);
  b->terrain = t;
  b->collide = true;
  b->furn = ALLOC_ARRAY(&ta, MvObb, MV_FURN_MAX);
  mesh_builder_begin(&b->mb, tmp, &(MeshBuilderDesc){.slot_count = MV_SLOT_COUNT});
  mv_build_scene(b);
  MvObb *furn = ALLOC_ARRAY(&b->alloc, MvObb, b->furn_n + 1u);
  mem_cpy(furn, b->furn, sizeof(MvObb) * b->furn_n);
  ecs_resource_set(w, MvFurniture, {.items = furn, .n = b->furn_n});
  mesh_builder_finish(&b->mb, &(MeshBuilderFinishDesc){.renderer = NULL, .world = w, .alloc = &b->alloc});
  mv_tree_bodies(w, t, &b->alloc);
  arena_destroy(b->scratch);
  arena_destroy(tmp);
}

hz_internal void mv_scene_materials(MvScene *sc, MvArt *art, RendererState *r) {
  for (u32 i = 0; i < MV_TEX_COUNT; i++)
    sc->mat[i] = art->mat[i];
  sc->mat[MV_SLOT_GLASS] = art->glass;
  sc->mat[MV_SLOT_FIRE] = art->fire;
  sc->mat[MV_SLOT_IRON] = art->iron;
  HzHandleT(RendererMaterial) prop = mv_art_material(r, &art->baked[MV_TEX_TIMBER], 0.08f);
  material_set_color4(r, prop, "color", (ColorF32){1.05f, 0.95f, 0.85f, 1.0f});
  sc->mat[MV_SLOT_PROP] = prop;
  HzHandleT(RendererMaterial) bark = mv_art_material(r, &art->baked[MV_TEX_TIMBER], 0.05f);
  material_set_color4(r, bark, "color", (ColorF32){0.9f, 0.82f, 0.74f, 1.0f});
  sc->mat[MV_SLOT_BARK] = bark;
  HzHandleT(RendererMaterial) cream = mv_art_material(r, &art->baked[MV_TEX_PLASTER], 0.05f);
  material_set_color4(r, cream, "color", (ColorF32){1.35f, 1.05f, 0.62f, 1.0f});
  sc->mat[MV_SLOT_CREAM] = cream;
  sc->mat[MV_SLOT_HAY] = mv_flat_material(r, (ColorF32){0.62f, 0.46f, 0.14f, 1.0f}, 0.05f, 0.0f);
  sc->mat[MV_SLOT_CLOTH] = mv_flat_material(r, (ColorF32){0.55f, 0.08f, 0.07f, 1.0f}, 0.1f, 0.0f);
  sc->mat[MV_SLOT_REED] = mv_flat_material(r, (ColorF32){0.36f, 0.44f, 0.15f, 1.0f}, 0.05f, 0.0f);
  sc->mat[MV_SLOT_CATTAIL] = mv_flat_material(r, (ColorF32){0.26f, 0.15f, 0.07f, 1.0f}, 0.1f, 0.0f);
  sc->mat[MV_SLOT_LILY] = mv_flat_material(r, (ColorF32){0.2f, 0.34f, 0.1f, 1.0f}, 0.25f, 0.0f);
  sc->mat[MV_SLOT_ROCK] = mv_flat_material(r, (ColorF32){0.30f, 0.27f, 0.23f, 1.0f}, 0.12f, 0.0f);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  MaterialDesc *wd = ALLOC(&ta.allocator, MaterialDesc);
  *wd = *shader_mv_water_material_desc();
  // before the blend: the variant swap overwrites it; no multiview twin (the game never renders stereo)
  material_apply_mode_variant(r, wd, embed_mv_water_gbuffer_variant(), embed_mv_water_gbuffer_taau_variant(), NULL, NULL, "mv_water");
  wd->is_transparent = true;
  wd->pipeline.blend = (GpuBlendState){.enabled = true, .src_factor = GPU_BLEND_SRC_ALPHA, .dst_factor = GPU_BLEND_ONE_MINUS_SRC_ALPHA, .op = GPU_BLEND_OP_ADD,
                                       .src_factor_alpha = GPU_BLEND_ONE, .dst_factor_alpha = GPU_BLEND_ONE_MINUS_SRC_ALPHA, .op_alpha = GPU_BLEND_OP_ADD};
  wd->pipeline.depth_write = false;
  wd->pipeline.cull_mode = GPU_CULL_NONE;
  HzHandleT(RendererMaterial) water = renderer_create_material(r, wd);
  tctx_temp_allocator_end(ta);
  material_set_color4(r, water, "deep", (ColorF32){0.08f, 0.14f, 0.17f, 1.0f});
  material_set_color4(r, water, "shallow", (ColorF32){0.3f, 0.27f, 0.17f, 1.0f});
  material_set_color4(r, water, "bank", (ColorF32){0.1f, 0.14f, 0.08f, 1.0f});
  material_set_float(r, water, "opacity", 0.92f);
  material_set_float(r, water, "ripple", 0.05f);
  sc->mat[MV_SLOT_WATER] = water;
}

// client: the same scene uploaded, one static batch per mesh part
hz_internal EcsEntity mv_light(EcsWorld *w, v3 p, ColorF32 c, f32 cd, f32 radius) {
  EcsEntity e = ecs_entity_create(w);
  ecs_component_set(w, e, LocalTransform, {.position = p, .rotation = quat_identity(), .scale = V3_ONE});
  ecs_component_set(w, e, EcsPointLight, {.color = c, .radius = radius, .intensity = cd});
  return e;
}

hz_internal void mv_view_scene(EcsWorld *w, MeshBuilder *mb, Allocator *alloc); // mv_view.c

hz_internal void mv_wind_islets(MvBuild *b) {
  static const v4 islands[] = {{-29,11,18,8.4f},{28,18,47,13.0f},{-52,28,79,11.0f},{12,32,119,15.0f}};
  MeshBuilderStyle cliff = mv_st(MV_SLOT_ROCK), sod = mv_st(MV_SLOT_LILY), shingle = mv_st(MV_TEX_SHINGLE);
  for (u32 i = 0; i < sizeof(islands)/sizeof(islands[0]); i++) {
    v4 p = islands[i];
    f32 r = p.w;
    v3 top = {p.x, p.y, p.z};
    mesh_builder_cylinder_between(&b->mb, &cliff, (v3){p.x - 0.2f*r,p.y - r,p.z}, top, 0.12f*r, r, 7);
    mesh_builder_cylinder_between(&b->mb, &sod, top, (v3){p.x,p.y + 0.18f*r,p.z}, r, 0.8f*r, 7);
    for (u32 j = 0; j < 3; j++) {
      f32 a = (f32)j * 2.21f + (f32)i, x = p.x + r*0.55f*m_cosf(a), z = p.z + r*0.55f*m_sinf(a);
      mesh_builder_cone_between(&b->mb, &cliff, (v3){x,p.y-0.1f*r,z}, (v3){x-0.9f,p.y-(0.54f+0.1f*(f32)j)*r,z}, r*0.31f, 5);
      mesh_builder_cone_between(&b->mb, &sod, (v3){x,p.y+0.17f*r,z}, (v3){x,p.y+0.52f*r,z}, r*0.14f, 6);
    }
    if (i != 0 && i != 1) continue;
    f32 floor = p.y+0.17f*r, hub = floor+0.67f*r, face = p.z-0.21f*r;
    MeshBuilderStyle tower = mv_st(MV_TEX_PLASTER);
    mesh_builder_cylinder_between(&b->mb,&tower,(v3){p.x,floor,p.z},(v3){p.x,hub+0.08f*r,p.z},0.23f*r,0.16f*r,8);
    mesh_builder_cone_between(&b->mb,&shingle,(v3){p.x,hub+0.08f*r,p.z},(v3){p.x,hub+0.36f*r,p.z},0.23f*r,8);
    for (u32 j = 0; j < 4; j++) {
      f32 a = 0.44f + (f32)j*M_PI*0.5f, dx = -m_sinf(a), dy = m_cosf(a);
      MvFrame f = {.origin = {p.x,hub,face}};
      mv_wbox(b,&f,MV_TEX_TIMBER,0.23f*r*dx,0.23f*r*dy,0,(v3){0.04f*r,0.46f*r,0.04f*r},a);
      mv_wbox(b,&f,MV_SLOT_CREAM,0.34f*r*dx+0.04f*r*dy,0.34f*r*dy-0.04f*r*dx,-0.08f,(v3){0.09f*r,0.24f*r,0.04f*r},a);
    }
  }
}

hz_internal void mv_build_visual(EcsWorld *w, MvScene *sc, MvArt *art, RendererState *r, ArenaAllocator *arena, const MvTerrain *t) {
  ColorF32 warm = {1.0f, 0.86f, 0.60f, 1.0f};
  for (u32 f = 0; f < 2; f++) { // the hall's lights, and the same over the upper floor
    f32 dy = f ? MV_INN_UPPER_Y - MV_INN_HALL_Y : 0.0f;
    mv_light(w, (v3){30.0f, 3.1f + dy, 0.0f}, warm, 260000.0f, 13.0f);
    mv_light(w, (v3){42.0f, 3.1f + dy, 0.0f}, warm, 260000.0f, 13.0f);
    mv_light(w, (v3){36.0f, 2.6f + dy, 7.0f}, warm, 170000.0f, 10.0f);
    mv_light(w, (v3){47.0f, 2.6f + dy, 5.0f}, warm, 170000.0f, 10.0f);
    mv_light(w, (v3){26.0f, 2.6f + dy, -7.0f}, warm, 150000.0f, 9.0f);
  }
  sc->hearth_light = mv_light(w, (v3){39.0f, 1.2f, -10.6f}, (ColorF32){1.0f, 0.58f, 0.24f, 1.0f}, 170000.0f, 10.0f);
  mv_light(w, (v3){13.55f, 3.4f, -6.0f}, warm, 70000.0f, 11.0f); // the inn's lamp posts' lanterns, over the street
  mv_light(w, (v3){13.55f, 3.4f, 9.0f}, warm, 70000.0f, 11.0f);
  mv_light(w, (v3){-8.05f, 3.4f, -14.0f}, warm, 70000.0f, 11.0f);
  mv_light(w, v3_add(mv_smithy_hearth(t), (v3){1.3f, 0.8f, 0.0f}), (ColorF32){1.0f, 0.56f, 0.22f, 1.0f}, 70000.0f, 9.0f); // the smithy's hearth: out over its floor, so it spills on the stone and the smiths instead of blowing out the back wall
  ArenaAllocator *tmp = arena_create(MB(768), MB(16));
  Allocator ta = make_arena_allocator(tmp);
  MvBuild *b = ALLOC(&ta, MvBuild);
  b->scratch = arena_create(MB(8), MB(1));
  b->alloc = make_arena_allocator(arena);
  b->terrain = t;
  b->collide = false;
  mesh_builder_begin(&b->mb, tmp, &(MeshBuilderDesc){.slot_count = MV_SLOT_COUNT, .vtx_reserve = 8192, .idx_reserve = 32768});
  mv_build_scene(b);
  mv_wind_islets(b);
  MeshBuilderResult res = mesh_builder_finish(&b->mb, &(MeshBuilderFinishDesc){.renderer = r, .world = NULL, .alloc = &b->alloc, .uv_per_metre = 0.3f});
  mv_view_scene(w, &b->mb, &b->alloc);
  mv_scene_materials(sc, art, r);
  for (u32 s = 0; s < res.slot_count; s++) {
    for (u32 p = 0; p < res.slots[s].part_count && sc->count < MV_SCENE_PARTS; p++) {
      if (s == MV_SLOT_WATER) {
        renderer_submesh_instantiate(r, &(RendererSubMeshInstanceDesc){.submesh = res.slots[s].parts[p], .material = sc->mat[s], .transform = {.rotation = quat_identity(), .scale = V3_ONE}});
        continue;
      }
      sc->batch[sc->count] = renderer_instance_batch_create(r, &(RendererInstanceBatchDesc){.submesh = res.slots[s].parts[p], .material = sc->mat[s], .capacity = 1});
      sc->slot_of[sc->count++] = s;
    }
  }
  for (u32 k = 0; k < b->chimney_n; k++)
    sc->chimney[k] = b->chimney[k];
  sc->chimney_n = b->chimney_n;
  mem_cpy(sc->lantern, b->lantern, sizeof(sc->lantern));
  sc->lantern_n = b->lantern_n;
  mem_cpy(sc->stack, b->stack, sizeof(sc->stack));
  sc->stack_n = b->stack_n;
  mem_cpy(sc->deco, b->deco, sizeof(sc->deco));
  sc->deco_n = b->deco_n;
  arena_destroy(b->scratch);
  arena_destroy(tmp);
  sc->built = true;
}

// every frame: the static meshes at the origin
hz_internal void mv_scene_draw(const MvScene *sc, RendererState *r) {
  Transform id = {.rotation = quat_identity(), .scale = V3_ONE};
  for (u32 i = 0; i < sc->count; i++) {
    renderer_instance_batch_write(r, sc->batch[i], 0, &id, 1);
    renderer_instance_batch_submit(r, sc->batch[i], 1);
  }
}
