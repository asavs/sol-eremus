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

static b32 pick_point(const FlyffWorldState *field, v3 origin, v3 ray, f32 limit, v3 *point) {
  FfSurfaceHit hit;
  if (!flyff_ground_click(field, ~0u, origin, ray, limit, &hit)) return false;
  *point = ray_at(origin,v3_normalize(ray),hit.distance);
  return true;
}

int main(void) {
  f32 m = ff_world_mpu;
  v3 hit = {1, 2, 3};
  v3 down = {0,-1,0};
  FlyffWorldState field = {0};
  for (u32 i = 0; i < ARRAY_SIZE(ff_world_tiles); ++i) field.slots[i].tile = &ff_world_tiles[i];
  CHECK(!pick_point(&field,point(20, 30, 30), V3_UP, 500, &hit));
  CHECK(!pick_point(&field,point(10, -2, 30), V3_UP, 500, &hit));
  CHECK(!pick_point(&field,point(270, 30, 30), down, 500, &hit));
  CHECK(close_to(hit, (v3){1,2,3}));
  CHECK(!pick_point(&field,point(10, 10, 30), V3_RIGHT, 12*m, &hit));
  CHECK(pick_point(&field,point(10, 10, 30), V3_RIGHT, 16*m, &hit));
  CHECK(close_to(hit, point(19.5f, 10, 30)));
  CHECK(pick_point(&field,point(30, 10, 30), (v3){-1,0,0}, 200*m, &hit));
  CHECK(close_to(hit, point(20.5f, 10, 30)));
  CHECK(pick_point(&field,point(18, 10, 18), (v3){1,0,-1}, 20*m, &hit));
  CHECK(close_to(hit, point(19.5f, 10, 19.5f)));
  CHECK(pick_point(&field,point(3, 100, 4), down, 100, &hit));
  CHECK(close_to(hit, point(3, 10, 4)));
  CHECK(pick_point(&field,point(4, 100, 5), down, 100, &hit));
  CHECK(close_to(hit, point(4, 3, 5)));
  CHECK(pick_point(&field,point(128, 1, 29), down, 1, &hit));
  CHECK(close_to(hit, point(128, 0, 29)));
  // This march phase visits the ridge's back face first and breaks that X row (World3D.cpp:2393,2412).
  CHECK(!pick_point(&field,point(255, 10, 30), V3_RIGHT, 320*m, &hit));
  f32 wall = 149.5f*m;
  CHECK(pick_point(&field,point(254, 10, 30), V3_RIGHT, 2*wall - 1, &hit));
  CHECK(close_to(hit, point(384+19.5f, 10, 30)));
  CHECK(!pick_point(&field,point(254, 10, 30), V3_RIGHT, 2*(wall - 4*m), &hit));
  CHECK(pick_point(&field,point(254, 10, 30), V3_RIGHT, 512, &hit) == (wall < 256));
  CHECK(!pick_point(&field,point(10, 16*m, 30), down, 8, &hit));
  CHECK(pick_point(&field,point(10, 16*m, 30), (v3){0,-1.25f,0}, 8, &hit));
  CHECK(close_to(hit, point(10, 0, 30)));
  CHECK(pick_point(&field,point(510.75f, 10, 30), down, 512, &hit));
  CHECK(!pick_point(&field,point(511, 10, 30), down, 512, &hit));
  if (m == 4) {
    v3 eye = point(32.25f, 10, 32.75f);
    FfSurfaceHit land;
    CHECK(flyff_ground_click(&field, ~0u, eye, down, 512, &land));
    CHECK(m_absf(land.distance - 9.25f) < .00001f);
    CHECK(close_to(land.normal, v3_normalize((v3){-1,1,0})));
    f32 support;
    CHECK(flyff_world_height(eye.x, eye.z, &support) && support == 1.0f);
    f32 deck = ray_triangle_dist(eye, down, point(32, .875f, 32), point(33, .875f, 32), point(32, .875f, 33));
    CHECK(deck == 9.125f && deck < land.distance && eye.y - support < deck);
    u32 i = 0;
    while (i < ARRAY_SIZE(ff_world_tiles) && (field.slots[i].tile->x != 7 || field.slots[i].tile->z != 3)) ++i;
    CHECK(i < ARRAY_SIZE(ff_world_tiles));
    CHECK(!flyff_ground_click(&field, ~(1u << i), eye, down, 512, &land));
    CHECK(flyff_pick_land_normal(&field, eye, &hit));
    // A visible march centre can sample a bilinear corner from a hidden neighbour, but not an unstreamed one.
    v3 seam = point(127.875f, 10, 80);
    CHECK(flyff_ground_click(&field, 1u << i, seam, down, 512, &land));
    CHECK(m_absf(land.distance - 9.5f) < .00001f);
    u32 j = 0;
    while (j < ARRAY_SIZE(ff_world_tiles) && field.slots[j].tile->x != 8) ++j;
    CHECK(j < ARRAY_SIZE(ff_world_tiles));
    field.slots[j].tile = NULL;
    CHECK(flyff_ground_click(&field, 1u << i, seam, down, 512, &land) && land.distance == 10);
    field.slots[i].tile = NULL;
    CHECK(!flyff_ground_click(&field, ~0u, eye, down, 512, &land));
    CHECK(!flyff_pick_land_normal(&field, eye, &hit));
  }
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
