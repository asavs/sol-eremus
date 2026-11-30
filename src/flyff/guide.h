#ifndef FLYFF_GUIDE_H
#define FLYFF_GUIDE_H

#include "ecs/renderer/ecs_renderer.h"
#include "models.h"
#include "rendering/camera.h"

typedef struct FfGuideClipDef {
  CString token, clip, model, path;
  f32 seconds;
} FfGuideClipDef;

#include "private/guide.inc"

typedef enum {
  FF_GUIDE_HIDDEN = 0,
  FF_GUIDE_APPEAR,
  FF_GUIDE_DEFAULT,
  FF_GUIDE_DISAPPEAR,
} FfGuidePhase;

typedef struct FfGuide {
  HzHandleT(AnimationBlobAsset) clips[4];
  FfModelInstance model;
  FfGuidePhase phase;
  f32 time;
  b32 ready;
} FfGuide;

static const FfGuideClipDef *ff_guide_clip(FfGuidePhase phase) {
  for (u32 i = 0; i < ARRAY_SIZE(ff_guide_clip_defs); i++)
    if ((phase == FF_GUIDE_APPEAR && cstr_equal(ff_guide_clip_defs[i].token, "appear")) ||
        (phase == FF_GUIDE_DEFAULT && cstr_equal(ff_guide_clip_defs[i].token, "default")) ||
        (phase == FF_GUIDE_DISAPPEAR && cstr_equal(ff_guide_clip_defs[i].token, "disappear")))
      return &ff_guide_clip_defs[i];
  return NULL;
}

// The guide mesh has no FfDrawDef, so its three grafted clips load by their cooked path.
static i32 ff_guide_play(EcsWorld *w, AssetSystem *assets, FfGuide *g, FfGuidePhase phase, b32 loop) {
  const FfGuideClipDef *def = ff_guide_clip(phase);
  if (!def || !g->model.count) return -1;
  HzHandleT(AnimationBlobAsset) *clip = &g->clips[phase];
  if (!handle_is_valid(*clip)) *clip = asset_load(AnimationBlobAsset, assets, .path = def->path);
  if (!handle_is_valid(*clip) || asset_get_state(assets, HANDLE_CAST(AssetHandle, *clip)) == ASSET_STATE_FAILED)
    return -1;
  EcsEntity e = g->model.draws[0].entity;
  if (!asset_is_ready(assets, *clip) || !ecs_component_get(w, e, EcsModelInstance)) return 0;
  EcsAnimationLayer *al = ecs_component_get_mut(w, e, EcsAnimationLayer);
  if (!al) {
    ecs_component_set(w, e, EcsAnimationRef, {.animation = blob_asset_ref_from_handle(AnimationBlobAsset, *clip)});
    return 0;
  }
  animation_layer_play_ex(&al->layer, asset_get(assets, *clip, AnimationBlobAsset), ANIM_TRANSITION_SNAP,
                          0.0f, 1.0f, loop, 0.0f);
  ecs_component_set(w, e, EcsAnimationRef, {.animation = blob_asset_ref_from_handle(AnimationBlobAsset, *clip)});
  return 1;
}

static b32 ff_guide_begin(EcsWorld *w, AssetSystem *assets, FfGuide *g) {
  if (!g->model.count) {
    if (!ff_model_spawn_asset(w, assets, ff_guide_actor_model, (Transform){.rotation = quat_identity(), .scale = V3_ONE},
                              &g->model))
      return false;
    for (u32 i = 0; i < g->model.count; i++) {
      ecs_component_set(w, g->model.draws[i].entity, EcsProjectionOverride, {0});
      ecs_component_set(w, g->model.draws[i].entity, EcsVisibility, {.visible = false, .casts_shadow = false});
    }
    g->phase = FF_GUIDE_APPEAR;
  }
  for (u32 i = 0; i < g->model.count; i++)
    if (!asset_is_ready(assets, g->model.draws[i].model)) return false;
  if (!g->ready) {
    g->ready = ff_guide_play(w, assets, g, FF_GUIDE_APPEAR, false) == 1;
    g->time = 0;
  }
  return g->ready;
}

// appear once -> default looped; `hide` starts disappear; true once the disappear clip has played out
static b32 ff_guide_update(EcsWorld *w, AssetSystem *assets, FfGuide *g, f32 dt, b32 hide) {
  if (!g->ready) return false;
  const FfGuideClipDef *clip = ff_guide_clip(g->phase);
  g->time += dt;
  if (g->phase == FF_GUIDE_DEFAULT && hide) {
    g->phase = FF_GUIDE_DISAPPEAR;
    g->time = 0;
    if (ff_guide_play(w, assets, g, FF_GUIDE_DISAPPEAR, false) != 1) return false;
  }
  if (g->phase == FF_GUIDE_APPEAR && g->time >= clip->seconds) {
    g->phase = FF_GUIDE_DEFAULT;
    g->time = 0;
    if (ff_guide_play(w, assets, g, FF_GUIDE_DEFAULT, true) != 1) return false;
  } else if (g->phase == FF_GUIDE_DISAPPEAR && g->time >= clip->seconds) {
    g->phase = FF_GUIDE_HIDDEN;
    g->time = clip->seconds;
    for (u32 i = 0; i < g->model.count; i++)
      ecs_component_set(w, g->model.draws[i].entity, EcsVisibility, {.visible = false, .casts_shadow = false});
  }
  return g->phase == FF_GUIDE_HIDDEN;
}

// Native CWndGuideSystem::OnDraw framing: ortho 84x98 window, world scale 2.8, translate Y -0.8,
// eye (0,0.7,-5.5) at (0,0,3). `rect` is that ortho image in screen px, top-left origin; it keeps
// the 84:98 aspect. The mascot is placed in camera space so the camera's own projection reproduces
// the ortho framing, and the projection override's depth band keeps terrain from occluding it.
static void ff_guide_draw(EcsWorld *w, RendererState *r, const Camera *cam, FfGuide *g,
                          f32 screen_w, f32 screen_h, f32 x, f32 y, f32 width, f32 height) {
  if (!g->ready || g->phase == FF_GUIDE_HIDDEN) return;
  const f32 cot = 2.41421356f; // cos(fov/2)/sin(fov/2) at the native 45 deg vertical fov
  const f32 ortho_h = cot; // the native viewport is 84:98, so the rect must keep that aspect
  const f32 depth = 40.0f;
  f32 half_h = depth * tanf((cam->fov > 0.0f ? cam->fov : 60.0f) * 0.5f * (3.14159265358979f / 180.0f));
  f32 half_w = half_h * (screen_w / screen_h);
  v3 eye = {0.0f, 0.7f, -5.5f}, at = {0.0f, 0.0f, 3.0f}, up = {0.0f, 1.0f, 0.0f};
  v3 nz = v3_normalize(v3_sub(at, eye));
  v3 nx = v3_normalize(v3_cross(up, nz));
  v3 ny = v3_cross(nz, nx);
  v3 right = camera_right(cam), cup = camera_up(cam), fwd = v3_scale(camera_forward(cam), -1.0f);
  f32 per_px_y = 2.0f * half_h / screen_h, per_px_x = 2.0f * half_w / screen_w;
  f32 s = (height * per_px_y) / ortho_h;
  f32 ox = ((x + width * 0.5f) - screen_w * 0.5f) * per_px_x;
  f32 oy = (screen_h * 0.5f - (y + height * 0.5f)) * per_px_y;
  v3 origin = v3_sub((v3){0.0f, -0.8f, 0.0f}, eye);
  ox += v3_dot(origin, nx) * s;
  oy -= v3_dot(origin, ny) * s;
  m3 basis = {{ {right.x, right.y, right.z}, {cup.x, cup.y, cup.z}, {fwd.x, fwd.y, fwd.z} }};
  m3 native = {{ {nx.x, nx.y, nx.z}, {ny.x, ny.y, ny.z}, {nz.x, nz.y, nz.z} }};
  Transform tr = {
      .position = v3_add(cam->pos, v3_add(v3_add(v3_scale(right, ox), v3_scale(cup, oy)), v3_scale(camera_forward(cam), depth))),
      .rotation = quat_from_m3(m3_mul(basis, native)),
      .scale = {2.8f * s, 2.8f * s, 2.8f * s},
  };
  ff_model_set_transform(w, &g->model, tr);
  for (u32 i = 0; i < g->model.count; i++) {
    const EcsVisibility *v = ecs_component_get(w, g->model.draws[i].entity, EcsVisibility);
    if (!v || !v->visible)
      ecs_component_set(w, g->model.draws[i].entity, EcsVisibility, {.visible = true, .casts_shadow = false});
  }
  renderer_set_projection_override(r, &(RendererProjectionOverrideDesc){.depth_range = 0.002f});
}

static void ff_guide_release(EcsWorld *w, AssetSystem *assets, FfGuide *g) {
  ff_model_release(w, assets, &g->model);
  *g = (FfGuide){0};
}

#endif
