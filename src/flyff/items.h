#ifndef FLYFF_ITEMS_H
#define FLYFF_ITEMS_H

// Item container, equipment slots and Penya: the server-side state of CMover::m_Inventory, m_Bank and
// m_dwGold. Ported from _Common/Item.h (CItemContainer) and _Common/MoverParam.cpp (GetItemNum, RemoveItemA).
// The quest port calls ff_items_create / ff_items_quest_count / ff_items_quest_remove / ff_items_add_penya.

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
  i32 handed;
} FfItemProp;

#include "private/items.inc"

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
  i32 *penya;
  void (*on_change)(void *context, CString event, u32 item, i32 count);
  void *change_context;
} FfItems;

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

static void ff_items_init(FfItems *s, i32 *penya) {
  *s = (FfItems){.penya = penya, .bag.size = FF_INVENTORY_MAX};
  for (u32 i = 0; i < FF_BANK_SLOTS; ++i) s->bank[i].size = FF_BANK_MAX;
}

static void ff_items_notify(FfItems *s, CString event, u32 item, i32 count) {
  if (s->on_change && count) s->on_change(s->change_context, event, item, count);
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
  ff_items_notify(s, "item_add", item, count);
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
  ff_items_notify(s, "item_remove", item, n);
  return n;
}

static i32 ff_items_penya(const FfItems *s) { return *s->penya; }

// CMover::AddGold: refuses a change that would overflow or go below zero
static b32 ff_items_add_penya(FfItems *s, i32 delta) {
  i64 next = (i64)*s->penya + delta;
  if (next < 0 || next > 2147483647) return false;
  *s->penya = (i32)next;
  if (delta && s->on_change) s->on_change(s->change_context, "penya", 0, delta);
  return true;
}

#endif
