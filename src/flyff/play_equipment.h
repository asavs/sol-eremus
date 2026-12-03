#ifndef FLYFF_PLAY_EQUIPMENT_H
#define FLYFF_PLAY_EQUIPMENT_H

#include "ecs/transform/ecs_transform.h"
#include "models.h"

typedef struct { u32 item; CString joint; m4 local; } FfSocketDef;
typedef struct { u32 item, upper; f32 scale, radius; } FfGoldDef;
typedef struct { u32 item; f32 scale, radius; } FfGroundDef;
#include "private/equipment.inc"

typedef struct {
  FfModelInstance weapon;
  EcsEntity owner;
  u32 item;
  b32 failed;
} FfEquipment;

static void ff_equipment_release(EcsWorld *w, AssetSystem *assets, FfEquipment *s) {
  for (u32 i = 0; i < s->weapon.count; ++i)
    ecs_transform_unlink_child(w, s->owner, s->weapon.draws[i].entity);
  ff_model_release(w, assets, &s->weapon);
  *s = (FfEquipment){0};
}

static b32 ff_equipment_update(EcsWorld *w, AssetSystem *assets, FfEquipment *s,
                               const FfModelInstance *player, u32 item) {
  FfDraw *carrier = player->count ? &player->draws[0] : NULL;
  EcsEntity owner = carrier ? carrier->entity : ECS_ENTITY_INVALID;
  if (owner != s->owner || item != s->item) {
    ff_equipment_release(w, assets, s);
    s->owner = owner;
    s->item = item;
  }
  if (!carrier || s->failed) return false;
  if (s->weapon.count) return true;
  const EcsSkinnedModel *skin = ecs_component_get(w, owner, EcsSkinnedModel);
  if (!skin || !skin->bone_globals || !asset_is_ready(assets, carrier->model)) return false;
  const FfSocketDef *spec = NULL;
  for (u32 i = 0; i < ARRAY_SIZE(ff_equipment_sockets); ++i)
    if (ff_equipment_sockets[i].item == item) spec = &ff_equipment_sockets[i];
  if (!spec) return false;
  ModelBlobAsset *model = asset_get(assets, carrier->model, ModelBlobAsset);
  Array(StringBlob) names = blob_array_get(StringBlob, &model->joint_names);
  u32 joint = 0;
  while (joint < names.len && !cstr_equal(string_blob_get(&names.items[joint]), spec->joint)) ++joint;
  if (joint >= names.len || joint >= skin->joint_count) {
    s->failed = true;
    log_error("FlyFF equipment: cooked joint missing for item %", fmt_u32(item));
    return false;
  }
  m4 rotation;
  v4 pos;
  v3 scale;
  m4_decompose(spec->local, &pos, &rotation, &scale);
  Transform tr = {.position = {pos.x, pos.y, pos.z}, .rotation = quat_normalize(quat_from_m4(rotation)), .scale = scale};
  if (!ff_model_spawn_binding(w, assets, ff_equipment_type, item, -1, tr, &s->weapon)) {
    s->failed = true;
    log_error("FlyFF equipment: could not spawn item %", fmt_u32(item));
    return false;
  }
  for (u32 i = 0; i < s->weapon.count; ++i) {
    EcsEntity child = s->weapon.draws[i].entity;
    ecs_component_set(w, child, EcsBoneAttachment, {.bone_index = joint});
    ecs_component_set(w, child, LocalTransform, {.position = tr.position, .rotation = tr.rotation, .scale = tr.scale});
    ecs_component_set(w, child, EcsParent, {.parent = owner});
  }
  log_info("FlyFF equipment: item % bound to %", fmt_u32(item), fmt_cstr(spec->joint));
  return true;
}

static const FfGoldDef *ff_equipment_gold(i32 amount) {
  if (amount <= 0) return NULL;
  for (u32 i = 0; i < ARRAY_SIZE(ff_gold_tiers); ++i)
    if ((u32)amount <= ff_gold_tiers[i].upper) return &ff_gold_tiers[i];
  return NULL;
}

static f32 ff_equipment_gold_radius(i32 amount) {
  const FfGoldDef *gold = ff_equipment_gold(amount);
  return gold ? gold->radius : 0;
}

// an item lying on the ground: its OT_ITEM mesh at the item's scale, and its reach from that mesh's radius
static const FfGroundDef *ff_equipment_ground(u32 item) {
  for (u32 i = 0; item && i < ARRAY_SIZE(ff_ground_items); ++i)
    if (ff_ground_items[i].item == item) return &ff_ground_items[i];
  return NULL;
}

static f32 ff_equipment_ground_radius(u32 item) {
  const FfGroundDef *g = ff_equipment_ground(item);
  return g ? g->radius : 0;
}

static b32 ff_equipment_ground_spawn(EcsWorld *w, AssetSystem *assets, u32 item, Transform tr, FfModelInstance *out) {
  const FfGroundDef *g = ff_equipment_ground(item);
  if (!g) return false;
  tr.scale = v3_scale(V3_ONE, g->scale);
  return ff_model_spawn_binding(w, assets, ff_equipment_type, item, -1, tr, out);
}

static b32 ff_equipment_gold_spawn(EcsWorld *w, AssetSystem *assets, i32 amount, Transform tr, FfModelInstance *out) {
  const FfGoldDef *gold = ff_equipment_gold(amount);
  if (!gold) return false;
  tr.scale = v3_scale(V3_ONE, gold->scale);
  return ff_model_spawn_binding(w, assets, ff_equipment_type, gold->item, -1, tr, out);
}

#endif
