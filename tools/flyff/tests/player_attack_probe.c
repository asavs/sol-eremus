#include <stdio.h>
#include <stdlib.h>
#include "lib/hzmath.h"

typedef struct { u32 count; } FfModelInstance;
#define FF_MOTION_MARK
typedef struct FfMotionMark { i32 key; f32 frame; } FfMotionMark;
typedef struct {
  f32 duration, hit_time, rate;
  i32 frames;
  const FfMotionMark *marks;
  u32 mark_count;
} FfMotionDef;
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
static f32 ff_equipment_ground_radius(u32 item) { return .2f; }
static b32 ff_equipment_ground_spawn(EcsWorld *w, AssetSystem *a, u32 item, Transform tr, FfModelInstance *m) { return false; }
static b32 ff_equipment_gold_spawn(EcsWorld *w, AssetSystem *a, u32 amount, Transform tr, FfModelInstance *m) {
  m->count = 1;
  return true;
}
// a sword-like clip: hit marker at motion frame 12, last key at frame 21
static const FfMotionMark fixture_marks[] = {{12, 12}};
static const FfMotionDef fixture_clip = {.duration = 21 / 30.f, .hit_time = 12 / 30.f, .rate = .5f, .frames = 22,
                                         .marks = fixture_marks, .mark_count = 1};
static const FfMotionDef *probe_clip = &fixture_clip;
static const FfMotionDef *ff_model_motion_def(u32 type, u32 id, CString token) {
  return token ? probe_clip : NULL;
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

// every slot alive at full HP, as the server's first snapshot shows them
static void spawn_all(FfPlay *p) {
  for (u32 i = 0; i < p->count; i++) p->mobs[i].state = FF_MOB_IDLE, p->mobs[i].hp = p->mobs[i].max_hp, p->mobs[i].serial = 1;
}

static FfPlay p;
static AssetSystem assets;

static void ready(u32 seed) {
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  spawn_all(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.mobs[0].hp = p.mobs[0].max_hp = 1 << 30;
  p.target = 0;
  p.position = p.mobs[0].pos;
  p.seed = seed;
}

// ticks a swing until it lets go and prints its clock (speed, rate, frame count), slot, whether a marker found its
// target (contact), whether a blow did damage, the tick it let go, the ticks its markers called contact and the
// markers; mode 0 has no target at the marker, mode 1 a contact the damage roll misses, mode 2 a contact that damages
static void run(CString name, f32 speed, f32 rate, i32 frames, const FfMotionMark *marks, u32 count, i32 slot, i32 mode) {
  for (u32 seed = 1; seed < 1000; ++seed) {
    ready(seed);
    u32 impacts = p.impacts;
    if (speed > 0) {
      FfMotionDef clip = {.rate = rate, .frames = frames, .marks = marks, .mark_count = count};
      ff_play_swing_start(&p, &clip, speed, slot);
      p.pending_slot = slot;
      p.pending_target = 0;
      p.pending_serial = p.mobs[0].serial + (mode == 0);
    } else if (!ff_play_attack(&p,0,p.target)) {
      printf("action_refused 1\n");
      return;
    }
    i32 hits[8], n = 0, end_tick = 0, fired = p.swing.fired;
    for (i32 tick = 1; tick < 1000 && !end_tick; ++tick) {
      ff_play_swing(&p);
      if (p.swing.fired != fired && n < 8) hits[n++] = tick;
      fired = p.swing.fired;
      if (!ff_play_movement_locked(&p)) end_tick = tick;
    }
    b32 damaged = p.impacts != impacts;
    if (n && damaged != (mode == 2)) continue;
    printf("%s %.9g %.9g %d %d %d %d %d %d", name, speed > 0 ? speed : p.motion_speed, rate, frames, slot, mode > 0,
           damaged, end_tick, n);
    for (i32 i = 0; i < n; ++i) printf(" %d", hits[i]);
    printf(" %u", count);
    for (u32 i = 0; i < count; ++i) printf(" %d %.9g", marks[i].key, marks[i].frame);
    printf("\n");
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
  printf("melee_boundary %d %d\n", ff_play_reach((v3){0}, (v3){1.263999939f, 0, 0}, 0, .11f, .22f),
         ff_play_reach((v3){0}, (v3){1.264000058f, 0, 0}, 0, .11f, .22f));
  ff_play_init(&p, &assets);
  printf("stats %d %d\n", p.dexterity, p.level);
  // DEX for the plus-value table's buckets 15, 16 and 17, and past the 187 cap
  const i32 dexes[] = {26, 29, 32, 40};
  i32 dexterity = p.dexterity;
  for (u32 i = 0; i < 4; ++i) {
    p.dexterity = dexes[i];
    printf("attack_speed_bucket %d %d %.9g\n", p.dexterity, p.level, ff_play_attack_speed(&p));
  }
  p.dexterity = dexterity;
  static const FfMotionMark at12[] = {{12, 12}}, at10[] = {{10, 10}}, at21[] = {{21, 21}}, at0[] = {{0, 0}},
                            at9[] = {{9, 9}}, at15[] = {{15, 15}}, quarter[] = {{12, 12.25f}},
                            twice[] = {{6, 6}, {14, 14.5f}};
  f32 speeds[] = {1.0f, 0.8f, 1.37f, 2.0f, 0.5f};
  for (u32 i = 0; i < 5; ++i)
    for (i32 mode = 0; mode < 3; ++mode) {
      run("swing", speeds[i], .5f, 22, at12, 1, 0, mode);
      run("swing", speeds[i], .5f, 19, at10, 1, 0, mode);
      run("swing", speeds[i], .5f, 22, at21, 1, 0, mode);
    }
  run("swing", 1.0f, .5f, 22, at0, 1, 0, 2);
  for (i32 mode = 0; mode < 3; mode += 2) {
    run("swing", 1.0f, .5f, 22, at9, 1, 1, mode);
    run("swing", 1.0f, .5f, 22, at15, 1, 1, mode);
    run("swing", 0.8f, .5f, 22, at12, 1, 2, mode);
  }
  run("swing", 1.0f, .5f, 22, quarter, 1, 0, 2);
  run("swing", 1.0f, .5f, 22, twice, 2, 0, 2);
  run("swing", 1.0f, .3337f, 22, at12, 1, 0, 2);
  run("swing", 1.0f, .75f, 22, at12, 1, 0, 2);
  for (i32 mode = 1; mode < 3; ++mode) run("action", 0, .5f, 22, at12, 1, 0, mode);
  // ATK1 then a chained ATK2, both with a marker on key 0: the tick each fires and the pause it leaves, and whether
  // ATK2 had advanced on the tick it was installed
  static const FfMotionDef zero_clip = {.duration = 21 / 30.f, .hit_time = 0, .rate = .5f, .frames = 22,
                                        .marks = at0, .mark_count = 1};
  probe_clip = &zero_clip;
  ready(1);
  p.chain = true;
  p.level = 60;
  ff_play_attack(&p, 0, p.target);
  i32 atk1_tick = 0, atk1_pause = 0, atk2_tick = 0, atk2_pause = 0, atk2_fired = -2;
  f32 atk2_frame = -1;
  for (i32 tick = 1; tick < 200 && !atk2_tick; ++tick) {
    i32 combo = p.combo, fired = p.swing.fired;
    ff_play_swing(&p);
    if (!atk1_tick && p.swing.fired == 0 && fired != 0) atk1_tick = tick, atk1_pause = p.swing.pause;
    if (p.combo != combo) atk2_tick = tick, atk2_fired = p.swing.fired, atk2_pause = p.swing.pause, atk2_frame = p.swing.frame;
  }
  printf("chain_zero %d %d %d %d %d %.3f\n", atk1_tick, atk1_pause, atk2_tick, atk2_fired, atk2_pause, atk2_frame);
  probe_clip = &fixture_clip;
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  spawn_all(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.target = 0;
  p.position = v3_add(p.mobs[0].pos, (v3){0.5f * (1 + .8f * (ra + rb)), 0, 0});
  printf("attack_started %d\n", ff_play_attack(&p,0,p.target));
  ff_play_destroy(&p, NULL, &assets);
  ff_play_init(&p, &assets);
  spawn_all(&p);
  ff_play_display(&p, p.mobs, NULL, &assets);
  p.target = 0;
  p.position = v3_add(p.mobs[0].pos, (v3){1.01f * (1 + .8f * (ra + rb)), 0, 0});
  printf("attack_out_of_range %d\n", ff_play_attack(&p,0,p.target));
  return 0;
}
