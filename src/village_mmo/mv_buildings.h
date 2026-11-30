// The buildings' footprints and the graveyard: the scene and the colliders build from them, test_mv_spawns_clear keeps the mob strolls out of them
#pragma once

// the respawn: the nearest spot to the old (-103.4, 103.4) whose straight walk to the street stays outside every hostile's aggro radius
#define MV_GRAVEYARD_X (-87.0f)
#define MV_GRAVEYARD_Z (58.3f)

typedef struct MvHouse {
  f32 x0, x1, z0, z1, y0, eave, pitch_deg;
  u32 wings;            // parallel ridges across the span
  b32 ridge_x;          // the ridge runs along X: the gables face west and east
  b32 door_side;        // 0 none, 1 west, 2 east, 3 north, 4 south
  f32 door_at;          // metres along that wall, from its local origin
  f32 door_w, door_h;
  u32 floors;
  b32 open_east;        // the smithy: no east wall, posts instead
  u32 chimney;          // 0 none, 1 outside the far gable, 2 outside the near gable
  b32 own_deck;         // the scene builds the ground floor's ceiling itself
  b32 plain;            // visual pass of a kit building: bare backing walls, the kit pieces are the facade
  f32 kit_out;          // how far the kit pieces stand out of the outer face: the collider grows by it so nobody walks into the plinth
} MvHouse;

// the village's two-storey houses around the crossroads: footprint, door and chimney (y0 and the eave come from the terrain)
hz_global const MvHouse mv_village[] = {
  {.x0 = 18.0f, .x1 = 30.0f, .z0 = 17.0f, .z1 = 26.0f, .pitch_deg = 54.0f, .wings = 1, .ridge_x = true, .door_side = 1, .door_at = 4.5f, .door_w = 1.6f, .door_h = 2.6f, .floors = 2, .chimney = 1},
  {.x0 = -26.0f, .x1 = -14.0f, .z0 = 40.0f, .z1 = 49.0f, .pitch_deg = 54.0f, .wings = 1, .ridge_x = true, .door_side = 2, .door_at = 4.5f, .door_w = 1.6f, .door_h = 2.6f, .floors = 2, .chimney = 2},
  {.x0 = 10.0f, .x1 = 22.0f, .z0 = -26.0f, .z1 = -17.0f, .pitch_deg = 54.0f, .wings = 1, .ridge_x = true, .door_side = 1, .door_at = 4.5f, .door_w = 1.6f, .door_h = 2.6f, .floors = 2, .chimney = 1},
  {.x0 = 20.0f, .x1 = 32.0f, .z0 = 41.0f, .z1 = 50.0f, .pitch_deg = 54.0f, .wings = 1, .ridge_x = true, .door_side = 3, .door_at = 6.0f, .door_w = 1.6f, .door_h = 2.6f, .floors = 2, .chimney = 1},
  {.x0 = 36.0f, .x1 = 48.0f, .z0 = 24.0f, .z1 = 33.0f, .pitch_deg = 54.0f, .wings = 1, .ridge_x = true, .door_side = 4, .door_at = 6.0f, .door_w = 1.6f, .door_h = 2.6f, .floors = 2, .chimney = 2},
};
#define MV_VILLAGE_COUNT (sizeof(mv_village) / sizeof(mv_village[0]))

// the outlying buildings' footprints: the colliders and the models both read them (y0 and the eave come from the terrain)
hz_global const MvHouse mv_smithy_def = {.x0 = -37.5f, .x1 = -14.6f, .z0 = -12.8f, .z1 = 3.7f, .y0 = 0.9f, .eave = 4.8f, .pitch_deg = 50.0f, .wings = 2, .ridge_x = true,
                                          .door_side = 0, .floors = 1, .open_east = true, .chimney = 2};
hz_global const MvHouse mv_skinner_def = {.x0 = 114.3f, .x1 = 132.6f, .z0 = -88.7f, .z1 = -66.8f, .pitch_deg = 52.0f, .wings = 2, .ridge_x = true,
                                            .door_side = 4, .door_at = 6.0f, .door_w = 1.8f, .door_h = 2.8f, .floors = 2, .chimney = 2};
hz_global const MvHouse mv_fisher_def = {.x0 = 149.5f, .x1 = 165.5f, .z0 = -85.0f, .z1 = -65.8f, .pitch_deg = 50.0f, .wings = 2, .ridge_x = true,
                                           .door_side = 4, .door_at = 5.0f, .door_w = 1.7f, .door_h = 2.6f, .floors = 1, .chimney = 1};
// the farm's barn on the field north-west of the street: footprint x0, x1, z0, z1
hz_global const f32 mv_barn_box[4] = {-52.0f, -34.0f, 66.0f, 82.0f};
// the inn: both the colliders and the kit read it; the door wall's seven bays of 3.91 m put the door at the centre of the second
hz_global const MvHouse mv_inn_def = {.x0 = 19.2f, .x1 = 53.0f, .z0 = -13.7f, .z1 = 13.7f, .y0 = 0.27f, .eave = 6.4f, .pitch_deg = 52.0f, .wings = 2, .ridge_x = true,
                                      .door_side = 1, .door_at = 5.871f, .door_w = 1.9f, .door_h = 2.5f, .floors = 2, .chimney = 1, .own_deck = true, .kit_out = 0.8f};

#define MV_BUILDING_COUNT ((u32)MV_VILLAGE_COUNT + 5u)
// building k's footprint as x0, x1, z0, z1: the village houses, then the smithy, the skinner's, the fisher's, the barn and the inn
force_inline v4 mv_building_box(u32 k) {
  if (k < MV_VILLAGE_COUNT)
    return (v4){mv_village[k].x0, mv_village[k].x1, mv_village[k].z0, mv_village[k].z1};
  k -= (u32)MV_VILLAGE_COUNT;
  const MvHouse *h = k == 0u ? &mv_smithy_def : k == 1u ? &mv_skinner_def : k == 2u ? &mv_fisher_def : k == 4u ? &mv_inn_def : NULL;
  return h ? (v4){h->x0, h->x1, h->z0, h->z1} : (v4){mv_barn_box[0], mv_barn_box[1], mv_barn_box[2], mv_barn_box[3]};
}
