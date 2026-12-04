#include <string.h>
#include "lib/hzmath/hzmath_m4.h"
#include <assert.h>

typedef int EcsWorld, AssetSystem, EcsEntity;
typedef Transform LocalTransform;
typedef struct { const char *s; } StringBlob;
typedef struct { StringBlob *items; u32 len; } Array(StringBlob);
typedef struct { Array(StringBlob) joint_names; } ModelBlobAsset;
typedef struct { b32 bone_globals; u32 joint_count; } EcsSkinnedModel;
typedef struct { EcsEntity entity; ModelBlobAsset *model; } FfDraw;
typedef struct { FfDraw *draws; u32 count; } FfModelInstance;
typedef struct { u32 bone_index; } EcsBoneAttachment;
typedef struct { EcsEntity parent; } EcsParent;

#define ECS_ENTITY_INVALID 0
#define blob_array_get(t,p) (*(p))
#define ecs_component_get(w,e,t) (&mock_skin)
#define ecs_component_set(w,e,t,...) do { assert((e) == weapon.entity); t v = __VA_ARGS__; saved_ ## t = v; } while (0)
#define asset_get(a,h,t) (h)
#define asset_is_ready(a,h) ((h) != NULL)
#define string_blob_get(p) ((p)->s)
#define cstr_equal(a,b) (strcmp((a),(b)) == 0)
#define log_error(...) ((void)0)
#define log_info(...) ((void)0)

static EcsSkinnedModel mock_skin;
static EcsParent saved_EcsParent;
static LocalTransform saved_LocalTransform;
static EcsBoneAttachment saved_EcsBoneAttachment;
static FfDraw weapon = {.entity = 22};
static u32 requests, unlinks, chosen;
static Transform initial;

static void ecs_transform_unlink_child(EcsWorld *w, EcsEntity parent, EcsEntity child) {
  assert(parent == saved_EcsParent.parent && child == weapon.entity);
  ++unlinks;
}

static void ff_model_release(EcsWorld *w, AssetSystem *assets, FfModelInstance *o) {
  *o = (FfModelInstance){0};
}

static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *a, u32 typ, u32 id, i32 variant,
                                  Transform tr, FfModelInstance *out) {
  assert(typ == 8 && variant == -1 && !out->count);
  ++requests;
  chosen = id;
  initial = tr;
  *out = (FfModelInstance){&weapon, 1};
  return true;
}

#include "play_equipment.h"

int main(void) {
  StringBlob names[] = {{"unrelated"}, {"TEST0 R Hand"}, {"extra-helper"}, {"TEST0 R ForeArm"}};
  ModelBlobAsset model = {{names, 4}};
  FfDraw parent = {9, &model};
  FfModelInstance actor = {&parent, 1};
  FfEquipment s = {0};
  assert(!ff_equipment_update(NULL, NULL, &s, &actor, 101));
  assert(!requests);
  mock_skin = (EcsSkinnedModel){true, 4};
  assert(ff_equipment_update(NULL, NULL, &s, &actor, 101));
  assert(saved_EcsBoneAttachment.bone_index == 1 && saved_EcsParent.parent == parent.entity);
  assert(saved_LocalTransform.position.z == -4 && saved_LocalTransform.position.x == 2);
  m4 m = m4_trs(saved_LocalTransform.position, saved_LocalTransform.rotation, saved_LocalTransform.scale);
  assert(fabsf(m.m[0][2]-1) < 1e-5f && fabsf(m.m[2][0]+1) < 1e-5f);
  assert(ff_equipment_update(NULL, NULL, &s, &actor, 101) && requests == 1);
  assert(ff_equipment_update(NULL, NULL, &s, &actor, 102));
  assert(chosen == 102 && saved_EcsBoneAttachment.bone_index == 3 && unlinks == 1);
  ff_equipment_release(NULL, NULL, &s);
  assert(unlinks == 2 && !s.weapon.count);
  assert(!ff_equipment_gold_radius(0) && ff_equipment_gold_radius(39) == 2);
  FfModelInstance drop = {0};
  assert(!ff_equipment_gold_spawn(NULL, NULL, 0, (Transform){0}, &drop));
  for (u32 i = 0; i < 4; ++i) {
    i32 amount = i ? 39*(i32)i+1 : 39;
    assert(ff_equipment_gold_spawn(NULL, NULL, amount, (Transform){0}, &drop));
    assert(chosen == 103+i && initial.scale.x == 2);
    ff_model_release(NULL, NULL, &drop);
  }
  assert(!ff_equipment_ground_radius(103) && ff_equipment_ground_radius(102) == 2);
  assert(!ff_equipment_ground_spawn(NULL, NULL, 0, (Transform){0}, &drop));
  assert(ff_equipment_ground_spawn(NULL, NULL, 101, (Transform){0}, &drop));
  assert(chosen == 101 && initial.scale.x == 2);
  ff_model_release(NULL, NULL, &drop);
  return 0;
}
