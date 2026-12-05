#ifndef FLYFF_ITEMS_H
#define FLYFF_ITEMS_H

// CMover::m_Inventory, m_Bank and m_dwGold, ported from _Common/Item.h (CItemContainer) and MoverParam.cpp

#define FF_INVENTORY_MAX 42
#define FF_BANK_MAX 42
#define FF_BANK_SLOTS 3
#define FF_PARTS_MAX 31

enum {
  FF_PARTS_UPPER_BODY = 2, FF_PARTS_LOWER_BODY = 3, FF_PARTS_HAND = 4, FF_PARTS_FOOT = 5, FF_PARTS_CAP = 6,
  FF_PARTS_ROBE = 7, FF_PARTS_CLOAK = 8, FF_PARTS_LWEAPON = 9, FF_PARTS_RWEAPON = 10, FF_PARTS_SHIELD = 11,
};

// one propItem.txt row, reduced to the fields the item systems read
typedef struct {
  u32 id;
  CString symbol;
  u32 kind1, kind2, kind3;
  i32 job, parts, sex, level;
  u32 cost, pack_max, endurance;
  i32 dst[3], adj[3];
  u32 cool_ms;
  i32 handed, limit_level, ability_min, ability_max, exclusive, circle_time;
  b32 permanence;
  u32 ready_ms; // dwSkillReadyType: the cast before the item is used, 0 for none
  i32 weapon_type, add_skill_min, add_skill_max; // dwWeaponType, nAddSkillMin, nAddSkillMax
  f32 attack_speed;                              // fAttackSpeed
  f32 flight_speed, flight_lr_angle, flight_tb_angle;
  i32 flight_limit;
  i32 order[4]; // dwItemAtkOrder1-4: a named Blinkwing's x, y, z and angle
} FfItemProp;

// one CMover::m_ShopInventory row: a vendor's tab entry and the stack it sells (Mover.cpp:4591)
typedef struct { CString npc; i32 tab; u32 item; i32 count; } FfShopItem;

#include "private/items.inc"
#include "private/shops.inc"

typedef struct { u32 item; i32 count, hitpoint; } FfItemElem;

typedef struct {
  FfItemElem slots[FF_INVENTORY_MAX];
  u32 size;
} FfItemContainer;

typedef struct FfItems {
  FfItemContainer bag;
  FfItemElem equip[FF_PARTS_MAX];
  FfItemContainer bank[FF_BANK_SLOTS];
  i32 bank_penya[FF_BANK_SLOTS];
  i32 penya;
  f32 cool_until[4], maintain_until[2];
} FfItems;

// Rules address the same slots in an offline container or in a replicated component's columns.
typedef struct {
  u32 size;
  FfItemElem *elems;
  u32 *item;
  i32 *count, *hitpoint;
} FfItemSlots;

static FfItemSlots ff_item_slots(FfItemContainer *c) {
  return (FfItemSlots){.size = c->size, .elems = c->slots};
}

static FfItemElem ff_slot_get(FfItemSlots s, u32 i) {
  return s.elems ? s.elems[i] : (FfItemElem){s.item[i], s.count[i], s.hitpoint[i]};
}

static void ff_slot_set(FfItemSlots s, u32 i, FfItemElem e) {
  if (s.elems) s.elems[i] = e;
  else s.item[i] = e.item, s.count[i] = e.count, s.hitpoint[i] = e.hitpoint;
}

// the CMover fields the equip and use checks read
typedef struct {
  i32 level, job, sex;
  u32 locked_parts;
  i32 *points[3], max_points[3];
  f32 now;
  u32 *limited; // DoUseItemFood: bit k set for each pool (HP, MP, FP) that took only 30%, short of its maximum
} FfItemsWearer;

// propItem row by id (prj.GetItemProp); NULL for an unknown id
static const FfItemProp *ff_item_prop(u32 id) {
  i32 lo = 0, hi = (i32)ARRAY_SIZE(ff_item_props) - 1;
  while (lo <= hi) {
    i32 mid = (lo + hi) / 2;
    if (ff_item_props[mid].id == id) return &ff_item_props[mid];
    if (ff_item_props[mid].id < id) lo = mid + 1;
    else hi = mid - 1;
  }
  return NULL;
}

// item id of an II_* symbol; 0 when the pack has none
static u32 ff_item_id(CString symbol) {
  for (u32 i = 0; symbol && i < ARRAY_SIZE(ff_item_props); ++i)
    if (cstr_equal(ff_item_props[i].symbol, symbol)) return ff_item_props[i].id;
  return 0;
}

static void ff_items_init(FfItems *s) {
  *s = (FfItems){.bag.size = FF_INVENTORY_MAX};
  for (u32 i = 0; i < FF_BANK_SLOTS; ++i) s->bank[i].size = FF_BANK_MAX;
}

// CItemContainer::Find: first slot holding the item, or -1
static i32 ff_items_find(const FfItemContainer *c, u32 item) {
  for (u32 i = 0; item && i < c->size; ++i)
    if (c->slots[i].item == item) return (i32)i;
  return -1;
}

// CItemContainer::GetAtItemNum over the visible slots: what inventory.bag reports
static i32 ff_items_count(const FfItemContainer *c, u32 item) {
  i32 n = 0;
  for (u32 i = 0; item && i < c->size; ++i)
    if (c->slots[i].item == item) n += c->slots[i].count;
  return n;
}

// CItemContainer::IsFull (Item.h:629): true when count more of the item cannot fit
static b32 ff_slots_full(FfItemSlots s, const FfItemProp *p, i32 count) {
  i64 left = count;
  for (u32 i = 0; i < s.size; ++i) {
    FfItemElem e = ff_slot_get(s, i);
    if (!e.item) left -= p->pack_max;
    else if (e.item == p->id) left -= (i32)p->pack_max - e.count;
    if (left <= 0) return false;
  }
  return true;
}

static b32 ff_items_full(const FfItemContainer *c, const FfItemProp *p, i32 count) {
  return ff_slots_full(ff_item_slots((FfItemContainer *)c), p, count);
}

// what a shop item dropped in the bag asks before anything opens (WndField.cpp:1774-1801): the retail client refuses
// with TID_DIAG_0048 while GetGold() - GetCost() is below zero, and opens nothing at all while the bag has no room for
// one; the server checks both again on FF_REQ_BUY (ff_town_buy)
enum { FF_SHOP_PREFLIGHT_PAY, FF_SHOP_PREFLIGHT_ROOM, FF_SHOP_PREFLIGHT_ASK };

static u32 ff_items_shop_preflight(i64 penya, const FfItemContainer *bag, const FfItemProp *p) {
  if (penya < (i64)MAX(1, (i32)p->cost)) return FF_SHOP_PREFLIGHT_PAY;
  return ff_items_full(bag, p, 1) ? FF_SHOP_PREFLIGHT_ROOM : FF_SHOP_PREFLIGHT_ASK;
}

// CItemContainer::Add (Item.h:660): tops up existing stacks, then fills empty slots; all or nothing
static b32 ff_slots_add(FfItemSlots s, u32 item, i32 count, i32 hitpoint) {
  const FfItemProp *p = ff_item_prop(item);
  if (!p || count <= 0 || ff_slots_full(s, p, count)) return false;
  i32 pack = (i32)p->pack_max;
  if (pack != 1)
    for (u32 i = 0; i < s.size && count; ++i) {
      FfItemElem e = ff_slot_get(s, i);
      if (e.item != item || e.count >= pack) continue;
      i32 n = MIN(count, pack - e.count);
      e.count += n, count -= n;
      ff_slot_set(s, i, e);
    }
  for (u32 i = 0; i < s.size && count; ++i) {
    if (ff_slot_get(s, i).item) continue;
    i32 n = MIN(count, pack);
    ff_slot_set(s, i, (FfItemElem){item, n, hitpoint});
    count -= n;
  }
  return true;
}

static b32 ff_items_add(FfItemContainer *c, u32 item, i32 count, i32 hitpoint) {
  return ff_slots_add(ff_item_slots(c), item, count, hitpoint);
}

// CMover::UpdateItem(UI_NUM) on one slot: lowers the stack, emptying it at zero
static i32 ff_slots_take(FfItemSlots s, u32 slot, i32 count) {
  if (slot >= s.size || count <= 0) return 0;
  FfItemElem e = ff_slot_get(s, slot);
  if (!e.item) return 0;
  i32 n = MIN(count, e.count);
  e.count -= n;
  ff_slot_set(s, slot, e.count ? e : (FfItemElem){0});
  return n;
}

static i32 ff_items_take(FfItemContainer *c, u32 slot, i32 count) {
  return ff_slots_take(ff_item_slots(c), slot, count);
}

// removes up to count of the item from the first slots holding it; returns how many were removed
static i32 ff_items_remove(FfItemContainer *c, u32 item, i32 count) {
  i32 left = count;
  for (u32 i = 0; item && i < c->size && left > 0; ++i)
    if (c->slots[i].item == item) left -= ff_items_take(c, i, left);
  return count - left;
}

// CMover::CreateItem (Mover.cpp:2291): a new item in the bag at full durability
static b32 ff_items_create(FfItems *s, u32 item, i32 count) {
  const FfItemProp *p = ff_item_prop(item);
  if (!p || !ff_items_add(&s->bag, item, count, (i32)p->endurance)) return false;
  return true;
}

// CMover::GetItemNum (MoverParam.cpp:3585): bag and equipped items, the count quest conditions read
static i32 ff_items_quest_count(const FfItems *s, u32 item) {
  i32 n = ff_items_count(&s->bag, item);
  for (u32 i = 0; item && i < FF_PARTS_MAX; ++i)
    if (s->equip[i].item == item) n += s->equip[i].count;
  return n;
}

// CMover::RemoveItemA (MoverParam.cpp:3627); count -1 removes every one (RemoveAllItem)
static i32 ff_items_quest_remove(FfItems *s, u32 item, i32 count) {
  i32 n = ff_items_remove(&s->bag, item, count < 0 ? 0x7fffffff : count);
  return n;
}

static i32 ff_items_penya(const FfItems *s) { return s->penya; }

// CMover::AddGold: refuses a change that would overflow or go below zero
static b32 ff_gold_add(i32 *penya, i32 delta) {
  i64 next = (i64)*penya + delta;
  if (next < 0 || next > 2147483647) return false;
  *penya = (i32)next;
  return true;
}

static b32 ff_items_add_penya(FfItems *s, i32 delta) {
  return ff_gold_add(&s->penya, delta);
}


static i32 ff_items_used(const FfItemContainer *c) {
  i32 n = 0;
  for (u32 i = 0; i < c->size; ++i) n += c->slots[i].item != 0;
  return n;
}

// CMover::IsInteriorityJob (MoverParam.cpp:408): Vagrant items and the character's own job; the
// second-job and master clauses have no character to apply to in this build
static b32 ff_items_job_fits(i32 need, i32 job) { return need < 0 || need == FF_JOB_VAGRANT || need == job; }

// CMover::IsEquipAble (MoverEquip.cpp:1478): sex, job, limit level
// (CItemElem::IsLimitLevel, Item.cpp:678) and the arrow-needs-a-bow rule
static b32 ff_item_fits(u32 weapon, const FfItemProp *p, FfItemsWearer w) {
  if (p->parts == FF_PARTS_RIDE) {
    // Mover.h:538; MoverEquip.cpp:1492-1506 (__NOLIMIT_RIDE_ITEM, Neuz/VersionCommon.h:82).
    i32 limit = p->flight_limit < 0 ? 1 : p->flight_limit;
    if (!cstr_equal(p->symbol, "II_RID_RID_STI_MAGIC01") && (w.level >= 20) < limit) return false;
  }
  if (p->sex >= 0 && p->sex != w.sex) return false;
  if (!ff_items_job_fits(p->job, w.job)) return false;
  if (p->limit_level >= 0 && w.level < p->limit_level) return false;
  const FfItemProp *hand = ff_item_prop(weapon);
  return p->kind3 != FF_IK3_ARROW || (hand && hand->kind3 == FF_IK3_BOW);
}

static b32 ff_items_equip_able(const FfItems *s, const FfItemProp *p, FfItemsWearer w) {
  return ff_item_fits(s->equip[FF_PARTS_RWEAPON].item, p, w);
}

// CItemContainer::UnEquip: the part's item moves to the first empty bag slot; fails on a full bag
static b32 ff_slots_unequip(FfItemSlots bag, FfItemSlots gear, i32 part) {
  if (part < 0 || (u32)part >= gear.size) return false;
  FfItemElem e = ff_slot_get(gear, (u32)part);
  if (!e.item) return true;
  const FfItemProp *ride = part == FF_PARTS_RIDE ? ff_item_prop(e.item) : NULL;
  for (u32 i = 0; i < bag.size; ++i) {
    if (ff_slot_get(bag, i).item) continue;
    // EquipItem removes a temporary Vagrant ride only after a successful dismount (MoverEquip.cpp:2562-2568).
    if (!ride || ride->job != FF_JOB_VAGRANT) ff_slot_set(bag, i, e);
    ff_slot_set(gear, (u32)part, (FfItemElem){0});
    return true;
  }
  return false;
}

static b32 ff_items_unequip(FfItems *s, i32 part) {
  return ff_slots_unequip(ff_item_slots(&s->bag), (FfItemSlots){.size = FF_PARTS_MAX, .elems = s->equip}, part);
}

// the compiled CMover::DoEquip (MoverEquip.cpp:459): a shield drops a two-handed weapon; a two-handed weapon
// drops the shield, then the right hand, then dwExclusive; the part's old item returns to the bag last
static b32 ff_slots_equip(FfItemSlots bag, FfItemSlots gear, u32 slot, FfItemsWearer w) {
  if (slot >= bag.size) return false;
  FfItemElem wear = ff_slot_get(bag, slot);
  const FfItemProp *p = ff_item_prop(wear.item);
  u32 weapon = ff_slot_get(gear, FF_PARTS_RWEAPON).item;
  if (!p || p->parts < 0 || (u32)p->parts >= gear.size || !ff_item_fits(weapon, p, w)) return false;
  if (p->parts == FF_PARTS_RIDE && ff_slot_get(gear, FF_PARTS_RIDE).item) return false;
  const FfItemProp *hand = ff_item_prop(weapon);
  u32 displaced = 1u << p->parts;
  if (p->kind3 == FF_IK3_SHIELD && hand && hand->handed == FF_HD_TWO) displaced |= 1u << FF_PARTS_RWEAPON;
  if (p->handed == FF_HD_TWO && p->parts == FF_PARTS_RWEAPON) displaced |= (1u << FF_PARTS_SHIELD) | (1u << FF_PARTS_RWEAPON);
  if (p->exclusive >= (i32)gear.size) return false;
  if (p->exclusive >= 0) displaced |= 1u << p->exclusive;
  if (displaced & w.locked_parts) return false;
  i32 needed = 0;
  for (u32 i = 0; i < gear.size; ++i) needed += (displaced & (1u << i)) && ff_slot_get(gear, i).item;
  for (u32 i = 0; i < bag.size && needed > 0; ++i) needed -= !ff_slot_get(bag, i).item;
  if (needed > 0) return false;
  if (p->kind3 == FF_IK3_SHIELD && hand && hand->handed == FF_HD_TWO) ff_slots_unequip(bag, gear, FF_PARTS_RWEAPON);
  if (p->handed == FF_HD_TWO && p->parts == FF_PARTS_RWEAPON) {
    ff_slots_unequip(bag, gear, FF_PARTS_SHIELD);
    ff_slots_unequip(bag, gear, FF_PARTS_RWEAPON);
  }
  if (p->exclusive >= 0) ff_slots_unequip(bag, gear, p->exclusive);
  ff_slots_unequip(bag, gear, p->parts);
  ff_slot_set(gear, (u32)p->parts, wear);
  ff_slot_set(bag, slot, (FfItemElem){0});
  return true;
}

static b32 ff_items_equip(FfItems *s, u32 slot, FfItemsWearer w) {
  return ff_slots_equip(ff_item_slots(&s->bag), (FfItemSlots){.size = FF_PARTS_MAX, .elems = s->equip}, slot, w);
}

// CCooltimeMgr::GetGroup (CooltimeMgr.cpp:19): food 1, pills 2, skill items 3, others none
static i32 ff_items_cool_group(const FfItemProp *p) {
  if (!p->cool_ms) return 0;
  if (p->kind2 == FF_IK2_FOOD) return p->kind3 == FF_IK3_PILL ? 2 : 1;
  return p->kind2 == FF_IK2_SKILL ? 3 : 0;
}

// CMover::SetDestParamEquip / ResetDestParamEquip (MoverEquip.cpp:2135, :2216) for STR, STA, DEX, INT and ADJDEF,
// SumEquipDefenseAbility (MoverParam.cpp:1919) over armor, and the right hand's row
typedef struct {
  i32 stat[4], adj_def, armor_min, armor_max, weapon_min, weapon_max;
  i32 weapon_type, add_skill_min, add_skill_max; // dwWeaponType, and an equipped weapon's nAddSkillMin/Max
  f32 weapon_speed;
} FfItemsBonus;

// GetActiveHandItemProp (Mover.cpp:2930-2954): the hand's ability, weapon type and speed; only an equipped weapon adds
// its skill bonus (MoverAttack.cpp:1517-1525)
static void ff_items_hand(FfItemsBonus *b, const FfItemProp *e, b32 equipped) {
  if (!e) return;
  b->weapon_min = e->ability_min, b->weapon_max = e->ability_max, b->weapon_type = e->weapon_type;
  b->add_skill_min = equipped ? e->add_skill_min : 0, b->add_skill_max = equipped ? e->add_skill_max : 0;
  b->weapon_speed = e->attack_speed;
}

// nothing worn: a hand holding nothing is II_WEA_HAN_HAND's
static FfItemsBonus ff_items_bare(void) {
  FfItemsBonus b = {0};
  ff_items_hand(&b, ff_item_prop(FF_II_WEA_HAN_HAND), false);
  return b;
}

static void ff_items_part_bonus(FfItemsBonus *b, i32 part, const FfItemProp *e) {
  static const i32 dst[5] = {FF_DST_STR, FF_DST_STA, FF_DST_DEX, FF_DST_INT, FF_DST_ADJDEF};
  if (!e) return;
  if (e->kind2 == FF_IK2_ARMOR || e->kind2 == FF_IK2_ARMORETC) b->armor_min += e->ability_min, b->armor_max += e->ability_max;
  for (i32 i = 0; i < 3; ++i)
    for (i32 k = 0; k < 5; ++k)
      if (e->dst[i] == dst[k]) *(k < 4 ? &b->stat[k] : &b->adj_def) += e->adj[i];
  if (part == FF_PARTS_RWEAPON) ff_items_hand(b, e, true);
}

static FfItemsBonus ff_items_bonus(const FfItems *s) {
  FfItemsBonus b = ff_items_bare();
  for (i32 part = 0; part < FF_PARTS_MAX; ++part) ff_items_part_bonus(&b, part, ff_item_prop(s->equip[part].item));
  return b;
}

// CMover::DoUseItemFood (MoverSkill.cpp:3054): the Super Hotdog fills every pool; otherwise each HP/MP/FP dest
// heals, 30% past dwAbilityMin; DoUseItemFood_SM (dwCircleTime) and non-pool DoApplySkill buffs are refused
static b32 ff_items_food(const FfItemProp *p, FfItemsWearer w) {
  if (p->id == ff_item_id("II_GEN_FOO_INS_SUPERHOTDOG")) {
    for (i32 at = 0; at < 3; ++at)
      if (w.points[at]) *w.points[at] = w.max_points[at];
    return true;
  }
  if (p->circle_time != -1) return false;
  for (u32 i = 0; i < 3; ++i)
    if (p->dst[i] != -1 && p->dst[i] != FF_DST_HP && p->dst[i] != FF_DST_MP && p->dst[i] != FF_DST_FP) return false;
  for (u32 i = 0; i < 3; ++i) {
    i32 at = p->dst[i] == FF_DST_HP ? 0 : p->dst[i] == FF_DST_MP ? 1 : p->dst[i] == FF_DST_FP ? 2 : -1;
    if (at < 0 || !w.points[at] || p->adj[i] == -1) continue;
    i32 now = *w.points[at], top = w.max_points[at], add = p->adj[i];
    if (now >= p->ability_min && now + add * 0.3f >= top) add = top - now;
    else if (now >= p->ability_min) {
      add = (i32)(add * 0.3f);
      if (w.limited) *w.limited |= 1u << at;
    }
    *w.points[at] = MIN(top, now + add);
  }
  return true;
}

// DoUseItem's timed refresher and potion (MoverSkill.cpp:1514, :1537): SM_MAINTAIN_MP / SM_MAINTAIN_FP fill the
// pool and run for dwCircleTime seconds; a second use while one runs is refused
static b32 ff_items_maintain(f32 *until, const FfItemProp *p, FfItemsWearer w) {
  i32 mode = p->kind2 == FF_IK2_REFRESHER ? 0 : 1, at = mode + 1;
  if (w.now < until[mode]) return false;
  until[mode] = w.now + (f32)p->circle_time;
  if (w.points[at]) *w.points[at] = w.max_points[at];
  return true;
}

// CMover::DoUseItem (MoverSkill.cpp:1275): equipment toggles through DoUseEquipmentItem (MoverEquip.cpp:2587);
// food, potions and refreshers heal, respect their cooltime group and spend one from the stack
static b32 ff_slots_use(FfItemSlots bag, FfItemSlots gear, f32 *cool, f32 *maintain, u32 slot, FfItemsWearer w) {
  if (w.points[0] && *w.points[0] <= 0) return false;
  if (slot >= bag.size || !ff_slot_get(bag, slot).item) return false;
  const FfItemProp *p = ff_item_prop(ff_slot_get(bag, slot).item);
  if (!p) return false;
  if (p->parts >= 0) return ff_slots_equip(bag, gear, slot, w);
  if (p->kind2 != FF_IK2_FOOD && p->kind2 != FF_IK2_POTION && p->kind2 != FF_IK2_REFRESHER) return false;
  i32 group = ff_items_cool_group(p);
  if (group && cool[group] > 0 && w.now <= cool[group]) return false;
  b32 timed = p->circle_time != -1 && p->kind2 != FF_IK2_FOOD;
  if (!(timed ? ff_items_maintain(maintain, p, w) : ff_items_food(p, w))) return false;
  if (group) cool[group] = w.now + p->cool_ms / 1000.0f;
  // CItemElem::UseItem (Item.cpp:272): a bPermanence item is never spent
  if (p->permanence) return true;
  ff_slots_take(bag, slot, 1);
  return true;
}

static b32 ff_items_use(FfItems *s, u32 slot, FfItemsWearer w) {
  return ff_slots_use(ff_item_slots(&s->bag), (FfItemSlots){.size = FF_PARTS_MAX, .elems = s->equip},
                      s->cool_until, s->maintain_until, slot, w);
}

// CWndInventory::OnLButtonDblClk -> CDPSrvr::OnDoEquip (DPSrvr.cpp:733): an equipped part goes back to the bag
static b32 ff_items_take_off(FfItems *s, i32 part) {
  return part >= 0 && part < FF_PARTS_MAX && s->equip[part].item && ff_items_unequip(s, part);
}

// CDPSrvr::OnBuyItem (DPSrvr.cpp:2802) at shop rate 1.0 and no tax: clamps to the stack and to what the
// Penya pays for, then creates the item before charging
static i32 ff_items_buy(FfItems *s, const FfShopItem *it, i32 count) {
  const FfItemProp *p = it ? ff_item_prop(it->item) : NULL;
  if (!p || count < 1) return 0;
  count = MIN(count, it->count);
  i32 cost = MAX(1, (i32)p->cost);
  count = MIN(count, s->penya / cost);
  if (count <= 0 || !ff_items_create(s, p->id, count)) return 0;
  ff_items_add_penya(s, -cost * count);
  return count;
}

// CDPSrvr::OnSellItem (DPSrvr.cpp:3072): a quarter of dwCost each, at least 1, never past 2,100,000,000
static i32 ff_slots_sell(FfItemSlots bag, i32 *penya, u32 slot, i32 count) {
  if (slot >= bag.size || !ff_slot_get(bag, slot).item || count < 1) return 0;
  FfItemElem e = ff_slot_get(bag, slot);
  const FfItemProp *p = ff_item_prop(e.item);
  if (!p || p->kind3 == FF_IK3_EVENTMAIN || p->kind3 == FF_IK3_QUEST || ff_item_id("II_SYS_SYS_SCR_SEALCHARACTER") == p->id ||
      ff_item_id("II_SYS_SYS_SCR_PERIN") == p->id || (p->parts == FF_PARTS_RIDE && p->job == FF_JOB_VAGRANT))
    return 0;
  count = MIN(count, e.count);
  i32 each = MAX(1, (i32)(p->cost / 4));
  if ((i64)*penya + (i64)each * count >= 2100000000) return 0;
  ff_gold_add(penya, each * count);
  ff_slots_take(bag, slot, count);
  return count;
}

static i32 ff_items_sell(FfItems *s, u32 slot, i32 count) {
  return ff_slots_sell(ff_item_slots(&s->bag), &s->penya, slot, count);
}

// CDPSrvr::OnPutItemBank (DPSrvr.cpp:3428) into the character's own bank slot; -1 when the bank cannot take the whole
// stack (m_Bank.IsFull, :3499, then AddBankIsFull, :3519-3523)
static i32 ff_slots_bank_put(FfItemSlots bag, FfItemSlots bank, u32 slot, i32 count) {
  if (slot >= bag.size || !ff_slot_get(bag, slot).item) return 0;
  FfItemElem e = ff_slot_get(bag, slot);
  const FfItemProp *p = ff_item_prop(e.item);
  if (!p || p->kind3 == FF_IK3_EVENTMAIN || p->kind3 == FF_IK3_LINK ||
      (p->parts == FF_PARTS_RIDE && p->job == FF_JOB_VAGRANT)) return 0;
  count = MAX(1, MIN(count, e.count));
  if (!ff_slots_add(bank, e.item, count, e.hitpoint)) return -1;
  ff_slots_take(bag, slot, count);
  return count;
}

static i32 ff_items_bank_put(FfItems *s, u32 bank, u32 slot, i32 count) {
  return bank < FF_BANK_SLOTS ? ff_slots_bank_put(ff_item_slots(&s->bag), ff_item_slots(&s->bank[bank]), slot, count) : 0;
}

// CDPSrvr::OnGetItemBank (DPSrvr.cpp:3789): needs a free bag slot even when the stack could merge, like
// MAX_INVENTORY > GetCount() (:3818); -1 when there is none (AddBankIsFull, :3837-3841)
static i32 ff_slots_bank_get(FfItemSlots bag, FfItemSlots bank, u32 slot, i32 count) {
  if (slot >= bank.size || !ff_slot_get(bank, slot).item) return 0;
  FfItemElem e = ff_slot_get(bank, slot);
  count = MAX(1, MIN(count, e.count));
  u32 free = 0;
  while (free < bag.size && ff_slot_get(bag, free).item) ++free;
  if (free == bag.size || !ff_slots_add(bag, e.item, count, e.hitpoint)) return -1;
  ff_slots_take(bank, slot, count);
  return count;
}

static i32 ff_items_bank_get(FfItems *s, u32 bank, u32 slot, i32 count) {
  return bank < FF_BANK_SLOTS ? ff_slots_bank_get(ff_item_slots(&s->bag), ff_item_slots(&s->bank[bank]), slot, count) : 0;
}

// CDPSrvr::OnPutGoldBank / OnGetGoldBank (DPSrvr.cpp:3846, 3898); a positive amount deposits. The amount clamps to
// what the source holds (:3869-3870, :3922-3923), and CanAdd (:108-116) refuses a move of 0 or an int32 overflow
static b32 ff_gold_transfer(i32 *purse, i32 *bank, i32 amount) {
  if (!amount) return false;
  i64 want = amount;
  i32 move = want > 0 ? (i32)MIN(want, (i64)*purse) : -(i32)MIN(-want, (i64)*bank);
  if (!move || (i64)*bank + move > 2147483647 || !ff_gold_add(purse, -move)) return false;
  *bank += move;
  return true;
}

static b32 ff_items_bank_penya(FfItems *s, u32 bank, i32 amount) {
  return bank < FF_BANK_SLOTS && ff_gold_transfer(&s->penya, &s->bank_penya[bank], amount);
}

// the stock rows of one vendor tab in display order (CWndShop tab n shows m_ShopInventory[n])
static i32 ff_shop_find(CString npc, i32 tab, i32 index) {
  for (u32 i = 0; npc && i < ARRAY_SIZE(ff_shop_items); ++i)
    if (ff_shop_items[i].tab == tab && cstr_equal(ff_shop_items[i].npc, npc) && index-- == 0) return (i32)i;
  return -1;
}

static b32 ff_shop_any(CString npc) { return ff_shop_find(npc, 0, 0) >= 0 || ff_shop_find(npc, 1, 0) >= 0 ||
                                             ff_shop_find(npc, 2, 0) >= 0 || ff_shop_find(npc, 3, 0) >= 0; }

#endif
