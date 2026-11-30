#include <math.h>
#include <string.h>
#include "lib/hzmath/hzmath_m4.h"
#include <assert.h>

#include "guide_npcs.h"

static FlyffPlacement placements[] = {{5, 212, {.position = {300, 9, -310}}}};
static FlyffTile tile = {.x = 1, .z = 1, .placements = placements, .count = 1};
static FfModelInstance spawned[1];
static FlyffWorldState world = {.slots = {{.tile = &tile, .objects = spawned, .spawned = 0}}};

int main(void) {
  FfGuideNpcs g;
  v3 destination = V3_ZERO;
  ff_guide_npcs_init(&g);
  spawned[0].count = 0;
  assert(ff_guide_bank_click(&g, &world, (v3){0, 0, 0}, &destination) == 0 && g.missing);
  spawned[0].count = 1;
  world.slots[0].spawned = 1;
  assert(ff_guide_bank_click(&g, &world, (v3){0, 0, 0}, &destination) == 0 && g.approaching && !g.missing);
  assert(destination.x == ff_guide_bank.position.x && destination.z == ff_guide_bank.position.z);
  assert(ff_guide_bank_arrive(&g, &world, (v3){100, 9, -400}) == 0 && g.approaching);
  const v3 near = {ff_guide_bank.position.x - 1.0f, ff_guide_bank.position.y,
                   ff_guide_bank.position.z + 1.0f};
  assert(ff_guide_bank_arrive(&g, &world, near) == ff_guide_bank.window && g.opened && !g.approaching);
  FfGuideNpcs h = {0};
  assert(ff_guide_bank_click(&h, &world, near, &destination) == ff_guide_bank.window && h.opened);
  assert(ff_guide_store_click(&h) == ff_guide_store.window && h.opened);
  return 0;
}
