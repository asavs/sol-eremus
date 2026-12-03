#include <stdlib.h>
#include <string.h>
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

// lets the swing run out its client frames without its blow, then moves the clock on
static void finish(FfPlay *p, f32 later) {
  p->pending_slot = -1;
  while (p->swing.active) ff_play_swing(p);
  p->time += later;
}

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

static v3 sched_slide(void *c, v3 knee, v3 probe) { return probe; }
static b32 sched_height(void *c, f32 x, f32 z, f32 *y) { *y = 0; return true; }
static u32 sched_attribute(void *c, f32 x, f32 z) { return FF_ATTR_NONE; }
static b32 sched_land_slide(void *c, f32 x, f32 z, v3 *out) { return false; }

typedef struct { b32 swinging; i32 frame, move, mob_hp, seq; v3 pos; } Step;
enum { SCHED_STEPS = 100, SCHED_PRESS = 50 };

// the host loop at one render rate: inputs are sampled per render frame, the world runs in whole 16 ms steps;
// auto-attack on a mob in reach until W is pressed at 0.8 s, which cancels it as the host does
static u32 schedule(f32 frame_dt, Step *trace) {
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  for (u32 i=0;i<p.count;i++) p.mobs[i].pos=p.mobs[i].home=(v3){400,0,400};
  FfPlayMob *mob = p.mobs+1;
  mob->pos = mob->home = (v3){0, 0, -5};
  bind(&mob->model, mob->pos, .8f);
  FfMotion m = ff_motion_start((v3){0, 0, -3.5f}, M_PI);
  FfMotionWorld w = {.slide = sched_slide, .height = sched_height, .attribute = sched_attribute,
                     .land_slide = sched_land_slide};
  FfInteraction in = {0};
  p.position = m.pos;
  p.target = (i32)(mob-p.mobs);
  ff_interact_click(&in, &p, (FfPick){.mob = p.target});
  assert(in.mode == FF_INTERACT_AUTO);
  f32 clock = 0;
  u32 steps = 0;
  while (steps < SCHED_STEPS) {
    b32 w_down = steps >= SCHED_PRESS;
    if (steps == SCHED_PRESS) ff_interact_cancel(&in);
    FfMotionInput input = {.ahead = w_down};
    for (u32 n = ff_motion_ticks(&clock, frame_dt); n && steps < SCHED_STEPS; --n, ++steps) {
      ff_play_step(&p, &in, &m, input, false, .1f, &w, NULL, &assets);
      trace[steps] = (Step){p.swing.active, p.swing.frame, m.move, mob->hp, p.motion_seq, m.pos};
    }
  }
  ff_play_destroy(&p, NULL, &assets);
  return steps;
}

static void schedules(void) {
  static Step fine[SCHED_STEPS], coarse[SCHED_STEPS], uneven[SCHED_STEPS];
  assert(schedule(.016f, fine) == SCHED_STEPS);
  assert(schedule(.16f, coarse) == SCHED_STEPS);
  assert(schedule(.08f, uneven) == SCHED_STEPS);
  for (u32 i = 0; i < SCHED_STEPS; ++i) {
    assert(!memcmp(&fine[i], &coarse[i], sizeof fine[i]));
    assert(!memcmp(&fine[i], &uneven[i], sizeof fine[i]));
  }
  // auto-attack starts the next swing on the step the last one lets go, so it never idles a step between swings
  i32 swings = 0;
  for (u32 i = 0; i < SCHED_PRESS; ++i) {
    assert(fine[i].swinging && fine[i].move == FF_MOVE_STAND);
    if (i && fine[i].seq != fine[i-1].seq) ++swings;
  }
  assert(swings >= 1);
  // the held W is refused while the swing locks the mover and takes effect on the step it releases
  u32 release = SCHED_PRESS;
  while (fine[release].swinging) {
    assert(fine[release].move == FF_MOVE_STAND);
    ++release;
  }
  assert(release < SCHED_STEPS - 1 && fine[release].move == FF_MOVE_FORWARD);
  assert(fine[release].pos.z == fine[release-1].pos.z && fine[release+1].pos.z < fine[release].pos.z);
}

// the same command stream (a first W press, Space while running, release, a ground click, Space while following)
// through the public motion step and the playable step: every step's mover state matches
static FfMotionInput stream(u32 step) {
  FfMotionInput in = {.ahead = step >= 2 && step < 100, .jump = step == 10 || step == 160};
  if (step == 120) in = (FfMotionInput){.click = true, .click_at = {3, 0, 8}};
  return in;
}

static void consumers(void) {
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  for (u32 i=0;i<p.count;i++) p.mobs[i].pos=p.mobs[i].home=(v3){400,0,400};
  FfMotionWorld w = {.slide = sched_slide, .height = sched_height, .attribute = sched_attribute,
                     .land_slide = sched_land_slide};
  FfMotion a = ff_motion_start((v3){0}, 0), b = a;
  FfInteraction in = {0};
  b32 started = false, stopped = false, clicked = false;
  for (u32 step = 0; step < 260; ++step) {
    ff_motion_step(&a, stream(step), .1f, &w);
    ff_play_step(&p, &in, &b, stream(step), false, .1f, &w, NULL, &assets);
    assert(!memcmp(&a.pos, &b.pos, sizeof a.pos) && a.jump == b.jump && a.move == b.move && a.has_dest == b.has_dest &&
           a.angle == b.angle);
    // the press, the stop and the click are read after the world process, so each acts on the next step
    if (step == 2) assert(a.move == FF_MOVE_FORWARD && a.pos.z == 0);
    if (step == 3) started = a.pos.z > 0;
    if (step == 100) stopped = a.move == FF_MOVE_STAND && a.jump == FF_JUMP_NONE;
    if (step == 120) clicked = a.has_dest && a.dest.z == 8;
  }
  assert(started && stopped && clicked);
  ff_play_destroy(&p, NULL, &assets);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "consumers")) {
    consumers();
    return 0;
  }
  if (argc > 1) {
    schedules();
    return 0;
  }
  UNUSED(argv);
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
  assert(!ff_interact_step(&in, &p, true, &destination) && !p.swing.active);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && p.target == (i32)(near-p.mobs));
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE);
  assert(p.target == (i32)(near-p.mobs) && !p.swing.active);

  p.target = -1;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && !p.swing.active);
  assert(!ff_interact_step(&in, &p, true, &destination) && !p.swing.active);
  p.time = in.hold_at + .01f;
  assert(!ff_interact_step(&in, &p, true, &destination));
  assert(p.pending_slot == 0 && p.swing.active && in.mode == FF_INTERACT_AUTO);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);
  finish(&p, .01f);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);
  ff_interact_cancel(&in);

  p.target = -1;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  p.target = (i32)(near-p.mobs);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_AUTO);
  finish(&p, .01f);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.pending_slot == 0);

  near->pos = near->home = (v3){0, 1, -40};
  bind(&near->model, near->pos, .8f);
  finish(&p, 1);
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
  p.penya = 0;
  finish(&p, .01f);
  ff_interact_click(&in, &p, (FfPick){.coin = 5});
  assert(in.mode == FF_INTERACT_LOOT && p.target == -1);
  assert(ff_interact_step(&in, &p, false, &destination) && destination.z == -30 && p.penya == 0);
  finish(&p, 0);
  p.position = drop.pos;
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE);
  assert(p.penya == 12 && drop.amount == 0);

  FfPlayCoin gone = {.serial = 6, .amount = 4, .expires = p.time - 1, .pos = (v3){0, 0, -2}};
  bind(&gone.model, gone.pos, .2f);
  p.coins = &gone;
  ff_interact_click(&in, &p, (FfPick){.coin = 6});
  assert(in.mode == FF_INTERACT_LOOT);
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE && p.penya == 12);

  ff_interact_click(&in, &p, (FfPick){.mob = 0});
  ff_interact_click(&in, &p, (FfPick){.mob = -1});
  assert(in.mode == FF_INTERACT_IDLE);
  p.hp = 0;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_IDLE && p.target != (i32)(near-p.mobs));
  ff_play_revive(&p);
  assert(p.hp > 0);

  FfPlayCoin *key = calloc(1, sizeof *key);
  *key = (FfPlayCoin){.serial = 7, .amount = 3, .expires = p.time + 10, .pos = (v3){0, 0, -1}};
  bind(&key->model, key->pos, .2f);
  p.coins = key;
  p.position = (v3){0};
  finish(&p, 0);
  assert(ff_play_pickup(&p) && p.penya == 15 && key->amount == 0);
  p.stat_points = 1;
  assert(ff_play_allocate(&p, 1));
  ff_play_tick(&p, NULL, &assets, p.position, 0);
  ff_play_destroy(&p, NULL, &assets);
  return 0;
}
