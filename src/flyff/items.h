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

// the CMover fields the equip and use checks read
typedef struct {
  i32 level, job, sex;
  i32 *points[3], max_points[3];
  f32 now;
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
static b32 ff_items_full(const FfItemContainer *c, const FfItemProp *p, i32 count) {
  i32 left = count, pack = (i32)p->pack_max;
  for (u32 i = 0; i < c->size; ++i) {
    const FfItemElem *e = &c->slots[i];
    if (!e->item) {
      if (left > pack) left -= pack;
      else return false;
    } else if (e->item == p->id) {
      if (e->count + left > pack) left -= pack - e->count;
      else return false;
    }
  }
  return true;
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
static b32 ff_items_add(FfItemContainer *c, u32 item, i32 count, i32 hitpoint) {
  const FfItemProp *p = ff_item_prop(item);
  if (!p || count <= 0 || ff_items_full(c, p, count)) return false;
  i32 left = count, pack = (i32)p->pack_max;
  if (pack != 1)
    for (u32 i = 0; i < c->size && left > 0; ++i) {
      FfItemElem *e = &c->slots[i];
      if (e->item != item || e->count >= pack) continue;
      i32 n = m_min(left, pack - e->count);
      e->count += n;
      left -= n;
    }
  for (u32 i = 0; i < c->size && left > 0; ++i) {
    FfItemElem *e = &c->slots[i];
    if (e->item) continue;
    i32 n = m_min(left, pack);
    *e = (FfItemElem){.item = item, .count = n, .hitpoint = hitpoint};
    left -= n;
  }
  return true;
}

// CMover::UpdateItem(UI_NUM) on one slot: lowers the stack, emptying it at zero
static i32 ff_items_take(FfItemContainer *c, u32 slot, i32 count) {
  if (slot >= c->size || !c->slots[slot].item || count <= 0) return 0;
  FfItemElem *e = &c->slots[slot];
  i32 n = m_min(count, e->count);
  e->count -= n;
  if (!e->count) *e = (FfItemElem){0};
  return n;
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
static b32 ff_items_add_penya(FfItems *s, i32 delta) {
  i64 next = (i64)s->penya + delta;
  if (next < 0 || next > 2147483647) return false;
  s->penya = (i32)next;
  return true;
}


static i32 ff_items_used(const FfItemContainer *c) {
  i32 n = 0;
  for (u32 i = 0; i < c->size; ++i) n += c->slots[i].item != 0;
  return n;
}

// CMover::IsInteriorityJob (MoverParam.cpp:408): Vagrant items and the character's own job; the
// second-job and master clauses have no character to apply to in this build
static b32 ff_items_job_fits(i32 need, i32 job) { return need < 0 || need == FF_JOB_VAGRANT || need == job; }

// CMover::IsEquipAble (MoverEquip.cpp:1478) for ground equipment: sex, job, limit level
// (CItemElem::IsLimitLevel, Item.cpp:678) and the arrow-needs-a-bow rule
static b32 ff_items_equip_able(const FfItems *s, const FfItemProp *p, FfItemsWearer w) {
  if (p->sex >= 0 && p->sex != w.sex) return false;
  if (!ff_items_job_fits(p->job, w.job)) return false;
  if (p->limit_level >= 0 && w.level < p->limit_level) return false;
  const FfItemProp *hand = ff_item_prop(s->equip[FF_PARTS_RWEAPON].item);
  return p->kind3 != FF_IK3_ARROW || (hand && hand->kind3 == FF_IK3_BOW);
}

// CItemContainer::UnEquip: the part's item moves to the first empty bag slot; fails on a full bag
static b32 ff_items_unequip(FfItems *s, i32 part) {
  if (part < 0 || part >= FF_PARTS_MAX) return false;
  FfItemElem *e = &s->equip[part];
  if (!e->item) return true;
  for (u32 i = 0; i < s->bag.size; ++i) {
    if (s->bag.slots[i].item) continue;
    s->bag.slots[i] = *e;
    *e = (FfItemElem){0};
    return true;
  }
  return false;
}

// the compiled CMover::DoEquip (MoverEquip.cpp:459): a shield drops a two-handed weapon; a two-handed weapon
// drops the shield, then the right hand, then dwExclusive; the part's old item returns to the bag last
static b32 ff_items_equip(FfItems *s, u32 slot, FfItemsWearer w) {
  if (slot >= s->bag.size || !s->bag.slots[slot].item) return false;
  const FfItemProp *p = ff_item_prop(s->bag.slots[slot].item);
  if (!p || p->parts < 0 || p->parts >= FF_PARTS_MAX || !ff_items_equip_able(s, p, w)) return false;
  const FfItemProp *hand = ff_item_prop(s->equip[FF_PARTS_RWEAPON].item);
  if (p->kind3 == FF_IK3_SHIELD && hand && hand->handed == FF_HD_TWO && !ff_items_unequip(s, FF_PARTS_RWEAPON))
    return false;
  if (p->handed == FF_HD_TWO && p->parts == FF_PARTS_RWEAPON &&
      (!ff_items_unequip(s, FF_PARTS_SHIELD) || !ff_items_unequip(s, FF_PARTS_RWEAPON)))
    return false;
  if (p->exclusive >= 0 && !ff_items_unequip(s, p->exclusive)) return false;
  if (!ff_items_unequip(s, p->parts)) return false;
  s->equip[p->parts] = s->bag.slots[slot];
  s->bag.slots[slot] = (FfItemElem){0};
  return true;
}

// CCooltimeMgr::GetGroup (CooltimeMgr.cpp:19): food 1, pills 2, skill items 3, others none
static i32 ff_items_cool_group(const FfItemProp *p) {
  if (!p->cool_ms) return 0;
  if (p->kind2 == FF_IK2_FOOD) return p->kind3 == FF_IK3_PILL ? 2 : 1;
  return p->kind2 == FF_IK2_SKILL ? 3 : 0;
}

// CMover::SetDestParamEquip / ResetDestParamEquip (MoverEquip.cpp:2135, :2216) for STR, STA, DEX, INT and ADJDEF,
// SumEquipDefenseAbility (MoverParam.cpp:1919) over armor, and the right hand's ability range
typedef struct {
  i32 stat[4], adj_def, armor_min, armor_max, weapon_min, weapon_max;
} FfItemsBonus;

static void ff_items_part_bonus(FfItemsBonus *b, i32 part, const FfItemProp *e) {
  static const i32 dst[5] = {FF_DST_STR, FF_DST_STA, FF_DST_DEX, FF_DST_INT, FF_DST_ADJDEF};
  if (!e) return;
  if (e->kind2 == FF_IK2_ARMOR || e->kind2 == FF_IK2_ARMORETC) b->armor_min += e->ability_min, b->armor_max += e->ability_max;
  for (i32 i = 0; i < 3; ++i)
    for (i32 k = 0; k < 5; ++k)
      if (e->dst[i] == dst[k]) *(k < 4 ? &b->stat[k] : &b->adj_def) += e->adj[i];
  if (part == FF_PARTS_RWEAPON) b->weapon_min = e->ability_min, b->weapon_max = e->ability_max;
}

static FfItemsBonus ff_items_bonus(const FfItems *s) {
  FfItemsBonus b = {0};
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
    if (now >= p->ability_min) add = now + add * 0.3f >= top ? top - now : (i32)(add * 0.3f);
    *w.points[at] = MIN(top, now + add);
  }
  return true;
}

// DoUseItem's timed refresher and potion (MoverSkill.cpp:1514, :1537): SM_MAINTAIN_MP / SM_MAINTAIN_FP fill the
// pool and run for dwCircleTime seconds; a second use while one runs is refused
static b32 ff_items_maintain(FfItems *s, const FfItemProp *p, FfItemsWearer w) {
  i32 mode = p->kind2 == FF_IK2_REFRESHER ? 0 : 1, at = mode + 1;
  if (w.now < s->maintain_until[mode]) return false;
  s->maintain_until[mode] = w.now + (f32)p->circle_time;
  if (w.points[at]) *w.points[at] = w.max_points[at];
  return true;
}

// CMover::DoUseItem (MoverSkill.cpp:1275): equipment toggles through DoUseEquipmentItem (MoverEquip.cpp:2587);
// food, potions and refreshers heal, respect their cooltime group and spend one from the stack
static b32 ff_items_use(FfItems *s, u32 slot, FfItemsWearer w) {
  if (w.points[0] && *w.points[0] <= 0) return false;
  if (slot >= s->bag.size || !s->bag.slots[slot].item) return false;
  const FfItemProp *p = ff_item_prop(s->bag.slots[slot].item);
  if (!p) return false;
  if (p->parts >= 0) return ff_items_equip(s, slot, w);
  if (p->kind2 != FF_IK2_FOOD && p->kind2 != FF_IK2_POTION && p->kind2 != FF_IK2_REFRESHER) return false;
  i32 group = ff_items_cool_group(p);
  if (group && s->cool_until[group] > 0 && w.now <= s->cool_until[group]) return false;
  b32 timed = p->circle_time != -1 && p->kind2 != FF_IK2_FOOD;
  if (!(timed ? ff_items_maintain(s, p, w) : ff_items_food(p, w))) return false;
  if (group) s->cool_until[group] = w.now + p->cool_ms / 1000.0f;
  // CItemElem::UseItem (Item.cpp:272): a bPermanence item is never spent
  if (p->permanence) return true;
  ff_items_take(&s->bag, slot, 1);
  return true;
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
static i32 ff_items_sell(FfItems *s, u32 slot, i32 count) {
  if (slot >= s->bag.size || !s->bag.slots[slot].item || count < 1) return 0;
  FfItemElem *e = &s->bag.slots[slot];
  const FfItemProp *p = ff_item_prop(e->item);
  if (!p || p->kind3 == FF_IK3_EVENTMAIN || p->kind3 == FF_IK3_QUEST || ff_item_id("II_SYS_SYS_SCR_SEALCHARACTER") == p->id ||
      ff_item_id("II_SYS_SYS_SCR_PERIN") == p->id || (p->parts == FF_PARTS_RIDE && p->job == FF_JOB_VAGRANT))
    return 0;
  count = MIN(count, e->count);
  i32 each = MAX(1, (i32)(p->cost / 4));
  if ((i64)s->penya + (i64)each * count >= 2100000000) return 0;
  ff_items_add_penya(s, each * count);
  ff_items_take(&s->bag, slot, count);
  return count;
}

// CDPSrvr::OnPutItemBank (DPSrvr.cpp:3428) into the character's own bank slot
static i32 ff_items_bank_put(FfItems *s, u32 bank, u32 slot, i32 count) {
  if (bank >= FF_BANK_SLOTS || slot >= s->bag.size || !s->bag.slots[slot].item) return 0;
  FfItemElem *e = &s->bag.slots[slot];
  const FfItemProp *p = ff_item_prop(e->item);
  if (!p || p->kind3 == FF_IK3_EVENTMAIN || p->kind3 == FF_IK3_LINK ||
      (p->parts == FF_PARTS_RIDE && p->job == FF_JOB_VAGRANT)) return 0;
  count = MAX(1, MIN(count, e->count));
  if (!ff_items_add(&s->bank[bank], e->item, count, e->hitpoint)) return 0;
  ff_items_take(&s->bag, slot, count);
  return count;
}

// CDPSrvr::OnGetItemBank (DPSrvr.cpp:3789): needs a free bag slot, like MAX_INVENTORY > GetCount()
static i32 ff_items_bank_get(FfItems *s, u32 bank, u32 slot, i32 count) {
  if (bank >= FF_BANK_SLOTS || slot >= s->bank[bank].size || !s->bank[bank].slots[slot].item) return 0;
  FfItemElem *e = &s->bank[bank].slots[slot];
  count = MAX(1, MIN(count, e->count));
  if (ff_items_used(&s->bag) >= (i32)s->bag.size || !ff_items_add(&s->bag, e->item, count, e->hitpoint)) return 0;
  ff_items_take(&s->bank[bank], slot, count);
  return count;
}

// CDPSrvr::OnPutGoldBank / OnGetGoldBank (DPSrvr.cpp:3846, 3898); a positive amount deposits
static b32 ff_items_bank_penya(FfItems *s, u32 bank, i32 amount) {
  if (bank >= FF_BANK_SLOTS || !amount) return false;
  i64 want = amount;
  i32 move = want > 0 ? (i32)MIN(want, (i64)s->penya) : -(i32)MIN(-want, (i64)s->bank_penya[bank]);
  if ((i64)s->bank_penya[bank] + move > 2147483647 || !ff_items_add_penya(s, -move)) return false;
  s->bank_penya[bank] += move;
  return true;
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
