// Original Flaris figures, baked once in local space with Kaigen's primitive mesh builder.
#include "gameplay/mesh_builder/mesh_builder.h"

typedef struct FfFigureBatches {
  HzHandleT(RendererInstanceBatch) batch[FF_FIG_COUNT];
  Transform *buf[FF_FIG_COUNT];
  u32 n[FF_FIG_COUNT];
} FfFigureBatches;

static MeshBuilderStyle ff_paint(u32 slot, u32 color) {
  return (MeshBuilderStyle){.slot = slot, .color = mesh_builder_hex(color), .shade_lo = 0.86f, .shade_hi = 1.0f};
}

static void ff_oval(MeshBuilder *b, u32 slot, u32 color, v3 p, v3 radii) {
  MeshBuilderStyle s = ff_paint(slot, color);
  mesh_builder_sphere(b, &s, m4_trs(p, quat_identity(), radii), 12, 7);
}

static void ff_branch(MeshBuilder *b, u32 slot, u32 color, v3 a, v3 tip, f32 base_r, f32 tip_r) {
  MeshBuilderStyle s = ff_paint(slot, color);
  if (tip_r == 0.0f)
    mesh_builder_cone_between(b, &s, a, tip, base_r, 7);
  else
    mesh_builder_cylinder_between(b, &s, a, tip, base_r, tip_r, 7);
}

static v3 ff_wing_skin(f32 u, f32 v, void *ctx) {
  f32 side = *(const f32 *)ctx;
  f32 ridge = 0.28f * m_sinf(M_PI * u) + 0.12f * u;
  f32 sail = (0.21f + 0.21f * m_absf(m_cosf(3.0f * M_PI * u))) * (1.02f - u);
  return (v3){side * 0.80f * u, ridge - sail * v, 0.08f * m_sinf(M_PI * u) - 0.48f * u - (0.28f + sail) * (1.0f - u) * v};
}

static void ff_aibatt(MeshBuilder *b) {
  u32 s = FF_FIG_AIBATT;
  ff_oval(b, s, 0x5e416f, V3_ZERO, (v3){0.43f, 0.43f, 0.39f});
  ff_oval(b, s, 0x33283f, (v3){0, 0.015f, 0.18f}, (v3){0.36f, 0.34f, 0.26f});
  ff_oval(b, s, 0xfff0bf, (v3){0, 0.012f, 0.26f}, (v3){0.315f, 0.29f, 0.22f});
  ff_oval(b, s, 0xf59839, (v3){0, 0.02f, 0.43f}, (v3){0.17f, 0.207f, 0.076f});
  ff_oval(b, s, 0x231c39, (v3){0, 0.02f, 0.485f}, (v3){0.079f, 0.146f, 0.032f});
  ff_oval(b, s, 0xfff8df, (v3){-0.053f, 0.102f, 0.506f}, (v3){0.048f, 0.052f, 0.016f});
  for (i32 i = -1; i <= 1; i += 2) {
    f32 d = (f32)i;
    ff_branch(b, s, 0x765478, (v3){0.22f * d, 0.26f, -0.04f}, (v3){0.33f * d, 0.56f, -0.14f}, 0.12f, 0);
    ff_branch(b, s, 0xf8dfba, (v3){0.15f * d, -0.24f, 0.20f}, (v3){0.16f * d, -0.40f, 0.27f}, 0.056f, 0);
    u32 w = i < 0 ? FF_FIG_WING_L : FF_FIG_WING_R;
    MeshBuilderStyle membrane = ff_paint(w, 0xa75282);
    mesh_builder_sheet(b, &membrane, m4_identity(), ff_wing_skin, &d, 0.022f, 12, 3);
    for (u32 j = 0; j < 4; j++) {
      f32 a = (f32)j / 4.0f, z = (f32)(j + 1) / 4.0f;
      ff_branch(b, w, 0x47364e, ff_wing_skin(a, 0, &d), ff_wing_skin(z, 0, &d), 0.044f - a * 0.027f, 0.044f - z * 0.027f);
    }
    for (u32 j = 0; j < 3; j++) {
      f32 a = (f32)j / 3.0f;
      ff_branch(b, w, 0x684060, ff_wing_skin(0.38f, 0, &d), ff_wing_skin(a, 1, &d), 0.025f, 0.008f);
    }
  }
}

static void ff_mushpang(MeshBuilder *b) {
  u32 s = FF_FIG_MUSHPANG;
  ff_oval(b, s, 0xf5d29b, (v3){0, 0.53f, 0}, (v3){0.34f, 0.48f, 0.31f});
  for (i32 i = -1; i <= 1; i += 2) {
    f32 d = (f32)i;
    ff_oval(b, s, 0x965e46, (v3){0.19f * d, 0.115f, 0.04f}, (v3){0.19f, 0.11f, 0.24f});
    ff_oval(b, s, 0xe4b684, (v3){0.32f * d, 0.52f, 0.01f}, (v3){0.15f, 0.135f, 0.14f});
    ff_oval(b, s, 0x362b3a, (v3){0.13f * d, 0.64f, 0.278f}, (v3){0.049f, 0.079f, 0.034f});
  }
  ff_oval(b, s, 0xe8bc8c, (v3){0, 0.91f, 0}, (v3){0.65f, 0.12f, 0.58f});
  static const v2 cap[] = {{0.01f, 0.91f}, {0.58f, 0.90f}, {0.70f, 0.98f}, {0.65f, 1.13f}, {0.50f, 1.32f}, {0.29f, 1.43f}, {0, 1.47f}};
  MeshBuilderStyle red = ff_paint(s, 0xcb503c);
  mesh_builder_lathe(b, &red, m4_trs(V3_ZERO, quat_identity(), (v3){1, 1, 0.90f}), cap, ARRAY_SIZE(cap), 20);
  for (u32 i = 0; i < 7; i++) {
    f32 a = (f32)i * (2.0f * M_PI / 7.0f), ca = m_cosf(a), sa = m_sinf(a);
    MeshBuilderStyle spots = ff_paint(s, i & 1u ? 0xf6c795 : 0xffe9bf);
    v3 p = {0.50f * ca, 1.305f, 0.45f * sa};
    quat q = quat_from_to(V3_UP, v3_normalize((v3){ca, 1.0f, sa}));
    mesh_builder_sphere(b, &spots, m4_trs(p, q, (v3){0.105f, 0.039f, 0.092f}), 9, 5);
  }
  ff_oval(b, s, 0xffe7bc, (v3){-0.12f, 1.449f, 0.05f}, (v3){0.122f, 0.035f, 0.09f});
}

static void ff_burudeng(MeshBuilder *b) {
  u32 s = FF_FIG_BURUDENG;
  ff_oval(b, s, 0x293c48, (v3){0, 0.34f, -0.06f}, (v3){0.41f, 0.25f, 0.57f});
  ff_oval(b, s, 0x399b9a, (v3){0, 0.43f, 0.31f}, (v3){0.36f, 0.27f, 0.32f});
  ff_oval(b, s, 0x29455c, (v3){0, 0.35f, 0.57f}, (v3){0.28f, 0.22f, 0.22f});
  for (i32 i = -1; i <= 1; i += 2) {
    f32 d = (f32)i;
    ff_oval(b, s, 0x348799, (v3){0.183f * d, 0.47f, -0.14f}, (v3){0.208f, 0.28f, 0.52f});
    ff_oval(b, s, 0xfac64c, (v3){0.202f * d, 0.41f, 0.70f}, (v3){0.076f, 0.075f, 0.061f});
    ff_branch(b, s, 0xe9ae52, (v3){0.12f * d, 0.39f, 0.68f}, (v3){0.22f * d, 0.47f, 0.94f}, 0.072f, 0.04f);
    ff_branch(b, s, 0xffdb87, (v3){0.22f * d, 0.47f, 0.94f}, (v3){0.10f * d, 0.58f, 0.98f}, 0.046f, 0);
    for (i32 j = -1; j <= 1; j++) {
      f32 z = (f32)j * 0.29f;
      v3 knee = {0.51f * d, 0.27f, z - 0.08f};
      ff_branch(b, s, 0x745746, (v3){0.29f * d, 0.31f, z}, knee, 0.062f, 0.045f);
      ff_branch(b, s, 0x463949, knee, (v3){0.62f * d, 0.035f, z + 0.03f}, 0.048f, 0.02f);
    }
    ff_oval(b, s, 0x7dc6af, (v3){0.19f * d, 0.731f, -0.21f}, (v3){0.056f, 0.026f, 0.20f});
  }
}

static void ff_pukepuke(MeshBuilder *b) {
  u32 s = FF_FIG_PUKEPUKE;
  ff_oval(b, s, 0x91a767, (v3){0, 0.65f, 0}, (v3){0.285f, 0.36f, 0.25f});
  ff_oval(b, s, 0xb95f43, (v3){0, 0.49f, 0}, (v3){0.29f, 0.14f, 0.26f});
  ff_oval(b, s, 0x9cb776, (v3){0, 1.02f, 0.063f}, (v3){0.31f, 0.29f, 0.26f});
  ff_oval(b, s, 0xbcd38a, (v3){0, 0.964f, 0.272f}, (v3){0.212f, 0.113f, 0.135f});
  for (i32 i = -1; i <= 1; i += 2) {
    f32 d = (f32)i;
    ff_branch(b, s, 0x819357, (v3){0.14f * d, 0.44f, 0}, (v3){0.18f * d, 0.14f, 0.025f}, 0.12f, 0.096f);
    ff_oval(b, s, 0x674f48, (v3){0.18f * d, 0.093f, 0.07f}, (v3){0.148f, 0.095f, 0.19f});
    ff_branch(b, s, 0x8fa765, (v3){0.235f * d, 0.78f, 0}, (v3){0.39f * d, 0.52f, 0.12f}, 0.105f, 0.083f);
    ff_oval(b, s, 0xa9bc78, (v3){0.39f * d, 0.50f, 0.15f}, (v3){0.11f, 0.11f, 0.115f});
    ff_branch(b, s, 0x96ab69, (v3){0.23f * d, 1.06f, 0}, (v3){0.51f * d, 1.26f, -0.06f}, 0.115f, 0);
    ff_oval(b, s, 0x38313a, (v3){0.126f * d, 1.101f, 0.286f}, (v3){0.061f, 0.049f, 0.031f});
    ff_branch(b, s, 0xffedc7, (v3){0.144f * d, 0.91f, 0.347f}, (v3){0.164f * d, 1.03f, 0.37f}, 0.041f, 0);
  }
  ff_oval(b, s, 0x704e47, (v3){0, 1.22f, 0.035f}, (v3){0.30f, 0.12f, 0.24f});
  ff_branch(b, s, 0xb36c47, (v3){0, 1.27f, -0.03f}, (v3){0.08f, 1.46f, -0.22f}, 0.13f, 0);
  ff_branch(b, s, 0x775344, (v3){0.40f, 0.39f, 0.16f}, (v3){0.52f, 0.92f, 0.33f}, 0.043f, 0.064f);
  ff_oval(b, s, 0x9c6b4a, (v3){0.52f, 0.89f, 0.32f}, (v3){0.12f, 0.19f, 0.14f});
}

static void ff_giggle_box(MeshBuilder *b) {
  u32 s = FF_FIG_GIGGLE_BOX;
  MeshBuilderStyle wood = ff_paint(s, 0xa55f43), lid = ff_paint(s, 0xc97a49);
  MeshBuilderStyle brass = ff_paint(s, 0xe0af61), inside = ff_paint(s, 0x493048);
  mesh_builder_round_box(b, &wood, m4_trs((v3){0, 0.39f, 0}, quat_identity(), V3_ONE), (v3){0.96f, 0.49f, 0.70f}, 0.08f);
  mesh_builder_round_box(b, &inside, m4_trs((v3){0, 0.66f, -0.04f}, quat_rotate_x(-0.18f), V3_ONE), (v3){0.83f, 0.17f, 0.58f}, 0.06f);
  quat tilt = quat_rotate_x(-0.30f);
  mesh_builder_round_box(b, &lid, m4_trs((v3){0, 0.83f, 0}, tilt, V3_ONE), (v3){1.01f, 0.29f, 0.74f}, 0.09f);
  for (i32 i = -1; i <= 1; i += 2) {
    f32 d = (f32)i;
    ff_oval(b, s, 0x684652, (v3){0.32f * d, 0.14f, 0.03f}, (v3){0.15f, 0.13f, 0.20f});
    mesh_builder_round_box(b, &brass, m4_trs((v3){0.32f * d, 0.39f, 0}, quat_identity(), V3_ONE), (v3){0.072f, 0.50f, 0.715f}, 0.02f);
    mesh_builder_round_box(b, &brass, m4_trs((v3){0.32f * d, 0.83f, 0}, tilt, V3_ONE), (v3){0.084f, 0.30f, 0.75f}, 0.024f);
    ff_oval(b, s, 0xffde82, (v3){0.21f * d, 0.94f, 0.32f}, (v3){0.089f, 0.083f, 0.047f});
    ff_oval(b, s, 0x362738, (v3){0.21f * d, 0.94f, 0.359f}, (v3){0.035f, 0.046f, 0.021f});
    ff_branch(b, s, 0xffeac1, (v3){0.34f * d, 0.80f, 0.33f}, (v3){0.30f * d, 0.64f, 0.348f}, 0.066f, 0);
    ff_branch(b, s, 0xffeac1, (v3){0.12f * d, 0.61f, 0.31f}, (v3){0.13f * d, 0.75f, 0.34f}, 0.057f, 0);
  }
}

static void ff_figures_init(FfFigureBatches *f, RendererState *r, Allocator *al) {
  ArenaAllocator *tmp = arena_create(MB(12), MB(1));
  Allocator scratch = make_arena_allocator(tmp);
  MeshBuilder b;
  mesh_builder_begin(&b, tmp, &(MeshBuilderDesc){.slot_count = FF_FIG_COUNT, .streams = PG_STREAM_COLOR});
  ff_aibatt(&b);
  ff_mushpang(&b);
  ff_burudeng(&b);
  ff_pukepuke(&b);
  ff_giggle_box(&b);
  MeshBuilderResult result = mesh_builder_finish(&b, &(MeshBuilderFinishDesc){.renderer = r, .alloc = &scratch});
  HzHandleT(RendererMaterial) mat = renderer_create_material_instance(r, renderer_default_material(r));
  material_set_color4(r, mat, "color", (ColorF32){1, 1, 1, 1});
  material_set_float(r, mat, "smoothness", 0.26f);
  for (u32 i = 0; i < FF_FIG_COUNT; i++) {
    assert(result.slots[i].part_count == 1);
    f->batch[i] =
        renderer_instance_batch_create(r, &(RendererInstanceBatchDesc){.submesh = result.slots[i].parts[0], .material = mat, .capacity = MV_SPAWN_COUNT, .casts_shadow = true});
    f->buf[i] = ALLOC_ARRAY_NO_ZERO(al, Transform, MV_SPAWN_COUNT);
  }
  arena_destroy(tmp);
}

static void ff_figure_put(FfFigureBatches *f, FfFigure s, v3 pos, quat rot) {
  u32 idx = atomic_u32_add_eval(&f->n[s], 1) - 1;
  if (idx < MV_SPAWN_COUNT)
    f->buf[s][idx] = (Transform){.position = pos, .rotation = rot, .scale = V3_ONE};
}

static void ff_figure_pose(FfFigureBatches *f, FfFigure s, const MvMobUnit *u, v3 feet, f32 yaw, f32 phase, b32 moving, f32 attack, f32 hit) {
  b32 dead = u->state == MV_MOB_DEAD;
  f32 gait = moving && !dead ? m_sinf(phase) : 0;
  f32 roll = dead ? 1.42f : 0.085f * gait;
  quat q = quat_mul(quat_rotate_y(yaw), quat_mul(quat_rotate_z(roll), quat_rotate_x(dead ? 0 : 0.27f * attack - 0.24f * hit)));
  v3 root = feet;
  if (s == FF_FIG_AIBATT) {
    root.y += ff_mob_center_y(u) + (dead ? 0 : 0.066f * m_sinf(phase * 0.44f));
    ff_figure_put(f, s, root, q);
    f32 flap = dead ? 0.85f : 0.21f + 0.60f * m_sinf(phase * 1.65f);
    for (i32 i = -1; i <= 1; i += 2) {
      f32 d = (f32)i;
      v3 joint = v3_add(root, quat_rotate(q, (v3){0.31f * d, 0.09f, -0.012f}));
      ff_figure_put(f, i < 0 ? FF_FIG_WING_L : FF_FIG_WING_R, joint, quat_mul(q, quat_rotate_z(flap * d)));
    }
    return;
  }
  if (dead) {
    f32 pivot = s == FF_FIG_BURUDENG ? 0.37f : 0.71f;
    root.y += ff_mob_center_y(u);
    root = v3_sub(root, quat_rotate(q, (v3){0, pivot, 0}));
  } else {
    root.y += (s == FF_FIG_MUSHPANG ? 0.13f : 0.055f) * m_absf(gait);
  }
  ff_figure_put(f, s, root, q);
}
