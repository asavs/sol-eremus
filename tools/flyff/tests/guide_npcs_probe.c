#include <math.h>
#include <string.h>
#include "lib/hzmath/hzmath_m4.h"
#include <assert.h>

#include "guide_npcs.h"

// two movers share the bank NPC's model; only the one at the bank position is the bank NPC
static FlyffPlacement placements[2];
static FlyffTile tile = {.x = 1, .z = 1, .placements = placements, .count = 2};
static FfModelInstance spawned[2];
static FlyffWorldState world = {.slots = {{.tile = &tile, .objects = spawned, .spawned = 0}}};

int main(void) {
  v3 at = V3_ZERO;
  placements[0] = (FlyffPlacement){ff_guide_bank.type_id, ff_guide_bank.index,
                                   {.position = {ff_guide_bank.position.x + 30, ff_guide_bank.position.y,
                                                 ff_guide_bank.position.z}}};
  placements[1] = (FlyffPlacement){ff_guide_bank.type_id, ff_guide_bank.index, {.position = ff_guide_bank.position}};
  spawned[0].count = spawned[1].count = 1;
  assert(ff_guide_instance(&world, &ff_guide_bank, &at) == NULL);
  world.slots[0].spawned = 1;
  assert(ff_guide_instance(&world, &ff_guide_bank, &at) == NULL);
  world.slots[0].spawned = 2;
  assert(ff_guide_instance(&world, &ff_guide_bank, &at) == &spawned[1]);
  assert(at.x == ff_guide_bank.position.x && at.z == ff_guide_bank.position.z);
  spawned[1].count = 0;
  assert(ff_guide_instance(&world, &ff_guide_bank, &at) == NULL);
  return 0;
}
