// The modelled scenery: the village houses and the forest's oaks as model entities, drawn instead of the procedural geometry; colliders stay the procedural ones


hz_global const char *const mv_prop_files[MVP_COUNT] = {"house_timber", "farmhouse", "cottage", "oak_left", "oak_mid", "oak_right", "oak_young", "fern", "bush", "forge", "barn", "kit_wall", "kit_window", "kit_door", "kit_plinth", "kit_post", "kit_gable", "kit_dormer", "kit_roof", "kit_chimney", "inn_bar", "inn_barcorner", "inn_barrel", "inn_barrelrack", "inn_bench", "inn_books", "inn_bottle", "inn_bottlecrate", "inn_chair", "inn_chandelier", "inn_crate", "inn_door", "inn_fireplace", "inn_halfwall", "inn_jug", "inn_lantern", "inn_mug", "inn_plate", "inn_post", "inn_potrack", "inn_rug", "inn_sack", "inn_shelf", "inn_stairs", "inn_stool", "inn_table", "kit_doorway", "kit_door_leaf_l", "kit_door_leaf_r", "training_dummy", "rock_boulder_a", "rock_boulder_b", "lamp_post", "baker_booth", "fence_section", "signpost", "red_cottage", "hay_cart", "guard_booth"};

// one spawned model: kept for the view layer (mv_view.c)
typedef struct MvPropInst {
  u32 id;
  v3 pos, scale;
  quat rot;
} MvPropInst;
#define MV_INST_MAX 32768u

typedef struct MvProps {
  HzHandleT(ModelBlobAsset) model[MVP_COUNT];
  v3 bmin[MVP_COUNT], bmax[MVP_COUNT]; // each model's bounds in its own space, from the cooked meshes
  MvPropInst *inst;
  u32 inst_n;
  b32 spawned;
  HzHandleT(RendererMaterial) foliage_rm[2]; // the bush's and the fern's shared materials: the frame's hero position is set on them (mv_foliage.glsl)
  EcsEntity *fol;                            // the planted undergrowth, where those materials are found
  u8 *fol_kind;
  u32 fol_n, fol_left;                       // fol_left: kinds whose material is still to be found
} MvProps;

hz_internal void mv_props_init(MvProps *p, AssetSystem *assets) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (u32 i = 0; i < MVP_COUNT; i++)
    p->model[i] = asset_load(ModelBlobAsset, assets, .path = str_format(&ta.allocator, "village_mmo/props/%.glb", fmt_cstr(mv_prop_files[i])).value);
  p->fol_left = 2u;
  tctx_temp_allocator_end(ta);
}

hz_internal EcsEntity mv_prop_spawn_q(EcsWorld *w, MvProps *p, u32 id, v3 pos, quat rot, v3 scale) {
  EcsEntity e = ecs_entity_create(w);
  if (p->inst && p->inst_n < MV_INST_MAX)
    p->inst[p->inst_n++] = (MvPropInst){.id = id, .pos = pos, .scale = scale, .rot = rot};
  ecs_component_set(w, e, WorldTransform, {.position = pos, .rotation = rot, .scale = scale});
  ecs_component_set(w, e, EcsModelRef, {.model = blob_asset_ref_from_handle(ModelBlobAsset, p->model[id])});
  ecs_component_set(w, e, EcsVisibility, {.visible = true, .casts_shadow = true});
  return e;
}

hz_internal EcsEntity mv_prop_spawn(EcsWorld *w, MvProps *p, u32 id, v3 pos, f32 yaw, v3 scale) { return mv_prop_spawn_q(w, p, id, pos, quat_axis_angle(V3_UP, yaw), scale); }

// a model fitted to a footprint (mv_house_place) at one uniform scale, the yaw turns its front to the door
hz_internal void mv_prop_house(EcsWorld *w, MvProps *p, const MvTerrain *t, u32 id, f32 x0, f32 x1, f32 z0, f32 z1, u32 door_side, f32 height) {
  MvPlace pl = mv_house_place(t, id, x0, x1, z0, z1, door_side, height);
  mv_prop_spawn(w, p, id, pl.pos, pl.yaw, pl.scale);
}

// the four walls of a house: west, east, north, south
hz_global const f32 mv_wall_yaw[4] = {-1.5707963f, 1.5707963f, 3.1415927f, 0.0f};
hz_global const v3 mv_wall_out[4] = {{-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}};
hz_global const v3 mv_wall_along[4] = {{0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}};

// one kit piece on a wall: `at` on the wall's outer face, `out` the outward unit, `up` its base height, scaled in its own axes (x along the wall, y up, z out)
hz_internal void mv_kit_piece(EcsWorld *w, MvProps *p, u32 id, f32 yaw, v3 at, v3 out, f32 up, v3 scale) {
  f32 back = mv_prop_size[id].z * scale.z * 0.5f - 0.08f; // the piece's back sits just inside the plaster
  mv_prop_spawn(w, p, id, (v3){at.x + out.x * back, up, at.z + out.z * back}, yaw, scale);
}

// one slope of the inn's roof from kit segments: `side` -1 or +1 is the way it descends in z from the ridge at ur, `reach` the horizontal run to the eave edge
hz_internal void mv_inn_slope(EcsWorld *w, MvProps *p, const MvHouse *h, f32 ur, f32 ridge_y, f32 side, f32 reach) {
  f32 pitch = h->pitch_deg * 0.0174532925f, cp = m_cosf(pitch), sp = m_sinf(pitch);
  f32 kit_pitch = m_atan2f(2.09f, 3.2f), run = reach / cp;
  f32 along = h->x1 - h->x0 + 2.0f;
  u32 nx = (u32)(along / 3.06f + 0.5f), rows = (u32)(run / 3.8f + 0.99f);
  f32 sx = along / (f32)nx / 3.06f, sl = run / (f32)rows / 3.82f;
  quat q = quat_mul(quat_axis_angle(V3_UP, side > 0.0f ? 0.0f : 3.1415927f), quat_axis_angle((v3){1.0f, 0.0f, 0.0f}, pitch - kit_pitch));
  v3 top = quat_rotate(q, (v3){0.0f, 1.05f * sl, 0.0f}); // the middle of the piece's slope surface, in its own frame
  for (u32 r = 0; r < rows; r++) {
    f32 l = ((f32)r + 0.5f) * run / (f32)rows;
    v3 c = {0.0f, ridge_y - l * sp - 0.12f, ur + side * l * cp};
    for (u32 i = 0; i < nx; i++) {
      f32 x = h->x0 - 1.0f + ((f32)i + 0.5f) * along / (f32)nx;
      mv_prop_spawn_q(w, p, MVP_K_ROOF, (v3){x - top.x, c.y - top.y, c.z - top.z}, q, (v3){sx, sl, sl});
    }
  }
}

// the inn's facade from the kit on the interior's own window bays: plinth, two rows of window bays between posts, the door bay, gables, roof, dormers and chimney
hz_internal void mv_props_inn(EcsWorld *w, MvProps *p) {
  const MvHouse *h = &mv_inn_def;
  f32 lx = h->x1 - h->x0, lz = h->z1 - h->z0, hh = h->eave - h->y0, plinth = MV_BASE, row = (hh - plinth) * 0.5f;
  const f32 *yaw = mv_wall_yaw;
  const v3 *out = mv_wall_out, *along = mv_wall_along;
  for (u32 sd = 0; sd < 4; sd++) {
    f32 wl = sd < 2 ? lz : lx;
    v3 st = {(sd == 0 || sd == 3) ? h->x0 : h->x1, 0.0f, (sd == 0 || sd == 2) ? h->z0 : h->z1};
    u32 bays = (u32)m_floorf(wl / 3.8f); // the interior's window rule: mv_wall_holes
    f32 bw = wl / (f32)bays, win = bw - 1.0f;
    for (u32 i = 0; i <= bays; i++) { // posts at the bay boundaries, a storey each
      f32 s = (f32)i * bw;
      v3 at = {st.x + along[sd].x * s, 0.0f, st.z + along[sd].z * s};
      for (u32 k = 0; k < 2; k++)
        mv_kit_piece(w, p, MVP_K_POST, yaw[sd], at, out[sd], h->y0 + plinth + (f32)k * row, (v3){0.95f, row / 2.93f, 1.15f});
    }
    for (u32 i = 0; i < bays; i++) {
      f32 s = ((f32)i + 0.5f) * bw;
      v3 at = {st.x + along[sd].x * s, 0.0f, st.z + along[sd].z * s};
      b32 door = h->door_side == sd + 1 && (u32)(h->door_at / bw) == i;
      f32 y0 = h->y0 + plinth;
      if (door) { // the doorway, its two leaves swung in against the jambs: the way in is open and nothing drawn stands in it
        v3 ds = {1.15f * win / 2.8f, (plinth + row * 1.04f) / 2.57f, 1.2f};
        mv_kit_piece(w, p, MVP_K_DOORWAY, yaw[sd], v3_add(at, v3_scale(out[sd], 0.05f)), out[sd], h->y0 + 0.04f, ds);
        f32 back = mv_prop_size[MVP_K_DOORWAY].z * ds.z * 0.5f - 0.08f + 0.05f;
        v3 c = {at.x + out[sd].x * back, h->y0 + 0.04f, at.z + out[sd].z * back};
        for (u32 k = 0; k < 2u; k++) {
          f32 sgn = k ? 1.0f : -1.0f, swing = k ? -1.48f : 1.48f;
          v3 hinge = v3_add(c, quat_rotate(quat_axis_angle(V3_UP, yaw[sd]), (v3){sgn * 0.62f * ds.x, 0.0f, 0.0f}));
          mv_prop_spawn(w, p, k ? MVP_K_LEAF_R : MVP_K_LEAF_L, hinge, yaw[sd] + swing, ds);
        }
      } else {
        mv_kit_piece(w, p, MVP_K_PLINTH, yaw[sd], at, out[sd], h->y0, (v3){bw / 3.2f, plinth / 2.19f, 1.0f});
        mv_kit_piece(w, p, MVP_K_WINDOW, yaw[sd], at, out[sd], y0 + row * 0.09f, (v3){win * 0.82f / 2.93f, row * 0.82f / 2.71f, 1.0f}); // a smaller bay piece: its rails thin out and the plaster shows round it
      }
      mv_kit_piece(w, p, MVP_K_WINDOW, yaw[sd], at, out[sd], y0 + row * 1.09f, (v3){win * 0.82f / 2.93f, row * 0.82f / 2.71f, 1.0f});
    }
  }
  f32 wspan = lz / (f32)h->wings, tp = m_tanf(h->pitch_deg * 0.0174532925f), half = wspan * 0.5f, ridge_y = h->eave + half * tp, rise = half * tp - 0.6f;
  for (u32 e = 0; e < 2; e++)
    for (u32 g = 0; g < h->wings; g++) {
      f32 gz = h->z0 + ((f32)g + 0.5f) * wspan, gx = e ? h->x1 : h->x0;
      mv_kit_piece(w, p, MVP_K_GABLE, yaw[e], (v3){gx, 0.0f, gz}, out[e], h->y0 + hh - 0.1f, (v3){wspan * 0.97f / 3.8f, rise / 3.2f, 1.2f});
    }
  for (u32 g = 0; g < h->wings; g++) {
    f32 ur = h->z0 + ((f32)g + 0.5f) * wspan;
    mv_inn_slope(w, p, h, ur, ridge_y, -1.0f, half + (g == 0 ? 1.7f : 0.15f));
    mv_inn_slope(w, p, h, ur, ridge_y, 1.0f, half + (g + 1 == h->wings ? 1.7f : 0.15f));
  }
  u32 dorm = (u32)m_floorf(lx / 8.0f);
  for (u32 k = 0; k < dorm; k++) {
    f32 pos = h->x0 + ((f32)k + 0.5f) * lx / (f32)dorm;
    for (u32 sd = 0; sd < 2; sd++) {
      f32 sg = sd ? 1.0f : -1.0f, d = half * 0.62f, ur = h->z0 + (sd ? (f32)(h->wings - 1) + 0.5f : 0.5f) * wspan, uf = ur + sg * d;
      f32 yb = ridge_y - d * tp - 0.4f;
      mv_prop_spawn(w, p, MVP_K_DORMER, (v3){pos, yb, uf - sg * 2.25f * 0.5f}, sd ? 0.0f : 3.1415927f, (v3){1.0f, 1.0f, 1.0f});
    }
  }
  mv_prop_spawn(w, p, MVP_K_CHIMNEY, mv_inn_chimney(h), 0.0f, v3_scale(V3_ONE, MV_INN_CHIMNEY_SCALE));
}

// the hall's table clusters (x, z): two chairs or a bench either side of each
hz_global const v2 mv_inn_lanterns[8] = {{24.0f, -13.4f}, {34.0f, -13.4f}, {47.0f, -13.4f}, {25.0f, 13.4f}, {32.0f, 13.4f}, {49.0f, 13.4f}, {19.5f, -2.0f}, {19.5f, 7.0f}};

hz_internal void mv_sink_spawn(MvSink *sk, u32 id, v3 pos, f32 yaw, v3 scale) { mv_prop_spawn(sk->w, sk->p, id, pos, yaw, scale); }

// one prop at floor level with a uniform scale
hz_internal void mv_ip(MvSink *sk, u32 id, f32 x, f32 y, f32 z, f32 yaw, f32 s) { mv_sink_put(sk, id, (v3){x, y, z}, yaw, (v3){s, s, s}); }

// the inn's hall from the interior kit: bar, hearth corner, stair, shelves, table clusters and lantern pools
hz_internal void mv_inn_interior_place(MvSink *sk) {
  const f32 fy = MV_INN_HALL_Y, hp = 1.5707963f, pi = 3.1415927f, tt = fy + 0.73f * 1.3f;
  ColorF32 warm = {1.0f, 0.78f, 0.45f, 1.0f};
  for (u32 i = 0; i < 4; i++) { // the bar counter, shelves of bottles behind it
    mv_sink_put(sk, MVP_I_BAR, (v3){40.3f + 2.6f * (f32)i, fy, -2.0f}, 0.0f, V3_ONE);
    mv_ip(sk, MVP_I_SHELF, 40.6f + 2.2f * (f32)i, fy, -4.2f, 0.0f, 1.1f);
    mv_ip(sk, MVP_I_MUG, 40.8f + 2.6f * (f32)i, fy + 1.36f, -1.9f, 0.4f * (f32)i, 1.5f);
    mv_ip(sk, (i & 1) ? MVP_I_BOTTLE : MVP_I_JUG, 41.6f + 2.6f * (f32)i, fy + 1.36f, -2.2f, 0.0f, 1.4f);
  }
  mv_ip(sk, MVP_I_BARCORNER, 50.2f, fy, -2.0f, 0.0f, 1.0f);
  mv_ip(sk, MVP_I_FIREPLACE, 39.0f, fy, -12.76f, 0.0f, 1.5f); // the hearth corner
  mv_sink_put(sk, MVP_I_RUG, (v3){39.0f, fy - 1.5f * 0.2f, -9.4f}, 0.0f, v3_scale(V3_ONE, 1.5f));
  mv_ip(sk, MVP_I_BENCH, 36.3f, fy, -9.4f, hp, 1.15f);
  mv_ip(sk, MVP_I_BENCH, 41.7f, fy, -9.4f, -hp, 1.15f);
  mv_ip(sk, MVP_I_STOOL, 39.0f, fy, -7.6f, 0.0f, 1.1f);
  mv_sink_put(sk, MVP_I_STAIRS, (v3){41.0f, fy, 11.8f}, 0.0f, v3_scale(V3_ONE, 1.26f));
  mv_sink_put(sk, MVP_I_RUG, (v3){30.0f, fy - 2.0f * 0.2f, 0.0f}, 0.0f, v3_scale(V3_ONE, 2.0f));
  mv_sink_put(sk, MVP_I_RUG, (v3){44.0f, fy - 1.6f * 0.2f, 3.5f}, hp, v3_scale(V3_ONE, 1.6f));
  mv_sink_put(sk, MVP_I_RUG, (v3){26.0f, fy - 1.2f * 0.2f, -8.0f}, 0.0f, v3_scale(V3_ONE, 1.2f));
  for (u32 i = 0; i < 10; i++) {
    f32 tx = mv_inn_tables[i].x, tz = mv_inn_tables[i].y;
    b32 east = i >= 8;
    mv_ip(sk, MVP_I_TABLE, tx, fy, tz, 0.0f, 1.3f);
    for (u32 k = 0; k < 2; k++) {
      f32 sd = k ? 1.0f : -1.0f;
      if (east)
        mv_sink_put(sk, MVP_I_BENCH, (v3){tx, fy, tz + sd * 0.95f}, k ? pi : 0.0f, v3_scale(V3_ONE, 1.15f));
      else
        mv_ip(sk, MVP_I_CHAIR, tx + (f32)(i & 1) * 0.3f - 0.15f, fy, tz + sd * 0.95f, k ? pi : 0.0f, 1.15f);
    }
    if (i & 1)
      mv_ip(sk, MVP_I_STOOL, tx + 1.7f, fy, tz, 0.0f, 1.1f);
    mv_ip(sk, MVP_I_MUG, tx - 0.6f, tt, tz + 0.2f, 0.3f * (f32)i, 1.5f);
    mv_ip(sk, MVP_I_MUG, tx + 0.5f, tt, tz - 0.2f, 0.7f * (f32)i, 1.5f);
    mv_ip(sk, (i % 3 == 0) ? MVP_I_JUG : MVP_I_BOTTLE, tx + 0.05f, tt, tz + 0.15f, 0.0f, 1.3f);
    mv_ip(sk, (i & 1) ? MVP_I_BOOKS : MVP_I_PLATE, tx - 0.2f, tt, tz - 0.25f, 0.5f * (f32)i, 1.2f);
  }
  for (u32 i = 0; i < 3; i++) { // barrels, a rack, crates and sacks along the north wall; barrels in the south-east corner
    mv_ip(sk, MVP_I_BARREL, 43.8f + 1.1f * (f32)i, fy, -13.0f, 0.0f, 1.15f);
    mv_ip(sk, MVP_I_BARREL, 50.8f - 1.1f * (f32)(i & 1), fy, 12.3f - 1.1f * (f32)(i / 2), 0.0f, 1.15f);
  }
  mv_ip(sk, MVP_I_BARREL, 44.4f, fy + 1.09f, -13.0f, 0.0f, 1.15f);
  mv_ip(sk, MVP_I_BARREL, 45.5f, fy + 1.09f, -13.0f, 0.0f, 1.15f);
  mv_ip(sk, MVP_I_BARRELRACK, 49.6f, fy, -12.8f, 0.0f, 1.3f);
  mv_ip(sk, MVP_I_CRATE, 51.9f, fy, -12.4f, 0.4f, 1.2f);
  mv_ip(sk, MVP_I_SACK, 51.4f, fy, -10.9f, 1.0f, 1.2f);
  mv_ip(sk, MVP_I_BOTTLECRATE, 51.9f, fy, -10.6f, 0.0f, 1.2f);
  for (u32 i = 0; i < 4; i++) { // the south wall's stores: crates, sacks, a barrel and a rack
    mv_ip(sk, (i & 1) ? MVP_I_CRATE : MVP_I_BARREL, 21.5f + 1.3f * (f32)i, fy, 12.6f, 0.3f * (f32)i, 1.2f);
    mv_ip(sk, MVP_I_SACK, 21.3f + 1.2f * (f32)i, fy, 11.5f, 0.8f * (f32)i, 1.2f);
  }
  mv_ip(sk, MVP_I_BARRELRACK, 28.0f, fy, 12.7f, pi, 1.3f);
  mv_ip(sk, MVP_I_POTRACK, 36.4f, fy + 1.3f, -13.3f, 0.0f, 1.3f);
  mv_ip(sk, MVP_I_BOTTLECRATE, 37.2f, fy, -11.0f, 0.2f, 1.2f);
  mv_ip(sk, MVP_I_STOOL, 28.0f, fy, 7.4f, 0.4f, 1.1f);
  mv_ip(sk, MVP_I_STOOL, 47.5f, fy, 2.2f, 1.0f, 1.1f);
  const f32 uy = MV_INN_UPPER_Y;
  for (u32 i = 0; i < 5; i++) // a rail round the stairwell
    mv_sink_put(sk, MVP_I_HALFWALL, (v3){39.68f + 2.0f * (f32)i - (i == 4 ? 0.4f : 0.0f), uy, i == 4 ? 8.63f : 8.6f}, 0.0f, V3_ONE); // the last panel overlaps its neighbour a hair behind it rather than being squeezed
  for (u32 i = 0; i < 2; i++)
    mv_ip(sk, MVP_I_HALFWALL, 48.7f, uy, 9.9f + 2.2f * (f32)i, hp, 1.0f);
  mv_sink_put(sk, MVP_I_HALFWALL, (v3){38.85f, uy, 9.66f}, hp, V3_ONE);
  const v2 up_tables[4] = {{24.0f, 6.0f}, {24.0f, -5.0f}, {30.0f, -9.5f}, {30.0f, 2.0f}};
  for (u32 i = 0; i < 4; i++) { // the upper room: tables with chairs, rugs, the stores along the north wall, shelves on the west wall
    mv_ip(sk, MVP_I_TABLE, up_tables[i].x, uy, up_tables[i].y, 0.0f, 1.3f);
    mv_ip(sk, MVP_I_CHAIR, up_tables[i].x - 0.2f, uy, up_tables[i].y - 0.95f, 0.0f, 1.15f);
    mv_ip(sk, MVP_I_CHAIR, up_tables[i].x + 0.2f, uy, up_tables[i].y + 0.95f, pi, 1.15f);
    mv_ip(sk, (i & 1) ? MVP_I_JUG : MVP_I_BOOKS, up_tables[i].x, uy + 0.95f, up_tables[i].y, 0.4f * (f32)i, 1.3f);
  }
  mv_sink_put(sk, MVP_I_RUG, (v3){27.0f, uy - 1.8f * 0.2f, 0.5f}, hp, v3_scale(V3_ONE, 1.8f));
  mv_sink_put(sk, MVP_I_RUG, (v3){42.0f, uy - 1.6f * 0.2f, -6.0f}, 0.0f, v3_scale(V3_ONE, 1.6f));
  for (u32 i = 0; i < 4; i++) {
    mv_ip(sk, (i & 1) ? MVP_I_CRATE : MVP_I_BARREL, 43.0f + 1.4f * (f32)i, uy, -12.6f, 0.3f * (f32)i, 1.15f);
    mv_ip(sk, MVP_I_SACK, 43.5f + 1.4f * (f32)i, uy, -11.2f, 0.7f * (f32)i, 1.15f);
  }
  for (u32 i = 0; i < 3; i++)
    mv_ip(sk, MVP_I_SHELF, 19.7f, uy, -4.0f + 3.0f * (f32)i, hp, 1.1f);
  mv_ip(sk, MVP_I_BARRELRACK, 51.4f, uy, -6.0f, -hp, 1.2f);
  mv_ip(sk, MVP_I_BENCH, 50.8f, uy, 1.0f, -hp, 1.15f);
  for (u32 i = 0; i < 6; i++) // shelves along the west wall
    mv_ip(sk, MVP_I_SHELF, 19.7f, fy, -3.0f + 2.0f * (f32)i, hp, 1.1f);
  for (u32 i = 0; i < 2; i++) { // chandeliers hang from the ceiling deck over the two big rugs, clear of the bar
    const f32 cs = 0.8f, deck = 0.27f + MV_BASE + (6.13f - MV_BASE) * 0.5f - 0.15f;
    mv_ip(sk, MVP_I_CHANDELIER, i ? 44.0f : 30.0f, deck - 1.45f * cs, i ? 3.5f : 0.0f, 0.0f, cs);
  }
  for (u32 i = 0; i < 16; i++) { // wall lanterns on both floors, each with its lamp pool on the floor
    f32 lx = mv_inn_lanterns[i % 8u].x, lz = mv_inn_lanterns[i % 8u].y, dy = i < 8u ? 0.0f : uy - fy;
    b32 west = lx < 30.0f && (i % 8u >= 6);
    f32 yaw = west ? hp : (lz < 0.0f ? 0.0f : pi);
    mv_ip(sk, MVP_I_LANTERN, lx, 2.2f + dy, lz, yaw, 1.4f);
    if (sk->w)
      mv_light(sk->w, (v3){lx + (west ? 0.5f : 0.0f), 2.1f + dy, lz + (west ? 0.0f : (lz < 0.0f ? 0.5f : -0.5f))}, warm, 90000.0f, 7.5f);
  }
}

// a model's bounds in its own space: its meshes' boxes under their nodes' placement
hz_internal void mv_model_bounds(ModelBlobAsset *m, v3 *out_min, v3 *out_max) {
  v3 mn = {1.0e9f, 1.0e9f, 1.0e9f}, mx = {-1.0e9f, -1.0e9f, -1.0e9f};
  Array(ModelNodeBlobAsset) nodes = blob_array_get(ModelNodeBlobAsset, &m->nodes);
  Array(MeshBlobAsset) meshes = blob_array_get(MeshBlobAsset, &m->meshes);
  for (u32 i = 0; i < nodes.len; i++) {
    const ModelNodeBlobAsset *nd = &nodes.items[i];
    if (nd->mesh == MODEL_NODE_NO_MESH || nd->mesh >= meshes.len)
      continue;
    Array(SubMeshBlobAsset) subs = blob_array_get(SubMeshBlobAsset, &meshes.items[nd->mesh].submeshes);
    for (u32 s = 0; s < subs.len; s++)
      for (u32 c = 0; c < 8u; c++) {
        v3 lp = {(c & 1u) ? subs.items[s].aabb_max.x : subs.items[s].aabb_min.x, (c & 2u) ? subs.items[s].aabb_max.y : subs.items[s].aabb_min.y, (c & 4u) ? subs.items[s].aabb_max.z : subs.items[s].aabb_min.z};
        v3 wp = v3_add(nd->model_position, quat_rotate(nd->model_rotation, (v3){lp.x * nd->model_scale.x, lp.y * nd->model_scale.y, lp.z * nd->model_scale.z}));
        mn = (v3){m_minf(mn.x, wp.x), m_minf(mn.y, wp.y), m_minf(mn.z, wp.z)};
        mx = (v3){m_maxf(mx.x, wp.x), m_maxf(mx.y, wp.y), m_maxf(mx.z, wp.z)};
      }
  }
  *out_min = mn;
  *out_max = mx;
}

// main lane, once every model is resident: the village houses fitted to their footprints and every oak of the forest
hz_internal void mv_view_props(EcsWorld *w, MvProps *p, AssetSystem *assets, Allocator *alloc); // mv_view.c

hz_internal void mv_props_update(MvProps *p, EcsWorld *w, AssetSystem *assets, const MvTerrain *t, const MvScene *sc, ArenaAllocator *arena) {
  if (p->spawned || !sc->built)
    return;
  for (u32 i = 0; i < MVP_COUNT; i++)
    if (!asset_is_ready(assets, p->model[i]))
      return;
  p->spawned = true;
  for (u32 i = 0; i < MVP_COUNT; i++) {
    ModelBlobAsset *mb = asset_get(assets, p->model[i], ModelBlobAsset);
    if (mb)
      mv_model_bounds(mb, &p->bmin[i], &p->bmax[i]);
  }
  for (u32 i = 0; i < MV_VILLAGE_COUNT; i++)
    mv_prop_house(w, p, t, mv_village_prop[i], mv_village[i].x0, mv_village[i].x1, mv_village[i].z0, mv_village[i].z1, mv_village[i].door_side, 12.0f);
  mv_prop_house(w, p, t, MVP_FARMHOUSE, mv_skinner_def.x0, mv_skinner_def.x1, mv_skinner_def.z0, mv_skinner_def.z1, mv_skinner_def.door_side, 11.5f);
  mv_prop_house(w, p, t, MVP_COTTAGE, mv_fisher_def.x0, mv_fisher_def.x1, mv_fisher_def.z0, mv_fisher_def.z1, mv_fisher_def.door_side, 9.0f);
  mv_prop_house(w, p, t, MVP_FORGE, mv_smithy_def.x0, mv_smithy_def.x1, mv_smithy_def.z0, mv_smithy_def.z1, 2, 14.9f);
  mv_prop_house(w, p, t, MVP_BARN, mv_barn_box[0], mv_barn_box[1], mv_barn_box[2], mv_barn_box[3], 4, 11.0f);
  mv_props_inn(w, p);
  mv_inn_interior_place(&(MvSink){.w = w, .p = p});
  for (u32 k = 0; k < sc->lantern_n; k++)
    mv_ip(&(MvSink){.w = w, .p = p}, MVP_I_LANTERN, sc->lantern[k].x, sc->lantern[k].y, sc->lantern[k].z, 0.5f * (f32)k, 1.3f);
  for (u32 k = 0; k < sc->deco_n; k++)
    mv_prop_spawn(w, p, sc->deco[k].prop, sc->deco[k].pos, sc->deco[k].yaw, sc->deco[k].scale);
  for (u32 k = 0; k < sc->stack_n; k++) { // a house's chimney stack: kit pieces stacked from the ground to the flue top
    v4 st = sc->stack[k];
    f32 seg = mv_prop_size[MVP_K_CHIMNEY].y * 0.95f;
    u32 n = (u32)m_ceilf(st.w / seg);
    for (u32 i = 0; i < n; i++) // laid down from the flue top at the piece's own proportions; the lowest sinks into the ground
      mv_prop_spawn(w, p, MVP_K_CHIMNEY, (v3){st.x, st.z + st.w - (f32)(i + 1u) * seg, st.y}, 0.0f, v3_scale(V3_ONE, 0.95f));
  }
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  MvTreeSpot *spots = ALLOC_ARRAY(&ta.allocator, MvTreeSpot, MV_TREE_MAX);
  u32 n = mv_tree_spots(spots);
  for (u32 i = 0; i < n; i++) {
    const MvTreeSpot *s = &spots[i];
    mv_prop_spawn(w, p, MVP_OAK0 + s->variant, (v3){s->x, mv_terrain_y(t, s->x, s->z) - 0.15f, s->z}, s->yaw, (v3){s->scale, s->scale, s->scale});
    for (u32 c = 0; c < 3u; c++) { // undergrowth round each trunk: ferns and bushes, two or three clumps
      u32 h = (u32)(s->x * 73.0f + s->z * 151.0f + (f32)c * 37.0f) * 2654435761u;
      f32 a = (f32)(h >> 8 & 255u) * 0.02454f, d = 2.5f + (f32)(h >> 16 & 255u) * 0.026f, k = 0.8f + (f32)(h >> 24) * 0.0035f;
      f32 ux = s->x + m_cosf(a) * d, uz = s->z + m_sinf(a) * d;
      if (c == 2u && (h & 2u))
        continue;
      u32 id = (h & 1u) ? MVP_FERN : MVP_BUSH;
      v3 fp = {ux, mv_terrain_y(t, ux, uz) - 0.05f, uz};
      EcsEntity fe = mv_prop_spawn(w, p, id, fp, a, (v3){k, k, k});
      if (p->fol && p->fol_n < MV_TREE_MAX * 3u) {
        p->fol_kind[p->fol_n] = id == MVP_FERN ? 1u : 0u;
        p->fol[p->fol_n++] = fe;
      }
    }
  }
  tctx_temp_allocator_end(ta);
  Allocator pa = make_arena_allocator(arena);
  mv_view_props(w, p, assets, &pa);
}

// main lane, every frame: the material every bush (and every fern) draws with, the asset's shared one, learns where the hero's chest is, so the
// dither (mv_foliage.glsl) parts round the line from the lens to it; each kind's material is found on its first plant whose instance exists
hz_internal void mv_foliage_hero(MvProps *p, RendererState *r, EcsWorld *w, v3 chest, b32 has) {
  for (u32 i = 0; i < p->fol_n && p->fol_left; i++) {
    u32 k = p->fol_kind[i];
    if (handle_is_valid(HANDLE_CAST(HzHandle, p->foliage_rm[k])))
      continue;
    const EcsSubMeshInstance *si = ecs_component_get(w, p->fol[i], EcsSubMeshInstance);
    if (!si)
      continue;
    p->foliage_rm[k] = renderer_submesh_instance_material(r, si->instance);
    p->fol_left -= handle_is_valid(HANDLE_CAST(HzHandle, p->foliage_rm[k])) ? 1u : 0u;
  }
  for (u32 k = 0; k < 2u; k++) {
    Material *mm = handle_is_valid(HANDLE_CAST(HzHandle, p->foliage_rm[k])) ? renderer_material_mut(r, p->foliage_rm[k]) : NULL;
    MaterialProperty *hp = mm ? material_find_property(mm, "hero_pos") : NULL, *on = mm ? material_find_property(mm, "hero_on") : NULL;
    if (!hp || !on)
      continue;
    hp->v3 = (vec3){chest.x, chest.y, chest.z};
    on->f = has ? 1.0f : 0.0f;
    renderer_material_push(r, p->foliage_rm[k]);
  }
}
