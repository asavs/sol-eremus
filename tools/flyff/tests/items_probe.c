#include <stdlib.h>
#include <string.h>
#include "lib/hzmath.h"
#include <assert.h>

static b32 cstr_equal(CString a, CString b) { return a && b && !strcmp(a, b); }
#include "items.h"

static i32 adds, penya_events;
static void changed(void *ctx, CString event, u32 item, i32 count) {
  if (!strcmp(event, "item_add")) adds += count;
  if (!strcmp(event, "penya")) penya_events += count;
}

int main(void) {
  i32 penya = 0;
  FfItems s;
  ff_items_init(&s, &penya);
  s.on_change = changed;
  u32 bread = ff_item_id("II_GEN_FOO_INS_BREAD"), sword = ff_item_id("II_WEA_SWO_LONG");
  assert(bread == 2804 && sword == 23 && !ff_item_id("II_NOPE"));
  assert(ff_item_prop(2804)->pack_max == 99 && !ff_item_prop(5));

  assert(ff_items_create(&s, bread, 150));
  assert(s.bag.slots[0].count == 99 && s.bag.slots[1].count == 51);
  assert(ff_items_count(&s.bag, bread) == 150 && adds == 150);
  assert(ff_items_create(&s, bread, 10) && s.bag.slots[1].count == 61 && ff_items_find(&s.bag, bread) == 0);
  assert(ff_items_create(&s, sword, 2) && s.bag.slots[2].item == sword && s.bag.slots[3].item == sword);
  assert(s.bag.slots[2].hitpoint == (i32)ff_item_prop(sword)->endurance);

  for (u32 i = 4; i < FF_INVENTORY_MAX; ++i) assert(ff_items_create(&s, sword, 1));
  assert(!ff_items_create(&s, sword, 1));
  assert(ff_items_create(&s, bread, 38) && !ff_items_create(&s, bread, 1));

  s.equip[FF_PARTS_RWEAPON] = (FfItemElem){.item = sword, .count = 1};
  assert(ff_items_quest_count(&s, sword) == 41 && ff_items_count(&s.bag, sword) == 40);
  assert(ff_items_quest_remove(&s, bread, 100) == 100 && ff_items_count(&s.bag, bread) == 98);
  assert(s.bag.slots[0].item == 0 && s.bag.slots[1].count == 98);
  assert(ff_items_quest_remove(&s, sword, -1) == 40 && ff_items_quest_count(&s, sword) == 1);

  assert(ff_items_add_penya(&s, 190) && penya == 190 && !ff_items_add_penya(&s, -191) && penya == 190);
  assert(ff_items_add_penya(&s, -190) && ff_items_penya(&s) == 0 && penya_events == 0);
  return 0;
}
