#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned u32;
typedef unsigned long long u64;
typedef int i32, b32, EcsEntity, EcsWorld, ModelBlobAsset, AnimationBlobAsset, EcsModelInstance;
typedef float f32, m3x4;
typedef const char *CString;
typedef struct { u32 idx, gen; } AssetHandle;
typedef struct { int allocator; } AssetSystem;
typedef struct { AssetHandle handle; } BlobRef;
typedef struct { BlobRef animation; } EcsAnimationRef;
typedef struct { int unused; } Transform;
typedef struct { BlobRef model_asset; Transform transform; b32 casts_shadow; CString name; } EcsRendererSpawnDesc;
typedef struct { AnimationBlobAsset *animation; f32 time; b32 loop; f32 speed; } AnimationState;
typedef struct { struct { AnimationState *items; u32 len; } states; u32 current_index; } AnimationLayer;
typedef struct { AnimationLayer layer; } EcsAnimationLayer;
typedef struct { u32 joint_count; m3x4 *bone_matrices; } EcsSkinnedModel;
typedef struct { CString path; } LoadDesc;

enum { ASSET_STATE_FAILED = -1, ANIM_TRANSITION_SNAP = 0, ECS_ENTITY_INVALID = 0 };
static int loads, snaps, writes, load_state[3], have_layer[3];
static EcsAnimationRef refs[3];
static EcsAnimationLayer layers[3];
static AnimationState states[3];
static AnimationBlobAsset clips[3];

static AssetHandle load(LoadDesc d) {
  ++loads;
  return (AssetHandle){!strcmp(d.path, "clip-a") ? 1u : 2u, 1};
}
static void animation_layer_play_ex(AnimationLayer *l, AnimationBlobAsset *a, int mode,
                                    float transition, float speed, b32 loop, float start) {
  assert(mode == ANIM_TRANSITION_SNAP && !transition && speed == 1 && !start);
  *l->states.items = (AnimationState){a, start, loop, speed};
  ++snaps;
}
static void animation_layer_set_speed(AnimationLayer *layer, float speed) { layer->states.items->speed = speed; }
static void *component(EcsEntity e, CString type) {
  if (!strcmp(type, "EcsAnimationLayer")) return have_layer[e] ? layers+e : NULL;
  if (!strcmp(type, "EcsAnimationRef")) return refs[e].animation.handle.gen ? refs+e : NULL;
  if (!strcmp(type, "EcsModelInstance")) return layers+e;
  return NULL;
}

#define HzHandleT(t) AssetHandle
#define HANDLE_CAST(t,h) (h)
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(*(a)))
#define ALLOC_ARRAY(a,t,n) ((t*)calloc((n),sizeof(t)))
#define ALLOC_FREE(a,p) free(p)
#define handle_is_valid(h) ((h).gen!=0)
#define handle_equals(a,b) ((a).gen==(b).gen && (a).idx==(b).idx)
#define cstr_equal(a,b) (!strcmp(a,b))
#define m_isfinitef(x) isfinite(x)
#define asset_load(t,s,...) load((LoadDesc){__VA_ARGS__})
#define asset_get(s,h,t) (&clips[(h).idx])
#define asset_get_state(s,h) (load_state[(h).idx])
#define asset_is_ready(s,h) (load_state[(h).idx]==1)
#define blob_asset_ref_from_handle(t,h) ((BlobRef){h})
#define ecs_component_get(w,e,t) ((const t*)component(e,#t))
#define ecs_component_get_mut(w,e,t) ((t*)component(e,#t))
#define ecs_component_set(w,e,t,...) (refs[e]=(t)__VA_ARGS__,writes++)
#define ecs_renderer_spawn(...) 1
#define ecs_entity_destroy(...) ((void)0)
#define asset_unload(...) ((void)0)
#define ecs_renderer_set_transform(...) ((void)0)
#define fnv1a_hash_64_n(...) 0
#define log_info(...) ((void)0)
#include "models.h"

int main(void) {
  AssetSystem a = {0};
  FfModelInstance actor = {0};
  assert(ff_model_spawn_binding(NULL, &a, 5, 44, -1, (Transform){0}, &actor));
  assert(actor.pick_box == &pick_box && actor.pick_box->max[2] == 5);
  actor.draws[0].entity = 1;
  actor.draws[1].entity = 2;
  loads = 0;
  for (int e = 1; e <= 2; ++e) layers[e].layer.states.items = states+e;
  assert(ff_model_motion_def(5,44,"strike")->hit_time == 0.25f);
  assert(!ff_model_motion_def(4,44,"strike"));
  assert(ff_model_play(NULL,&a,&actor,"unknown",false,false) == -1);
  assert(ff_model_play(NULL,&a,&actor,"strike",false,true) == 0 && loads == 2 && !snaps);
  load_state[1] = 1;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,false) == 0 && !writes);
  load_state[2] = 1;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,false) == 0 && writes == 2);
  have_layer[1] = 1;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,false) == 0 && writes == 2 && !snaps);
  have_layer[2] = 1;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,false) == 1 && snaps == 2 && loads == 2);
  assert(!states[1].loop && !states[2].loop);
  states[1].time = states[2].time = 1;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,false) == 1 && states[1].time == 1 && snaps == 2);
  ff_model_speed(NULL,&actor,0.7f);
  ff_model_speed(NULL,&actor,NAN);
  ff_model_speed(NULL,&actor,-1);
  assert(states[1].time == 1 && states[1].speed == 0.7f && states[2].speed == 0.7f && snaps == 2);
  assert(ff_model_play(NULL,&a,&actor,"strike",false,true) == 1 && states[1].time == 0 && snaps == 4);
  assert(states[1].speed == 1);
  states[1].time = states[2].time = 0.3f;
  load_state[2] = 0;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,true) == 0 && snaps == 4);
  load_state[2] = 1;
  assert(ff_model_play(NULL,&a,&actor,"strike",false,false) == 1 && snaps == 6 && states[2].time == 0);
  assert(ff_model_motion(NULL,&a,&actor,"strike") && snaps == 8 && states[2].loop);
  ff_model_speed(NULL,&actor,1.5f);
  assert(ff_model_motion_id(NULL,&a,&actor,0) == 1 && snaps == 8);
  assert(states[1].speed == 1 && states[2].speed == 1);
  assert(ff_model_motion_id(NULL,&a,&actor,1) == -1);
  load_state[2] = ASSET_STATE_FAILED;
  assert(ff_model_play(NULL,&a,&actor,"strike",true,true) == -1);
  ff_model_release(NULL,&a,&actor);
  assert(!actor.pick_box);
  assert(ff_model_spawn_asset(NULL,&a,"mesh",(Transform){0},&actor) && !actor.pick_box);
  ff_model_release(NULL,&a,&actor);
}
