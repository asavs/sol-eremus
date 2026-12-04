#include "lib/hzmath.h"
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

#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)

static FfMotion hold(f32 x) {
  FfMotion m = ff_motion_start((v3){x, 112.125f, -3046}, 0);
  FfMotionInput w = {.ahead = 1};
  for (u32 frame = 0; frame < 252; ++frame) ff_motion_step(&m, w, 0.1f, &ff_motion_world);
  return m;
}

static int boundary(void) {
  FfMotion m = hold(7254);
  // §22 repeats ended at native Z 3036.090 (client, rounded to mm) and 3036.098 (world server).
  CHECK(m.blocked && m.pos.x == 7254 && m_absf(m.pos.z + 3036.090f) <= 0.0005f);
  CHECK(m_absf(m.pos.z + 3036.098f) < 0.01f);
  f32 stop = m.pos.z;
  for (u32 frame = 0; frame < 60; ++frame) {
    ff_motion_step(&m, (FfMotionInput){.ahead = 1}, 0.1f, &ff_motion_world);
    CHECK(m.blocked && m.pos.z == stop);
  }
  FfMotion nomove = hold(7262), nofly = hold(7258), open = hold(7250);
  CHECK(nomove.blocked && nomove.pos.z == stop);
  CHECK(!nofly.blocked && nofly.pos.z > -3032 && nofly.pos.z == open.pos.z);
  return 0;
}

static int corner(void) {
  // ProcessCollisionGround tests X at the old Z, then Z at the accepted X (ActionMoverCollision.cpp:233-264).
  v3 at = {7251.98f, 112.125f, -3036.02f};
  FfMotion m = ff_motion_start(at, M_PI * 0.25f);
  m.move = FF_MOVE_FORWARD;
  ff_motion_process(&m, 0.1f, &ff_motion_world);
  CHECK(m.blocked && m.pos.x > 7252 && m.pos.z == at.z);
  at.z = -3035.98f;
  m = ff_motion_start(at, M_PI * 0.75f);
  m.move = FF_MOVE_FORWARD;
  ff_motion_process(&m, 0.1f, &ff_motion_world);
  CHECK(m.blocked && m.pos.x == at.x && m.pos.z < -3036);
  m = ff_motion_start((v3){7262, at.y, -3036.02f}, 0);
  ff_motion_command(&m, (FfMotionInput){.ahead = 1, .jump = true});
  ff_motion_process(&m, 0.1f, &ff_motion_world);
  CHECK(m.blocked && m.pos.z == -3036.02f && m.pos.y > at.y);
  return 0;
}

static int reciprocal(void) {
  // At MPU 3 the float immediately below 15 scales to 5 by multiplication but truncates to 4 by division.
  f32 edge = 0x1.dffffep+3f;
  CHECK(flyff_world_attribute(edge, -edge) == FF_ATTR_NOMOVE);
  CHECK(flyff_world_attribute(14.99f, -edge) == FF_ATTR_NONE);
  CHECK(flyff_world_attribute(edge, -14.99f) == FF_ATTR_NONE);
  return 0;
}

int main(void) { return PROBE(); }
