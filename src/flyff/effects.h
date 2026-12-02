#ifndef FLYFF_EFFECTS_H
#define FLYFF_EFFECTS_H

// Native SFX playback: CSfxModel::Process / Render2 (sfxbase.cpp L2699, L2063) over the part
// key frames, CSfxPart::GetPrevKey / GetNextKey (L107, L118, bSkip TRUE per sfxbase.h L117),
// CSfxPartBill::Render2 (L196) and CSfxPartCustomMesh::Render2 (L1445). Keys are in the source's
// left-handed D3D space and frames count client frames; a z reflection turns each D3DX yaw-pitch-roll into a right-handed
// rotation with yaw and pitch negated.

#include "shaders/flyff_sfx_material.h"

typedef struct { u16 frame; i16 alpha; v3 pos, pos_rotate, rotate, scale; } FfSfxKey;
typedef struct { u8 kind, glow; u16 points, texture, key_first, key_count; } FfSfxPartDef;
typedef struct { u16 id, part_first, part_count; } FfSfxDef;

#include "private/effects.inc"

#define FF_SFX_MAX_PARTS 8

typedef struct {
  const FfSfxDef *def;
  i32 frame;
  v3 pos;
  quat angle;
  EcsEntity entity[FF_SFX_MAX_PARTS];
  HzHandleT(RendererMaterial) material[FF_SFX_MAX_PARTS];
  HzHandleT(RendererSubMesh) mesh[FF_SFX_MAX_PARTS];
  v3 mesh_scale[FF_SFX_MAX_PARTS], mesh_uv[FF_SFX_MAX_PARTS];
  b32 textured[FF_SFX_MAX_PARTS];
} FfSfx;

typedef struct {
  FfSfx move_mark; // g_pMoveMark: one at a time (WndWorldControlPlayer.cpp L343-L345)
  FfSfx ending;    // the previous mark, pushed to frame 180 so its next Process deletes it
} FfEffects;

static quat ff_sfx_ypr(v3 degrees) {
  v3 r = v3_scale(degrees, PI / 180.0f);
  return quat_mul(quat_rotate_y(-r.y), quat_mul(quat_rotate_x(-r.x), quat_rotate_z(r.z)));
}

static v3 ff_sfx_mirror(v3 v) { return (v3){v.x, v.y, -v.z}; }

static b32 ff_sfx_same(v3 a, v3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

static const FfSfxKey *ff_sfx_prev_key(const FfSfxPartDef *part, i32 frame) {
  const FfSfxKey *key = NULL;
  for (u32 i = 0; i < part->key_count; ++i) {
    if (ff_sfx_keys[part->key_first + i].frame > frame) break;
    key = ff_sfx_keys + part->key_first + i;
  }
  return key;
}

static const FfSfxKey *ff_sfx_next_key(const FfSfxPartDef *part, i32 frame) {
  for (u32 i = 0; i < part->key_count; ++i)
    if (ff_sfx_keys[part->key_first + i].frame >= frame) return ff_sfx_keys + part->key_first + i;
  return NULL;
}

static b32 ff_sfx_key(const FfSfxPartDef *part, i32 frame, FfSfxKey *out) {
  const FfSfxKey *a = ff_sfx_prev_key(part, frame), *b = ff_sfx_next_key(part, frame);
  if (!a || !b) return false;
  *out = *a;
  i32 span = b->frame - a->frame;
  if (span) {
    f32 t = (f32)(frame - a->frame) / (f32)span;
    out->pos = v3_add(a->pos, v3_scale(v3_sub(b->pos, a->pos), t));
    out->pos_rotate = v3_add(a->pos_rotate, v3_scale(v3_sub(b->pos_rotate, a->pos_rotate), t));
    out->rotate = v3_add(a->rotate, v3_scale(v3_sub(b->rotate, a->rotate), t));
    out->scale = v3_add(a->scale, v3_scale(v3_sub(b->scale, a->scale), t));
    out->alpha = (i16)(a->alpha + (b->alpha - a->alpha) * (frame - a->frame) / span);
  }
  return true;
}

// the billboard vertex buffer of CSfxMng::RestoreDeviceObjects (L1847), m_fScale 0.5 (sfxbase.h L259)
static HzHandleT(RendererSubMesh) ff_sfx_quad(RendererState *r) {
  v3 pos[4] = {{-0.5f, 0.5f, 0}, {0.5f, 0.5f, 0}, {0.5f, -0.5f, 0}, {-0.5f, -0.5f, 0}};
  v3 nrm[4] = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
  v2 uv[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  u16 idx[6] = {0, 1, 2, 0, 2, 3};
  return renderer_upload_submesh(r, &(SubMeshDesc){.vertex_count = 4, .index_count = 6,
      .index_format = GPU_INDEX_FORMAT_U16, .indices = idx, .positions = pos, .normals = nrm, .uvs = uv});
}

// CSfxPartCustomMesh::Render2's strip (L1535-L1560): x = top radius, y = height, z = bottom radius
static HzHandleT(RendererSubMesh) ff_sfx_ring(RendererState *r, u32 points, v3 scale, v3 uvkey) {
  u32 rows = points * 2 + 1, count = rows * 2, tris = points * 4;
  v3 pos[2 * (2 * 64 + 1)], nrm[2 * (2 * 64 + 1)];
  v2 uv[2 * (2 * 64 + 1)];
  u16 idx[3 * 4 * 64];
  if (points == 0 || points > 64) return (HzHandleT(RendererSubMesh)){0};
  for (u32 i = 0; i < rows; ++i) {
    f32 a = (f32)((360 / (points * 2)) * i) * PI / 180.0f;
    pos[i * 2] = ff_sfx_mirror((v3){sinf(a) * scale.x, scale.y, cosf(a) * scale.x});
    pos[i * 2 + 1] = ff_sfx_mirror((v3){sinf(a) * scale.z, 0, cosf(a) * scale.z});
    nrm[i * 2] = nrm[i * 2 + 1] = (v3){0, 1, 0};
    f32 u = uvkey.x == 0 ? (i / 2 * 2 == i ? 0.0f : 1.0f) : uvkey.x * (f32)i / (f32)(points * 2);
    uv[i * 2] = (v2){u, uvkey.y + 0.1f};
    uv[i * 2 + 1] = (v2){u, uvkey.z};
  }
  for (u32 k = 0; k < tris; ++k) {
    idx[k * 3] = (u16)k;
    idx[k * 3 + 1] = (u16)(k + 1);
    idx[k * 3 + 2] = (u16)(k + 2);
  }
  return renderer_upload_submesh(r, &(SubMeshDesc){.vertex_count = count, .index_count = tris * 3,
      .index_format = GPU_INDEX_FORMAT_U16, .indices = idx, .positions = pos, .normals = nrm, .uvs = uv});
}

static void ff_sfx_release(EcsWorld *w, RendererState *r, FfSfx *fx) {
  if (!fx->def) return;
  for (u32 i = 0; i < fx->def->part_count; ++i) {
    if (fx->entity[i]) ecs_entity_destroy(w, fx->entity[i]);
    if (handle_is_valid(fx->material[i])) renderer_destroy_material(r, fx->material[i]);
    if (handle_is_valid(fx->mesh[i])) renderer_destroy_submesh(r, fx->mesh[i]);
  }
  *fx = (FfSfx){0};
}

static b32 ff_sfx_spawn(EcsWorld *w, RendererState *r, FfSfx *fx, u32 id, v3 pos, quat angle) {
  ff_sfx_release(w, r, fx);
  const FfSfxDef *def = NULL;
  for (u32 i = 0; i < FF_SFX_COUNT; ++i)
    if (ff_sfx_defs[i].id == id) def = ff_sfx_defs + i;
  if (!def || def->part_count > FF_SFX_MAX_PARTS) return false;
  *fx = (FfSfx){.def = def, .pos = pos, .angle = angle};
  for (u32 i = 0; i < def->part_count; ++i) {
    const FfSfxPartDef *part = ff_sfx_parts + def->part_first + i;
    MaterialDesc desc = *shader_flyff_sfx_material_desc();
    // CSfxModel::Render2 (L2063): SRCBLEND SRCALPHA, ZWRITE off, CULL none; DESTBLEND ONE for glow, INVSRCALPHA for blend
    desc.is_transparent = true;
    desc.pipeline.blend = (GpuBlendState){.enabled = true, .src_factor = GPU_BLEND_SRC_ALPHA,
        .dst_factor = part->glow ? GPU_BLEND_ONE : GPU_BLEND_ONE_MINUS_SRC_ALPHA, .op = GPU_BLEND_OP_ADD,
        .src_factor_alpha = GPU_BLEND_ONE, .dst_factor_alpha = GPU_BLEND_ONE_MINUS_SRC_ALPHA,
        .op_alpha = GPU_BLEND_OP_ADD};
    desc.pipeline.depth_test = true;
    desc.pipeline.depth_write = false;
    desc.pipeline.depth_compare = GPU_COMPARE_GREATER_EQUAL;
    desc.pipeline.cull_mode = GPU_CULL_NONE;
    fx->material[i] = renderer_create_material(r, &desc);
    fx->mesh[i] = part->kind == 0 ? ff_sfx_quad(r) : (HzHandleT(RendererSubMesh)){0};
  }
  return true;
}

static void ff_sfx_draw(EcsWorld *w, RendererState *r, const FfMedia *media, FfSfx *fx) {
  for (u32 i = 0; i < fx->def->part_count; ++i) {
    const FfSfxPartDef *part = ff_sfx_parts + fx->def->part_first + i;
    FfSfxKey key;
    b32 shown = ff_sfx_key(part, fx->frame, &key) && media->image_finished[part->texture] &&
                handle_is_valid(media->textures[part->texture]);
    if (shown && part->kind == 1 && (!handle_is_valid(fx->mesh[i]) || !ff_sfx_same(fx->mesh_scale[i], key.scale) ||
                                     !ff_sfx_same(fx->mesh_uv[i], key.pos_rotate))) {
      if (fx->entity[i]) ecs_entity_destroy(w, fx->entity[i]);
      if (handle_is_valid(fx->mesh[i])) renderer_destroy_submesh(r, fx->mesh[i]);
      fx->entity[i] = 0;
      fx->mesh[i] = ff_sfx_ring(r, part->points, key.scale, key.pos_rotate);
      fx->mesh_scale[i] = key.scale;
      fx->mesh_uv[i] = key.pos_rotate;
    }
    if (shown && !fx->entity[i] && handle_is_valid(fx->mesh[i]))
      fx->entity[i] = ecs_renderer_spawn(w, r, &(EcsRendererSpawnDesc){.submesh = fx->mesh[i],
          .material = fx->material[i], .transform = {.rotation = quat_identity(), .scale = V3_ONE}, .hidden = true,
          .name = "FlyffSfxPart"});
    if (!fx->entity[i]) continue;
    if (shown && !fx->textured[i]) {
      material_set_texture(r, fx->material[i], "albedo", media->textures[part->texture]);
      fx->textured[i] = true;
    }
    ecs_component_set(w, fx->entity[i], EcsVisibility, {.visible = shown});
    if (!shown) continue;
    Transform tr = {.rotation = quat_mul(fx->angle, ff_sfx_ypr(key.rotate))};
    v3 offset;
    if (part->kind == 0) {
      tr.scale = key.scale;
      offset = quat_rotate(quat_mul(ff_sfx_ypr(key.pos_rotate), fx->angle), ff_sfx_mirror(key.pos));
    } else {
      tr.scale = V3_ONE;
      offset = quat_rotate(fx->angle, ff_sfx_mirror(key.pos));
    }
    tr.position = v3_add(fx->pos, offset);
    ecs_renderer_set_transform(w, fx->entity[i], tr);
    material_set_color4(r, fx->material[i], "color", (ColorF32){1, 1, 1, (f32)key.alpha / 255.0f});
  }
}

// CSfxModel::Process: one frame per tick; done once no part has a key at or after the frame
static b32 ff_sfx_process(FfSfx *fx) {
  fx->frame++;
  for (u32 i = 0; i < fx->def->part_count; ++i)
    if (ff_sfx_next_key(ff_sfx_parts + fx->def->part_first + i, fx->frame)) return false;
  return true;
}

// a ground click (WndWorldControlPlayer.cpp L343-L370): the running mark jumps to frame 180, a new
// XI_GEN_MOVEMARK01 starts at the picked point, turned to the picked surface's normal; CreateSfx lifts it
// 0.01 (CreateObj.cpp L315) and CSfxGenMoveMark::Render draws it 0.05 higher still (Sfx.cpp L495)
static void ff_effects_move_mark(FfEffects *e, EcsWorld *w, RendererState *r, v3 hit, v3 normal) {
  if (e->move_mark.def) {
    ff_sfx_release(w, r, &e->ending);
    e->ending = e->move_mark;
    e->ending.frame = 180;
    e->move_mark = (FfSfx){0};
  }
  quat angle = quat_from_to((v3){0, 1, 0}, normal);
  if (ff_sfx_spawn(w, r, &e->move_mark, FF_XI_GEN_MOVEMARK01, v3_add(hit, (v3){0, 0.06f, 0}), angle))
    log_info("Flaris: move mark at %,%,% normal %,%,%", fmt_f32(hit.x), fmt_f32(hit.y), fmt_f32(hit.z),
             fmt_f32(normal.x), fmt_f32(normal.y), fmt_f32(normal.z));
}

// the client moves a frame per rendered frame: CD3DApplication::Render3DEnvironment calls FrameMove once
// (d3dapp.cpp L1642-L1650), and CNeuzApp::FrameMove processes every object once (Neuz.cpp L1028, L1097)
static void ff_effects_tick(FfEffects *e, EcsWorld *w, RendererState *r, const FfMedia *media) {
  FfSfx *fx[2] = {&e->move_mark, &e->ending};
  for (u32 i = 0; i < 2; ++i)
    if (fx[i]->def && ff_sfx_process(fx[i])) {
      if (i == 0) log_info("Flaris: move mark ended at frame %", fmt_i32(fx[i]->frame));
      ff_sfx_release(w, r, fx[i]);
    }
  if (e->move_mark.def) ff_sfx_draw(w, r, media, &e->move_mark);
  if (e->ending.def) ff_sfx_draw(w, r, media, &e->ending);
}

#endif
