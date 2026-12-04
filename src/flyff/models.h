#ifndef FLYFF_MODELS_H
#define FLYFF_MODELS_H

#include "ecs/renderer/ecs_renderer.h"

#ifndef FF_MOTION_MARK
#define FF_MOTION_MARK
// a hit marker: the motion key that carries MA_HIT and that key's float frame m_fFrame (Bone.h:162-168)
typedef struct FfMotionMark {
  i32 key;
  f32 frame;
} FfMotionMark;
#endif

// duration and hit_time (the earliest hit marker) are seconds at 30 keys a second; rate is the clip's m_fPerSlerp,
// frames m_nMaxFrame and marks its MA_HIT keys (Bone.cpp:530-535)
typedef struct FfMotionDef {
  CString token;
  u32 id;
  b32 has_id;
  CString alias, source, clip;
  b32 unique_id;
  f32 duration, hit_time, rate;
  i32 frames;
  const FfMotionMark *marks;
  u32 mark_count;
} FfMotionDef;

typedef struct FfDrawDef {
  i32 variant;
  CString slot, asset;
  u32 first_motion, motion_count;
} FfDrawDef;

typedef struct FfBindingDef {
  u32 type_id, index;
  CString status;
  u32 first_draw, draw_count;
  const aabb *pick_box;
} FfBindingDef;

#include "private/models.inc"

typedef struct FfClip {
  HzHandleT(AnimationBlobAsset) handle;
  b32 reported;
} FfClip;

typedef struct FfDraw {
  EcsEntity entity;
  HzHandleT(ModelBlobAsset) model;
  const FfDrawDef *def;
  FfClip *clips;
  f32 sample_time;
  u64 palette_hash;
} FfDraw;

typedef struct FfModelInstance {
  FfDraw *draws;
  u32 count;
  const aabb *pick_box;
  CString playing;
  u32 playing_slot, restart_slot_plus_one;
  f32 playing_speed;
  b32 playing_loop, sampled;
} FfModelInstance;

static const FfBindingDef *ff_model_lookup(u32 type_id, u32 index) {
  u32 lo = 0, hi = ARRAY_SIZE(ff_binding_defs) - 1;
  while (lo < hi) {
    u32 mid = lo + (hi - lo) / 2;
    const FfBindingDef *b = &ff_binding_defs[mid];
    if (b->type_id == type_id && b->index == index) return b;
    if (b->type_id < type_id || (b->type_id == type_id && b->index < index))
      lo = mid + 1;
    else
      hi = mid;
  }
  return NULL;
}

static void ff_model_release(EcsWorld *w, AssetSystem *assets, FfModelInstance *instance) {
  for (u32 i = 0; i < instance->count; ++i) {
    FfDraw *draw = &instance->draws[i];
    if (draw->entity) ecs_entity_destroy(w, draw->entity);
    if (draw->clips) {
      for (u32 m = 0; m < draw->def->motion_count; ++m)
        if (handle_is_valid(draw->clips[m].handle)) asset_unload(assets, HANDLE_CAST(AssetHandle, draw->clips[m].handle));
      ALLOC_FREE(&assets->allocator, draw->clips);
    }
    if (handle_is_valid(draw->model)) asset_unload(assets, HANDLE_CAST(AssetHandle, draw->model));
  }
  if (instance->draws) ALLOC_FREE(&assets->allocator, instance->draws);
  *instance = (FfModelInstance){0};
}

static b32 ff_model_draw(EcsWorld *w, AssetSystem *assets, FfDraw *draw, CString key, Transform tr) {
  draw->model = asset_load(ModelBlobAsset, assets, .path = key);
  if (!handle_is_valid(draw->model)) return false;
  draw->entity = ecs_renderer_spawn(w, NULL, &(EcsRendererSpawnDesc){
      .model_asset = blob_asset_ref_from_handle(ModelBlobAsset, draw->model),
      .transform = tr, .casts_shadow = true, .name = key});
  return draw->entity != ECS_ENTITY_INVALID;
}

static b32 ff_model_spawn_asset(EcsWorld *w, AssetSystem *assets, CString key, Transform tr, FfModelInstance *out) {
  if (!key || out->draws) return false;
  out->draws = ALLOC_ARRAY(&assets->allocator, FfDraw, 1);
  out->count = 1;
  if (ff_model_draw(w, assets, out->draws, key, tr)) return true;
  ff_model_release(w, assets, out);
  return false;
}

static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *assets, u32 type_id, u32 index, i32 variant,
                                  Transform tr, FfModelInstance *out) {
  const FfBindingDef *binding = ff_model_lookup(type_id, index);
  if (!binding || out->draws) return false;
  u32 count = 0;
  for (u32 i = 0; i < binding->draw_count; ++i)
    count += ff_draw_defs[binding->first_draw + i].variant == variant;
  if (!count) return false;
  out->draws = ALLOC_ARRAY(&assets->allocator, FfDraw, count);
  for (u32 i = 0; i < binding->draw_count; ++i) {
    const FfDrawDef *def = &ff_draw_defs[binding->first_draw + i];
    if (def->variant != variant) continue;
    FfDraw *draw = &out->draws[out->count++];
    draw->def = def;
    if (!ff_model_draw(w, assets, draw, def->asset, tr)) {
      ff_model_release(w, assets, out);
      return false;
    }
    if (def->motion_count)
      draw->clips = ALLOC_ARRAY(&assets->allocator, FfClip, def->motion_count);
  }
  out->pick_box = binding->pick_box;
  return true;
}

static b32 ff_model_spawn_player(EcsWorld *w, AssetSystem *assets, Transform tr, FfModelInstance *out) {
  return ff_has_player && ff_model_spawn_binding(w, assets, ff_player_type, ff_player_index, -1, tr, out);
}

static void ff_model_set_transform(EcsWorld *w, FfModelInstance *instance, Transform tr) {
  for (u32 i = 0; i < instance->count; ++i)
    ecs_renderer_set_transform(w, instance->draws[i].entity, tr);
}

static const FfMotionDef *ff_model_motion_def(u32 type_id, u32 index, CString token) {
  const FfBindingDef *binding = ff_model_lookup(type_id, index);
  if (!binding || !binding->draw_count || !token) return NULL;
  const FfDrawDef *draw = &ff_draw_defs[binding->first_draw];
  for (u32 m = 0; m < draw->motion_count; ++m) {
    const FfMotionDef *motion = &ff_motion_defs[draw->first_motion + m];
    if (cstr_equal(token, motion->token)) return motion;
  }
  return NULL;
}

static i32 ff_model_start_slot(EcsWorld *w, AssetSystem *assets, FfModelInstance *instance, u32 slot,
                               b32 loop, b32 restart) {
  if (restart) instance->restart_slot_plus_one = slot + 1;
  else if (instance->restart_slot_plus_one != slot + 1) instance->restart_slot_plus_one = 0;
  if (!instance->restart_slot_plus_one && instance->playing && instance->playing_slot == slot &&
      instance->playing_loop == loop) return 1;
  b32 ready = true;
  for (u32 i = 0; i < instance->count; ++i) {
    FfDraw *draw = &instance->draws[i];
    if (!draw->def || slot >= draw->def->motion_count) return -1;
    const FfMotionDef *motion = &ff_motion_defs[draw->def->first_motion + slot];
    FfClip *clip = &draw->clips[slot];
    if (!handle_is_valid(clip->handle))
      clip->handle = asset_load(AnimationBlobAsset, assets, .path = motion->clip);
    if (!handle_is_valid(clip->handle) || asset_get_state(assets, HANDLE_CAST(AssetHandle, clip->handle)) == ASSET_STATE_FAILED
        || asset_get_state(assets, HANDLE_CAST(AssetHandle, draw->model)) == ASSET_STATE_FAILED) return -1;
    if (!asset_is_ready(assets, clip->handle) || !ecs_component_get(w, draw->entity, EcsModelInstance))
      ready = false;
  }
  if (!ready) return 0;
  for (u32 i = 0; i < instance->count; ++i) {
    FfDraw *draw = &instance->draws[i];
    if (!ecs_component_get(w, draw->entity, EcsAnimationLayer)) {
      HzHandleT(AnimationBlobAsset) clip = draw->clips[slot].handle;
      const EcsAnimationRef *ref = ecs_component_get(w, draw->entity, EcsAnimationRef);
      if (!ref || !handle_equals(ref->animation.handle, clip))
        ecs_component_set(w, draw->entity, EcsAnimationRef, {.animation = blob_asset_ref_from_handle(AnimationBlobAsset, clip)});
      ready = false;
    }
  }
  if (!ready) return 0;
  for (u32 i = 0; i < instance->count; ++i) {
    FfDraw *draw = &instance->draws[i];
    HzHandleT(AnimationBlobAsset) clip = draw->clips[slot].handle;
    EcsAnimationLayer *al = ecs_component_get_mut(w, draw->entity, EcsAnimationLayer);
    animation_layer_play_ex(&al->layer, asset_get(assets, clip, AnimationBlobAsset),
                            ANIM_TRANSITION_SNAP, 0.0f, 1.0f, loop, 0.0f);
    ecs_component_set(w, draw->entity, EcsAnimationRef, {.animation = blob_asset_ref_from_handle(AnimationBlobAsset, clip)});
  }
  instance->playing = ff_motion_defs[instance->draws[0].def->first_motion + slot].token;
  instance->playing_slot = slot;
  instance->restart_slot_plus_one = 0;
  instance->playing_loop = loop;
  instance->playing_speed = 1.0f;
  instance->sampled = false;
  return 1;
}

static i32 ff_model_play(EcsWorld *w, AssetSystem *assets, FfModelInstance *instance, CString token,
                         b32 loop, b32 restart) {
  if (!instance->count || !instance->draws[0].def || !token) return -1;
  const FfDrawDef *def = instance->draws[0].def;
  for (u32 m = 0; m < def->motion_count; m++)
    if (cstr_equal(token, ff_motion_defs[def->first_motion + m].token))
      return ff_model_start_slot(w, assets, instance, m, loop, restart);
  return -1;
}

static void ff_model_speed(EcsWorld *w, FfModelInstance *instance, f32 speed) {
  if (!instance->playing || !m_isfinitef(speed) || speed < 0 || instance->playing_speed == speed) return;
  for (u32 i = 0; i < instance->count; ++i) {
    EcsAnimationLayer *al = ecs_component_get_mut(w, instance->draws[i].entity, EcsAnimationLayer);
    if (al) animation_layer_set_speed(&al->layer, speed);
  }
  instance->playing_speed = speed;
}

// pins the playing clip to a time the caller's own clock computed; pair with speed 0 so playback does not run on
static void ff_model_seek(EcsWorld *w, FfModelInstance *instance, f32 seconds) {
  if (!instance->playing || !m_isfinitef(seconds)) return;
  for (u32 i = 0; i < instance->count; ++i) {
    EcsAnimationLayer *al = ecs_component_get_mut(w, instance->draws[i].entity, EcsAnimationLayer);
    if (al && al->layer.current_index < al->layer.states.len)
      al->layer.states.items[al->layer.current_index].time = seconds;
  }
}

static b32 ff_model_motion(EcsWorld *w, AssetSystem *assets, FfModelInstance *instance, CString token) {
  if (ff_model_play(w, assets, instance, token, true, false) != 1) return false;
  ff_model_speed(w, instance, 1.0f);
  return true;
}

static i32 ff_model_motion_id(EcsWorld *w, AssetSystem *assets, FfModelInstance *instance, u32 id) {
  if (!instance->count || !instance->draws[0].def) return -1;
  const FfDrawDef *def = instance->draws[0].def;
  for (u32 m = 0; m < def->motion_count; m++) {
    const FfMotionDef *entry = &ff_motion_defs[def->first_motion + m];
    if (entry->has_id && entry->unique_id && entry->id == id) {
      i32 result = ff_model_start_slot(w, assets, instance, m, true, false);
      if (result == 1) ff_model_speed(w, instance, 1.0f);
      return result;
    }
  }
  return -1;
}

static void ff_model_report_pose(EcsWorld *w, AssetSystem *assets, FfModelInstance *instance) {
  if (!instance->playing) return;
  u32 slot = instance->playing_slot, changed = 0;
  if (instance->draws[0].clips[slot].reported) return;
  f32 seconds = 0;
  for (u32 i = 0; i < instance->count; ++i) {
    FfDraw *draw = &instance->draws[i];
    const EcsAnimationLayer *al = ecs_component_get(w, draw->entity, EcsAnimationLayer);
    const EcsSkinnedModel *skin = ecs_component_get(w, draw->entity, EcsSkinnedModel);
    if (!al || !skin || !skin->bone_matrices || !skin->joint_count || al->layer.current_index >= al->layer.states.len) return;
    const AnimationState *state = &al->layer.states.items[al->layer.current_index];
    if (state->animation != asset_get(assets, draw->clips[slot].handle, AnimationBlobAsset)) return;
    u64 hash = fnv1a_hash_64_n((const char *)skin->bone_matrices, ecs_skinned_matrix_count(skin) * sizeof(m3x4));
    if (!instance->sampled) {
      draw->sample_time = state->time;
      draw->palette_hash = hash;
    } else if (state->time == draw->sample_time) {
      return;
    } else {
      changed += hash != draw->palette_hash;
      seconds = state->time;
    }
  }
  if (instance->sampled) {
    log_info("FlyFF preview MTI % advanced on % parts at % s; % skin palettes changed",
             fmt_cstr(instance->playing), fmt_u32(instance->count), fmt_f32(seconds), fmt_u32(changed));
    instance->draws[0].clips[slot].reported = true;
  }
  instance->sampled = true;
}

#endif
