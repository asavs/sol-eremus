#ifndef FLYFF_TOWN_H
#define FLYFF_TOWN_H

// The world server's half of Flaris: avatars are ghosts whose components hold the character, and one tick system
// applies each client's requests in the order CDPSrvr checks them, through the rules of items.h and quests.h

#include "ecs/ecs_netcode/ecs_netcode.h"
#include "town_net.h"
#include "generated/netcode_app.gen.h"
#include "items.h"
#include "quests.h"
#include "play_data.h"
#include "npc_data.h"
#include "build_rules.h"

_Static_assert(FF_TOWN_BAG == FF_INVENTORY_MAX && FF_TOWN_PARTS == FF_PARTS_MAX, "town bag and parts");
_Static_assert(FF_TOWN_BANK == FF_BANK_SLOTS * FF_BANK_MAX && FF_TOWN_BANKS == FF_BANK_SLOTS, "town bank");
_Static_assert(FF_TOWN_DONE == FF_MAX_COMPLETE_QUEST && FF_TOWN_QUESTS == FF_MAX_QUEST, "town quests");
_Static_assert(FF_JOB_SKILL_COUNT <= FF_TOWN_SKILLS && FF_SPAWN_SPEC_COUNT <= FF_TOWN_SPAWNS, "town skills and spawns");

#define FF_TOWN_ROSTER 64
#define FF_TOWN_SPACE ((aabb){{0.0f, -1000.0f, -16384.0f}, {16384.0f, 4000.0f, 0.0f}}) // Madrigal: x east, z south of 0
#define FF_TOWN_MENU_RANGE_SQ 1024.0f // MAX_LEN_MOVER_MENU (npchecker.h:4), squared metres
#define FF_TOWN_PICKUP_RANGE 4.0f
#define FF_TOWN_KILL_RANGE 64.0f      // the experience range of CMover::DoDie
#define FF_TOWN_MOVE_SLACK 2.5f       // the run speed times this bounds what an input may move
#define FF_TOWN_MOVE_BUDGET 6.0f      // metres of movement an avatar may bank after a stall
#define FF_TOWN_DROP_SECONDS 180.0f

// one character as the roster keeps it between connections
typedef struct FfTownSave {
  u64 key;
  FfBody body;
  FfGear gear;
  FfCharacter character;
  FfPurse purse;
  FfBank bank;
  FfQuestLog quests;
} FfTownSave;

// server: every character that ever joined, keyed by its player
ECS_COMPONENT_TYPEDEF(FfRoster);
typedef struct FfRoster {
  FfTownSave *saves;
  u32 count;
} FfRoster;

// server: the netcode the tick reports views to
ECS_COMPONENT_TYPEDEF(FfTownSide);
typedef struct FfTownSide {
  NetcodeServer *srv;
} FfTownSide;

// client: requests waiting for a tick of their own, oldest first
typedef struct FfTownAsks {
  u32 op[16], a[16], b[16], c[16], d[16];
  u32 first, count;
} FfTownAsks;

static void ff_town_ask(FfTownAsks *q, u32 op, u32 a, u32 b, u32 c, u32 d) {
  if (!q) return;
  if (q->count == ARRAY_SIZE(q->op)) {
    log_warn("Flaris: request % dropped: % already waiting", fmt_u32(op), fmt_u32(q->count));
    return;
  }
  u32 at = (q->first + q->count++) % ARRAY_SIZE(q->op);
  q->op[at] = op, q->a[at] = a, q->b[at] = b, q->c[at] = c, q->d[at] = d;
}

// once per input tick: the oldest request into that tick's input, or no press
static void ff_town_ask_send(FfTownAsks *q, FfInput *in) {
  in->request = (NetInputEvent){0};
  if (!q->count) return;
  u32 at = q->first;
  in->op = q->op[at], in->a = q->a[at], in->b = q->b[at], in->c = q->c[at], in->d = q->d[at];
  net_input_event_set(&in->request);
  q->first = (q->first + 1) % ARRAY_SIZE(q->op);
  --q->count;
}

// client: the server's last character, to notice what changed
typedef struct FfTownSeen {
  b32 joined;
  NetTick input_tick; // the tick whose input was last written
  u32 feed_seq;
  FfPurse purse;
  FfBank bank;
  FfGear gear;
  FfQuestLog quests;
  FfCharacter character;
  u32 drops[FF_TOWN_DROPS];
} FfTownSeen;

// ---------- the components as the rules' state ----------

static void ff_town_items_load(FfItems *s, const FfPurse *p, const FfBank *b, const FfGear *g) {
  ff_items_init(s);
  s->penya = p->penya;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i) s->bag.slots[i] = (FfItemElem){p->item[i], p->count[i], p->hitpoint[i]};
  for (u32 i = 0; i < FF_TOWN_PARTS; ++i) s->equip[i] = (FfItemElem){g->item[i], g->item[i] ? 1 : 0, g->hitpoint[i]};
  for (u32 k = 0; k < FF_TOWN_BANKS; ++k) {
    s->bank_penya[k] = b->penya[k];
    for (u32 i = 0; i < FF_BANK_MAX; ++i) {
      u32 at = k * FF_BANK_MAX + i;
      s->bank[k].slots[i] = (FfItemElem){b->item[at], b->count[at], b->hitpoint[at]};
    }
  }
  for (u32 i = 0; i < 4; ++i) s->cool_until[i] = p->cool_until[i];
  for (u32 i = 0; i < 2; ++i) s->maintain_until[i] = p->maintain_until[i];
}

static void ff_town_items_store(const FfItems *s, FfPurse *p, FfBank *b, FfGear *g) {
  p->penya = s->penya;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i)
    p->item[i] = s->bag.slots[i].item, p->count[i] = s->bag.slots[i].count, p->hitpoint[i] = s->bag.slots[i].hitpoint;
  for (u32 i = 0; i < FF_TOWN_PARTS; ++i) g->item[i] = s->equip[i].item, g->hitpoint[i] = s->equip[i].hitpoint;
  for (u32 k = 0; k < FF_TOWN_BANKS; ++k) {
    b->penya[k] = s->bank_penya[k];
    for (u32 i = 0; i < FF_BANK_MAX; ++i) {
      u32 at = k * FF_BANK_MAX + i;
      const FfItemElem *e = &s->bank[k].slots[i];
      b->item[at] = e->item, b->count[at] = e->count, b->hitpoint[at] = e->hitpoint;
    }
  }
  for (u32 i = 0; i < 4; ++i) p->cool_until[i] = s->cool_until[i];
  for (u32 i = 0; i < 2; ++i) p->maintain_until[i] = s->maintain_until[i];
}

static void ff_town_quests_load(FfQuests *q, const FfQuestLog *l, FfQuestHost host) {
  ff_quests_init(q, host);
  q->quest_count = MIN(l->count, (u32)FF_TOWN_QUESTS);
  for (u32 i = 0; i < q->quest_count; ++i)
    q->quests[i] = (FfQuest){.id = l->id[i], .state = l->state[i], .patrol = l->patrol[i], .time = l->time[i],
                             .kills = {l->kills0[i], l->kills1[i]}};
  q->completed_count = MIN(l->done_count, (u32)FF_TOWN_DONE);
  for (u32 i = 0; i < q->completed_count; ++i) q->completed[i] = l->done[i];
}

// false when more quests run than the log carries: the change is not kept
static b32 ff_town_quests_store(const FfQuests *q, FfQuestLog *l) {
  if (q->quest_count > FF_TOWN_QUESTS) return false;
  *l = (FfQuestLog){.count = q->quest_count, .done_count = q->completed_count};
  for (u32 i = 0; i < q->quest_count; ++i) {
    const FfQuest *it = &q->quests[i];
    l->id[i] = it->id, l->state[i] = it->state, l->patrol[i] = (u8)(it->patrol != 0), l->time[i] = it->time;
    l->kills0[i] = it->kills[0], l->kills1[i] = it->kills[1];
  }
  for (u32 i = 0; i < q->completed_count; ++i) l->done[i] = q->completed[i];
  return true;
}

static void ff_town_feed(FfFeed *f, u32 kind, u32 a, i32 b) {
  u32 at = f->seq % FF_TOWN_FEED;
  f->kind[at] = kind, f->a[at] = a, f->b[at] = b;
  ++f->seq;
}

// ---------- a new Vagrant ----------

// BASE_VALUE_TBL for a new male Vagrant (Database/1. Database.sql:2741, read by CHARACTER_STR :10358): the worn
// starter set and the job's weapon, Lollipops, a Biscuit and Blinkwings in the bag, no Penya
static void ff_town_new(FfTownSave *s, u64 key) {
  *s = (FfTownSave){.key = key, .body = {.pos = ff_play_start}, .character = {.level = 1, .job = FF_JOB_VAGRANT, .sex = FF_SEX_MALE, .str = 15, .sta = 15, .dex = 15, .intl = 15}};
  FfItems items;
  ff_items_init(&items);
  static const char *const worn[] = {"II_ARM_M_VAG_SUIT01", "II_ARM_M_VAG_GAUNTLET01", "II_ARM_M_VAG_BOOTS01"};
  for (u32 i = 0; i < ARRAY_SIZE(worn); ++i) {
    const FfItemProp *w = ff_item_prop(ff_item_id((CString)worn[i]));
    if (w && w->parts >= 0) items.equip[w->parts] = (FfItemElem){w->id, 1, (i32)w->endurance};
  }
  const FfItemProp *weapon = ff_item_prop(ff_job_specs[0].item_id);
  if (weapon && weapon->parts >= 0) items.equip[weapon->parts] = (FfItemElem){weapon->id, 1, (i32)weapon->endurance};
  static const struct { const char *symbol; i32 count; } bag[] = {
    {"II_GEN_FOO_INS_LOLLIPOP", 3}, {"II_GEN_FOO_INS_BISCUIT", 1}, {"II_SYS_BLI_TWO_TOWNBLINKWING", 5}};
  for (u32 i = 0; i < ARRAY_SIZE(bag); ++i) {
    const FfItemProp *b = ff_item_prop(ff_item_id((CString)bag[i].symbol));
    if (b) ff_items_add(&items.bag, b->id, bag[i].count, (i32)b->endurance);
  }
  ff_town_items_store(&items, &s->purse, &s->bank, &s->gear);
}

// ---------- experience ----------

// the Vagrant cap the client's ff_play_cap applies
static i32 ff_town_cap(const FfCharacter *c) { return MIN(c->job == FF_JOB_VAGRANT ? 15 : 60, FF_LEVEL_SPEC_COUNT - 1); }

static i64 ff_town_next_xp(const FfCharacter *c) { return c->level < ff_town_cap(c) ? ff_level_specs[c->level + 1].xp : 0; }

// CMover::AddExperience over the level table, as ff_play_gain: points per level, the excess carried over
static void ff_town_gain(FfCharacter *c, FfFeed *f, i64 amount) {
  if (amount <= 0 || c->level >= ff_town_cap(c)) return;
  c->xp += amount;
  ff_town_feed(f, FF_FEED_EXP, 0, (i32)amount);
  for (i64 next = ff_town_next_xp(c); next > 0 && c->xp >= next; next = ff_town_next_xp(c)) {
    c->xp -= next;
    ++c->level;
    c->stat_points += ff_level_specs[c->level].points;
    c->skill_points += 2 + (c->level - 1) / 20;
    ff_town_feed(f, FF_FEED_LEVEL, 0, c->level);
  }
  if (!ff_town_next_xp(c)) c->xp = 0;
}

// ---------- one avatar's tick ----------

typedef struct {
  FfItems items;
  FfQuests quests;
  FfBody *body;
  FfCharacter *character;
  FfFeed *feed;
  FfDrops *drops;
  FfAvatar *avatar;
  f32 now;
} FfTownCtx;

static i32 ff_town_qh_level(void *c) { return ((FfTownCtx *)c)->character->level; }
static i32 ff_town_qh_job(void *c) { return ((FfTownCtx *)c)->character->job; }
static i32 ff_town_qh_sex(void *c) { return ((FfTownCtx *)c)->character->sex; }
static i64 ff_town_qh_gold(void *c) { return ff_items_penya(&((FfTownCtx *)c)->items); }
// GetExpPercent (MoverParam.cpp L484-490): hundredths of a percent
static i32 ff_town_qh_exp_percent(void *c) {
  const FfCharacter *ch = ((FfTownCtx *)c)->character;
  i64 next = ff_town_next_xp(ch);
  return next ? (i32)(ch->xp * 10000 / next) : 0;
}
static i32 ff_town_qh_item_count(void *c, u32 item) { return ff_items_quest_count(&((FfTownCtx *)c)->items, item); }
static i32 ff_town_qh_skill_level(void *c, u32 skill) { (void)c, (void)skill; return 0; }
static i32 ff_town_qh_empty_slots(void *c) {
  const FfItemContainer *bag = &((FfTownCtx *)c)->items.bag;
  i32 n = 0;
  for (u32 i = 0; i < bag->size; ++i) n += !bag->slots[i].item;
  return n;
}
static b32 ff_town_qh_create_item(void *c, u32 item, i32 count) {
  FfTownCtx *x = c;
  if (!ff_items_create(&x->items, item, count)) return false;
  ff_town_feed(x->feed, FF_FEED_ITEM, item, count);
  return true;
}
static void ff_town_qh_remove_item(void *c, u32 item, i32 count) {
  FfTownCtx *x = c;
  i32 n = ff_items_quest_remove(&x->items, item, count);
  if (n) ff_town_feed(x->feed, FF_FEED_ITEM, item, -n);
}
static void ff_town_qh_add_gold(void *c, i32 amount) {
  FfTownCtx *x = c;
  if (ff_items_add_penya(&x->items, amount)) ff_town_feed(x->feed, FF_FEED_PENYA, 0, amount);
}
static void ff_town_qh_add_exp(void *c, i64 amount) { FfTownCtx *x = c; ff_town_gain(x->character, x->feed, amount); }
static void ff_town_qh_add_skill_points(void *c, i32 amount) { ((FfTownCtx *)c)->character->skill_points += amount; }
static u32 ff_town_roll(FfAvatar *a, u32 bound) {
  a->rng = a->rng * 1664525u + 1013904223u;
  return bound ? (a->rng >> 8) % bound : 0;
}
static u32 ff_town_qh_random(void *c, u32 bound) { return ff_town_roll(((FfTownCtx *)c)->avatar, bound); }
static void ff_town_qh_event(void *c, CString kind, u32 quest, i32 a, i32 b) {
  FfTownCtx *x = c;
  if (cstr_equal(kind, "quest_begin") || cstr_equal(kind, "quest_state") || cstr_equal(kind, "quest_complete"))
    ff_town_feed(x->feed, FF_FEED_QUEST, quest, cstr_equal(kind, "quest_begin") ? FF_QS_BEGIN : a);
  (void)b;
}

static FfQuestHost ff_town_host(FfTownCtx *x) {
  return (FfQuestHost){x, ff_town_qh_level, ff_town_qh_job, ff_town_qh_sex, ff_town_qh_gold, ff_town_qh_exp_percent,
                       ff_town_qh_item_count, ff_town_qh_skill_level, ff_town_qh_empty_slots, ff_town_qh_create_item,
                       ff_town_qh_remove_item, ff_town_qh_add_gold, ff_town_qh_add_exp, ff_town_qh_add_skill_points,
                       ff_town_qh_random, ff_town_qh_event};
}

static u32 ff_town_pack_max(u32 item) {
  const FfItemProp *p = ff_item_prop(item);
  return p ? (u32)p->pack_max : 1;
}

// CNpcChecker::IsCloseNpc (npchecker.cpp:56) for the NPC the request names: it offers the menu and stands in reach
static b32 ff_town_npc_close(u32 npc, u32 menu, v3 at) {
  if (npc >= FF_NPC_COUNT) return false;
  const FfNpc *n = &ff_npcs[npc];
  b32 offers = menu == FF_MMI_DIALOG;
  for (u32 m = 0; m < n->menu_count && !offers; ++m) offers = ff_npc_menus[n->first_menu + m].id == menu;
  return offers && v3_distancesq(n->position, at) < FF_TOWN_MENU_RANGE_SQ;
}

static b32 ff_town_quest_offered(u32 npc, u32 quest) {
  const FfQuestSource *src = ff_quest_sources_of(ff_npcs[npc].key);
  for (u32 i = 0; src && i < src->count; ++i)
    if (ff_quest_source_ids[src->first + i] == quest) return true;
  return false;
}

// CDPSrvr::OnBuyItem (DPSrvr.cpp:2802-2929): vendor, IsCloseNpc, the stock row the vendor sells (GetAtId), its
// stack, what the Penya pays for (TID_GAME_LACKMONEY), then CreateItem (TID_GAME_LACKSPACE) before AddGold; shop
// rate 1.0 and no tax
static u32 ff_town_buy(FfTownCtx *x, u32 npc, u32 entry, i32 count) {
  if (count < 1 || npc >= FF_NPC_COUNT) return FF_TID_INVALID;
  if (!ff_town_npc_close(npc, FF_MMI_TRADE, x->body->pos)) return FF_TID_RANGE;
  const FfShopItem *it = entry < ARRAY_SIZE(ff_shop_items) ? &ff_shop_items[entry] : NULL;
  const FfItemProp *p = it && cstr_equal(it->npc, ff_npcs[npc].key) ? ff_item_prop(it->item) : NULL;
  if (!p) return FF_TID_INVALID;
  count = MIN(count, it->count);
  i32 cost = MAX(1, (i32)p->cost);
  count = MIN(count, x->items.penya / cost);
  if (count <= 0) return FF_TID_LACKMONEY;
  if (!ff_items_create(&x->items, p->id, count)) return FF_TID_LACKSPACE;
  ff_items_add_penya(&x->items, -cost * count);
  ff_town_feed(x->feed, FF_FEED_ITEM, p->id, count);
  ff_town_feed(x->feed, FF_FEED_PENYA, 0, -cost * count);
  return 0;
}

static FfItemsWearer ff_town_wearer(const FfTownCtx *x) {
  return (FfItemsWearer){.level = x->character->level, .job = x->character->job, .sex = x->character->sex, .now = x->now};
}

// CMover::DoDie for a kill the client's combat reports: the server checks the mover lives near the avatar and
// credits experience, the Penya drop and quest kills from its own tables and rolls
static u32 ff_town_kill(FfTownCtx *x, u32 mover, f64 now) {
  const FfMobSpec *m = NULL;
  i32 spec = -1;
  for (u32 i = 0; i < FF_MOB_SPEC_COUNT && !m; ++i)
    if (ff_mob_specs[i].id == mover) m = &ff_mob_specs[i], spec = (i32)i;
  if (!m) return FF_TID_INVALID;
  b32 near = false;
  i32 region = -1;
  v3 at = x->body->pos;
  FfAvatar *a = x->avatar;
  f64 elapsed = now - a->kills_at;
  a->kills_at = now;
  for (u32 i = 0; i < FF_SPAWN_SPEC_COUNT; ++i) {
    const FfSpawnSpec *s = &ff_spawn_specs[i];
    // a region refills its count at most every 1 + seconds/2 (the fastest wave of ff_play_population)
    a->kills[i] = MAX(0.0f, a->kills[i] - (f32)(elapsed * s->count / (1.0 + s->seconds * 0.5)));
    if (s->spec != spec || at.x < s->xmin - FF_TOWN_KILL_RANGE || at.x > s->xmax + FF_TOWN_KILL_RANGE ||
        at.z < s->zmin - FF_TOWN_KILL_RANGE || at.z > s->zmax + FF_TOWN_KILL_RANGE)
      continue;
    near = true;
    if (region < 0 && a->kills[i] + 1.0f <= (f32)s->count) region = (i32)i;
  }
  if (!near) return FF_TID_RANGE;
  if (region < 0) return FF_TID_TOOFAST;
  a->kills[region] += 1.0f;
  FfCharacter *c = x->character;
  i32 delta = c->level - m->level;
  i32 chance = delta <= 1 ? 100 : delta == 2 ? 80 : delta <= 4 ? 60 : delta <= 7 ? 30 : 10;
  if ((i32)ff_town_roll(x->avatar, 100) < chance) {
    i32 amount = m->gold_min + (m->gold_max > m->gold_min ? (i32)ff_town_roll(x->avatar, (u32)(m->gold_max - m->gold_min)) : 0);
    amount = amount * (delta <= 2 ? 100 : delta <= 4 ? 80 : delta <= 7 ? 65 : 50) / 100;
    FfDrops *d = x->drops;
    u32 slot = d->next_serial % FF_TOWN_DROPS;
    if (amount > 0) {
      d->serial[slot] = ++d->next_serial, d->amount[slot] = amount, d->expires[slot] = x->now + FF_TOWN_DROP_SECONDS;
      d->x[slot] = at.x, d->y[slot] = at.y, d->z[slot] = at.z;
    }
  }
  f64 fraction = delta <= 0 ? 1 : delta <= 2 ? .7 : delta <= 4 ? .4 : .1;
  ff_town_gain(c, x->feed, MIN((i64)(m->xp * fraction), ff_level_specs[c->level].cap));
  ff_quests_on_kill(&x->quests, mover);
  return 0;
}

static u32 ff_town_pickup(FfTownCtx *x, u32 serial) {
  FfDrops *d = x->drops;
  for (u32 i = 0; serial && i < FF_TOWN_DROPS; ++i) {
    if (d->serial[i] != serial) continue;
    if (v3_distancesq((v3){d->x[i], d->y[i], d->z[i]}, x->body->pos) > FF_TOWN_PICKUP_RANGE * FF_TOWN_PICKUP_RANGE)
      return FF_TID_RANGE;
    if (!ff_items_add_penya(&x->items, d->amount[i])) return FF_TID_INVALID;
    ff_town_feed(x->feed, FF_FEED_PENYA, 0, d->amount[i]);
    d->serial[i] = 0, d->amount[i] = 0;
    return 0;
  }
  return FF_TID_INVALID;
}

// one request, in the checks of its CDPSrvr handler; 0 when it happened, else the refusal
static u32 ff_town_request(FfTownCtx *x, const FfInput *in, f64 now) {
  v3 at = x->body->pos;
  switch (in->op) {
  case FF_REQ_BUY: return ff_town_buy(x, in->a, in->b, (i32)in->d);
  case FF_REQ_SELL: {
    if (!ff_town_npc_close(in->a, FF_MMI_TRADE, at)) return FF_TID_RANGE;
    u32 item = in->b < FF_TOWN_BAG ? x->items.bag.slots[in->b].item : 0;
    i32 before = x->items.penya, n = ff_items_sell(&x->items, in->b, (i32)in->c);
    if (!n) return FF_TID_INVALID;
    ff_town_feed(x->feed, FF_FEED_ITEM, item, -n);
    ff_town_feed(x->feed, FF_FEED_PENYA, 0, x->items.penya - before);
    return 0;
  }
  case FF_REQ_USE: {
    u32 item = in->a < FF_TOWN_BAG ? x->items.bag.slots[in->a].item : 0;
    const FfItemProp *p = ff_item_prop(item);
    if (!p || !ff_items_use(&x->items, in->a, ff_town_wearer(x))) return FF_TID_CANNOT_EQUIP;
    ff_town_feed(x->feed, p->parts >= 0 ? FF_FEED_EQUIP : FF_FEED_USED, item, p->parts);
    return 0;
  }
  case FF_REQ_TAKE_OFF: return ff_items_take_off(&x->items, (i32)in->a) ? 0 : FF_TID_LACKSPACE;
  case FF_REQ_BANK_PUT:
    if (!ff_town_npc_close(in->a, FF_MMI_BANKING, at)) return FF_TID_RANGE;
    return ff_items_bank_put(&x->items, in->b, in->c, (i32)in->d) ? 0 : FF_TID_INVALID;
  case FF_REQ_BANK_GET:
    if (!ff_town_npc_close(in->a, FF_MMI_BANKING, at)) return FF_TID_RANGE;
    return ff_items_bank_get(&x->items, in->b, in->c, (i32)in->d) ? 0 : FF_TID_LACKSPACE;
  case FF_REQ_BANK_PENYA:
    if (!ff_town_npc_close(in->a, FF_MMI_BANKING, at)) return FF_TID_RANGE;
    return ff_items_bank_penya(&x->items, in->b, (i32)in->c) ? 0 : FF_TID_INVALID;
  case FF_REQ_QUEST_BEGIN:
    // __QuestBeginYes (ScriptHelper.cpp L756-840): the NPC offers the quest and its begin condition holds
    if (!ff_town_npc_close(in->a, FF_MMI_DIALOG, at)) return FF_TID_RANGE;
    if (!ff_town_quest_offered(in->a, in->b) || !ff_quest_begin_condition(&x->quests, in->b)) return FF_TID_QUEST_CONDITION;
    ff_quest_run(&x->quests, in->b);
    return 0;
  case FF_REQ_QUEST_END: {
    // __QuestEndComplete (ScriptHelper.cpp L848-880) at the quest's end character
    if (!ff_town_npc_close(in->a, FF_MMI_DIALOG, at)) return FF_TID_RANGE;
    const FfQuestProp *p = ff_quest_prop(in->b);
    if (!p || !ff_quest_str_ieq(p->end_character, ff_npcs[in->a].key) || !ff_quest_end_condition(&x->quests, in->b))
      return FF_TID_QUEST_CONDITION;
    return ff_quest_end(&x->quests, in->b, true, ff_town_pack_max) ? 0 : FF_TID_QUEST_NOSPACE;
  }
  case FF_REQ_KILL: return ff_town_kill(x, in->a, now);
  case FF_REQ_PICKUP: return ff_town_pickup(x, in->a);
  case FF_REQ_STATS: {
    FfCharacter *c = x->character;
    i32 *const stat[FF_STAT_COUNT] = {&c->str, &c->sta, &c->dex, &c->intl};
    const i32 add[FF_STAT_COUNT] = {(i32)in->a, (i32)in->b, (i32)in->c, (i32)in->d};
    return ff_stats_spend(&c->stat_points, stat, add) ? 0 : FF_TID_INVALID;
  }
  case FF_REQ_SKILLS: {
    const i32 level[FF_TOWN_SKILLS] = {(i32)in->a, (i32)in->b, (i32)in->c, (i32)in->d};
    return ff_skills_spend(x->character->skill, &x->character->skill_points, level) ? 0 : FF_TID_INVALID;
  }
  default: return FF_TID_INVALID;
  }
}

// the reported position, moved at most the run speed the ticks since the last one allow
static void ff_town_move(FfBody *body, FfAvatar *a, const FfInput *in) {
  a->budget = MIN(a->budget + ff_player_spec.speed * FF_TOWN_MOVE_SLACK / 60.0f, FF_TOWN_MOVE_BUDGET);
  if (in->pos.x == 0 && in->pos.z == 0) return;
  v3 step = v3_sub(in->pos, body->pos);
  f32 flat = m_sqrtf(step.x * step.x + step.z * step.z);
  if (flat > a->budget) step = v3_scale(step, a->budget / flat), flat = a->budget;
  a->budget -= flat;
  body->pos = v3_add(body->pos, step);
  body->yaw = in->yaw;
}

// server, simulate: each avatar's movement and request, then its character into the roster
ecs_system(ff_town_tick, EcsIn(FfInput), EcsIn(NetGhost), EcsInOut(FfAvatar), EcsInOut(FfBody), EcsInOut(FfGear),
           EcsInOut(FfCharacter), EcsInOut(FfPurse), EcsInOut(FfBank), EcsInOut(FfQuestLog), EcsInOut(FfDrops),
           EcsInOut(FfFeed), EcsResIn(NetSimTime), EcsResInOut(FfRoster), EcsResIn(FfTownSide)) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  f64 now = (f64)tick / 60.0;
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  NetcodeServer *srv = ecs_sys_get_resource(FfTownSide)->srv;
  for (i32 i = 0; i < it->count; i++) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    FfAvatar *a = ecs_sys_get_component_mut(FfAvatar, i);
    FfBody *body = ecs_sys_get_component_mut(FfBody, i);
    FfPurse *purse = ecs_sys_get_component_mut(FfPurse, i);
    FfBank *bank = ecs_sys_get_component_mut(FfBank, i);
    FfGear *gear = ecs_sys_get_component_mut(FfGear, i);
    FfQuestLog *log = ecs_sys_get_component_mut(FfQuestLog, i);
    ff_town_move(body, a, in);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownCtx *x = ALLOC(&ta.allocator, FfTownCtx);
    *x = (FfTownCtx){.body = body, .character = ecs_sys_get_component_mut(FfCharacter, i),
                     .feed = ecs_sys_get_component_mut(FfFeed, i), .drops = ecs_sys_get_component_mut(FfDrops, i),
                     .avatar = a, .now = (f32)now};
    ff_town_items_load(&x->items, purse, bank, gear);
    ff_town_quests_load(&x->quests, log, ff_town_host(x));
    FfCharacter *character_before = ALLOC(&ta.allocator, FfCharacter);
    FfFeed *feed_before = ALLOC(&ta.allocator, FfFeed);
    FfDrops *drops_before = ALLOC(&ta.allocator, FfDrops);
    *character_before = *x->character, *feed_before = *x->feed, *drops_before = *x->drops;
    if (in->request.count) {
      u32 refused = ff_town_request(x, in, now);
      if (refused) ff_town_feed(x->feed, FF_FEED_REFUSED, refused, (i32)in->op);
    }
    ff_quests_on_move(&x->quests, 1, body->pos.x, -body->pos.z);
    for (u32 d = 0; d < FF_TOWN_DROPS; ++d)
      if (x->drops->serial[d] && x->drops->expires[d] < x->now) x->drops->serial[d] = 0, x->drops->amount[d] = 0;
    if (ff_town_quests_store(&x->quests, log)) ff_town_items_store(&x->items, purse, bank, gear);
    else {
      // a quest log the component cannot hold undoes the whole request
      *x->character = *character_before, *x->drops = *drops_before, *x->feed = *feed_before;
      ff_town_feed(x->feed, FF_FEED_REFUSED, FF_TID_QUEST_CONDITION, (i32)in->op);
    }
    tctx_temp_allocator_end(ta);
    if (a->slot < roster->count) {
      FfTownSave *s = &roster->saves[a->slot];
      s->body = *body, s->gear = *gear, s->character = *x->character, s->purse = *purse, s->bank = *bank, s->quests = *log;
    }
    u32 owner = ecs_sys_get_component(NetGhost, i)->owner;
    if (srv && owner) netcode_server_set_view(srv, owner - 1, body->pos, 400.0f);
  }
}

// the roster key of a connection: its verified player, else its client id
static u64 ff_town_key(NetcodeServer *srv, const NetConnection *c) {
  NetcodeIdentity who = {0};
  if (srv && netcode_server_identity(srv, c->id, &who) && who.player.len) {
    u64 h = 1469598103934665603ull;
    for (u64 i = 0; i < who.player.len; ++i) h = (h ^ (u8)who.player.value[i]) * 1099511628211ull;
    return h | 1ull << 63;
  }
  return c->client_id;
}

// server: an avatar per joining connection, its character from the roster or a new Vagrant
ecs_system(ff_town_join, EcsIn(NetConnection), EcsWith(NetConnectionJoined), EcsResInOut(FfRoster), EcsResIn(FfTownSide)) {
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  NetcodeServer *srv = ecs_sys_get_resource(FfTownSide)->srv;
  for (i32 i = 0; i < it->count; i++) {
    const NetConnection *c = ecs_sys_get_component(NetConnection, i);
    u64 key = ff_town_key(srv, c);
    u32 slot = 0;
    while (slot < roster->count && roster->saves[slot].key != key) ++slot;
    if (slot == roster->count) {
      if (roster->count == FF_TOWN_ROSTER) {
        log_error("Flaris: roster full; connection % gets no avatar", fmt_u32(c->id));
        continue;
      }
      ff_town_new(&roster->saves[roster->count++], key);
    }
    const FfTownSave *s = &roster->saves[slot];
    EcsEntity e = ecs_entity_create(it->world);
    ecs_component_set(it->world, e, FfBody, s->body);
    ecs_component_set(it->world, e, FfGear, s->gear);
    ecs_component_set(it->world, e, FfCharacter, s->character);
    ecs_component_set(it->world, e, FfPurse, s->purse);
    ecs_component_set(it->world, e, FfBank, s->bank);
    ecs_component_set(it->world, e, FfQuestLog, s->quests);
    ecs_component_set(it->world, e, FfDrops, {0});
    ecs_component_set(it->world, e, FfFeed, {0});
    ecs_component_set(it->world, e, FfInput, {.pos = s->body.pos, .yaw = s->body.yaw});
    ecs_component_set(it->world, e, FfAvatar, {.connection = c->id, .slot = slot, .rng = (u32)(key * 2654435761u) | 1u,
                                               .budget = FF_TOWN_MOVE_BUDGET});
    ecs_component_set(it->world, e, NetGhost, {.type = NET_GHOST_ID(FfAvatarGhost), .owner = NET_OWNER(c->id)});
    if (srv) netcode_server_set_view(srv, c->id, s->body.pos, 400.0f);
    log_info("Flaris: connection % plays character % (level %, % Penya)", fmt_u32(c->id), fmt_u32(slot),
             fmt_i32(s->character.level), fmt_i32(s->purse.penya));
  }
}

// both worlds' simulate: the server joins and ticks avatars; a client predicts nothing of the town
static void ff_town_schedule(EcsWorld *w, b32 server) {
  if (!server) return;
  ecs_schedule_single(w, ff_town_join);
  ecs_schedule_single(w, ff_town_tick);
}

// the server world's resources: the roster lives as long as the world
static void ff_town_server_init(EcsWorld *w, Allocator *al) {
  ecs_resource_set(w, FfRoster, {.saves = ALLOC_ARRAY(al, FfTownSave, FF_TOWN_ROSTER)});
  ecs_resource_set(w, FfTownSide, {0});
}

#endif
