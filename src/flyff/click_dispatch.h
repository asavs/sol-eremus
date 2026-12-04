#ifndef FLYFF_CLICK_DISPATCH_H
#define FLYFF_CLICK_DISPATCH_H

#include "npc_data.h"

enum { FF_CLICK_MISS, FF_CLICK_NPC, FF_CLICK_MOB, FF_CLICK_ITEM, FF_CLICK_WALK };
typedef struct { i32 kind, npc; v3 point, normal; } FfClickResult;

static const FfModelInstance *ff_npc_instance(const FlyffWorldState *world, const FfNpc *npc) {
  for (u32 s=0; s<ARRAY_SIZE(world->slots); ++s) {
    const FlyffTileSlot *slot = &world->slots[s];
    for (u32 j=0; slot->tile && j<slot->spawned; ++j) {
      const FlyffPlacement *p = &slot->tile->placements[j];
      if (p->type_id == npc->type_id && p->index == npc->index &&
          v3_distancesq(p->transform.position,npc->position) < 1e-4f)
        return slot->objects[j].count ? &slot->objects[j] : NULL;
    }
  }
  return NULL;
}

// WndWorld.cpp:6299–6328,6431–6435,6844–6848,6989–7001: highlighted movers and items
// share a cull list. The free-move branch alone asks ClientPointToVector for a destination.
static FfClickResult ff_dispatch_click(FfPlay *p, FfInteraction *interact, FfMotion *motion, FfMotionInput keys,
                                       const FlyffWorldState *field, const FfPickScene *scene,
                                       v3 origin, v3 ray, f32 far_plane) {
  FfClickResult out = {.npc=-1};
  p->cmd = p->cmd_target = p->next_action = -1;
  FfPick pick = ff_interact_pick(p,scene->ecs,scene->renderer,origin,ray,far_plane);
  for (i32 i=0; i<FF_NPC_COUNT; ++i) {
    const FfModelInstance *model = ff_npc_instance(field,&ff_npcs[i]);
    if (model && ff_highlight_model(scene->ecs,scene->renderer,model,ff_npcs[i].position,origin,ray,far_plane,&pick.origin_sq))
      out.npc = i;
  }
  if (out.npc >= 0) {
    ff_interact_cancel(interact);
    out.kind = FF_CLICK_NPC;
    return out;
  }
  if (pick.mob < 0 && !pick.coin) {
    FfSurfaceHit surface;
    if (ff_scene_click(field,scene,origin,ray,far_plane,&surface)) {
      out.normal = surface.normal;
      out.point = surface.point;
      pick.coin = ff_interact_ground_item(p,out.point);
      out.kind = FF_CLICK_WALK;
    }
  }
  ff_interact_click(interact,p,pick);
  if (pick.mob >= 0) out.kind = FF_CLICK_MOB;
  else if (pick.coin) out.kind = FF_CLICK_ITEM;
  else if (out.kind == FF_CLICK_WALK) ff_play_ground_click(p,interact,motion,keys,out.point);
  return out;
}

#endif
