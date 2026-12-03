#include <stdio.h>
#include <stdlib.h>
#include "lib/hzmath.h"

typedef struct { u32 count; } FfModelInstance;
typedef struct { f32 duration, hit_time; } FfMotionDef;
typedef int EcsWorld;
typedef struct { Allocator allocator; } AssetSystem;
static const unsigned ff_player_type = 37;
static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *a, u32 type, u32 id, i32 variant, Transform tr,
                                  FfModelInstance *model) {
  model->count = 1;
  return true;
}
static void ff_model_release(EcsWorld *w, AssetSystem *a, FfModelInstance *m) { m->count = 0; }
static i32 ff_model_play(EcsWorld *w, AssetSystem *a, FfModelInstance *m, CString token, b32 loop, b32 restart) {
  return m->count && token;
}
static void ff_model_set_transform(EcsWorld *w, FfModelInstance *m, Transform tr) {}
static f32 ff_equipment_gold_radius(i32 amount) { return .2f; }
static b32 ff_equipment_gold_spawn(EcsWorld *w, AssetSystem *a, u32 amount, Transform tr, FfModelInstance *m) {
  m->count = 1;
  return true;
}
// a sword-like clip: hit marker at motion frame 12, last key at frame 21
static const FfMotionDef fixture_clip = {.duration = 21 / 30.f, .hit_time = 12 / 30.f};
static const FfMotionDef *ff_model_motion_def(u32 type, u32 id, CString token) {
  return token ? &fixture_clip : NULL;
}
static b32 flyff_world_height(f32 x, f32 z, f32 *h) {
  *h = 0;
  return true;
}
static b32 flyff_ground_step(v3 *p, v3 d, f32 n) { return false; }
#undef ALLOC_ARRAY
#undef ALLOC_FREE
#define ALLOC_ARRAY(a, t, n) ((t *)calloc(n, sizeof(t)))
#define ALLOC_FREE(a, p) free(p)
#include "play_sim.h"

static FfPlay p;
static AssetSystem assets;

static void ready(u32 seed) {
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.mobs[0].hp = p.mobs[0].max_hp = 1 << 30;
  p.target = 0;
  p.position = p.mobs[0].pos;
  p.seed = seed;
}

// ticks the swing until it lets go; prints the tick the blow landed on, the tick it let go, and whether it did damage
static void run(CString name, f32 speed, f32 hit, f32 last, b32 want_hit) {
  for (u32 seed = 1; seed < 1000; ++seed) {
    ready(seed);
    u32 impacts = p.impacts;
    if (speed > 0) {
      ff_play_swing_start(&p, &(FfMotionDef){.duration = last / 30.f, .hit_time = hit / 30.f}, speed);
      p.pending_slot = 0;
      p.pending_target = 0;
      p.pending_serial = p.mobs[0].serial;
    } else if (!ff_play_action(&p, 0)) {
      printf("action_refused 1\n");
      return;
    }
    i32 hit_tick = 0, end_tick = 0;
    for (i32 tick = 1; tick < 1000 && !end_tick; ++tick) {
      ff_play_swing(&p);
      if (!hit_tick && p.pending_slot < 0) hit_tick = tick;
      if (!ff_play_movement_locked(&p)) end_tick = tick;
    }
    b32 damaged = p.impacts != impacts;
    if (damaged != want_hit) continue;
    printf("%s %.9g %.9g %.9g %d %d %d\n", name, p.motion_speed && speed <= 0 ? p.motion_speed : speed, hit, last,
           hit_tick, end_tick, damaged);
    return;
  }
}

int main(int argc, char **argv) {
  f32 ra = ff_player_spec.radius, rb = ff_mob_specs[0].radius, reach = ff_job_specs[0].reach;
  for (f32 d = 0; d < 4; d += 0.001f) {
    if (!ff_play_reach((v3){0}, (v3){d, 0, 0}, reach, ra, rb)) {
      printf("melee_limit %.3f\n", d);
      break;
    }
  }
  ff_play_init(&p, &assets);
  printf("stats %d %d\n", p.dexterity, p.level);
  f32 speeds[] = {1.0f, 0.8f, 1.37f, 2.0f, 0.5f};
  for (u32 i = 0; i < 5; ++i)
    for (i32 hit = 0; hit < 2; ++hit) {
      run("swing", speeds[i], 12, 21, hit);
      run("swing", speeds[i], 10, 18, hit);
    }
  run("swing", 1.0f, 21, 21, true);
  for (i32 hit = 0; hit < 2; ++hit) run("action", 0, 12, 21, hit);
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.target = 0;
  p.position = v3_add(p.mobs[0].pos, (v3){0.5f * (1 + .8f * (ra + rb)), 0, 0});
  printf("attack_started %d\n", ff_play_action(&p, 0));
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.target = 0;
  p.position = v3_add(p.mobs[0].pos, (v3){1.01f * (1 + .8f * (ra + rb)), 0, 0});
  printf("attack_out_of_range %d\n", ff_play_action(&p, 0));
  return 0;
}
