#ifndef FLYFF_PLAY_RIDE_H
#define FLYFF_PLAY_RIDE_H

#include "ecs/transform/ecs_transform.h"
#include "models.h"

// a ride (PARTS_RIDE) as its rider shows it: the OT_ITEM mesh CMover::m_pRide draws under the rider (MoverRender.cpp:591-652)
// and the rider's dwUseMotion + MTA_FSTAND1, MTA_FRUNNING1, MTA_FLTURN1 and MTA_FRTURN1 clips (ActionMoverState2.cpp:468-512).
// stick is IK3_STICK, the broom MoverRender lifts to the rider's root bone; any other ride sits at the rider's origin
typedef struct {
  u32 item;
  b32 stick;
  CString stand, run, left, right;
} FfRideDef;
#include "private/rides.inc"

typedef struct {
  FfModelInstance mesh;
  EcsEntity owner;
  u32 item, root_plus_one;
  b32 failed;
} FfRide;

static const FfRideDef *ff_ride_def(u32 item) {
  for (u32 i = 0; item && i < ARRAY_SIZE(ff_ride_defs); ++i)
    if (ff_ride_defs[i].item == item) return &ff_ride_defs[i];
  return NULL;
}

// ProcessState2: a turn's FLTURN/FRTURN wins over the move state (STAND and FMOVE break on OBJSTA_TURN_ALL), FMOVE runs
// while ControlFlying's propulsion (OBJSTAF_ACC) holds, else FSTAND. turn > 0 is LTURN, which adds to the angle
static CString ff_ride_pose(const FfRideDef *r, b32 propelled, i32 turn) {
  return turn > 0 ? r->left : turn < 0 ? r->right : propelled ? r->run : r->stand;
}

// CMover's m_matRotation, YawPitchRoll(-angle, -angleX, 0) (Mover.cpp:4131): the pitch about the rider's own x axis, then
// the heading. pitch is m_fAngleX in degrees, negative nose-up (OBJSTA_LOOKUP adds -fFlightTBAngle)
static quat ff_ride_rotation(f32 heading, f32 pitch) {
  return quat_mul(quat_rotate_y(heading), quat_rotate_x(pitch * (M_PI / 180.0f)));
}

static void ff_ride_release(EcsWorld *w, AssetSystem *assets, FfRide *s) {
  for (u32 i = 0; i < s->mesh.count; ++i)
    ecs_transform_unlink_child(w, s->owner, s->mesh.draws[i].entity);
  ff_model_release(w, assets, &s->mesh);
  *s = (FfRide){0};
}

// the ride item's mesh as a child of the rider's carrier part, so it takes the rider's position, heading and pitch.
// A broom rides at the height of the rider's root bone in the pose last skinned: mRide = Translation(0, bone0._42, 0) *
// m_matWorld (MoverRender.cpp:601-608). Returns whether the ride is drawn
static b32 ff_ride_update(EcsWorld *w, AssetSystem *assets, FfRide *s, const FfModelInstance *player, u32 item) {
  const FfRideDef *def = ff_ride_def(item);
  FfDraw *carrier = player->count ? &player->draws[0] : NULL;
  EcsEntity owner = carrier ? carrier->entity : ECS_ENTITY_INVALID;
  u32 shown = def ? def->item : 0;
  if (owner != s->owner || shown != s->item) {
    ff_ride_release(w, assets, s);
    s->owner = owner;
    s->item = shown;
  }
  if (!def || !carrier || s->failed) return false;
  v3 lift = V3_ZERO;
  if (def->stick) {
    const EcsSkinnedModel *skin = ecs_component_get(w, owner, EcsSkinnedModel);
    if (!skin || !skin->bone_globals || !asset_is_ready(assets, carrier->model)) return false;
    if (!s->root_plus_one) {
      ModelBlobAsset *model = asset_get(assets, carrier->model, ModelBlobAsset);
      Array(StringBlob) names = blob_array_get(StringBlob, &model->joint_names);
      u32 joint = 0;
      while (joint < names.len && !cstr_equal(string_blob_get(&names.items[joint]), ff_broom_root)) ++joint;
      if (joint >= names.len || joint >= skin->joint_count) {
        s->failed = true;
        log_error("FlyFF ride: cooked root joint missing for item %", fmt_u32(def->item));
        return false;
      }
      s->root_plus_one = joint + 1;
    }
    lift.y = skin->bone_globals[s->root_plus_one - 1].m[3][1];
  }
  LocalTransform local = {.position = lift, .rotation = quat_identity(), .scale = V3_ONE};
  if (!s->mesh.count) {
    Transform tr = {.position = lift, .rotation = quat_identity(), .scale = V3_ONE};
    if (!ff_model_spawn_binding(w, assets, ff_ride_type, def->item, -1, tr, &s->mesh)) {
      s->failed = true;
      log_error("FlyFF ride: could not spawn item %", fmt_u32(def->item));
      return false;
    }
    for (u32 i = 0; i < s->mesh.count; ++i) {
      ecs_component_set(w, s->mesh.draws[i].entity, LocalTransform, local);
      ecs_component_set(w, s->mesh.draws[i].entity, EcsParent, {.parent = owner});
    }
    log_info("FlyFF ride: item % under the rider", fmt_u32(def->item));
  } else if (def->stick) {
    for (u32 i = 0; i < s->mesh.count; ++i) ecs_component_set(w, s->mesh.draws[i].entity, LocalTransform, local);
  }
  return true;
}

#endif
