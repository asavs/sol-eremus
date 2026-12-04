#include "lib/hzmath.h"

typedef int EcsWorld, AssetSystem, FfModelInstance;
void ff_model_release(EcsWorld *, AssetSystem *, FfModelInstance *);
i32 ff_model_motion_id(EcsWorld *, AssetSystem *, FfModelInstance *, u32);
i32 ff_model_play(EcsWorld *, AssetSystem *, FfModelInstance *, const char *, b32, b32);
void ff_model_speed(EcsWorld *, FfModelInstance *, f32);
b32 ff_model_spawn_binding(EcsWorld *, AssetSystem *, u32, u32, i32, Transform, FfModelInstance *);
b32 ff_model_spawn_asset(EcsWorld *, AssetSystem *, CString, Transform, FfModelInstance *);

#include "world.h"
#include "navigation.h"

#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)

static v3 point(f32 x, f32 y, f32 z) {
  return (v3){(7 * 128 + x) * ff_world_mpu, y, -(3 * 128 + z) * ff_world_mpu};
}

static b32 close_to(v3 actual, v3 expected) {
  return v3_length(v3_sub(actual, expected)) < 0.002f;
}

static b32 pick_point(b32 (*query)(v3,v3,f32,FfSurfaceHit*), v3 origin, v3 ray, f32 limit, v3 *point) {
  FfSurfaceHit hit;
  if (!query(origin,ray,limit,&hit)) return false;
  *point = ray_at(origin,ray,hit.distance);
  return true;
}

int main(void) {
  f32 m = ff_world_mpu;
  v3 hit = {1, 2, 3};
  v3 down = {0,-1,0};
  CHECK(!pick_point(flyff_world_pick,point(20, 30, 30), V3_UP, 500, &hit));
  CHECK(!pick_point(flyff_world_pick,point(270, 30, 30), down, 500, &hit));
  CHECK(close_to(hit, (v3){1,2,3}));
  CHECK(!pick_point(flyff_world_pick,point(10, 10, 30), V3_RIGHT, 9.4f*m, &hit));
  CHECK(pick_point(flyff_world_pick,point(10, 10, 30), V3_RIGHT, 9.5f*m, &hit));
  CHECK(close_to(hit, point(19.5f, 10, 30)));
  CHECK(pick_point(flyff_world_pick,point(30, 10, 30), (v3){-1,0,0}, 200*m, &hit));
  CHECK(close_to(hit, point(20.5f, 10, 30)));
  CHECK(pick_point(flyff_world_pick,point(18, 10, 18), v3_normalize((v3){1,0,-1}), 20*m, &hit));
  CHECK(close_to(hit, point(19.5f, 10, 19.5f)));
  CHECK(pick_point(flyff_world_pick,point(2.75f, 100, 4.25f), down, 100, &hit));
  CHECK(close_to(hit, point(2.75f, 17.5f, 4.25f)));
  CHECK(pick_point(flyff_world_pick,point(3.75f, 100, 4.75f), down, 100, &hit));
  CHECK(close_to(hit, point(3.75f, 39, 4.75f)));
  CHECK(pick_point(flyff_world_pick,point(128, 1, 29), down, 1, &hit));
  CHECK(close_to(hit, point(128, 0, 29)));
  CHECK(pick_point(flyff_world_pick,point(255, 10, 30), V3_RIGHT, 200*m, &hit));
  CHECK(close_to(hit, point(384+19.5f, 10, 30)));
  // a ground click finds the land only within half the far plane: the wall 148.5 cells out
  f32 wall = 148.5f*m;
  CHECK(pick_point(flyff_ground_click,point(255, 10, 30), V3_RIGHT, 2*wall + 1, &hit) && close_to(hit, point(384+19.5f, 10, 30)));
  CHECK(!pick_point(flyff_ground_click,point(255, 10, 30), V3_RIGHT, 2*wall - 1, &hit));
  CHECK(pick_point(flyff_ground_click,point(255, 10, 30), V3_RIGHT, 512, &hit) == (wall < 256));
  v3 p = point(2.25f, -1000, 4.25f);
  CHECK(flyff_ground_step(&p, point(3.75f, -1000, 4.25f), 0.5f*m));
  CHECK(close_to(p, point(2.75f, 17.5f, 4.25f)));
  CHECK(flyff_ground_step(&p, point(3.25f, -1000, 4.25f), 5*m));
  CHECK(close_to(p, point(3.25f, 42.5f, 4.25f)));
  CHECK(!flyff_ground_step(&p, point(3.25f, 0, 4.25f), 5*m));
  p = point(127, 0, 29);
  CHECK(flyff_ground_step(&p, point(128, 0, 29), m));
  CHECK(flyff_ground_step(&p, point(127, 100, 29), m));
  CHECK(close_to(p, point(127, 0, 29)));
  CHECK(flyff_ground_step(&p, point(400, 100, 29), 400*m));
  v3 edge = point(256, 0, 29);
  CHECK(p.x < edge.x && edge.x - p.x < 0.005f && p.y == 0);
  CHECK(!flyff_ground_step(&p, point(400, 100, 29), 400*m));
  p = point(256, 0, 29);
  CHECK(!flyff_ground_step(&p, point(255, 0, 29), 3*m));
  p = point(-1, 0, -1);
  CHECK(flyff_ground_step(&p, point(1, 0, 1), 5*m));
  CHECK(p.x < point(0, 0, 0).x && p.z > point(0, 0, 0).z);
  CHECK(!flyff_ground_step(&p, point(1, 0, 1), 5*m));
  return 0;
}
