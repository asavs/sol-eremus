#include <string.h>
#include "lib/hzmath/hzmath_m4.h"
#include <assert.h>

typedef int EcsWorld, AssetSystem, EcsEntity;
typedef Transform LocalTransform;
typedef struct { const char *s; } StringBlob;
typedef struct { StringBlob *items; u32 len; } Array(StringBlob);
typedef struct { Array(StringBlob) joint_names; } ModelBlobAsset;
typedef struct { m4 *bone_globals; u32 joint_count; } EcsSkinnedModel;
typedef struct { EcsEntity entity; ModelBlobAsset *model; } FfDraw;
typedef struct { FfDraw *draws; u32 count; } FfModelInstance;
typedef struct { EcsEntity parent; } EcsParent;

#define ECS_ENTITY_INVALID 0
#define blob_array_get(t,p) (*(p))
#define ecs_component_get(w,e,t) (assert((e) == 9), mock_skin)
#define ecs_component_set(w,e,t,...) do { assert((e) == mesh.entity); t v = __VA_ARGS__; saved_ ## t = v; ++sets_ ## t; } while (0)
#define asset_get(a,h,t) (h)
#define asset_is_ready(a,h) ((h) != NULL)
#define string_blob_get(p) ((p)->s)
#define cstr_equal(a,b) (strcmp((a),(b)) == 0)
#define log_error(...) ((void)0)
#define log_info(...) ((void)0)

static EcsSkinnedModel *mock_skin;
static EcsParent saved_EcsParent;
static LocalTransform saved_LocalTransform;
static u32 sets_EcsParent, sets_LocalTransform;
static FfDraw mesh = {.entity = 22};
static u32 requests, unlinks, chosen, kind;
static b32 refuse;

static void ecs_transform_unlink_child(EcsWorld *w, EcsEntity parent, EcsEntity child) {
  assert(parent == saved_EcsParent.parent && child == mesh.entity);
  ++unlinks;
}

static void ff_model_release(EcsWorld *w, AssetSystem *assets, FfModelInstance *o) { *o = (FfModelInstance){0}; }

static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *a, u32 typ, u32 id, i32 variant, Transform tr,
                                  FfModelInstance *out) {
  assert(variant == -1 && !out->count);
  ++requests;
  kind = typ, chosen = id;
  if (refuse) return false;
  *out = (FfModelInstance){&mesh, 1};
  return true;
}

#include "play_ride.h"

static f32 forward_y(quat q) { return quat_rotate(q, (v3){0, 0, 1}).y; }

int main(void) {
  const FfRideDef *broom = ff_ride_def(201), *board = ff_ride_def(202);
  assert(broom && board && broom->stick && !board->stick && !ff_ride_def(0) && !ff_ride_def(7));
  // a turn wins over propulsion, propulsion over standing; LTURN is a positive turn
  assert(!strcmp(ff_ride_pose(broom, false, 0), "MTI_FSTAND1_A"));
  assert(!strcmp(ff_ride_pose(broom, true, 0), "MTI_FRUNNING1_A"));
  assert(!strcmp(ff_ride_pose(broom, true, 1), "MTI_FLTURN1_A"));
  assert(!strcmp(ff_ride_pose(board, false, -1), "MTI_FRTURN1_B"));
  assert(!strcmp(ff_ride_pose(board, true, 0), "MTI_FRUNNING1_B"));
  // negative pitch noses the rider up, positive down; level pitch is the heading alone
  assert(forward_y(ff_ride_rotation(1.0f, -30)) > 0.49f && forward_y(ff_ride_rotation(1.0f, 30)) < -0.49f);
  v3 level = quat_rotate(ff_ride_rotation(1.0f, 0), (v3){0, 0, 1});
  v3 yaw = quat_rotate(quat_rotate_y(1.0f), (v3){0, 0, 1});
  assert(fabsf(level.x - yaw.x) < 1e-6f && fabsf(level.z - yaw.z) < 1e-6f);
  v3 up = quat_rotate(ff_ride_rotation(1.0f, -30), (v3){0, 0, 1});
  assert(up.x * yaw.z - up.z * yaw.x < 1e-5f && up.x * yaw.x + up.z * yaw.z > 0.86f);

  StringBlob names[] = {{"unrelated"}, {"TEST0 R ForeArm"}};
  ModelBlobAsset model = {{names, 2}};
  FfDraw carrier = {9, &model};
  FfModelInstance rider = {&carrier, 1};
  FfRide s = {0};
  // a board needs no pose and sits at the rider's origin as its child
  assert(ff_ride_update(NULL, NULL, &s, &rider, 202) && requests == 1 && kind == 8 && chosen == 202);
  assert(saved_EcsParent.parent == 9 && saved_LocalTransform.position.y == 0 && saved_LocalTransform.scale.x == 1);
  assert(ff_ride_update(NULL, NULL, &s, &rider, 202) && requests == 1 && sets_LocalTransform == 1);
  // a broom waits for the rider's skin, then rides at its root bone's height as the pose moves it
  assert(!ff_ride_update(NULL, NULL, &s, &rider, 201) && unlinks == 1 && requests == 1);
  m4 bones[2] = {m4_identity(), m4_identity()};
  bones[1].m[3][1] = 0.75f;
  bones[0].m[3][1] = 9;
  EcsSkinnedModel skin = {bones, 2};
  mock_skin = &skin;
  assert(ff_ride_update(NULL, NULL, &s, &rider, 201) && requests == 2 && chosen == 201);
  assert(saved_LocalTransform.position.y == 0.75f && saved_EcsParent.parent == 9);
  bones[1].m[3][1] = 0.5f;
  assert(ff_ride_update(NULL, NULL, &s, &rider, 201) && saved_LocalTransform.position.y == 0.5f && requests == 2);
  // dismounting, or an item with no ride row, takes the mesh away
  assert(!ff_ride_update(NULL, NULL, &s, &rider, 0) && unlinks == 2 && !s.mesh.count);
  assert(!ff_ride_update(NULL, NULL, &s, &rider, 7) && requests == 2);
  // a carrier without the cooked root joint fails once, without retrying every frame
  names[1].s = "other";
  assert(!ff_ride_update(NULL, NULL, &s, &rider, 201) && s.failed && requests == 2);
  assert(!ff_ride_update(NULL, NULL, &s, &rider, 201) && requests == 2);
  names[1].s = "TEST0 R ForeArm";
  assert(ff_ride_update(NULL, NULL, &s, &rider, 202) && requests == 3);
  ff_ride_release(NULL, NULL, &s);
  assert(unlinks == 3 && !s.mesh.count && !s.item);
  refuse = true;
  assert(!ff_ride_update(NULL, NULL, &s, &rider, 202) && s.failed && requests == 4);
  return 0;
}
