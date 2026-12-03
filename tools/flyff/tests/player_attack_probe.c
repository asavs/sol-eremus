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
static const FfMotionDef *ff_model_motion_def(u32 type, u32 id, CString token) {
  static const FfMotionDef clip = {.duration = .7f, .hit_time = .3f};
  return token ? &clip : NULL;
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

int main(int argc, char **argv) {
  f32 ra = ff_player_spec.radius, rb = ff_mob_specs[0].radius, reach = ff_job_specs[0].reach;
  for (f32 d = 0; d < 4; d += 0.001f) {
    if (!ff_play_reach((v3){0}, (v3){d, 0, 0}, reach, ra, rb)) {
      printf("melee_limit %.3f\n", d);
      break;
    }
  }
  f32 speeds[] = {1.0f, 1.37f, 2.0f, 0.5f};
  for (u32 i = 0; i < 4; ++i)
    printf("hit_frames %.3f %.0f\nend_frames %.3f %.0f\n", speeds[i], ff_play_hit_delay(.3f, speeds[i]) * 60,
           speeds[i], ff_play_end_delay(.7f, speeds[i]) * 60);
  FfPlay p;
  AssetSystem assets = {0};
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.target = 0;
  p.position = v3_add(p.mobs[0].pos, (v3){0.5f * (1 + .8f * (ra + rb)), 0, 0});
  b32 started = ff_play_action(&p, 0);
  printf("attack_started %d\nattack_speed %.6f\nattack_hit %.6f\nattack_end %.6f\n", started, p.motion_speed,
         p.impact_at - p.time, p.attack_ready - p.time);
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  ff_play_population(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.target = 0;
  p.position = v3_add(p.mobs[0].pos, (v3){1.01f * (1 + .8f * (ra + rb)), 0, 0});
  printf("attack_out_of_range %d\n", ff_play_action(&p, 0));
  return 0;
}
