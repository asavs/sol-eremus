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
#include "combat.h"

_Static_assert(FF_TOWN_BAG == FF_INVENTORY_MAX && FF_TOWN_PARTS == FF_PARTS_MAX, "town bag and parts");
_Static_assert(FF_TOWN_BANK == FF_BANK_SLOTS * FF_BANK_MAX && FF_TOWN_BANKS == FF_BANK_SLOTS, "town bank");
_Static_assert(FF_TOWN_DONE == FF_MAX_COMPLETE_QUEST && FF_TOWN_QUESTS == FF_MAX_QUEST, "town quests");
_Static_assert(FF_JOB_SKILL_COUNT <= FF_TOWN_SKILLS, "town skills");

#define FF_TOWN_ROSTER 64
#define FF_TOWN_SPACE ((aabb){{0.0f, -1000.0f, -16384.0f}, {16384.0f, 4000.0f, 0.0f}}) // Madrigal: x east, z south of 0
#define FF_TOWN_MENU_RANGE_SQ 1024.0f // MAX_LEN_MOVER_MENU (npchecker.h:4), squared metres
#define FF_TOWN_PICKUP_RANGE 4.0f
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
  u64 rng;         // the character's dice, so a reconnect does not replay its rolls
  u32 connection;  // while live: the connection playing it
  b32 live;
} FfTownSave;

// server: every character that ever joined, keyed by its player; a key of 0 is a free slot
ECS_COMPONENT_TYPEDEF(FfRoster);
typedef struct FfRoster {
  FfTownSave *saves;
  u32 count;
  CString path;  // where it is kept on disk (NULL: memory only)
  f64 saved_at;  // server seconds of the last write
} FfRoster;

#define FF_TOWN_ROSTER_MAGIC 0x53524646u // "FFRS"
#define FF_TOWN_ROSTER_VERSION 2u
#define FF_TOWN_ROSTER_SECONDS 30.0     // between two writes while anyone plays
#define FF_TOWN_GUEST_BIT (1ull << 62)  // a guest key's roster key; a verified player's has bit 63

typedef struct {
  u32 magic, version, save_size, count;
} FfTownRosterHeader;

// the roster on disk: a header, then every character as the server keeps it, written whole and atomically
static b32 ff_town_roster_write(FfRoster *r, f64 now) {
  r->saved_at = now;
  if (!r->path) return false;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  u64 len = sizeof(FfTownRosterHeader) + (u64)r->count * sizeof(FfTownSave);
  u8 *buf = ALLOC_ARRAY(&ta.allocator, u8, len);
  *(FfTownRosterHeader *)buf = (FfTownRosterHeader){FF_TOWN_ROSTER_MAGIC, FF_TOWN_ROSTER_VERSION, sizeof(FfTownSave), r->count};
  FfTownSave *out = (FfTownSave *)(buf + sizeof(FfTownRosterHeader));
  for (u32 i = 0; i < r->count; ++i) out[i] = r->saves[i], out[i].live = false, out[i].connection = 0;
  b32 ok = os_write_file_atomic(r->path, buf, len, OS_WRITE_ATOMIC_DURABLE) == OS_WRITE_OK;
  tctx_temp_allocator_end(ta);
  if (!ok) log_error("Flaris: the roster could not be written to %", fmt_cstr(r->path));
  return ok;
}

// the roster a server starts with: the file's, when it is one this build wrote
static void ff_town_roster_read(FfRoster *r, Allocator *a) {
  if (!r->path) return;
  PlatformFileData f = os_read_file(r->path, a);
  if (!f.success || !f.buffer_len) {
    if (f.success) ALLOC_FREE(a, f.buffer);
    log_info("Flaris: no roster at %; the town starts empty", fmt_cstr(r->path));
    return;
  }
  const FfTownRosterHeader *h = (const FfTownRosterHeader *)f.buffer;
  if (f.buffer_len < sizeof *h || h->magic != FF_TOWN_ROSTER_MAGIC || h->version != FF_TOWN_ROSTER_VERSION ||
      h->save_size != sizeof(FfTownSave) || h->count > FF_TOWN_ROSTER ||
      f.buffer_len != sizeof *h + (u64)h->count * sizeof(FfTownSave)) {
    log_error("Flaris: % is not a roster this build reads; the town starts empty", fmt_cstr(r->path));
  } else {
    mem_cpy(r->saves, f.buffer + sizeof *h, h->count * sizeof(FfTownSave));
    r->count = h->count;
    log_info("Flaris: % characters from %", fmt_u32(r->count), fmt_cstr(r->path));
  }
  ALLOC_FREE(a, f.buffer);
}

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
  i32 tutorial; // the guide chapter last sent
  b32 guest_sent;
} FfTownSeen;

// ---------- the components as the rules' state ----------

static void ff_town_items_load(FfItems *s, const FfPurse *p, const FfBank *b, const FfGear *g) {
  ff_items_init(s);
  s->penya = p->penya;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i) s->bag.slots[i] = (FfItemElem){p->item[i], p->count[i], p->hitpoint[i]};
  for (u32 i = 0; i < FF_TOWN_PARTS; ++i) s->equip[i] = (FfItemElem){g->item[i], g->item[i] ? MAX(1, g->count[i]) : 0, g->hitpoint[i]};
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
  for (u32 i = 0; i < FF_TOWN_PARTS; ++i)
    g->item[i] = s->equip[i].item, g->count[i] = s->equip[i].count, g->hitpoint[i] = s->equip[i].hitpoint;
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

// the numbers the combat formulas read: the character's stats with its gear, as ff_item_ui_stats gives the sim
static FfFighter ff_town_fighter(const FfCharacter *c, const FfItems *items) {
  FfItemsBonus b = ff_items_bonus(items);
  return (FfFighter){.level = c->level, .strength = c->str + b.stat[0], .stamina = c->sta + b.stat[1],
                     .dexterity = c->dex + b.stat[2], .intelligence = c->intl + b.stat[3], .weapon_min = b.weapon_min,
                     .weapon_max = b.weapon_max, .armor_min = b.armor_min, .armor_max = b.armor_max, .adj_def = b.adj_def};
}

// the pools against their maxima: a level reached refills them (ff_play_gain), otherwise they only clamp
static void ff_town_pools(FfCharacter *c, const FfItems *items, b32 refill) {
  FfFighter f = ff_town_fighter(c, items);
  i32 hp, mp, fp;
  ff_combat_max_pools(&f, &hp, &mp, &fp);
  c->hp = refill ? hp : MIN(c->hp, hp);
  c->mp = refill ? mp : MIN(c->mp, mp);
  c->fp = refill ? fp : MIN(c->fp, fp);
}

// the server's dice: the whole u32 range, so a bound past 2^24 (a quest drop's 3,000,000,000) is honoured
static u32 ff_town_roll(u64 *rng, u32 bound) {
  *rng = *rng * 6364136223846793005ull + 1442695040888963407ull;
  return (u32)(((*rng >> 32) * (u64)bound) >> 32);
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
  ff_town_pools(&s->character, &items, true);
  s->rng = key * 0x9e3779b97f4a7c15ull | 1u;
}

// ---------- the mobs ----------

#define FF_TOWN_SWING_SECONDS 0.5333f    // MTI_ATK1_01 of the male mover: the clip ff_play_action times a swing by
#define FF_TOWN_CLEANHIT_SECONDS 1.6667f // MTI_VAG_ONE_CLEANHIT
#define FF_TOWN_SWING_SLACK 0.1f         // how early a swing may arrive against the server's clock
#define FF_TOWN_CORPSE_SECONDS 4.0f
#define FF_TOWN_FIGHT 64

_Static_assert(FF_SPAWN_POPULATION <= FF_TOWN_MOBS, "town mobs");

// server: every spawn slot's entity, and the regions' wave timers (ff_play_population)
ECS_COMPONENT_TYPEDEF(FfTownMobs);
typedef struct FfTownMobs {
  EcsEntity *entity;
  f64 region_due[FF_SPAWN_SPEC_COUNT];
  b32 half_wave[FF_SPAWN_SPEC_COUNT];
  u64 rng;
} FfTownMobs;

typedef struct {
  EcsEntity avatar;
  u32 mob, serial;
  i32 skill;
  FfFighter fighter;
} FfTownHit;

typedef struct {
  EcsEntity avatar;
  u32 spec;
  v3 pos;
} FfTownKill;

// server: this tick's accepted swings, then the deaths they caused; one writer per step, in request order
ECS_COMPONENT_TYPEDEF(FfTownFight);
typedef struct FfTownFight {
  FfTownHit hits[FF_TOWN_FIGHT];
  FfTownKill kills[FF_TOWN_FIGHT];
  u32 count, kill_count;
  u64 rng;
} FfTownFight;

// ---------- one avatar's transaction ----------

typedef struct {
  FfBody *body;
  FfGear *gear;
  FfCharacter *character;
  FfPurse *purse;
  FfBank *bank;
  FfQuestLog *log;
  FfDrops *drops;
  FfFeed *feed;
  FfAvatar *avatar;
} FfTownParts;

typedef struct {
  FfTownParts p;
  FfItems items;
  FfQuests quests;
  FfCharacter character_before;
  FfDrops drops_before;
  FfFeed feed_before;
  FfAvatar avatar_before;
  EcsWorld *world;
  EcsEntity self;
  const FfTownMobs *mobs;
  FfTownFight *fight;
  f32 now;
} FfTownCtx;

static i32 ff_town_qh_level(void *c) { return ((FfTownCtx *)c)->p.character->level; }
static i32 ff_town_qh_job(void *c) { return ((FfTownCtx *)c)->p.character->job; }
static i32 ff_town_qh_sex(void *c) { return ((FfTownCtx *)c)->p.character->sex; }
static i64 ff_town_qh_gold(void *c) { return ff_items_penya(&((FfTownCtx *)c)->items); }
// GetExpPercent (MoverParam.cpp L484-490): hundredths of a percent
static i32 ff_town_qh_exp_percent(void *c) {
  const FfCharacter *ch = ((FfTownCtx *)c)->p.character;
  i64 next = ff_town_next_xp(ch);
  return next ? (i32)(ch->xp * 10000 / next) : 0;
}
static i32 ff_town_qh_item_count(void *c, u32 item) { return ff_items_quest_count(&((FfTownCtx *)c)->items, item); }
// GetSkillLevel over the character's job skills
static i32 ff_town_qh_skill_level(void *c, u32 skill) {
  const FfCharacter *ch = ((FfTownCtx *)c)->p.character;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i)
    if (ff_job_skills[i].id == skill) return ch->skill[i];
  return 0;
}
static i32 ff_town_qh_empty_slots(void *c) {
  const FfItemContainer *bag = &((FfTownCtx *)c)->items.bag;
  i32 n = 0;
  for (u32 i = 0; i < bag->size; ++i) n += !bag->slots[i].item;
  return n;
}
static b32 ff_town_qh_create_item(void *c, u32 item, i32 count) {
  FfTownCtx *x = c;
  if (!ff_items_create(&x->items, item, count)) return false;
  ff_town_feed(x->p.feed, FF_FEED_ITEM, item, count);
  return true;
}
static void ff_town_qh_remove_item(void *c, u32 item, i32 count) {
  FfTownCtx *x = c;
  i32 n = ff_items_quest_remove(&x->items, item, count);
  if (n) ff_town_feed(x->p.feed, FF_FEED_ITEM, item, -n);
}
static void ff_town_qh_add_gold(void *c, i32 amount) {
  FfTownCtx *x = c;
  if (ff_items_add_penya(&x->items, amount)) ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, amount);
}
static void ff_town_qh_add_exp(void *c, i64 amount) { FfTownCtx *x = c; ff_town_gain(x->p.character, x->p.feed, amount); }
static void ff_town_qh_add_skill_points(void *c, i32 amount) { ((FfTownCtx *)c)->p.character->skill_points += amount; }
static u32 ff_town_qh_random(void *c, u32 bound) { return ff_town_roll(&((FfTownCtx *)c)->p.avatar->rng, bound); }
static void ff_town_qh_event(void *c, CString kind, u32 quest, i32 a, i32 b) {
  FfTownCtx *x = c;
  if (cstr_equal(kind, "quest_begin") || cstr_equal(kind, "quest_state") || cstr_equal(kind, "quest_complete"))
    ff_town_feed(x->p.feed, FF_FEED_QUEST, quest, cstr_equal(kind, "quest_begin") ? FF_QS_BEGIN : a);
  (void)b;
}
static i32 ff_town_qh_tutorial(void *c) { return ((FfTownCtx *)c)->p.character->tutorial; }

static FfQuestHost ff_town_host(FfTownCtx *x) {
  return (FfQuestHost){x, ff_town_qh_level, ff_town_qh_job, ff_town_qh_sex, ff_town_qh_gold, ff_town_qh_exp_percent,
                       ff_town_qh_item_count, ff_town_qh_skill_level, ff_town_qh_empty_slots, ff_town_qh_create_item,
                       ff_town_qh_remove_item, ff_town_qh_add_gold, ff_town_qh_add_exp, ff_town_qh_add_skill_points,
                       ff_town_qh_random, ff_town_qh_event, ff_town_qh_tutorial};
}

// the components as the rules' state, with what a refusal puts back
static void ff_town_open(FfTownCtx *x) {
  ff_town_items_load(&x->items, x->p.purse, x->p.bank, x->p.gear);
  ff_town_quests_load(&x->quests, x->p.log, ff_town_host(x));
  x->character_before = *x->p.character, x->drops_before = *x->p.drops, x->feed_before = *x->p.feed;
  x->avatar_before = *x->p.avatar;
}

// a refused request, or a quest log the component cannot hold, keeps nothing of what the request changed
static void ff_town_commit(FfTownCtx *x, u32 refused, u32 op) {
  if (!refused && !ff_town_quests_store(&x->quests, x->p.log)) refused = FF_TID_QUEST_CONDITION;
  if (!refused) {
    ff_town_items_store(&x->items, x->p.purse, x->p.bank, x->p.gear);
    return;
  }
  *x->p.character = x->character_before, *x->p.drops = x->drops_before, *x->p.feed = x->feed_before;
  *x->p.avatar = x->avatar_before;
  ff_town_feed(x->p.feed, FF_FEED_REFUSED, refused, (i32)op);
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
  if (npc >= FF_NPC_COUNT) return false;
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
  if (!ff_town_npc_close(npc, FF_MMI_TRADE, x->p.body->pos)) return FF_TID_RANGE;
  const FfShopItem *it = entry < ARRAY_SIZE(ff_shop_items) ? &ff_shop_items[entry] : NULL;
  const FfItemProp *p = it && cstr_equal(it->npc, ff_npcs[npc].key) ? ff_item_prop(it->item) : NULL;
  if (!p) return FF_TID_INVALID;
  count = MIN(count, it->count);
  i32 cost = MAX(1, (i32)p->cost);
  count = MIN(count, x->items.penya / cost);
  if (count <= 0) return FF_TID_LACKMONEY;
  if (!ff_items_create(&x->items, p->id, count)) return FF_TID_LACKSPACE;
  ff_items_add_penya(&x->items, -cost * count);
  ff_town_feed(x->p.feed, FF_FEED_ITEM, p->id, count);
  ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, -cost * count);
  return 0;
}

static FfItemsWearer ff_town_wearer(FfTownCtx *x) {
  FfCharacter *c = x->p.character;
  FfFighter f = ff_town_fighter(c, &x->items);
  FfItemsWearer w = {.level = c->level, .job = c->job, .sex = c->sex, .now = x->now, .points = {&c->hp, &c->mp, &c->fp}};
  ff_combat_max_pools(&f, &w.max_points[0], &w.max_points[1], &w.max_points[2]);
  return w;
}

// ff_play_action and ff_play_impact on the server: a live mob of that spawn in the weapon's or the skill's reach, the
// last swing's clip over, and for Clean Hit its learned level, the character's level and the FP; the hit itself
// lands in ff_town_resolve
static u32 ff_town_attack(FfTownCtx *x, u32 slot, u32 serial, u32 skill, f64 now) {
  if (slot >= FF_SPAWN_POPULATION || skill > 1) return FF_TID_INVALID;
  const FfMob *m = ecs_component_get(x->world, x->mobs->entity[slot], FfMob);
  if (!m || m->state != FF_TOWN_MOB_ALIVE || m->serial != serial) return FF_TID_TARGET;
  FfCharacter *c = x->p.character;
  FfAvatar *a = x->p.avatar;
  const FfSkillSpec *k = skill ? &ff_skill_specs[0] : NULL;
  v3 at = x->p.body->pos, to = {m->pos.x, at.y, m->pos.z};
  if (!ff_combat_reach(at, to, k ? k->reach : ff_job_specs[0].reach, ff_player_spec.radius, ff_mob_specs[m->spec].radius))
    return FF_TID_RANGE;
  if (now < a->attack_ready - FF_TOWN_SWING_SLACK || x->fight->count == FF_TOWN_FIGHT) return FF_TID_TOOFAST;
  FfFighter f = ff_town_fighter(c, &x->items);
  if (k) {
    i32 learned = 0;
    for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) learned = ff_job_skills[i].id == k->id ? c->skill[i] : learned;
    if (!learned || c->level < k->level || c->fp < MAX(0, k->fp) || c->mp < MAX(0, k->mp)) return FF_TID_SKILL;
    c->fp -= MAX(0, k->fp);
    c->mp -= MAX(0, k->mp);
  }
  a->attack_ready = now + (k ? FF_TOWN_CLEANHIT_SECONDS : FF_TOWN_SWING_SECONDS / ff_combat_attack_speed(&f));
  x->fight->hits[x->fight->count++] =
      (FfTownHit){.avatar = x->self, .mob = slot, .serial = serial, .skill = (i32)skill, .fighter = f};
  return 0;
}

// CMover::DoDie for the avatar whose hit killed the mob: experience by the level gap, the Penya drop where the mob
// fell, and the quest kill counters and drops (Mover.cpp:5287-5323, 7726-7747)
static void ff_town_die(FfTownCtx *x, const FfTownKill *k) {
  const FfMobSpec *m = &ff_mob_specs[k->spec];
  FfCharacter *c = x->p.character;
  i32 delta = c->level - m->level;
  i32 chance = delta <= 1 ? 100 : delta == 2 ? 80 : delta <= 4 ? 60 : delta <= 7 ? 30 : 10;
  if ((i32)ff_town_roll(&x->p.avatar->rng, 100) < chance) {
    i32 amount = m->gold_min + (m->gold_max > m->gold_min ? (i32)ff_town_roll(&x->p.avatar->rng, (u32)(m->gold_max - m->gold_min)) : 0);
    amount = amount * (delta <= 2 ? 100 : delta <= 4 ? 80 : delta <= 7 ? 65 : 50) / 100;
    FfDrops *d = x->p.drops;
    u32 at = d->next_serial % FF_TOWN_DROPS;
    if (amount > 0) {
      d->serial[at] = ++d->next_serial, d->amount[at] = amount, d->expires[at] = x->now + FF_TOWN_DROP_SECONDS;
      d->x[at] = k->pos.x, d->y[at] = k->pos.y, d->z[at] = k->pos.z;
    }
  }
  i32 level = c->level;
  f64 fraction = delta <= 0 ? 1 : delta <= 2 ? .7 : delta <= 4 ? .4 : .1;
  ff_town_gain(c, x->p.feed, MIN((i64)(m->xp * fraction), ff_level_specs[c->level].cap));
  ff_quests_on_kill(&x->quests, m->id);
  ff_town_pools(c, &x->items, c->level > level);
}

static u32 ff_town_pickup(FfTownCtx *x, u32 serial) {
  FfDrops *d = x->p.drops;
  for (u32 i = 0; serial && i < FF_TOWN_DROPS; ++i) {
    if (d->serial[i] != serial) continue;
    if (v3_distancesq((v3){d->x[i], d->y[i], d->z[i]}, x->p.body->pos) > FF_TOWN_PICKUP_RANGE * FF_TOWN_PICKUP_RANGE)
      return FF_TID_RANGE;
    if (!ff_items_add_penya(&x->items, d->amount[i])) return FF_TID_INVALID;
    ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, d->amount[i]);
    d->serial[i] = 0, d->amount[i] = 0;
    return 0;
  }
  return FF_TID_INVALID;
}

// one request, in the checks of its CDPSrvr handler; 0 when it happened, else the refusal
static u32 ff_town_request(FfTownCtx *x, const FfInput *in, f64 now) {
  v3 at = x->p.body->pos;
  switch (in->op) {
  case FF_REQ_BUY: return ff_town_buy(x, in->a, in->b, (i32)in->d);
  case FF_REQ_SELL: {
    if (!ff_town_npc_close(in->a, FF_MMI_TRADE, at)) return FF_TID_RANGE;
    u32 item = in->b < FF_TOWN_BAG ? x->items.bag.slots[in->b].item : 0;
    i32 before = x->items.penya, n = ff_items_sell(&x->items, in->b, (i32)in->c);
    if (!n) return FF_TID_INVALID;
    ff_town_feed(x->p.feed, FF_FEED_ITEM, item, -n);
    ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, x->items.penya - before);
    return 0;
  }
  case FF_REQ_USE: {
    u32 item = in->a < FF_TOWN_BAG ? x->items.bag.slots[in->a].item : 0;
    const FfItemProp *p = ff_item_prop(item);
    if (!p || !ff_items_use(&x->items, in->a, ff_town_wearer(x))) return FF_TID_CANNOT_EQUIP;
    ff_town_feed(x->p.feed, p->parts >= 0 ? FF_FEED_EQUIP : FF_FEED_USED, item, p->parts);
    return 0;
  }
  case FF_REQ_TAKE_OFF: return ff_items_take_off(&x->items, (i32)in->a) ? 0 : FF_TID_LACKSPACE;
  // the bank: only the character's own slot of the account's three; the other two belong to characters this roster
  // does not hold
  case FF_REQ_BANK_PUT:
    if (!ff_town_npc_close(in->a, FF_MMI_BANKING, at)) return FF_TID_RANGE;
    return in->b == 0 && ff_items_bank_put(&x->items, 0, in->c, (i32)in->d) ? 0 : FF_TID_INVALID;
  case FF_REQ_BANK_GET:
    if (!ff_town_npc_close(in->a, FF_MMI_BANKING, at)) return FF_TID_RANGE;
    return in->b == 0 && ff_items_bank_get(&x->items, 0, in->c, (i32)in->d) ? 0 : FF_TID_LACKSPACE;
  case FF_REQ_BANK_PENYA:
    if (!ff_town_npc_close(in->a, FF_MMI_BANKING, at)) return FF_TID_RANGE;
    return in->b == 0 && ff_items_bank_penya(&x->items, 0, (i32)in->c) ? 0 : FF_TID_INVALID;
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
    i32 level = x->p.character->level;
    if (!ff_quest_end(&x->quests, in->b, true, ff_town_pack_max)) return FF_TID_QUEST_NOSPACE;
    ff_town_pools(x->p.character, &x->items, x->p.character->level > level);
    return 0;
  }
  case FF_REQ_ATTACK: return ff_town_attack(x, in->a, in->b, in->c, now);
  case FF_REQ_PICKUP: return ff_town_pickup(x, in->a);
  case FF_REQ_STATS: {
    FfCharacter *c = x->p.character;
    i32 *const stat[FF_STAT_COUNT] = {&c->str, &c->sta, &c->dex, &c->intl};
    const i32 add[FF_STAT_COUNT] = {(i32)in->a, (i32)in->b, (i32)in->c, (i32)in->d};
    return ff_stats_spend(&c->stat_points, stat, add) ? 0 : FF_TID_INVALID;
  }
  case FF_REQ_SKILLS: {
    const i32 level[FF_TOWN_SKILLS] = {(i32)in->a, (i32)in->b, (i32)in->c, (i32)in->d};
    return ff_skills_spend(x->p.character->skill, &x->p.character->skill_points, level) ? 0 : FF_TID_INVALID;
  }
  // CDPSrvr::OnTutorialState (DPSrvr.cpp:11808): the guide chapter the client reached, which v15 also takes on the
  // client's word once it is signed with the character's name
  case FF_REQ_TUTORIAL: x->p.character->tutorial = (i32)MIN(in->a, 1000u); return 0;
  default: return FF_TID_INVALID;
  }
}

static b32 ff_town_inside(v3 p) {
  aabb box = FF_TOWN_SPACE;
  return p.x >= box.min.x && p.x <= box.max.x && p.y >= box.min.y && p.y <= box.max.y && p.z >= box.min.z && p.z <= box.max.z;
}

// the reported position, moved at most the run speed the ticks since the last one allow, height included; a
// position outside the world (or not a number) is ignored
static void ff_town_move(FfBody *body, FfAvatar *a, const FfInput *in) {
  a->budget = MIN(a->budget + ff_player_spec.speed * FF_TOWN_MOVE_SLACK / 60.0f, FF_TOWN_MOVE_BUDGET);
  if ((in->pos.x == 0 && in->pos.z == 0) || !ff_town_inside(in->pos) || !(in->yaw == in->yaw)) return;
  v3 step = v3_sub(in->pos, body->pos);
  f32 length = v3_length(step);
  if (length > a->budget) step = v3_scale(step, a->budget / length), length = a->budget;
  a->budget -= length;
  body->pos = v3_add(body->pos, step);
  body->yaw = in->yaw;
}

#define FF_TOWN_PARTS_OF(i)                                                                                           \
  ((FfTownParts){.body = ecs_sys_get_component_mut(FfBody, i), .gear = ecs_sys_get_component_mut(FfGear, i),        \
                 .character = ecs_sys_get_component_mut(FfCharacter, i), .purse = ecs_sys_get_component_mut(FfPurse, i), \
                 .bank = ecs_sys_get_component_mut(FfBank, i), .log = ecs_sys_get_component_mut(FfQuestLog, i),      \
                 .drops = ecs_sys_get_component_mut(FfDrops, i), .feed = ecs_sys_get_component_mut(FfFeed, i),       \
                 .avatar = ecs_sys_get_component_mut(FfAvatar, i)})

// server: the spawn regions' waves (ff_play_population, standing at the region's height: the server has no terrain)
// and the corpses' end; the fight list starts each tick empty
ecs_system(ff_town_mobs, EcsInOut(FfMob), EcsResInOut(FfTownMobs), EcsResInOut(FfTownFight), EcsResIn(NetSimTime)) {
  FfTownMobs *ms = ecs_sys_get_resource_mut(FfTownMobs);
  FfTownFight *fight = ecs_sys_get_resource_mut(FfTownFight);
  fight->count = fight->kill_count = 0;
  f64 now = (f64)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step) / 60.0;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfMob **by = ALLOC_ARRAY(&ta.allocator, FfMob *, FF_SPAWN_POPULATION);
  for (i32 i = 0; i < it->count; i++) {
    FfMob *m = ecs_sys_get_component_mut(FfMob, i);
    if (m->slot < FF_SPAWN_POPULATION) by[m->slot] = m;
    if (m->state == FF_TOWN_MOB_CORPSE && now >= m->died + FF_TOWN_CORPSE_SECONDS) m->state = FF_TOWN_MOB_EMPTY;
  }
  u32 base = 0;
  for (i32 k = 0; k < FF_SPAWN_SPEC_COUNT; k++) {
    const FfSpawnSpec *g = &ff_spawn_specs[k];
    if (now >= ms->region_due[k]) {
      ms->region_due[k] = now + 1 + (i32)(g->seconds * (50 + (i32)ff_town_roll(&ms->rng, 100)) / 100);
      i32 avail = ms->half_wave[k] ? g->count / 2 : g->count;
      ms->half_wave[k] = !ms->half_wave[k];
      for (i32 j = 0; j < g->count; j++) avail -= by[base + j] && by[base + j]->state != FF_TOWN_MOB_EMPTY;
      for (i32 j = 0; j < g->count && avail > 0; j++) {
        FfMob *m = by[base + j];
        if (!m || m->state != FF_TOWN_MOB_EMPTY) continue;
        m->pos = (v3){g->xmin + (i32)ff_town_roll(&ms->rng, (u32)MAX(1, (i32)(g->xmax - g->xmin))), g->y,
                      g->zmax - (i32)ff_town_roll(&ms->rng, (u32)MAX(1, (i32)(g->zmax - g->zmin)))};
        m->state = FF_TOWN_MOB_ALIVE;
        m->hp = m->max_hp;
        ++m->serial;
        --avail;
      }
    }
    base += (u32)g->count;
  }
  tctx_temp_allocator_end(ta);
}

// a guest's first request names the key its browser or machine keeps: the character saved under it replaces the
// new one the connection was given, or the new one is kept under that key. A verified player's key stands
static void ff_town_claim(FfRoster *r, FfTownParts p, u64 guest) {
  FfAvatar *a = p.avatar;
  if (a->verified || a->claimed || !guest || a->slot >= r->count) {
    a->claimed = true;
    return;
  }
  a->claimed = true;
  u64 key = (guest & ~(3ull << 62)) | FF_TOWN_GUEST_BIT;
  FfTownSave *mine = &r->saves[a->slot];
  u32 slot = 0;
  while (slot < r->count && r->saves[slot].key != key) ++slot;
  if (slot == r->count) {
    mine->key = key;
    return;
  }
  FfTownSave *s = &r->saves[slot];
  if (s->live) {
    log_warn("Flaris: guest character % is already playing; connection % keeps a new one", fmt_u32(slot), fmt_u32(a->connection));
    return;
  }
  *mine = (FfTownSave){0};
  s->live = true, s->connection = a->connection;
  a->slot = slot, a->rng = s->rng;
  *p.body = s->body, *p.gear = s->gear, *p.character = s->character, *p.purse = s->purse, *p.bank = s->bank;
  *p.log = s->quests;
  log_info("Flaris: connection % plays guest character % (level %, % Penya)", fmt_u32(a->connection), fmt_u32(slot),
           fmt_i32(s->character.level), fmt_i32(s->purse.penya));
}

// server, simulate: each avatar's movement and request, its recovery, then its character into the roster
ecs_system(ff_town_tick, EcsIn(FfInput), EcsIn(NetGhost), EcsInOut(FfAvatar), EcsInOut(FfBody), EcsInOut(FfGear),
           EcsInOut(FfCharacter), EcsInOut(FfPurse), EcsInOut(FfBank), EcsInOut(FfQuestLog), EcsInOut(FfDrops),
           EcsInOut(FfFeed), EcsResIn(NetSimTime), EcsResInOut(FfRoster), EcsResIn(FfTownSide), EcsResIn(FfTownMobs),
           EcsResInOut(FfTownFight), ecs_deps(EcsExternIn(FfMob))) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  f64 now = (f64)tick / 60.0;
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  NetcodeServer *srv = ecs_sys_get_resource(FfTownSide)->srv;
  for (i32 i = 0; i < it->count; i++) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    if (in->request.count && in->op == FF_REQ_GUEST) {
      ff_town_claim(roster, FF_TOWN_PARTS_OF(i), (u64)in->b << 32 | in->a);
      continue;
    }
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownCtx *x = ALLOC(&ta.allocator, FfTownCtx);
    *x = (FfTownCtx){.p = FF_TOWN_PARTS_OF(i), .world = it->world, .self = it->entities[i],
                     .mobs = ecs_sys_get_resource(FfTownMobs), .fight = ecs_sys_get_resource_mut(FfTownFight), .now = (f32)now};
    FfTownParts p = x->p;
    ff_town_move(p.body, p.avatar, in);
    ff_town_open(x);
    // drops past their time go before any pickup is weighed
    for (u32 d = 0; d < FF_TOWN_DROPS; ++d)
      if (p.drops->serial[d] && p.drops->expires[d] < x->now) p.drops->serial[d] = 0, p.drops->amount[d] = 0;
    x->drops_before = *p.drops;
    u32 refused = 0;
    if (in->request.count) {
      // a swing the fight list kept stays in it only if the transaction stands
      u32 hits = x->fight->count;
      refused = ff_town_request(x, in, now);
      if (refused) x->fight->count = hits;
    }
    ff_quests_on_move(&x->quests, 1, p.body->pos.x, -p.body->pos.z);
    ff_town_commit(x, refused, in->op);
    if (now >= p.avatar->recovery_at) {
      FfFighter f = ff_town_fighter(p.character, &x->items);
      i32 hp, mp, fp;
      ff_combat_max_pools(&f, &hp, &mp, &fp);
      if (p.character->hp > 0) ff_combat_recovery(&f, hp, mp, fp, &p.character->hp, &p.character->mp, &p.character->fp);
      p.avatar->recovery_at = now + 3;
    }
    ff_town_pools(p.character, &x->items, false);
    tctx_temp_allocator_end(ta);
    if (p.avatar->slot < roster->count) {
      FfTownSave *s = &roster->saves[p.avatar->slot];
      s->body = *p.body, s->gear = *p.gear, s->character = *p.character, s->purse = *p.purse, s->bank = *p.bank;
      s->quests = *p.log, s->rng = p.avatar->rng;
    }
    u32 owner = ecs_sys_get_component(NetGhost, i)->owner;
    if (srv && owner) netcode_server_set_view(srv, owner - 1, p.body->pos, 400.0f);
  }
  if (it->count && now >= roster->saved_at + FF_TOWN_ROSTER_SECONDS) ff_town_roster_write(roster, now);
}

// ff_play_strike on the server: this tick's swings against each mob in request order; the killing swing's avatar is
// the one credited (CMover::DoDie)
ecs_system(ff_town_resolve, EcsInOut(FfMob), EcsResInOut(FfTownFight), EcsResIn(NetSimTime)) {
  FfTownFight *f = ecs_sys_get_resource_mut(FfTownFight);
  if (!f->count) return;
  f64 now = (f64)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step) / 60.0;
  for (i32 i = 0; i < it->count; i++) {
    FfMob *m = ecs_sys_get_component_mut(FfMob, i);
    for (u32 k = 0; k < f->count; k++) {
      FfTownHit *h = &f->hits[k];
      if (h->mob != m->slot || h->serial != m->serial || m->state != FF_TOWN_MOB_ALIVE) continue;
      const FfMobSpec *spec = &ff_mob_specs[m->spec];
      h->fighter.seed = (u32)(f->rng >> 32) | 1u;
      i32 damage = h->skill ? ff_combat_skill_damage(&h->fighter, &ff_skill_specs[0], spec) : ff_combat_basic(&h->fighter, spec, false);
      ff_town_roll(&f->rng, 1);
      if (!damage) continue;
      m->hp -= MIN(damage, m->hp);
      ++m->hits;
      if (m->hp > 0) continue;
      m->state = FF_TOWN_MOB_CORPSE;
      m->died = (f32)now;
      if (f->kill_count < FF_TOWN_FIGHT) f->kills[f->kill_count++] = (FfTownKill){.avatar = h->avatar, .spec = m->spec, .pos = m->pos};
    }
  }
}

// server: each death's experience, drop and quest credit on the avatar that dealt it
ecs_system(ff_town_credit, EcsInOut(FfAvatar), EcsInOut(FfBody), EcsInOut(FfGear), EcsInOut(FfCharacter), EcsInOut(FfPurse),
           EcsInOut(FfBank), EcsInOut(FfQuestLog), EcsInOut(FfDrops), EcsInOut(FfFeed), EcsResIn(FfTownFight),
           EcsResIn(NetSimTime), EcsResInOut(FfRoster)) {
  const FfTownFight *f = ecs_sys_get_resource(FfTownFight);
  if (!f->kill_count) return;
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  f32 now = (f32)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step) / 60.0f;
  for (i32 i = 0; i < it->count; i++) {
    for (u32 k = 0; k < f->kill_count; k++) {
      if (f->kills[k].avatar != it->entities[i]) continue;
      TempAllocator ta = tctx_temp_allocator_begin(NULL);
      FfTownCtx *x = ALLOC(&ta.allocator, FfTownCtx);
      *x = (FfTownCtx){.p = FF_TOWN_PARTS_OF(i), .world = it->world, .self = it->entities[i], .now = now};
      ff_town_open(x);
      ff_town_die(x, &f->kills[k]);
      ff_town_commit(x, 0, FF_REQ_ATTACK);
      FfTownParts p = x->p;
      tctx_temp_allocator_end(ta);
      if (p.avatar->slot < roster->count) {
        FfTownSave *s = &roster->saves[p.avatar->slot];
        s->character = *p.character, s->purse = *p.purse, s->bank = *p.bank, s->gear = *p.gear, s->quests = *p.log;
        s->rng = p.avatar->rng;
      }
    }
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
    if (slot == roster->count)
      for (u32 k = 0; k < roster->count && slot == roster->count; ++k) slot = roster->saves[k].key ? slot : k;
    b32 fresh = slot == roster->count || !roster->saves[slot].key;
    if (slot < roster->count && roster->saves[slot].live) {
      log_warn("Flaris: character % is already playing; connection % gets no avatar", fmt_u32(slot), fmt_u32(c->id));
      continue;
    }
    if (fresh) {
      if (slot == FF_TOWN_ROSTER) {
        log_error("Flaris: the roster holds % characters; connection % gets no avatar", fmt_u32(FF_TOWN_ROSTER), fmt_u32(c->id));
        continue;
      }
      ff_town_new(&roster->saves[slot], key);
      roster->count = MAX(roster->count, slot + 1);
    }
    FfTownSave *s = &roster->saves[slot];
    s->live = true, s->connection = c->id;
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
    ecs_component_set(it->world, e, FfAvatar, {.connection = c->id, .slot = slot, .rng = s->rng, .budget = FF_TOWN_MOVE_BUDGET,
                                               .verified = (key >> 63) != 0});
    ecs_component_set(it->world, e, NetGhost, {.type = NET_GHOST_ID(FfAvatarGhost), .owner = NET_OWNER(c->id)});
    if (srv) netcode_server_set_view(srv, c->id, s->body.pos, 400.0f);
    log_info("Flaris: connection % plays character % (level %, % Penya)", fmt_u32(c->id), fmt_u32(slot),
             fmt_i32(s->character.level), fmt_i32(s->purse.penya));
  }
}

// server: a leaving connection's character is already saved by the tick; its slot may join again. The netcode
// destroys the avatar the connection owned
ecs_system(ff_town_leave, EcsIn(NetConnection), EcsWith(NetConnectionLeft), EcsResInOut(FfRoster), EcsResIn(NetSimTime)) {
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  f64 now = (f64)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step) / 60.0;
  for (i32 i = 0; i < it->count; i++) {
    const NetConnection *c = ecs_sys_get_component(NetConnection, i);
    for (u32 k = 0; k < roster->count; ++k) {
      FfTownSave *s = &roster->saves[k];
      if (!s->live || s->connection != c->id) continue;
      s->live = false;
      log_info("Flaris: connection % left; character % kept (level %, % Penya)", fmt_u32(c->id), fmt_u32(k),
               fmt_i32(s->character.level), fmt_i32(s->purse.penya));
    }
  }
  if (it->count) ff_town_roster_write(roster, now);
}

// both worlds' simulate: the server joins, spawns, ticks avatars, resolves their swings and credits the deaths; a
// client predicts nothing of the town
static void ff_town_schedule(EcsWorld *w, b32 server) {
  if (!server) return;
  ecs_schedule_single(w, ff_town_leave);
  ecs_schedule_single(w, ff_town_join);
  ecs_schedule_single(w, ff_town_mobs);
  ecs_schedule_single(w, ff_town_tick);
  ecs_schedule_single(w, ff_town_resolve);
  ecs_schedule_single(w, ff_town_credit);
}

// --roster <file>, else roster.bin in this user's app data for the game, else beside the process
static CString ff_town_roster_path(u32 argc, const char *const *argv, Allocator *a) {
  for (u32 i = 0; i + 1 < argc; ++i)
    if (cstr_equal((CString)argv[i], "--roster")) return str_to_cstr(str_format(a, "%", fmt_cstr((CString)argv[i + 1])), a);
  char *dir = ALLOC_ARRAY(a, char, 1024);
  u32 n = os_app_data_dir("flaris", dir, 1000);
  return n ? str_to_cstr(str_format(a, "%/roster.bin", fmt_cstr(dir)), a) : "flaris-roster.bin";
}

// the server world's resources and its mobs: one ghost per spawn slot, empty until its region's first wave
static void ff_town_server_init(EcsWorld *w, Allocator *al, CString roster_path) {
  ecs_resource_set(w, FfRoster, {.saves = ALLOC_ARRAY(al, FfTownSave, FF_TOWN_ROSTER), .path = roster_path});
  ff_town_roster_read(ecs_resource_get_mut(w, FfRoster), al);
  ecs_resource_set(w, FfTownSide, {0});
  ecs_resource_set(w, FfTownFight, {.rng = 0x5eed5eedull});
  EcsEntity *entity = ALLOC_ARRAY(al, EcsEntity, FF_SPAWN_POPULATION);
  u32 slot = 0;
  for (i32 k = 0; k < FF_SPAWN_SPEC_COUNT; k++) {
    const FfSpawnSpec *g = &ff_spawn_specs[k];
    for (i32 j = 0; j < g->count; j++, slot++) {
      entity[slot] = ecs_entity_create(w);
      ecs_component_set(w, entity[slot], FfMob, {.pos = {g->x, g->y, g->z}, .slot = slot, .spec = (u32)g->spec,
                                                .max_hp = ff_mob_specs[g->spec].hp});
      ecs_component_set(w, entity[slot], NetGhost, {.type = NET_GHOST_ID(FfMobGhost)});
    }
  }
  ecs_resource_set(w, FfTownMobs, {.entity = entity, .rng = 0x6d6f6273ull});
}

#endif
