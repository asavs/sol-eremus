#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lib/hzmath.h"
#include <assert.h>

static b32 cstr_equal(CString a, CString b) { return a && b && !strcmp(a, b); }
#include "items.h"

static i32 adds, removes, penya_events;
static char order[256];
static void changed(void *ctx, CString event, u32 item, i32 count) {
  if (!strcmp(event, "item_add")) adds += count;
  if (!strcmp(event, "item_remove")) removes += count;
  if (!strcmp(event, "penya")) penya_events += count;
  char line[32];
  snprintf(line, sizeof line, "%c%u ", event[5] == 'a' ? '+' : event[5] == 'r' ? '-' : '$', item);
  strncat(order, line, sizeof order - strlen(order) - 1);
}

static void container(void) {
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
}

static i32 slot_of(const FfItems *s, const char *symbol) { return ff_items_find(&s->bag, ff_item_id((CString)symbol)); }

static void equipment(void) {
  i32 penya = 0, hp = 100, mp = 10, fp = 10;
  FfItems s;
  ff_items_init(&s, &penya);
  s.on_change = changed;
  FfItemsWearer vagrant = {.level = 1, .job = FF_JOB_VAGRANT, .sex = FF_SEX_MALE,
                           .points = {&hp, &mp, &fp}, .max_points = {230, 63, 32}};
  u32 wooden = ff_item_id("II_WEA_SWO_WOODEN"), shield = ff_item_id("II_ARM_ARM_SHI_GREEN");
  s.equip[FF_PARTS_RWEAPON] = (FfItemElem){wooden, 1, 10};
  assert(ff_items_create(&s, ff_item_id("II_WEA_SWO_LONG"), 1) && ff_items_create(&s, shield, 1));
  assert(ff_items_create(&s, ff_item_id("II_WEA_KNU_OVERAM"), 1) && ff_items_create(&s, ff_item_id("II_ARM_F_SUIT"), 1));

  // MoverEquip.cpp:1478: limit level, job and sex refuse; the longsword's dwLimitLevel1 is 1
  assert(!ff_items_equip(&s, (u32)slot_of(&s, "II_ARM_ARM_SHI_GREEN"), vagrant));
  assert(!ff_items_equip(&s, (u32)slot_of(&s, "II_WEA_KNU_OVERAM"), (FfItemsWearer){.level = 60, .job = FF_JOB_VAGRANT}));
  assert(!ff_items_equip(&s, (u32)slot_of(&s, "II_ARM_F_SUIT"), vagrant));
  order[0] = 0;
  assert(ff_items_equip(&s, (u32)slot_of(&s, "II_WEA_SWO_LONG"), vagrant));
  assert(s.equip[FF_PARTS_RWEAPON].item == 23 && s.bag.slots[4].item == wooden && s.bag.slots[0].item == 0);
  assert(!strcmp(order, "+21 -23 "));

  vagrant.level = 3;
  assert(ff_items_equip(&s, (u32)slot_of(&s, "II_ARM_ARM_SHI_GREEN"), vagrant));
  assert(s.equip[FF_PARTS_SHIELD].item == shield);

  // a two-handed weapon drops the shield; a shield drops a two-handed weapon
  assert(ff_items_create(&s, ff_item_id("II_WEA_TWO_HANDED"), 1));
  assert(ff_items_equip(&s, (u32)slot_of(&s, "II_WEA_TWO_HANDED"), vagrant));
  assert(!s.equip[FF_PARTS_SHIELD].item && s.equip[FF_PARTS_RWEAPON].item == 40 && slot_of(&s, "II_WEA_SWO_LONG") >= 0);
  assert(ff_items_equip(&s, (u32)slot_of(&s, "II_ARM_ARM_SHI_GREEN"), vagrant));
  assert(!s.equip[FF_PARTS_RWEAPON].item && s.equip[FF_PARTS_SHIELD].item == shield);

  // dwExclusive: the suit empties the lower body
  s.equip[3] = (FfItemElem){ff_item_id("II_ARM_M_LOWER"), 1, 1};
  assert(ff_items_create(&s, ff_item_id("II_ARM_M_VAG_SUIT01"), 1));
  assert(ff_items_equip(&s, (u32)slot_of(&s, "II_ARM_M_VAG_SUIT01"), vagrant));
  assert(!s.equip[3].item && s.equip[2].item == 502 && slot_of(&s, "II_ARM_M_LOWER") >= 0);

  // double-click on a worn part takes it off; a full bag refuses
  assert(ff_items_take_off(&s, FF_PARTS_SHIELD) && !s.equip[FF_PARTS_SHIELD].item);
  assert(!ff_items_take_off(&s, FF_PARTS_SHIELD));
  for (i32 n = 0; ff_items_create(&s, ff_item_id("II_SYS_EVENT"), 1); ++n) {}
  assert(!ff_items_take_off(&s, 2) && s.equip[2].item == 502);
}

static void consumables(void) {
  i32 penya = 0, hp = 50, mp = 10, fp = 10;
  FfItems s;
  ff_items_init(&s, &penya);
  s.on_change = changed;
  FfItemsWearer w = {.level = 1, .job = FF_JOB_VAGRANT, .points = {&hp, &mp, &fp}, .max_points = {230, 63, 32}};
  assert(ff_items_create(&s, ff_item_id("II_GEN_FOO_INS_BREAD"), 3) && ff_items_create(&s, ff_item_id("II_GEN_POT_DRI_VITAL100"), 2));
  assert(ff_items_create(&s, ff_item_id("II_GEN_FOO_INS_BISCUIT"), 1));

  // MoverSkill.cpp:3054: 330 HP capped at the maximum, then the food cooltime group blocks for 2.5 s
  assert(ff_items_use(&s, 0, w) && hp == 230 && s.bag.slots[0].count == 2);
  hp = 10;
  assert(!ff_items_use(&s, 2, w) && hp == 10);
  w.now = 2.4f;
  assert(!ff_items_use(&s, 0, w));
  w.now = 2.6f;
  assert(ff_items_use(&s, 2, w) && hp == 110 && !s.bag.slots[2].item);
  // potions have no cooltime group
  assert(ff_items_use(&s, 1, w) && fp == 32 && ff_items_use(&s, 1, w) && !s.bag.slots[1].item);
  // the Super Hotdog fills all three pools; a buff food is refused and kept
  hp = 10, mp = 1, fp = 1, w.now = 6;
  assert(ff_items_create(&s, ff_item_id("II_GEN_FOO_INS_SUPERHOTDOG"), 1) && ff_items_create(&s, ff_item_id("II_GEN_FOO_INS_STRCANDY"), 1));
  assert(ff_items_use(&s, (u32)ff_items_find(&s.bag, 2810), w) && hp == 230 && mp == 63 && fp == 32);
  w.now = 9;
  assert(!ff_items_use(&s, (u32)ff_items_find(&s.bag, 2820), w) && ff_items_count(&s.bag, 2820) == 1);
  // a timed refresher maintains MP for dwCircleTime and refuses a second dose meanwhile
  mp = 1;
  assert(ff_items_create(&s, ff_item_id("II_GEN_REF_TIMED"), 2));
  assert(ff_items_use(&s, (u32)ff_items_find(&s.bag, 2830), w) && mp == 63 && ff_items_count(&s.bag, 2830) == 1);
  assert(!ff_items_use(&s, (u32)ff_items_find(&s.bag, 2830), w) && ff_items_count(&s.bag, 2830) == 1);
  // a bPermanence item heals without being spent
  hp = 100;
  assert(ff_items_create(&s, ff_item_id("II_GEN_FOO_PERMANENT"), 1));
  assert(ff_items_use(&s, (u32)ff_items_find(&s.bag, 2840), w) && hp == 110 && ff_items_count(&s.bag, 2840) == 1);
  // a dead character uses nothing
  hp = 0;
  w.now = 10;
  assert(!ff_items_use(&s, 0, w));
}

static void trade(void) {
  i32 penya = 1200;
  FfItems s;
  ff_items_init(&s, &penya);
  s.on_change = changed;
  const FfShopItem *bread = &ff_shop_items[ff_shop_find("MaFl_Losha", 0, 0)];
  assert(bread->item == 2804 && ff_shop_find("MaFl_Losha", 0, 2) < 0 && ff_shop_find("MaFl_Luda", 1, 0) == 3);
  assert(ff_shop_any("MaFl_Luda") && !ff_shop_any("MaFl_Nobody"));

  // DPSrvr.cpp:2802: 15 bread for 1200, then the purse caps the count
  order[0] = 0;
  assert(ff_items_buy(&s, bread, 15) == 15 && penya == 0 && ff_items_count(&s.bag, 2804) == 15);
  assert(!strcmp(order, "+2804 $0 "));
  penya = 200;
  assert(ff_items_buy(&s, bread, 99) == 2 && penya == 40);
  assert(ff_items_buy(&s, &ff_shop_items[ff_shop_find("MaFl_Luda", 0, 0)], 1) == 0 && penya == 40);

  // DPSrvr.cpp:3072: a quarter of dwCost each
  i32 slot = ff_items_find(&s.bag, 2804);
  assert(ff_items_sell(&s, (u32)slot, 5) == 5 && penya == 140 && ff_items_count(&s.bag, 2804) == 12);
  assert(ff_items_create(&s, ff_item_id("II_SYS_EVENT"), 1));
  assert(!ff_items_sell(&s, (u32)ff_items_find(&s.bag, 2900), 1));
  assert(ff_items_create(&s, ff_item_id("II_WEA_SWO_WOODEN"), 1));
  assert(ff_items_sell(&s, (u32)ff_items_find(&s.bag, 21), 1) == 1 && penya == 142);

  // DPSrvr.cpp:3428, 3789: the bank holds the biscuit and gives it back
  assert(ff_items_create(&s, ff_item_id("II_GEN_FOO_INS_BISCUIT"), 1));
  order[0] = 0;
  assert(ff_items_bank_put(&s, 0, (u32)ff_items_find(&s.bag, 2801), 1) == 1);
  assert(!ff_items_count(&s.bag, 2801) && ff_items_count(&s.bank[0], 2801) == 1);
  assert(ff_items_bank_get(&s, 0, 0, 1) == 1 && ff_items_count(&s.bag, 2801) == 1 && !s.bank[0].slots[0].item);
  assert(!strcmp(order, "-2801 +2801 "));
  assert(!ff_items_bank_put(&s, 0, (u32)ff_items_find(&s.bag, 2900), 1));
  assert(ff_items_bank_penya(&s, 0, 100) && penya == 42 && s.bank_penya[0] == 100);
  assert(ff_items_bank_penya(&s, 0, 500) && penya == 0 && s.bank_penya[0] == 142);
  assert(ff_items_bank_penya(&s, 0, -1000) && penya == 142 && s.bank_penya[0] == 0);
}

int main(void) {
  container();
  equipment();
  consumables();
  trade();
  return 0;
}
