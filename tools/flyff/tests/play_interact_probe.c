#include <stdlib.h>
#include "lib/hzmath.h"
#include <assert.h>

typedef struct { u32 entity; } FfDrawRef;
typedef struct { u32 count; FfDrawRef *draws; } FfModelInstance;
typedef struct { f32 duration, hit_time; } FfMotionDef;
typedef int EcsWorld;
typedef int RendererState;
typedef struct { Allocator allocator; } AssetSystem;
static const unsigned ff_player_type = 37;
typedef struct { u32 instance; } EcsModelInstance;
static EcsModelInstance probe_components[64];
static void *probe_component(EcsWorld *w, u32 entity) { return &probe_components[entity]; }
#define ecs_component_get(world, entity, T) ((const T*)probe_component((world), (entity)))
static void ff_model_release(EcsWorld *w, AssetSystem *a, FfModelInstance *m) { m->count = 0; }
static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *a, u32 type, u32 id, i32 variant,
                                  Transform tr, FfModelInstance *m) {
  assert(type == ff_player_type && id == 71 && variant == -1);
  m->count = 1;
  return true;
}
static i32 ff_model_play(EcsWorld *w, AssetSystem *a, FfModelInstance *m, CString token, b32 loop, b32 restart) {
  return m->count && token;
}
static void ff_model_set_transform(EcsWorld *w, FfModelInstance *m, Transform tr) {}
static f32 ff_equipment_gold_radius(i32 amount) { return .2f; }
static f32 ff_equipment_ground_radius(u32 item) { return .3f; }
static b32 ff_equipment_ground_spawn(EcsWorld *w, AssetSystem *a, u32 item, Transform tr, FfModelInstance *m) {
  m->count = 1;
  return true;
}
static b32 ff_equipment_gold_spawn(EcsWorld *w, AssetSystem *a, u32 amount, Transform tr, FfModelInstance *m) {
  m->count = 1;
  return true;
}
static const FfMotionDef *ff_model_motion_def(u32 type, u32 id, CString token) {
  static const FfMotionDef clip = {.duration = .7f, .hit_time = .3f};
  return token ? &clip : NULL;
}
static b32 flyff_world_height(f32 x, f32 z, f32 *h) { *h = 0; return true; }
static b32 flyff_ground_step(v3 *p, v3 d, f32 n) {
  f32 len = v3_length(v3_sub(d, *p));
  if (!len || n <= 0) return false;
  *p = v3_add(*p, v3_scale(v3_sub(d, *p), m_minf(1, n/len)));
  return true;
}
#undef ALLOC_ARRAY
#undef ALLOC_FREE
#define ALLOC_ARRAY(a,t,n) ((t*)calloc(n,sizeof(t)))
#define ALLOC_FREE(a,p) free(p)
#include "play_sim.h"

typedef struct {
  b32 visible, culled;
  aabb world_bounds;
} RendererModelInstance;
static RendererModelInstance probe_instances[64];
static RendererModelInstance *renderer_model_instance(RendererState *r, int handle) { return &probe_instances[handle]; }
static b32 renderer_model_instance_culled(const RendererModelInstance *mi) { return mi->culled; }
#include "play_interact.h"

static FfDrawRef probe_draws[64];
static u32 probe_entities = 1;

static void bind(FfModelInstance *model, v3 at, f32 half) {
  u32 entity = probe_entities++;
  probe_draws[entity] = (FfDrawRef){entity};
  probe_components[entity] = (EcsModelInstance){entity};
  probe_instances[entity] = (RendererModelInstance){
      .visible = true,
      .world_bounds = {(v3){at.x-half, at.y-half, at.z-half}, (v3){at.x+half, at.y+half, at.z+half}}};
  model->count = 1;
  model->draws = &probe_draws[entity];
}

int main(void) {
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  FfPlayMob *near = p.mobs+1, *far = p.mobs+2;
  near->pos = near->home = (v3){0, 1, -5};
  far->pos = far->home = (v3){0, 1, -10};
  for (u32 i=0;i<p.count;i++) if (p.mobs+i!=near && p.mobs+i!=far) p.mobs[i].pos=p.mobs[i].home=(v3){400,0,400};
  bind(&near->model, near->pos, .8f);
  bind(&far->model, far->pos, .8f);
  p.position = (v3){0};

  v3 ray = (v3){0, 0, -1};
  assert(ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100).mob == (i32)(near-p.mobs));
  probe_instances[near->model.draws[0].entity].culled = true;
  assert(ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100).mob == (i32)(far-p.mobs));
  probe_instances[near->model.draws[0].entity].culled = false;

  FfPlayCoin coin = {.serial = 900, .amount = 7, .expires = 100};
  coin.pos = (v3){0, 1, -3};
  bind(&coin.model, coin.pos, .2f);
  p.coins = &coin;
  FfPick hit = ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100);
  assert(hit.mob < 0 && hit.coin == 900);
  coin.pos = (v3){0, 1, -20};
  bind(&coin.model, coin.pos, .2f);
  assert(ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100).mob == (i32)(near-p.mobs));
  p.coins = NULL;

  FfInteraction in = {0};
  v3 destination;
  p.position = (v3){0, 0, -4};
  p.target = -1;
  assert(!ff_interact_step(&in, &p, true, &destination) && p.attack_ready == 0);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && p.target == (i32)(near-p.mobs));
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE);
  assert(p.target == (i32)(near-p.mobs) && p.attack_ready == 0);

  p.target = -1;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && p.attack_ready == 0);
  assert(!ff_interact_step(&in, &p, true, &destination) && p.attack_ready == 0);
  p.time = in.hold_at + .01f;
  assert(!ff_interact_step(&in, &p, true, &destination));
  assert(p.pending_slot == 0 && p.attack_ready > p.time && in.mode == FF_INTERACT_AUTO);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);
  p.time = p.attack_ready + .01f;
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);
  ff_interact_cancel(&in);

  p.target = -1;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  p.target = (i32)(near-p.mobs);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_AUTO);
  p.time = p.attack_ready + .01f;
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);

  near->pos = near->home = (v3){0, 1, -40};
  bind(&near->model, near->pos, .8f);
  p.time = p.attack_ready + 1;
  assert(ff_interact_step(&in, &p, false, &destination) && destination.z == -40 && in.mode == FF_INTERACT_AUTO);
  near->pos = near->home = (v3){0, 1, -5};
  bind(&near->model, near->pos, .8f);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);

  far->pos = far->home = (v3){0, 1, -10};
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(far-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && p.target == (i32)(far-p.mobs));
  far->serial = 77;
  p.time = in.hold_at + 1;
  assert(!ff_interact_step(&in, &p, true, &destination) && in.mode == FF_INTERACT_IDLE);

  FfPlayCoin drop = {.serial = 5, .amount = 12, .expires = p.time + 50, .pos = (v3){0, 0, -30}};
  bind(&drop.model, drop.pos, .2f);
  p.coins = &drop;
  p.picked_count = 0;
  p.time = p.attack_ready + .01f;
  ff_interact_click(&in, &p, (FfPick){.coin = 5});
  assert(in.mode == FF_INTERACT_LOOT && p.target == -1);
  assert(ff_interact_step(&in, &p, false, &destination) && destination.z == -30 && p.picked_count == 0);
  p.time = p.attack_ready;
  p.position = drop.pos;
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE);
  assert(p.picked_count == 1 && p.picked[0] == 5 && drop.amount == 0);

  FfPlayCoin gone = {.serial = 6, .amount = 4, .expires = p.time - 1, .pos = (v3){0, 0, -2}};
  bind(&gone.model, gone.pos, .2f);
  p.coins = &gone;
  ff_interact_click(&in, &p, (FfPick){.coin = 6});
  assert(in.mode == FF_INTERACT_LOOT);
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE && p.picked_count == 1);

  ff_interact_click(&in, &p, (FfPick){.mob = 0});
  ff_interact_click(&in, &p, (FfPick){.mob = -1});
  assert(in.mode == FF_INTERACT_IDLE);
  p.hp = 0;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_IDLE && p.target != (i32)(near-p.mobs));
  ff_play_revive(&p);
  assert(p.hp > 0);

  p.coins = NULL;
  assert(ff_play_place_coin(&p, 7, 0, 3, (v3){0, 0, -1}, p.time + 180));
  FfPlayCoin *key = p.coins;
  assert(key && key->serial == 7 && key->amount == 3);
  bind(&key->model, key->pos, .2f);
  p.position = key->pos;
  p.time = p.attack_ready;
  assert(ff_play_pickup(&p) && p.picked_count == 2 && p.picked[1] == 7 && key->amount == 0);
  i64 earned = p.earned_xp;
  ff_play_gain(&p, 1);
  assert(p.earned_xp == earned + 1);
  p.stat_points = 1;
  assert(ff_play_allocate(&p, 1));
  ff_play_tick(&p, NULL, &assets, p.position, 0);
  ff_play_destroy(&p, NULL, &assets);
  return 0;
}
