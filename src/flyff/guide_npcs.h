#ifndef FLYFF_GUIDE_NPCS_H
#define FLYFF_GUIDE_NPCS_H

#include "models.h"
#include "world.h"

// store: the taskbar's private-shop applet; bank: the mover that declares MMI_BANKING.
typedef struct { u32 window; CString caption, icon; i32 width, height; } FfGuideApplet;
typedef struct {
  u32 type_id, index;
  v3 position;
  CString name, portrait;
  i32 portrait_w, portrait_h;
  CString menu_caption;
  u32 menu, window;
  f32 range;
} FfGuideNpc;
#include "private/guide_npcs.inc"

// several movers share one model, so the placement is matched by position as well as typed index
static const FfModelInstance *ff_guide_instance(const FlyffWorldState *world, const FfGuideNpc *npc,
                                                v3 *at) {
  for (u32 s = 0; s < ARRAY_SIZE(world->slots); s++) {
    const FlyffTileSlot *slot = &world->slots[s];
    if (!slot->tile || !slot->objects)
      continue;
    for (u32 j = 0; j < slot->spawned; j++) {
      const FlyffPlacement *p = &slot->tile->placements[j];
      if (p->type_id != npc->type_id || p->index != npc->index ||
          v3_distancesq(p->transform.position, npc->position) >= 1e-4f)
        continue;
      *at = p->transform.position;
      return slot->objects[j].count ? &slot->objects[j] : NULL;
    }
  }
  return NULL;
}

#endif
