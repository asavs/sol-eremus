#include "lib/hzmath.h"
#include <stdio.h>
#include "collision.h"

typedef int EcsWorld, AssetSystem, FfModelInstance;
void ff_model_release(EcsWorld *, AssetSystem *, FfModelInstance *);
i32 ff_model_motion_id(EcsWorld *, AssetSystem *, FfModelInstance *, u32);
i32 ff_model_play(EcsWorld *, AssetSystem *, FfModelInstance *, const char *, b32, b32);
void ff_model_speed(EcsWorld *, FfModelInstance *, f32);
b32 ff_model_spawn_binding(EcsWorld *, AssetSystem *, u32, u32, i32, Transform, FfModelInstance *);
b32 ff_model_spawn_asset(EcsWorld *, AssetSystem *, CString, Transform, FfModelInstance *);
#include "world.h"
#include "motion_world.h"

static void step(FfMotion *m, const FfMotionWorld *w, i32 ahead, b32 jump) {
  ff_motion_step(m, (FfMotionInput){.ahead = ahead, .jump = jump}, 0.1f, w);
}

static void scenario(const FfMotionWorld *w) {
  FfMotion m = ff_motion_start((v3){532, 6, -532}, M_PI / 2);
  for (i32 i = 0; i < 160 && !m.ground; ++i) step(&m, w, 0, false);
  printf("land %.5f %d\n", m.pos.y, m.ground);
  for (i32 i = 0; i < 12; ++i) step(&m, w, 0, false);
  printf("stand %.5f %d\n", m.pos.y, m.ground);
  step(&m, w, 0, true);
  f32 apex = m.pos.y;
  i32 ticks = 0;
  do {
    step(&m, w, 0, false);
    apex = m_maxf(apex, m.pos.y);
    ++ticks;
  } while (!m.ground && ticks < 160);
  printf("deck_jump %.5f %d %.5f %d\n", apex, ticks, m.pos.y, m.ground);
  b32 left = false, falling = false;
  for (i32 i = 0; i < 160 && !(left && m.ground); ++i) {
    step(&m, w, 1, false);
    left |= !m.ground && m.pos.x > 534 && m.pos.y < 3.5f;
    falling |= !m.ground && m.jump == FF_JUMP_FALL;
  }
  printf("walk_off %d %d %.5f %d\n", left, falling, m.pos.y, m.ground);

  m = ff_motion_start((v3){526, 0, -532}, M_PI / 2);
  step(&m, w, 1, true);
  ticks = 0;
  do {
    step(&m, w, 1, false);
    ++ticks;
  } while (!m.ground && ticks < 160);
  printf("jump_onto %d %.5f %d\n", ticks, m.pos.y, m.ground);
  m = ff_motion_start((v3){532, 0, -532}, 0);
  step(&m, w, 0, true);
  apex = 0;
  f32 stopped = 0;
  for (i32 i = 0; i < 160 && m.jump; ++i) {
    f32 prev = m.vy;
    step(&m, w, 0, false);
    if (m.vy < 0 && prev > 0) stopped = m.vy;
    apex = m_maxf(apex, m.pos.y);
  }
  printf("underside %.5f %.5f %.5f %d\n", apex, stopped, m.pos.y, m.ground);

  m = ff_motion_start((v3){542, 4.1f, -532}, 0);
  step(&m, w, 0, false);
  printf("slope %.5f %.5f %d\n", m.pos.x - 542, m.pos.y, m.ground);
  f32 tie = 3.5f;
  v3 slide = {0};
  printf("tie %d\n", w->support(w->context, (v3){532, 4.5f, -532}, &tie, &slide));
  f32 terrain = 3.999f;
  w->support(w->context, (v3){572, 5, -532}, &terrain, &slide);
  printf("clamp %.5f\n", slide.y);
  for (i32 i = 0; i < 2; ++i) {
    m = ff_motion_start((v3){552 + 8.0f*i, 3.6f, -532}, 0);
    for (i32 j = 0; j < 160 && !m.ground; ++j) step(&m, w, 0, false);
    printf("excluded%d %.5f %d\n", i, m.pos.y, m.ground);
  }
}

int main(void) {
  scenario(&ff_motion_world);
  FfMotionWorld server = ff_motion_server_world();
  scenario(&server);
  return 0;
}
