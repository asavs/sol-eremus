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

// the first cell's centre on both terrain samplers, then the camera's obstruction test through the client's world
// queries along that cell's other diagonal at 3 m: hit and the pulled-in length
int main(void) {
  f32 land, tri;
  flyff_world_land_height(2, -2, &land);
  flyff_world_height(2, -2, &tri);
  v3 out;
  f32 length;
  b32 hit = ff_camera_bound(&ff_motion_world, (v3){0.1f, 3, -3.9f}, (v3){3.9f, 3, -0.1f}, &out, &length);
  printf("%.6f %.6f %d %.6f\n", land, tri, hit, length);
  return 0;
}
