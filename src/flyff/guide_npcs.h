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

typedef struct {
  b32 approaching;
  b32 opened;
  b32 missing;
} FfGuideNpcs;

static const FfModelInstance *ff_guide_instance(const FlyffWorldState *world, const FfGuideNpc *npc,
                                                v3 *at) {
  for (u32 s = 0; s < ARRAY_SIZE(world->slots); s++) {
    const FlyffTileSlot *slot = &world->slots[s];
    if (!slot->tile || !slot->objects)
      continue;
    for (u32 j = 0; j < slot->spawned; j++) {
      const FlyffPlacement *p = &slot->tile->placements[j];
      if (p->type_id != npc->type_id || p->index != npc->index)
        continue;
      *at = p->transform.position;
      return slot->objects[j].count ? &slot->objects[j] : NULL;
    }
  }
  return NULL;
}

static f32 ff_guide_distance(v3 player, v3 npc) {
  f32 dx = player.x - npc.x, dy = player.y - npc.y, dz = player.z - npc.z;
  return m_sqrtf(dx * dx + dy * dy + dz * dz);
}

static void ff_guide_npcs_init(FfGuideNpcs *g) { *g = (FfGuideNpcs){0}; }

// Returns the opened window id, or 0 when the bank NPC has not streamed in on this window.
static u32 ff_guide_bank_click(FfGuideNpcs *g, const FlyffWorldState *world, v3 player, v3 *destination) {
  v3 at;
  const FfGuideNpc *npc = &ff_guide_bank;
  if (!ff_guide_instance(world, npc, &at)) {
    g->missing = true;
    return 0;
  }
  g->missing = false;
  if (ff_guide_distance(player, at) >= npc->range) {
    g->approaching = true;
    *destination = at;
    return 0;
  }
  g->approaching = false;
  g->opened = true;
  return npc->window;
}

// Opens the bank once the walk started by a click arrives in native menu range.
static u32 ff_guide_bank_arrive(FfGuideNpcs *g, const FlyffWorldState *world, v3 player) {
  v3 at;
  if (!g->approaching || !ff_guide_instance(world, &ff_guide_bank, &at))
    return 0;
  if (ff_guide_distance(player, at) >= ff_guide_bank.range)
    return 0;
  g->approaching = false;
  g->opened = true;
  return ff_guide_bank.window;
}

// The taskbar applet opens the player's own Private Shop; there is no NPC vendor in this path.
static u32 ff_guide_store_click(FfGuideNpcs *g) {
  g->opened = true;
  return ff_guide_store.window;
}

#endif
