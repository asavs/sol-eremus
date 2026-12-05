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
#include "play_equipment.h"
#include "models.h"
#include "world.h"
#include "navigation.h"
#include "collision.h"
#include "player_motion.h"
#include "motion_world.h"
#include "flight_motion.h"
#include "lib/hztext.h"
#include "generated/flyff/town_roster.gen.h"

_Static_assert(FF_TOWN_BAG == FF_INVENTORY_MAX && FF_TOWN_PARTS == FF_PARTS_MAX, "town bag and parts");
_Static_assert(FF_TOWN_BANK == FF_BANK_SLOTS * FF_BANK_MAX && FF_TOWN_BANKS == FF_BANK_SLOTS, "town bank");
_Static_assert(FF_TOWN_DONE == FF_MAX_COMPLETE_QUEST && FF_TOWN_QUESTS == FF_MAX_QUEST, "town quests");
_Static_assert(FF_JOB_SKILL_COUNT <= FF_TOWN_SKILLS, "town skills");
_Static_assert(NETCODE_PLAYER_ID_MAX == 64 && FF_TOWN_BAG == 42 && FF_TOWN_PARTS == 31 && FF_TOWN_BANK == 126 &&
               FF_TOWN_BANKS == 3 && FF_TOWN_SKILLS == 45 && FF_TOWN_QUESTS == 100 && FF_TOWN_DONE == 300 &&
               FF_TOWN_BUFFS == 28,
               "update the roster migration when changing its capacities");

#define FF_TOWN_SPACE ((aabb){{0.0f, -1000.0f, -16384.0f}, {16384.0f, 4000.0f, 0.0f}}) // Madrigal: x east, z south of 0
#define FF_TOWN_MENU_RANGE_SQ 1024.0f // MAX_LEN_MOVER_MENU (npchecker.h:4), squared metres
#define FF_TOWN_PIN_TICKS 60u // approved departure: one bank PIN compared a second (60 sim ticks) per character
#define FF_TOWN_IGNORED 0xffffffffu // a request the server takes without acting on it or answering
#define FF_TOWN_DROP_TICKS 10800u // CItem::Process: MIN(3) on the ground at 60 ticks a second (Item.cpp:550-555)
#define FF_TOWN_TUTORIAL_MAX 16 // the last chapter (nLevel) of the client's Guide.inc; S300 needs 16 (quests.h)
#define FF_TOWN_ATTACK_PROCESSES 150 // IsAttackMode: m_nAtkCnt under SEC1 * 10 (__RECOVERY10, Mover.cpp:9227-9233)
#define FF_TOWN_PROCESS 4 // ticks a world process spans: ProcessAI once, ProcessAction four times (Mover.cpp:3813-3819)
#define FF_TOWN_REVIVAL_GUARD 75 // m_nDead = PROCESS_COUNT * 5 world processes after OnRevivalLodestar (DPSrvr.cpp:1086)

// whose a saved character is: a Kaigen verified player, or the guest key one browser or machine keeps
enum { FF_TOWN_KEY_NONE, FF_TOWN_KEY_PLAYER, FF_TOWN_KEY_GUEST };

// one character as the roster keeps it between connections
typedef struct FfTownSave {
  u32 kind;                         // FF_TOWN_KEY_*; NONE is a free slot
  u32 player_len;
  u8 player[NETCODE_PLAYER_ID_MAX]; // the verified player's id
  u64 guest;                        // the guest key
  FfBody body;
  FfGear gear;
  FfCharacter character;
  FfProgress progress;
  FfPurse purse;
  FfBank bank;
  FfQuestLog quests;
  FfBuffs buffs;
  FfSkillBar skill_bar;
  b32 buffs_paused; // its buffs' totals are what was left when it went: no time passes while offline (buff.cpp:124-158)
  u32 bank_pin;   // CUser::m_szBankPass as a number: 0, the 0000 every new bank has (1. Database.sql:12539)
  u64 rng;        // the character's dice, so a reconnect does not replay its rolls
  b32 relative;   // its purse timers are seconds left, as the file keeps them, not this server's clock
  u32 connection; // while live: the connection playing it
  b32 live;
  u32 pin_tick;   // in memory only: the tick + 1 of the last PIN compared for it, kept across its connections
} FfTownSave;

// server: every character that ever joined
ECS_COMPONENT_TYPEDEF(FfRoster);
typedef struct FfRoster {
  FfTownSave *saves;
  u32 count;
  CString path;    // where it is kept on disk (NULL: memory only)
  OsFileLock lock; // <path>.lock, held while this server writes the roster
  b32 broken;      // the file could not be read: nothing is written over it
  b32 due;         // a character left: write at the next frame
  f64 saved_at;    // server seconds of the last write
  f64 retry_at;    // after a failed write
} FfRoster;

#define FF_TOWN_ROSTER_VERSION 8u
#define FF_TOWN_ROSTER_BUFFLESS 5u // a v5 file has no buffs and reads with none: an absent field reads as zero
#define FF_TOWN_ROSTER_SKILLLESS 7u // a v7 file has no first-job skills and reads with none
#define FF_TOWN_ROSTER_BARLESS 6u  // a v6 file has no Action Slot and reads with an empty one and no Action Points
#define FF_TOWN_ROSTER_SECONDS 30.0 // between two writes while anyone plays
#define FF_TOWN_ROSTER_RETRY 5.0    // after a failed write

static b32 ff_town_stack_valid(u32 item, i32 count, i32 hitpoint) {
  if (!item) return count == 0;
  const FfItemProp *p = ff_item_prop(item);
  return p && count > 0 && count <= (i32)MAX(1u, p->pack_max) && hitpoint >= 0;
}

static b32 ff_town_finite(v3 v) { return v.x == v.x && v.y == v.y && v.z == v.z && m_absf(v.x) < 1e7f && m_absf(v.y) < 1e7f && m_absf(v.z) < 1e7f; }

// ---------- buffs ----------

#define FF_TOWN_BUFF_CHECK 64u // ProcessBuff when (m_nCount & CF_SEC) == 0: CF_SEC 15 at 15 frames a second (Mover.cpp:3483-3490, 3786-3790)
#define FF_TOWN_BUFF_LOAD_MAX (60u * 60u * 60u) // a loaded common buff keeps MIN(60) minutes at most (buff.cpp:146-158)

// the SetBuffSkill or first-job skill row of a held buff: its propSkillAdd parameters are what it adds
static const FfNpcBuff *ff_town_buff_row(u32 skill, i32 level) {
  for (i32 i = 0; i < FF_NPC_BUFF_COUNT; ++i)
    if (ff_npc_buffs[i].id == skill && ff_npc_buffs[i].level == level) return &ff_npc_buffs[i];
  for (i32 i = 0; i < FF_SKILL_BUFF_COUNT; ++i)
    if (ff_skill_buffs[i].id == skill && ff_skill_buffs[i].level == level) return &ff_skill_buffs[i];
  return NULL;
}

// m_adjParamAry: the held buffs' parameters, each through SetDestParam's generic sum (ApplyParam, MoverActEvent.cpp:
// 420-431; MoverParam.cpp:2483)
static void ff_town_buff_params(FfFighter *f, const FfBuffs *bs) {
  for (u32 i = 0; i < bs->count; ++i) {
    const FfNpcBuff *b = ff_town_buff_row(bs->skill[i], bs->level[i]);
    for (u32 k = 0; b && k < 2; ++k) {
      i32 v = b->adj[k];
      switch (b->dst[k]) {
      case FF_BDST_STR: f->adj_str += v; break;
      case FF_BDST_STA: f->adj_sta += v; break;
      case FF_BDST_DEX: f->adj_dex += v; break;
      case FF_BDST_INT: f->adj_int += v; break;
      case FF_BDST_HP_MAX: f->adj_hp_max += v; break;
      case FF_BDST_MP_MAX: f->adj_mp_max += v; break;
      case FF_BDST_FP_MAX: f->adj_fp_max += v; break;
      case FF_BDST_SPEED: f->adj_speed += v; break;
      case FF_BDST_ATTACKSPEED: f->adj_attack_speed += v; break;
      case FF_BDST_BLOCK_MELEE: f->adj_block_melee += v; break;
      case FF_BDST_ADJ_HITRATE: f->adj_hitrate += v; break;
      default: break;
      }
    }
  }
}

// GetSpeed: m_fSpeed (speed factor 1) plus DST_SPEED percent of it, never below 0 (__JEFF_11, MoverParam.cpp:3276-3283)
static f32 ff_town_run_speed(const FfBuffs *bs) {
  FfFighter f = {0};
  ff_town_buff_params(&f, bs);
  f32 speed = ff_player_spec.speed;
  return f.adj_speed ? m_maxf(0, speed + speed * (f.adj_speed / 100.0f)) : speed;
}

// IBuff::GetRemain (buff.cpp:61-67) in ticks
static u32 ff_town_buff_left(const FfBuffs *bs, u32 i, u32 tick) {
  u32 elapsed = tick - bs->start[i];
  return elapsed >= bs->total[i] ? 0 : bs->total[i] - elapsed;
}

static b32 ff_town_buff_held(const FfBuffs *bs, u32 skill) {
  for (u32 i = 0; i < bs->count; ++i)
    if (bs->skill[i] == skill) return true;
  return false;
}

// the owner's buff window (CWndBuffStatus) from its latest snapshot: each held row and what is left of it at the
// server's tick; nothing ticks on the client
typedef struct {
  u32 count;
  const FfNpcBuff *row[FF_TOWN_BUFFS];
  u32 remaining_ms[FF_TOWN_BUFFS];
} FfTownBuffView;

static FfTownBuffView ff_town_buff_view(const FfBuffs *said, u32 server_tick) {
  FfTownBuffView v = {0};
  for (u32 k = 0; k < said->count && k < FF_TOWN_BUFFS; ++k) {
    const FfNpcBuff *row = ff_town_buff_row(said->skill[k], said->level[k]);
    if (!row) continue;
    v.row[v.count] = row, v.remaining_ms[v.count++] = (u32)((u64)ff_town_buff_left(said, k, server_tick) * 1000 / 60);
  }
  return v;
}

// a refusal feed entry as the client shows it: TID_GAME_NPCBUFF_LEVELLIMIT with the row's range, TID_GAME_NPCBUFF_FAILED
// with its name (DPSrvr.cpp:11142-11148, 11172-11177); empty for any other entry
static String ff_town_buff_said(Allocator *a, u32 kind, u32 skill, i32 row) {
  // rows from FF_NPC_BUFF_COUNT on are the first-job skills' buffs
  const FfNpcBuff *b = row >= 0 && row < FF_NPC_BUFF_COUNT ? &ff_npc_buffs[row]
                       : row >= FF_NPC_BUFF_COUNT && row < FF_NPC_BUFF_COUNT + FF_SKILL_BUFF_COUNT
                           ? &ff_skill_buffs[row - FF_NPC_BUFF_COUNT]
                           : NULL;
  if (b && b->id != skill) b = NULL;
  if (b && kind == FF_FEED_BUFF_LEVEL) return str_format(a, ff_npc_buff_level_text, fmt_i32(b->min_level), fmt_i32(b->max_level));
  if (b && kind == FF_FEED_BUFF_FAILED) return str_format(a, ff_npc_buff_failed_text, fmt_cstr(b->name));
  return (String){0};
}

static void ff_town_buff_drop(FfBuffs *bs, u32 i) {
  for (u32 j = i; j + 1 < bs->count; ++j)
    bs->skill[j] = bs->skill[j + 1], bs->level[j] = bs->level[j + 1], bs->start[j] = bs->start[j + 1], bs->total[j] = bs->total[j + 1];
  --bs->count;
}

// CBuffMgr::AddBuff (buff.cpp:659-738): the same skill at the same level takes the longer of the new time and what is
// left and restarts its clock (IBuff::AddTotal, :36-41), adding nothing again; a lower level is released for the new
// one, a higher one ignores the cast (false). PrepareBS makes room past MAX_SKILLBUFF_COUNT by releasing the lowest
// skill id (:769-779)
static b32 ff_town_buff_add(FfBuffs *bs, u32 skill, i32 level, u32 total, u32 tick) {
  for (u32 i = 0; i < bs->count; ++i) {
    if (bs->skill[i] != skill) continue;
    if (bs->level[i] > level) return false;
    if (bs->level[i] == level) {
      bs->total[i] = MAX(total, ff_town_buff_left(bs, i, tick)), bs->start[i] = tick;
      return true;
    }
    ff_town_buff_drop(bs, i);
    break;
  }
  if (bs->count == FF_TOWN_BUFFS) {
    u32 lowest = 0;
    for (u32 i = 1; i < bs->count; ++i) lowest = bs->skill[i] < bs->skill[lowest] ? i : lowest;
    ff_town_buff_drop(bs, lowest);
  }
  u32 n = bs->count++;
  bs->skill[n] = (u16)skill, bs->level[n] = (u8)level, bs->start[n] = tick, bs->total[n] = total;
  return true;
}

// a record a server could play: an owner, a level the tables hold, and stacks of items that exist
// an Action Slot as CWndTaskBar::CheckAddSkill keeps it (WndTaskBar.cpp:1665-1782), of learned job skills: slot 0 a
// step or a general skill, no step after it, nothing after a finish, a circle or a finish never after a general skill,
// a general skill only after one, and no gap
static b32 ff_town_bar_fits(const u8 slot[FF_TOWN_ACTION_SLOTS], const u8 *learned) {
  i32 before = FF_COMBO_NONE;
  b32 gap = false;
  for (u32 i = 0; i < FF_TOWN_ACTION_SLOTS; ++i) {
    u32 s = slot[i];
    if (!s) {
      gap = true;
      continue;
    }
    if (gap || s > FF_JOB_SKILL_COUNT || learned[s - 1] < 1) return false;
    i32 combo = ff_job_skills[s - 1].combo;
    b32 fits = i == 0 ? combo == FF_COMBO_STEP || combo == FF_COMBO_GENERAL
                      : combo != FF_COMBO_STEP && combo != FF_COMBO_NONE && before != FF_COMBO_FINISH &&
                            (combo == FF_COMBO_GENERAL) == (before == FF_COMBO_GENERAL);
    if (!fits) return false;
    before = combo;
  }
  return true;
}

static b32 ff_town_save_valid(const FfTownSave *s) {
  if (s->kind == FF_TOWN_KEY_NONE) return true;
  if (s->player_len > NETCODE_PLAYER_ID_MAX ||
      (s->kind == FF_TOWN_KEY_PLAYER ? !s->player_len : s->kind != FF_TOWN_KEY_GUEST || !s->guest))
    return false;
  const FfCharacter *c = &s->character;
  const FfProgress *g = &s->progress;
  if (c->level < 1 || c->level >= FF_LEVEL_SPEC_COUNT || g->xp < 0 || (c->sex != FF_SEX_MALE && c->sex != FF_SEX_FEMALE) ||
      c->job < 0 || c->job >= 32 || g->stat_points < 0 || g->skill_points < 0 || c->hp < 0 || g->mp < 0 || g->fp < 0 ||
      g->str < 1 || g->sta < 1 || g->dex < 1 || g->intl < 1 || g->tutorial < 0 || g->tutorial > FF_TOWN_TUTORIAL_MAX ||
      s->bank_pin > 9999)
    return false;
  // only the character's m_aJobSkill, the Vagrant's and its job's, hold levels, none past ExpertMax
  for (u32 i = 0; i < FF_TOWN_SKILLS; ++i) {
    const FfJobSkill *k = i < FF_JOB_SKILL_COUNT ? &ff_job_skills[i] : NULL;
    if (g->skill[i] && (!k || g->skill[i] > k->expert_max ||
                        (k->job != FF_JOB_VAGRANT && k->job != c->job)))
      return false;
  }
  if (s->purse.penya < 0 || !ff_town_finite(s->body.pos) || !m_isfinitef(s->body.yaw)) return false;
  for (u32 i = 0; i < ARRAY_SIZE(s->purse.cool_until); ++i)
    if (!m_isfinitef(s->purse.cool_until[i]) || s->purse.cool_until[i] < 0) return false;
  for (u32 i = 0; i < ARRAY_SIZE(s->purse.maintain_until); ++i)
    if (!m_isfinitef(s->purse.maintain_until[i]) || s->purse.maintain_until[i] < 0) return false;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i)
    if (!ff_town_stack_valid(s->purse.item[i], s->purse.count[i], s->purse.hitpoint[i])) return false;
  for (u32 i = 0; i < FF_TOWN_BANK; ++i)
    if (!ff_town_stack_valid(s->bank.item[i], s->bank.count[i], s->bank.hitpoint[i])) return false;
  for (u32 i = 0; i < FF_TOWN_BANKS; ++i)
    if (s->bank.penya[i] < 0) return false;
  for (u32 i = 0; i < FF_TOWN_PARTS; ++i)
    if (s->gear.item[i] && !ff_town_stack_valid(s->gear.item[i], MAX(1, s->gear.count[i]), s->gear.hitpoint[i])) return false;
  if (s->buffs.count > FF_TOWN_BUFFS || s->skill_bar.action_point < 0 || s->skill_bar.action_point > 100) return false;
  if (!ff_town_bar_fits(s->skill_bar.slot, s->progress.skill)) return false;
  for (u32 i = 0; i < s->buffs.count; ++i) {
    if (!ff_town_buff_row(s->buffs.skill[i], s->buffs.level[i])) return false;
    for (u32 j = 0; j < i; ++j)
      if (s->buffs.skill[j] == s->buffs.skill[i]) return false; // CBuffMgr keeps one buff per skill (buff.cpp:659-675)
  }
  return s->quests.count <= FF_TOWN_QUESTS && s->quests.done_count <= FF_TOWN_DONE;
}

static CString ff_town_beside(CString path, CString suffix, Allocator *a) {
  return str_to_cstr(str_format(a, "%%", fmt_cstr(path), fmt_cstr(suffix)), a);
}

static u32 ff_town_store_stacks(FfRosterStack *out, const u32 *item, const i32 *count, const i32 *hp, u32 cap) {
  u32 n = 0;
  for (u32 i = 0; i < cap; ++i)
    if (item[i]) out[n++] = (FfRosterStack){i, item[i], count[i], hp[i]};
  return n;
}

static b32 ff_town_restore_stacks(const FfRosterStack *in, u32 n, u32 *item, i32 *count, i32 *hp, u32 cap) {
  if (n > cap) return false;
  for (u32 i = 0; i < n; ++i) {
    u32 slot = in[i].slot;
    if (slot >= cap || item[slot] || !in[i].item) return false;
    item[slot] = in[i].item, count[slot] = in[i].count, hp[slot] = in[i].hitpoint;
  }
  return true;
}

static void ff_town_store_entry(FfRosterEntry *d, const FfTownSave *s, f64 now) {
  const FfProgress *p = &s->progress;
  d->kind = s->kind, d->guest = s->guest, d->player.len = s->player_len;
  mem_cpy(d->player.items, s->player, s->player_len);
  d->position = s->body.pos, d->yaw = s->body.yaw;
  d->level = s->character.level, d->job = s->character.job, d->sex = s->character.sex;
  d->hp = s->character.hp, d->max_hp = s->character.max_hp;
  d->xp = p->xp, d->stat_points = p->stat_points, d->skill_points = p->skill_points;
  d->str = p->str, d->sta = p->sta, d->dex = p->dex, d->intl = p->intl;
  d->skills.len = 0;
  for (u32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    b32 vagrant = ff_job_skills[i].job == FF_JOB_VAGRANT;
    if (i < ARRAY_SIZE(d->skill)) d->skill[i] = vagrant ? p->skill[i] : 0;
    if (!vagrant && p->skill[i])
      d->skills.items[d->skills.len++] = (FfRosterSkill){ff_job_skills[i].id, (u8)p->skill[i]};
  }
  d->mp = p->mp, d->fp = p->fp, d->tutorial = p->tutorial, d->penya = s->purse.penya;
  d->bag.len = ff_town_store_stacks(d->bag.items, s->purse.item, s->purse.count, s->purse.hitpoint, FF_TOWN_BAG);
  d->gear.len = ff_town_store_stacks(d->gear.items, s->gear.item, s->gear.count, s->gear.hitpoint, FF_TOWN_PARTS);
  d->bank.len = ff_town_store_stacks(d->bank.items, s->bank.item, s->bank.count, s->bank.hitpoint, FF_TOWN_BANK);
  mem_cpy(d->bank_penya, s->bank.penya, sizeof d->bank_penya);
  d->bank_pin = s->bank_pin, d->rng = s->rng;
  f64 base = s->relative ? 0.0 : now;
  for (u32 i = 0; i < ARRAY_SIZE(d->cooldown_remaining); ++i)
    d->cooldown_remaining[i] = (f32)MAX(0.0, (f64)s->purse.cool_until[i] - base);
  for (u32 i = 0; i < ARRAY_SIZE(d->maintain_remaining); ++i)
    d->maintain_remaining[i] = (f32)MAX(0.0, (f64)s->purse.maintain_until[i] - base);
  const FfQuestLog *q = &s->quests;
  d->quests.len = q->count, d->completed.len = q->done_count;
  for (u32 i = 0; i < q->count; ++i)
    d->quests.items[i] = (FfRosterQuest){q->id[i], q->state[i], q->patrol[i], q->time[i], q->kills0[i], q->kills1[i]};
  mem_cpy(d->completed.items, q->done, q->done_count * sizeof *q->done);
  // CBuffMgr's save keeps what is left of each buff (buff.cpp:124-145)
  u32 tick = (u32)(now * 60.0 + 0.5);
  d->buffs.len = s->buffs.count;
  for (u32 i = 0; i < s->buffs.count; ++i)
    d->buffs.items[i] = (FfRosterBuff){s->buffs.skill[i], s->buffs.level[i],
                                       s->buffs_paused ? s->buffs.total[i] : ff_town_buff_left(&s->buffs, i, tick)};
  mem_cpy(d->action_slot, s->skill_bar.slot, sizeof d->action_slot);
  d->action_point = s->skill_bar.action_point;
}

static b32 ff_town_restore_entry(FfTownSave *s, const FfRosterEntry *d) {
  if (d->player.len > sizeof s->player || d->quests.len > FF_TOWN_QUESTS || d->completed.len > FF_TOWN_DONE ||
      d->buffs.len > FF_TOWN_BUFFS)
    return false;
  s->kind = d->kind, s->guest = d->guest, s->player_len = d->player.len;
  mem_cpy(s->player, d->player.items, d->player.len);
  s->body = (FfBody){.pos = d->position, .yaw = d->yaw};
  s->character = (FfCharacter){.level = d->level, .job = d->job, .sex = d->sex, .hp = d->hp, .max_hp = d->max_hp};
  FfProgress *p = &s->progress;
  p->xp = d->xp, p->stat_points = d->stat_points, p->skill_points = d->skill_points;
  p->str = d->str, p->sta = d->sta, p->dex = d->dex, p->intl = d->intl;
  for (u32 i = 0; i < ARRAY_SIZE(d->skill); ++i) {
    // the file's level is read whole before it narrows to the component's byte
    if (d->skill[i] < 0 || d->skill[i] > 255) return false;
    if (d->skill[i] && (i >= FF_JOB_SKILL_COUNT || ff_job_skills[i].job != FF_JOB_VAGRANT)) return false;
    p->skill[i] = d->skill[i];
  }
  for (u32 k = 0; k < d->skills.len; ++k) {
    i32 at = -1;
    for (i32 i = 0; i < FF_JOB_SKILL_COUNT && at < 0; ++i)
      if (ff_job_skills[i].id == d->skills.items[k].id && ff_job_skills[i].job != FF_JOB_VAGRANT) at = i;
    if (at < 0 || p->skill[at] || !d->skills.items[k].level) return false;
    p->skill[at] = d->skills.items[k].level;
  }
  p->mp = d->mp, p->fp = d->fp, p->tutorial = d->tutorial, s->purse.penya = d->penya;
  if (!ff_town_restore_stacks(d->bag.items, d->bag.len, s->purse.item, s->purse.count, s->purse.hitpoint, FF_TOWN_BAG) ||
      !ff_town_restore_stacks(d->gear.items, d->gear.len, s->gear.item, s->gear.count, s->gear.hitpoint, FF_TOWN_PARTS) ||
      !ff_town_restore_stacks(d->bank.items, d->bank.len, s->bank.item, s->bank.count, s->bank.hitpoint, FF_TOWN_BANK))
    return false;
  mem_cpy(s->bank.penya, d->bank_penya, sizeof d->bank_penya);
  s->bank_pin = d->bank_pin, s->rng = d->rng, s->relative = true;
  mem_cpy(s->purse.cool_until, d->cooldown_remaining, sizeof d->cooldown_remaining);
  mem_cpy(s->purse.maintain_until, d->maintain_remaining, sizeof d->maintain_remaining);
  FfQuestLog *q = &s->quests;
  q->count = d->quests.len, q->done_count = d->completed.len;
  for (u32 i = 0; i < q->count; ++i) {
    const FfRosterQuest *v = &d->quests.items[i];
    q->id[i] = v->id, q->state[i] = v->state, q->patrol[i] = v->patrol, q->time[i] = v->time;
    q->kills0[i] = v->kills0, q->kills1[i] = v->kills1;
  }
  mem_cpy(q->done, d->completed.items, q->done_count * sizeof *q->done);
  s->buffs = (FfBuffs){.count = d->buffs.len}, s->buffs_paused = true;
  for (u32 i = 0; i < d->buffs.len; ++i)
    s->buffs.skill[i] = d->buffs.items[i].skill, s->buffs.level[i] = d->buffs.items[i].level, s->buffs.total[i] = d->buffs.items[i].remaining;
  s->skill_bar = (FfSkillBar){.action_point = d->action_point, .queue = -1};
  mem_cpy(s->skill_bar.slot, d->action_slot, sizeof s->skill_bar.slot);
  return ff_town_save_valid(s);
}

static b32 ff_town_roster_write(FfRoster *r, f64 now) {
  if (!r->path || r->broken) return false;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfRosterFile *file = ALLOC(&ta.allocator, FfRosterFile);
  file->characters.len = r->count;
  b32 ok = r->count <= FF_TOWN_ROSTER;
  for (u32 i = 0; ok && i < r->count; ++i) {
    if (r->saves[i].kind == FF_TOWN_KEY_NONE) continue;
    ok = ff_town_save_valid(&r->saves[i]);
    if (ok) ff_town_store_entry(&file->characters.items[i], &r->saves[i], now);
  }
  StringBuilder sb = sb_create(4096, &ta.allocator);
  if (ok) hzt_write_file_generated(&sb, &FfRosterFile_typeinfo, file, FF_TOWN_ROSTER_VERSION);
  if (ok && os_file_exists(r->path)) {
    PlatformFileData old = os_read_file(r->path, &ta.allocator);
    ok = old.success && os_write_file_atomic(ff_town_beside(r->path, ".bak", &ta.allocator), old.buffer,
                                             old.buffer_len, OS_WRITE_ATOMIC_DURABLE) == OS_WRITE_OK;
  }
  ok = ok && os_write_file_atomic(r->path, (const u8 *)sb_get(&sb), sb_length(&sb), OS_WRITE_ATOMIC_DURABLE) == OS_WRITE_OK;
  tctx_temp_allocator_end(ta);
  if (ok) {
    r->saved_at = now, r->due = false;
  } else {
    r->retry_at = now + FF_TOWN_ROSTER_RETRY;
    log_error("Flaris: the roster could not be written to %; trying again in % s", fmt_cstr(r->path), fmt_f64(FF_TOWN_ROSTER_RETRY));
  }
  return ok;
}

typedef enum { FF_ROSTER_DAMAGED, FF_ROSTER_OK, FF_ROSTER_INCOMPATIBLE } FfRosterRead;

static FfRosterRead ff_town_roster_parse(FfRoster *r, CString path) {
  if (!os_file_exists(path) || os_file_size(path) > MB(128)) return FF_ROSTER_DAMAGED;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  PlatformFileData f = os_read_file(path, &ta.allocator);
  FfRosterRead result = FF_ROSTER_DAMAGED;
  if (f.success) {
    String text = STR(f.buffer, f.buffer_len);
    LineIter it = line_iter_create(text.value, text.len);
    Line line;
    b32 typed = line_iter_next(&it, &line) && str_equal(STR(line.start, line.len), STR_FROM_CSTR("type FfRosterFile"));
    b32 versioned = typed && line_iter_next(&it, &line) && str_starts_with(STR(line.start, line.len), STR_FROM_CSTR("version "));
    if (str_starts_with(text, STR_FROM_CSTR("FFRS"))) {
      result = FF_ROSTER_INCOMPATIBLE;
    } else if (versioned && !str_equal(STR(line.start, line.len), STR_FROM_CSTR("version 8")) &&
               !str_equal(STR(line.start, line.len), STR_FROM_CSTR("version 7")) &&
               !str_equal(STR(line.start, line.len), STR_FROM_CSTR("version 6")) &&
               !str_equal(STR(line.start, line.len), STR_FROM_CSTR("version 5"))) {
      result = FF_ROSTER_INCOMPATIBLE;
    } else if (versioned) {
      u64 hash;
      FfRosterFile *file = ALLOC(&ta.allocator, FfRosterFile);
      u32 version = 0;
      b32 ok = hzt_generated_hash(f.buffer, text.len, &hash) && !hzt_edited_since_generated(f.buffer, text.len) &&
               hzt_read_file(text, &FfRosterFile_typeinfo, file, &version, NULL) &&
               (version == FF_TOWN_ROSTER_VERSION || version == FF_TOWN_ROSTER_SKILLLESS ||
                version == FF_TOWN_ROSTER_BARLESS || version == FF_TOWN_ROSTER_BUFFLESS) &&
               file->characters.len <= FF_TOWN_ROSTER;
      FfTownSave *saves = ok && file->characters.len ? ALLOC_ARRAY(&ta.allocator, FfTownSave, file->characters.len) : NULL;
      for (u32 i = 0; ok && i < file->characters.len; ++i) ok = ff_town_restore_entry(&saves[i], &file->characters.items[i]);
      if (ok) {
        r->count = file->characters.len;
        if (r->count) mem_cpy(r->saves, saves, r->count * sizeof *saves);
        result = FF_ROSTER_OK;
      }
    }
  }
  tctx_temp_allocator_end(ta);
  return result;
}

// the roster a server starts with. Only one server writes a roster file; one that cannot be read is never written
// over: the server starts from its .bak and keeps the damaged file as <path>.bad, or does not start at all
static b32 ff_town_roster_read(FfRoster *r, Allocator *a) {
  if (!r->path) return true;
  OsFileLockResult held = os_file_lock_try(ff_town_beside(r->path, ".lock", a), OS_FILE_LOCK_EXCLUSIVE, &r->lock);
  if (held != OS_FILE_LOCK_ACQUIRED) {
    r->broken = true;
    log_error("Flaris: % is % ; this server will not start", fmt_cstr(r->path),
              fmt_cstr(held == OS_FILE_LOCK_HELD ? "kept by another server" : "not lockable"));
    return false;
  }
  CString bak = ff_town_beside(r->path, ".bak", a);
  if (!os_file_exists(r->path) && !os_file_exists(bak)) {
    log_info("Flaris: no roster at %; the town starts empty", fmt_cstr(r->path));
    return true;
  }
  FfRosterRead primary = ff_town_roster_parse(r, r->path);
  if (primary == FF_ROSTER_OK) {
    log_info("Flaris: % characters from %", fmt_u32(r->count), fmt_cstr(r->path));
    return true;
  }
  if (primary == FF_ROSTER_INCOMPATIBLE) {
    r->broken = true;
    log_error("Flaris: incompatible roster %; no files changed. Use the matching server or migrate the roster offline.", fmt_cstr(r->path));
    return false;
  }
  if (ff_town_roster_parse(r, bak) == FF_ROSTER_OK) {
    CString bad = ff_town_beside(r->path, ".bad", a);
    b32 kept = !os_file_exists(r->path) || os_rename(r->path, bad);
    log_error("Flaris: % is damaged; % characters from its .bak, the damaged file kept as %", fmt_cstr(r->path),
              fmt_u32(r->count), fmt_cstr(kept ? bad : r->path));
    r->broken = !kept;
    return kept;
  }
  r->broken = true;
  log_error("Flaris: neither % nor its .bak is a roster this build reads; this server will not start. Move both away "
            "to start an empty town", fmt_cstr(r->path));
  return false;
}

// server: NPCs an event stands in the town beside its own (CreateObj), each of a character.inc key, answering at
// FF_NPC_COUNT + its index
enum { FF_TOWN_EVENT_NPCS = 8 };
ECS_COMPONENT_TYPEDEF(FfTownEventNpcs);
typedef struct FfTownEventNpcs {
  u32 character[FF_TOWN_EVENT_NPCS]; // ff_npc_characters
  v3 position[FF_TOWN_EVENT_NPCS];
  u32 count;
} FfTownEventNpcs;

// an NPC the world adds outside the region files, as CMover::DoUseItem's MaFl_InstantBank (MoverSkill.cpp:2663-2673):
// CNpcChecker files it under its character's menus and no others (npchecker.cpp:18-34); a key character.inc lacks is
// refused
static b32 ff_town_event_npc(EcsWorld *w, CString key, v3 at) {
  FfTownEventNpcs *e = ecs_resource_get_mut(w, FfTownEventNpcs);
  if (!e || e->count == FF_TOWN_EVENT_NPCS) return false;
  for (u32 c = 0; c < FF_NPC_CHARACTER_COUNT; ++c) {
    if (!cstr_equal(ff_npc_characters[c].key, key)) continue;
    e->character[e->count] = c, e->position[e->count] = at;
    ++e->count;
    return true;
  }
  return false;
}

// server: the netcode the tick reports views to
ECS_COMPONENT_TYPEDEF(FfTownSide);
typedef struct FfTownSide {
  NetcodeServer *srv;
} FfTownSide;

// client: requests waiting for the server, oldest first; the first goes out until the server's ack reaches it
typedef struct FfTownAsks {
  u32 request[16], op[16], a[16], b[16], c[16], d[16];
  u32 first, count;
  u32 seq;       // the sequence number of the last request sent
  b32 sent;      // the first is out under seq
  b32 declined;  // a request found the queue full: the HUD says so once
  b32 bank_closing; // a bank close is owed (ff_town_client_bank): no BANK_OPEN queues until the server acks it
} FfTownAsks;

// the next request sequence: one past the last, never 0, which means no request
static u32 ff_town_next_seq(u32 seq) { return seq + 1 ? seq + 1 : 1; }

_Static_assert(FF_REQ_COUNT == 33 && (FF_KEY_DEST << 1) == 1024, "FfInput wire bounds");

static b32 ff_town_requested(const FfInput *in, u32 applied) {
  return in->action.count == 1 && in->seq == ff_town_next_seq(applied);
}

static b32 ff_town_valid_payload(const FfInput *in) {
  u32 a = in->a, b = in->b, c = in->c, d = in->d;
  switch (in->op) {
  case FF_REQ_BUY: return a < FF_NPC_COUNT && b < ARRAY_SIZE(ff_shop_items) && !c && d && d <= INT16_MAX;
  case FF_REQ_SELL: return a < FF_NPC_COUNT && b < FF_TOWN_BAG && c && c <= INT16_MAX && !d;
  case FF_REQ_USE: return a < FF_TOWN_BAG && !b && !c && !d;
  case FF_REQ_TAKE_OFF: return a < FF_TOWN_PARTS && !b && !c && !d;
  case FF_REQ_BANK_PUT: case FF_REQ_BANK_GET:
    return a < FF_NPC_COUNT + FF_TOWN_EVENT_NPCS && !b && c < (in->op == FF_REQ_BANK_PUT ? FF_TOWN_BAG : FF_BANK_MAX) && d <= INT16_MAX;
  case FF_REQ_BANK_PENYA: return a < FF_NPC_COUNT + FF_TOWN_EVENT_NPCS && !b && c && c != (u32)INT32_MIN && !d;
  case FF_REQ_QUEST_BEGIN: case FF_REQ_QUEST_END: return a < FF_NPC_COUNT && ff_quest_prop(b) && !c && !d;
  case FF_REQ_ATTACK: return a < FF_SPAWN_POPULATION && b && c <= FF_JOB_SKILL_COUNT && d <= (c ? 1u : 0u);
  case FF_REQ_SKILL_BAR: return a < (1u << (6 * FF_TOWN_ACTION_SLOTS)) && !b && !c && !d;
  case FF_REQ_SKILL_STOP: return !a && !b && !c && !d;
  case FF_REQ_CAST_CANCEL: return !a && !b && !c && !d;
  case FF_REQ_PICKUP: return a && !b && !c && !d;
  case FF_REQ_STATS: return (a | b | c | d) <= INT32_MAX;
  case FF_REQ_SKILLS: {
    const u32 word[4] = {a, b, c, d};
    u32 last = 0;
    for (u32 k = 0; k < 8; ++k) {
      u32 half = (word[k / 2] >> (16 * (k % 2))) & 0xffffu, skill = half >> 8;
      if (!half) continue;
      if (skill <= last || skill > FF_JOB_SKILL_COUNT) return false;
      last = skill;
    }
    return last != 0;
  }
  case FF_REQ_TUTORIAL: return a <= FF_TOWN_TUTORIAL_MAX && !b && !c && !d;
  case FF_REQ_GUEST: return !c && !d;
  case FF_REQ_REVIVE: case FF_REQ_BANK_CLOSE: return !a && !b && !c && !d;
  case FF_REQ_BANK_OPEN: return a < FF_NPC_COUNT + FF_TOWN_EVENT_NPCS && b <= 9999 && !c && !d;
  case FF_REQ_BANK_PIN: return a <= 9999 && b <= 9999 && !c && !d;
  case FF_REQ_NPC_BUFF: return !b && !c && !d;
  case FF_REQ_PARTY_INVITE: case FF_REQ_PARTY_KICK: case FF_REQ_PARTY_LEADER:
    return a && a <= FF_TOWN_ROSTER && !b && !c && !d;
  case FF_REQ_PARTY_ACCEPT: case FF_REQ_PARTY_LEAVE: return !a && !b && !c && !d;
  // a client sends the reasons 0 and 3 (DPClient.cpp:4496-4500; WndPartyConfirm.cpp:113-118), the modes 0-3
  case FF_REQ_PARTY_DECLINE: return (a == 0 || a == 3) && !b && !c && !d;
  case FF_REQ_PARTY_ITEM: case FF_REQ_PARTY_EXP: return a <= 3 && !b && !c && !d;
  case FF_REQ_SKILL_CAST: return a && a <= FF_JOB_SKILL_COUNT && b <= FF_TOWN_ROSTER && !c && !d;
  default: return false;
  }
}

// the stock client's bank prompts: APP_CONFIRM_BANK, or APP_BANK_PASSWORD to set the first PIN (flag 0) or change it
enum { FF_TOWN_BANK_ASK_NONE, FF_TOWN_BANK_ASK_PIN, FF_TOWN_BANK_ASK_SET, FF_TOWN_BANK_ASK_CHANGE };

// MMI_BANKING asks to set a PIN while the server's bank is unlocked (AddBankWindow(0), DPSrvr.cpp:3216-3220), else for
// the PIN (AddBankWindow(1), :3221-3225)
static u32 ff_town_bank_menu(b32 locked) { return locked ? FF_TOWN_BANK_ASK_PIN : FF_TOWN_BANK_ASK_SET; }

// the prompt a feed entry opens (CDPClient::OnChangeBankPass and OnConfirmBankPass, DPClient.cpp:3028-3080): a kept PIN
// asks for it; a wrong old PIN reopens the change, a wrong PIN the PIN prompt
static u32 ff_town_bank_answer(u32 kind, u32 tid, i32 op) {
  if (kind == FF_FEED_BANK_PIN) return FF_TOWN_BANK_ASK_PIN;
  if (kind != FF_FEED_REFUSED || tid != FF_TID_BANK_PIN) return FF_TOWN_BANK_ASK_NONE;
  return op == FF_REQ_BANK_PIN ? FF_TOWN_BANK_ASK_CHANGE : op == FF_REQ_BANK_OPEN ? FF_TOWN_BANK_ASK_PIN : FF_TOWN_BANK_ASK_NONE;
}

// A queued action owns its sequence until acknowledged; zero means nothing was queued.
static u32 ff_town_ask(FfTownAsks *q, u32 op, u32 a, u32 b, u32 c, u32 d) {
  if (!q || (op == FF_REQ_BANK_OPEN && q->bank_closing)) return false;
  if (q->count == ARRAY_SIZE(q->op)) {
    log_warn("Flaris: request % declined: % already waiting", fmt_u32(op), fmt_u32(q->count));
    q->declined = true;
    return false;
  }
  u32 at = (q->first + q->count) % ARRAY_SIZE(q->op);
  u32 previous = q->count ? q->request[(at + ARRAY_SIZE(q->op) - 1) % ARRAY_SIZE(q->op)] : q->seq;
  ++q->count;
  q->op[at] = op, q->a[at] = a, q->b[at] = b, q->c[at] = c, q->d[at] = d;
  return q->request[at] = ff_town_next_seq(previous);
}

// whether request seq still waits for the server's ack
static b32 ff_town_asked(const FfTownAsks *q, u32 seq) {
  for (u32 i = 0; i < q->count; ++i)
    if (q->request[(q->first + i) % ARRAY_SIZE(q->op)] == seq) return true;
  return false;
}

// whether a request of this op still waits for the server's ack
static b32 ff_town_asking(const FfTownAsks *q, u32 op) {
  for (u32 i = 0; i < q->count; ++i)
    if (q->op[(q->first + i) % ARRAY_SIZE(q->op)] == op) return true;
  return false;
}

// every input tick: the request the server has not answered yet, or the next one once ack reached the last
static void ff_town_ask_send(FfTownAsks *q, FfInput *in, u32 ack) {
  if (q->sent && ack == q->seq) {
    q->first = (q->first + 1) % ARRAY_SIZE(q->op);
    --q->count;
    q->sent = false;
  }
  if (q->count && !q->sent) {
    q->seq = q->request[q->first];
    q->sent = true;
    net_input_event_set(&in->action);
  }
  in->seq = q->seq;
  if (!q->sent) return;
  u32 at = q->first;
  in->op = q->op[at], in->a = q->a[at], in->b = q->b[at], in->c = q->c[at], in->d = q->d[at];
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
  FfProgress progress;
  FfBuffs buffs;
  i32 tutorial; // the guide chapter last sent
  b32 guest_sent;   // the waiting session has named the guest key
  b32 session_shown; // why the server refused the session is on the HUD
  EcsEntity own;     // the avatar this client predicts, 0 before it plays
  u32 keys, click;   // the movement FfInput carries: FF_KEY_* levels and the destinations set so far
  u32 flight_count, flight_mouse_x, flight_mouse_y;
  u32 walk_count;
  b32 walk_key, walk_poll;
  v3 dest;
  b32 jump, clear;   // a Space press or a ClearDest since the last input tick
  u32 attack_request, swings_seen, contacts_seen;
  v3 bank_at;        // where the avatar stood last frame: moving closes the bank (ff_town_client_bank)
  b32 bank_leave;    // it moved with a session open or asked for: the bank is closing until its close is acked
  u32 bank_close;    // that close request's sequence, 0 until it is queued
  struct {           // the newest snapshot's word on the avatar: its predicted entity is rewritten only on a rollback
    FfPurse purse;
    FfCast cast;
    FfBank bank;
    FfGear gear;
    FfCharacter character;
    FfProgress progress;
    FfQuestLog quests;
    FfFeed feed;
    FfStride stride;
    FfFlight flight;
    FfBuffs buffs;
    FfSkillBar skill_bar;
    FfParty party;
  } said;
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

static FfItemSlots ff_town_bag(FfPurse *p) {
  return (FfItemSlots){.size = FF_TOWN_BAG, .item = p->item, .count = p->count, .hitpoint = p->hitpoint};
}

static FfItemSlots ff_town_worn(FfGear *g) {
  return (FfItemSlots){.size = FF_TOWN_PARTS, .item = g->item, .count = g->count, .hitpoint = g->hitpoint};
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
  f->kind[at] = kind, f->a[at] = a, f->b[at] = b, f->req[at] = 0;
  ++f->seq;
}

// ---------- experience ----------

// the Vagrant cap the client's ff_play_cap applies
static i32 ff_town_cap(const FfCharacter *c) { return MIN(c->job == FF_JOB_VAGRANT ? 15 : 60, FF_LEVEL_SPEC_COUNT - 1); }

static i64 ff_town_next_xp(const FfCharacter *c) { return c->level < ff_town_cap(c) ? ff_level_specs[c->level + 1].xp : 0; }

// CMover::AddExperience over the level table, as ff_play_gain: points per level, the excess carried over
static void ff_town_gain(FfCharacter *c, FfProgress *g, FfFeed *f, i64 amount) {
  // a dead character gains nothing (MoverParam.cpp:1075-1079)
  if (amount <= 0 || c->hp <= 0 || c->level >= ff_town_cap(c)) return;
  g->xp += amount;
  ff_town_feed(f, FF_FEED_EXP, 0, (i32)amount);
  for (i64 next = ff_town_next_xp(c); next > 0 && g->xp >= next; next = ff_town_next_xp(c)) {
    g->xp -= next;
    ++c->level;
    g->stat_points += ff_level_specs[c->level].points;
    g->skill_points += 2 + (c->level - 1) / 20;
    ff_town_feed(f, FF_FEED_LEVEL, 0, c->level);
  }
  if (!ff_town_next_xp(c)) g->xp = 0;
}

// the right hand a basic swing takes: the converter lists each sword sharing the Vagrant row's combo motions, reach and
// speed (play_data.py, MoverAttack.cpp:69-85, 156-189); any other hand, an empty one included, is refused a basic swing
// rather than swung as a sword. The sheet and skills read every hand's own row (ff_items_hand)
static b32 ff_town_hand_id(u32 item) {
  for (u32 i = 0; item && i < FF_HAND_SPEC_COUNT; ++i)
    if (ff_hand_specs[i].job == 0 && ff_hand_specs[i].item == item) return true;
  return false;
}

static b32 ff_town_gear_hand(const FfGear *gear) { return ff_town_hand_id(gear->item[FF_PARTS_RWEAPON]); }

// IsFly: RedoEquip holds OBJSTAF_FLY to a ride in PARTS_RIDE (MoverEquip.cpp:1984-1990, 2028-2034)
static b32 ff_town_flying(const FfGear *gear) { return gear->item[FF_PARTS_RIDE] != 0; }

// GetActiveHandItemProp on the server (Mover.cpp:2949-2953): the right hand's row, II_WEA_HAN_HAND's when it is empty
static const FfItemProp *ff_town_hold(const FfGear *gear) {
  const FfItemProp *p = ff_item_prop(gear->item[FF_PARTS_RWEAPON]);
  return p ? p : ff_item_prop(FF_II_WEA_HAN_HAND);
}

// the bonus's right hand as the combat formulas read it
static FfHand ff_town_hand(const FfItemsBonus *b) {
  return (FfHand){.weapon_type = b->weapon_type, .add_skill_min = b->add_skill_min, .add_skill_max = b->add_skill_max,
                  .speed = b->weapon_speed};
}

// the numbers the combat formulas read: the character's stats with its gear, as ff_town_play_gear gives the sim, and its
// buffs' parameters
static FfFighter ff_town_fighter_bonus(const FfCharacter *c, const FfProgress *g, FfItemsBonus b, const FfBuffs *buffs) {
  FfFighter f = {.level = c->level, .job = c->job, .strength = g->str + b.stat[0], .stamina = g->sta + b.stat[1],
                 .dexterity = g->dex + b.stat[2], .intelligence = g->intl + b.stat[3], .weapon_min = b.weapon_min,
                 .weapon_max = b.weapon_max, .armor_min = b.armor_min, .armor_max = b.armor_max, .adj_def = b.adj_def,
                 .hand = ff_town_hand(&b)};
  ff_town_buff_params(&f, buffs);
  return f;
}

static FfFighter ff_town_gear_fighter(const FfCharacter *c, const FfProgress *g, const FfGear *gear, const FfBuffs *buffs) {
  FfItemsBonus b = ff_items_bare();
  for (i32 part = 0; part < FF_TOWN_PARTS; ++part) ff_items_part_bonus(&b, part, ff_item_prop(gear->item[part]));
  return ff_town_fighter_bonus(c, g, b, buffs);
}


// the pools filled to their maxima, as a level reached fills them (AddExperience, MoverParam.cpp:1414-1418); a
// maximum that drops leaves the currents where they are (ff_town_max_hp)
static void ff_town_pools(FfCharacter *c, FfProgress *g, const FfGear *gear, const FfBuffs *buffs) {
  FfFighter f = ff_town_gear_fighter(c, g, gear, buffs);
  ff_combat_max_pools(&f, &c->max_hp, &g->mp, &g->fp);
  c->hp = c->max_hp;
}

// GetMaxHitPoint with the hit points left where they are: SetDestParam and ResetDestParam never write them
// (MoverParam.cpp:2514-2700); the next SetHitPoint or SetPointParam clamps them (:849-857, :892-903)
static void ff_town_max_hp(FfCharacter *c, const FfProgress *g, const FfGear *gear, const FfBuffs *buffs) {
  FfFighter f = ff_town_gear_fighter(c, g, gear, buffs);
  i32 mp, fp;
  ff_combat_max_pools(&f, &c->max_hp, &mp, &fp);
}

// xRandom (xUtil.h:14-23): the 32-bit generator's next word modulo the bound, so under a 300,000,000 threshold of
// 3,000,000,000 lie the words below it and those from 3e9 to 3.3e9
static u32 ff_town_roll(u64 *rng, u32 bound) {
  *rng = (u32)*rng * 1103515245u + 12345u;
  return (u32)*rng % bound;
}

// ---------- a new Vagrant ----------

// BASE_VALUE_TBL for a new male Vagrant (Database/1. Database.sql:2741, read by CHARACTER_STR :10358): the worn
// starter set and the job's weapon, Lollipops, a Biscuit and Blinkwings in the bag, no Penya
static void ff_town_new(FfTownSave *s) {
  *s = (FfTownSave){.body = {.pos = ff_play_start}, .character = {.level = 1, .job = FF_JOB_VAGRANT, .sex = FF_SEX_MALE},
                    .progress = {.str = 15, .sta = 15, .dex = 15, .intl = 15}};
  static const char *const worn[] = {"II_ARM_M_VAG_SUIT01", "II_ARM_M_VAG_GAUNTLET01", "II_ARM_M_VAG_BOOTS01"};
  for (u32 i = 0; i < ARRAY_SIZE(worn); ++i) {
    const FfItemProp *w = ff_item_prop(ff_item_id((CString)worn[i]));
    if (w && w->parts >= 0) ff_slot_set(ff_town_worn(&s->gear), (u32)w->parts, (FfItemElem){w->id, 1, (i32)w->endurance});
  }
  const FfItemProp *weapon = ff_item_prop(ff_job_specs[0].item_id);
  if (weapon && weapon->parts >= 0)
    ff_slot_set(ff_town_worn(&s->gear), (u32)weapon->parts, (FfItemElem){weapon->id, 1, (i32)weapon->endurance});
  static const struct { const char *symbol; i32 count; } bag[] = {
    {"II_GEN_FOO_INS_LOLLIPOP", 3}, {"II_GEN_FOO_INS_BISCUIT", 1}, {"II_SYS_BLI_TWO_TOWNBLINKWING", 5}};
  for (u32 i = 0; i < ARRAY_SIZE(bag); ++i) {
    const FfItemProp *b = ff_item_prop(ff_item_id((CString)bag[i].symbol));
    if (b) ff_slots_add(ff_town_bag(&s->purse), b->id, bag[i].count, (i32)b->endurance);
  }
  ff_town_pools(&s->character, &s->progress, &s->gear, &s->buffs);
}

// ---------- the mobs ----------

#define FF_TOWN_FIGHT 64
#define FF_TOWN_ENEMIES (2 * FF_TOWN_PLAYERS) // attackers a mob remembers by name; past them they still count in its total
#define FF_TOWN_SHARE_RANGE 64.0f // IsValidArea(pEnemy, 64.0f) in AddExperienceKillMember (Mover.cpp:6110)

_Static_assert(FF_SPAWN_POPULATION <= FF_TOWN_MOBS, "town mobs");

#define FF_TOWN_RANGE_MOVE 30.0f    // RANGE_MOVE: how far from its anchor a mob wanders (AIMonster.cpp:19)
#define FF_TOWN_RANGE_HOME 7.0f     // a mob walking home is back within this (AIMonster.cpp:334-338)
#define FF_TOWN_LEASH_BEGIN 150.0f  // RANGE_RETURN_TO_BEGIN 120 + RANGE_MOVE from the anchor (AIMonster.cpp:1666-1695)
#define FF_TOWN_LEASH_DAMAGE 120.0f // RANGE_RETURN_TO_BEGIN from where it was last hit (same)
#define FF_TOWN_RAGE_MS 15000       // s_tmAttack = SEC(15) under __VER >= 9 (AIMonster.cpp:78)
#define FF_TOWN_RETURN_MS 20000     // a walk home past this teleports to the anchor (AIMonster.cpp:367-372)
#define FF_TOWN_STUCK 2.0f          // under this many metres a rage check warps it onto its target (AIMonster.cpp:1631-1650)
#define FF_TOWN_CHASE 2.0f          // MoveToDst's m_fSpeedFactor (AIMonster.cpp:156-172)
#define FF_TOWN_HOMEWARD 2.66f      // DoReturnToBegin's (AIMonster.cpp:286-299)
#define FF_TOWN_CORPSE_STEPS 180    // m_nDeadCnt = 60 * 3 in OBJSTA_DEAD (ActionMoverMsg.cpp:974)
#define FF_TOWN_GONE_STEPS 241      // then OBJSTA_DISAPPEAR until m_nCount > FRAME_PER_SEC (ActionMoverState.cpp:540-579)

// the world's rates, Project.cpp:255-262 defaults; retail can load others from its database (DPDatabaseClient.cpp:1707)
ECS_COMPONENT_TYPEDEF(FfRates);
typedef struct FfRates {
  f32 monster_hit; // m_fMonsterHitRate: GetATKMultiplier (MoverAttack.cpp:1153-1157)
  f32 hitpoint;    // m_fMonsterHitpointRate (MoverParam.cpp:2876-2883)
  f32 aggressive;  // m_fMonsterAggressiveRate (Respawn.cpp:620-633)
  f32 respawn;     // m_fMonsterRespawnRate (Respawn.cpp:460-465)
  f32 rebirth;     // m_fMonsterRebirthRate
} FfRates;

// server: every spawn slot's entity and its respawn rows (CRespawner, Respawn.cpp:375-660); rows is ff_spawn_specs
// unless a test hands its own
ECS_COMPONENT_TYPEDEF(FfTownMobs);
typedef struct FfTownMobs {
  EcsEntity *entity;
  const FfSpawnSpec *rows;
  u32 row_count, population;
  i32 *countdown;  // m_cbTime: respawn calls left before the row fires
  b32 *half;       // m_bHalf: every other fire refills only up to half the row
  u64 rng;         // the spawn rolls, seeded from the OS at boot; each spawn draws its mob's own dice from it
} FfTownMobs;

#define FF_TOWN_RESPOINTS 100 // MAX_RESPOINT_PER_REGION (Respawn.h:11)

// server: the region file's OT_ITEM respawn rows (CRespawner, Respawn.cpp:375-660), each slot the ground entry its
// CItem lies in; rows is ff_itemspawn_specs unless a test hands its own
ECS_COMPONENT_TYPEDEF(FfTownItems);
typedef struct FfTownItems {
  const FfItemSpawnSpec *rows;
  u32 row_count, population;
  u32 *serial, *at; // the ground serial and registry index of the slot's CItem, serial 0 while it is empty
  i32 *point;       // m_aResPoint: each row's FF_TOWN_RESPOINTS native x, z pairs
  b32 *loaded;      // GenResPoint found its points; a row that did not is never added (WorldFile.cpp:758-769)
  i32 *countdown;   // m_cbTime
  b32 *half;        // m_bHalf
  u64 rng;
} FfTownItems;

// server only: a first-job skill cast between its motion and its marker (OBJACT_USESKILL's act params, MoverSkill.cpp:
// 838-878): skill its job skill + 1, 0 none; level the learned level; target the mover it lands on; land its tick
ECS_COMPONENT_TYPEDEF(FfSkillCasting);
typedef struct FfSkillCasting {
  u32 skill, level;
  EcsEntity target;
  u32 land;
} FfSkillCasting;

// server only: CAIMonster's members that decide what a mob does; times are ms on the sim clock (AIMonster.cpp:93-132)
ECS_COMPONENT_TYPEDEF(FfMobBrain);
typedef struct FfMobBrain {
  u32 row;
  v3 anchor;   // m_vPosBegin
  v3 hit_at;   // m_vPosDamage: where it was last hit
  v3 stuck_at; // m_vOldPos: where the last 15 s check found it
  v3 dest;     // the point it walks to while idle or homeward
  b32 has_dest, arrived, returning, active_attack, counted;
  b32 go_target;     // m_bGoTarget: committed to its target since it last began to move (AIMonster.cpp:1373, 2104-2111)
  u32 dice;          // its own xRand g_next: every draw of its AI and its strikes, in v15's order for one mover
  EcsEntity target;  // the avatar it chases
  EcsEntity damaged; // AIMSG_DAMAGE: the first avatar that hurt it since its last AI process
  i64 tm_move, tm_attack, tm_attack_delay, tm_return;
  // the swing in flight: the tick its hit frame comes, its method, the hit roll made at its start, and its avatar
  NetTick strike_tick;
  u32 strike_method;
  b32 striking, strike_hit;
  EcsEntity strike_target;
  // the hit frame this mob's swing reached: on whom, on which tick, and what OnDamageMsgW is handed
  NetTick landed_tick;
  EcsEntity landed_on;
  i32 landed_damage;
  u32 landed_flags;
  NetTick died_tick;
} FfMobBrain;

// server: the avatars a mob can see and chase, in join order; written once a tick before the mobs think
ECS_COMPONENT_TYPEDEF(FfTownAvatars);
typedef struct FfTownAvatars {
  EcsEntity entity[FF_TOWN_PLAYERS];
  u32 count;
} FfTownAvatars;

// server only: who has hurt a mob in this life and by how much, as CMover::AddEnemy keeps it (Mover.cpp:5031,
// MoverAttack.cpp:1689)
ECS_COMPONENT_TYPEDEF(FfMobEnemies);
typedef struct FfMobEnemies {
  u32 serial; // the life it counts: a respawn starts it over
  EcsEntity enemy[FF_TOWN_ENEMIES];
  i32 hit[FF_TOWN_ENEMIES];
  i32 total;
} FfMobEnemies;

// server: the entity of each thing on the ground, 0 where a slot is free; it grows as the ground fills
ECS_COMPONENT_TYPEDEF(FfTownGround);
typedef struct FfTownGround {
  DynArray(EcsEntity) entity;
  u32 next_serial;
  u32 crt; // the C library's rand() state: random(n) is rand() % n (xUtil.h:28), apart from xRandom's stream
} FfTownGround;

// the world server's rand() (MSVC's: holdrand * 214013 + 2531011, bits 16-30) modulo bound
static u32 ff_town_crt_random(u32 *state, u32 bound) {
  *state = *state * 214013u + 2531011u;
  return ((*state >> 16) & 0x7fffu) % bound;
}

// PickupGoldCore's AddGold (Mover.cpp:576-596): a pickup saturates at INT_MAX and is told in full
static void ff_town_gold_pick(i32 *penya, i32 amount) { *penya = (i32)MIN((i64)*penya + amount, (i64)2147483647); }

#define FF_TOWN_LOOT_TICKS 420u // IsLoot: SEC(7) after it fell anyone may take another's drop (MoverActEvent.cpp:2234)
// IsLoot's age on whole ticks, unsigned, so neither a long-running tick count nor its wrap moves the boundary
static b32 ff_town_loot_locked(u32 tick, u32 drop_tick) { return tick - drop_tick < FF_TOWN_LOOT_TICKS; }
// CItem::Process deletes strictly past MIN(3); elapsed whole ticks stay exact at any uptime
static b32 ff_town_ground_expired(u32 tick, u32 drop_tick) { return tick - drop_tick > FF_TOWN_DROP_TICKS; }

typedef struct {
  EcsEntity avatar;
  u32 mob, serial;
  i32 skill, rank; // the melee skill's job skill + 1 and learned level, 0 for a basic swing
  b32 first;       // a hit of the first basic swing, OBJSTA_ATK1
  b32 force;       // a CT_FINISH skill's hit: SendDamageForce (Ctrl.cpp:1017-1023)
  b32 landed;      // resolve: it took HP
  f32 angle;       // the attacker's facing in degrees
  FfFighter fighter;
} FfTownHit;

// a death and who it rewards: EXP by each enemy's share of the damage (AddExperienceKillMember, Mover.cpp:6085-6164),
// the drop to the top damage dealer (DropItemByDied, :7238-7254), the quest kill to the killer (:5288-5331)
typedef struct {
  EcsEntity killer, loot;
  u32 spec;
  v3 pos;
  EcsEntity enemy[FF_TOWN_ENEMIES];
  i32 hit[FF_TOWN_ENEMIES];
  i32 total;
} FfTownKill;

// server: this tick's accepted swings and the deaths they caused; one writer per step, in request order
ECS_COMPONENT_TYPEDEF(FfTownFight);
typedef struct FfTownFight {
  FfTownHit hits[FF_TOWN_FIGHT];
  FfTownKill kills[FF_TOWN_FIGHT];
  u32 count, kill_count;
  u32 dice; // xRand's g_next (xUtil.h:14-23): every swing advances the one stream
} FfTownFight;

// ---------- parties ----------

#define FF_PARTIES FF_TOWN_PLAYERS // a party keeps one member online, or it is gone (party.cpp:1242-1252)
#define FF_PARTY_LEVEL_MAX 10      // MAX_PARTYLEVEL (ProjectCmn.h:28): a regular party's EXP stops there
_Static_assert(FF_PARTYLEVEL_SPEC_COUNT >= FF_PARTY_LEVEL_MAX, "expParty holds a row for every party level below the cap");
#define FF_PARTY_CLOCK 60u         // the core's party worker, every 1000 ms (party.cpp:1100)
#define FF_PARTY_TIMEOUT 36000u    // an away member goes after more than 600 s (party.cpp:1117)
#define FF_PARTY_LOOT_RANGE 32.0f  // IsValidArea(pMember, 32.0f) (MoverEquip.cpp:2340; MoverActEvent.cpp:2350)

// server only: one CParty (party.h:37-90, party.cpp:46-65): its members by roster slot + 1, the leader first; a row
// with id 0 is free. Each spawned party row stays for the server's life, as CPartyMng's parties live in core memory
ECS_COMPONENT_TYPEDEF(FfPartyRow);
typedef struct FfPartyRow {
  u32 id, size;
  u32 member[FF_PARTY_MEMBERS];
  EcsEntity avatar[FF_PARTY_MEMBERS];  // the avatar playing it, 0 while it is away (m_bRemove)
  u32 away_since[FF_PARTY_MEMBERS];    // m_tTime as the tick it went
  i32 level_of[FF_PARTY_MEMBERS], job_of[FF_PARTY_MEMBERS]; // as last seen, for the views while it is away
  i32 level, exp, point;               // m_nLevel, m_nExp, m_nPoint
  u32 share_item, share_exp;           // m_nTroupeShareItem, m_nTroupsShareExp (a regular party keeps 0)
  u32 last_item;                       // m_nGetItemPlayerId: roster slot + 1
  b32 dirty;                           // changed this tick: ff_town_party_clock republishes the members' views
} FfPartyRow;

// server: CPartyMng's ids, the party rows, and the avatar playing each roster slot, so a request names a character
ECS_COMPONENT_TYPEDEF(FfParties);
typedef struct FfParties {
  EcsEntity entity[FF_PARTIES];
  u32 next_id;       // m_id: the first party is 1 (party.cpp:888-891)
  EcsEntity *avatar; // by roster slot, 0 when nobody plays it
} FfParties;

// ---------- avatar component rows ----------

typedef struct {
  FfBody *body;
  FfGear *gear;
  FfCharacter *character;
  FfProgress *progress;
  FfPurse *purse;
  FfCast *cast;
  FfBank *bank;
  FfQuestLog *log;
  FfFeed *feed;
  FfBuffs *buffs;
  FfSkillBar *bar;
  FfAvatar *avatar;
} FfTownParts;

typedef struct {
  u32 kind, a;
  i64 amount;
} FfQuestEffect;
DYN_ARRAY_TYPEDEF(FfQuestEffect);

enum { FF_QUEST_PAY_SKILL = 0 };

typedef struct {
  FfPurse purse;
  u64 rng;
  DynArray(FfQuestEffect) effects;
} FfQuestPayment;

typedef struct {
  FfTownParts p;
  EcsWorld *world;
  EcsEntity self;
  const FfTownMobs *mobs;
  FfTownFight *fight;
  FfTownGround *ground;
  FfParties *parties;
  FfStride *stride;
  FfQuestPayment *payment;
  f32 now;
  NetTick tick;
} FfTownCtx;


static FfItemSlots ff_town_bank_bag(FfBank *b) {
  return (FfItemSlots){.size = FF_BANK_MAX, .item = b->item, .count = b->count, .hitpoint = b->hitpoint};
}

static b32 ff_town_create_item(FfPurse *purse, u32 item, i32 count) {
  const FfItemProp *p = ff_item_prop(item);
  return p && ff_slots_add(ff_town_bag(purse), item, count, (i32)p->endurance);
}

static void ff_town_quest_effect(FfTownCtx *x, FfQuestEffect e) {
  if (x->payment) dyn_arr_append(x->payment->effects, e);
  else if (e.kind == FF_FEED_EXP) ff_town_gain(x->p.character, x->p.progress, x->p.feed, e.amount);
  else if (e.kind == FF_QUEST_PAY_SKILL) x->p.progress->skill_points += (i32)e.amount;
  else ff_town_feed(x->p.feed, e.kind, e.a, (i32)e.amount);
}

// a ground slot's thing as its own ghost: it appears to every viewer near it and goes when its entity does
static void ff_town_ground_add(EcsWorld *w, FfTownGround *ground, u32 slot, FfGround g) {
  if (slot == ground->entity.len) dyn_arr_append(ground->entity, 0);
  EcsEntity e = ground->entity.items[slot] = ecs_entity_create(w);
  ecs_component_set(w, e, FfGround, g);
  ecs_component_set(w, e, NetGhost, {.type = NET_GHOST_ID(FfGroundGhost)});
}

// a CItem added to the world (ADDOBJ) for every viewer: Penya scattered up to a metre on x and z as DropItem places it
// (xRandomF(2.0f) - 1.0f, Mover.cpp:7912-7914), a quest item at its holder's feet (:7505); gone after MIN(3)
// (CItem::Process, Item.cpp:553). AddObj raises a dynamic object to GetLandHeight at its final X/Z, never lowers it
// (World.cpp:418-421, 1028-1042). v15 keeps any number on the ground: a free slot or a new one
static u32 ff_town_drop_at(FfTownCtx *x, FfGround g, b32 scatter, u32 *at) {
  u32 slot = x->ground->entity.len;
  for (u32 i = 0; i < x->ground->entity.len && slot == x->ground->entity.len; ++i) slot = x->ground->entity.items[i] ? slot : i;
  g.serial = ++x->ground->next_serial ? x->ground->next_serial : ++x->ground->next_serial;
  // xRandomF is the C library's rand() (xUtil.cpp:54), not xRandom's generator, so the scatter leaves the drop dice alone
  if (scatter) {
    u32 h = g.serial * 0x9e3779b9u;
    h ^= h >> 15, h *= 0x85ebca6bu, h ^= h >> 13;
    g.pos.x += (f32)(h & 0xffffu) / 32768.0f - 1.0f;
    g.pos.z += (f32)(h >> 16) / 32768.0f - 1.0f;
  }
  f32 land;
  if (flyff_world_land_height(g.pos.x, g.pos.z, &land) && g.pos.y < land) g.pos.y = land;
  g.drop_tick = (u32)x->tick;
  ff_town_ground_add(x->world, x->ground, slot, g);
  if (at) *at = slot;
  return g.serial;
}

static u32 ff_town_drop(FfTownCtx *x, FfGround g, b32 scatter) { return ff_town_drop_at(x, g, scatter, NULL); }

static i32 ff_town_qh_level(void *c) { return ((FfTownCtx *)c)->p.character->level; }
static i32 ff_town_qh_job(void *c) { return ((FfTownCtx *)c)->p.character->job; }
static i32 ff_town_qh_sex(void *c) { return ((FfTownCtx *)c)->p.character->sex; }
static i64 ff_town_qh_gold(void *c) { return ((FfTownCtx *)c)->p.purse->penya; }
// GetExpPercent (MoverParam.cpp L484-490): hundredths of a percent
static i32 ff_town_qh_exp_percent(void *c) {
  const FfTownCtx *x = c;
  i64 next = ff_town_next_xp(x->p.character);
  return next ? (i32)(x->p.progress->xp * 10000 / next) : 0;
}
static i32 ff_town_qh_item_count(void *c, u32 item) {
  const FfTownParts *p = &((FfTownCtx *)c)->p;
  i32 n = 0;
  for (u32 i = 0; item && i < FF_TOWN_BAG; ++i) if (p->purse->item[i] == item) n += p->purse->count[i];
  for (u32 i = 0; item && i < FF_TOWN_PARTS; ++i) if (p->gear->item[i] == item) n += MAX(1, p->gear->count[i]);
  return n;
}
// GetSkillLevel over the character's job skills
static i32 ff_town_qh_skill_level(void *c, u32 skill) {
  const FfProgress *g = ((FfTownCtx *)c)->p.progress;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i)
    if (ff_job_skills[i].id == skill) return g->skill[i];
  return 0;
}
static i32 ff_town_qh_empty_slots(void *c) {
  const FfPurse *bag = ((FfTownCtx *)c)->p.purse;
  i32 n = 0;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i) n += !bag->item[i];
  return n;
}
static b32 ff_town_qh_create_item(void *c, u32 item, i32 count) {
  FfTownCtx *x = c;
  if (!ff_town_create_item(x->p.purse, item, count)) return false;
  ff_town_quest_effect(x, (FfQuestEffect){FF_FEED_ITEM, item, count});
  return true;
}
static void ff_town_qh_remove_item(void *c, u32 item, i32 count) {
  FfTownCtx *x = c;
  FfItemSlots bag = ff_town_bag(x->p.purse);
  i32 n = 0, limit = count < 0 ? 0x7fffffff : count;
  for (u32 i = 0; item && i < bag.size && n < limit; ++i)
    if (bag.item[i] == item) n += ff_slots_take(bag, i, limit - n);
  if (n) ff_town_quest_effect(x, (FfQuestEffect){FF_FEED_ITEM, item, -n});
}
static b32 ff_town_qh_add_gold(void *c, i32 amount) {
  FfTownCtx *x = c;
  if (!ff_gold_add(&x->p.purse->penya, amount)) return false;
  ff_town_quest_effect(x, (FfQuestEffect){FF_FEED_PENYA, 0, amount});
  return true;
}
static void ff_town_qh_add_exp(void *c, i64 amount) { ff_town_quest_effect(c, (FfQuestEffect){FF_FEED_EXP, 0, amount}); }
static void ff_town_qh_add_skill_points(void *c, i32 amount) { ff_town_quest_effect(c, (FfQuestEffect){FF_QUEST_PAY_SKILL, 0, amount}); }
static u32 ff_town_qh_random(void *c, u32 bound) {
  FfTownCtx *x = c;
  return ff_town_roll(x->payment ? &x->payment->rng : &x->p.avatar->rng, bound);
}
static void ff_town_qh_event(void *c, CString kind, u32 quest, i32 a, i32 b) {
  FfTownCtx *x = c;
  if (cstr_equal(kind, "quest_begin") || cstr_equal(kind, "quest_state") || cstr_equal(kind, "quest_complete"))
    ff_town_quest_effect(x, (FfQuestEffect){FF_FEED_QUEST, quest, cstr_equal(kind, "quest_begin") ? FF_QS_BEGIN : a});
  // CreateItem failed: the item lies at the character's feet for it alone (m_idHolder, Mover.cpp:7495-7507)
  if (cstr_equal(kind, "quest_item_no_space")) {
    ff_town_roll(&x->p.avatar->rng, 360);  // SetAngle(xRandom(360)), :7506
    ff_town_drop(x, (FfGround){.item = (u32)a, .amount = b, .holder = x->p.avatar->slot + 1, .pos = x->p.body->pos}, false);
  }
}
static i32 ff_town_qh_tutorial(void *c) { return ((FfTownCtx *)c)->p.progress->tutorial; }

// g_PartyMng's party of the character: the server's row as this tick's party requests left it, away members counted
static i32 ff_town_qh_party(void *ctx, b32 *leader) {
  FfTownCtx *x = ctx;
  const FfAvatar *a = ecs_component_get(x->world, x->self, FfAvatar);
  const FfParties *ps = ecs_resource_get(x->world, FfParties);
  u32 me = a ? a->slot + 1 : 0;
  for (u32 k = 0; me && ps && k < FF_PARTIES; ++k) {
    const FfPartyRow *r = ecs_component_get(x->world, ps->entity[k], FfPartyRow);
    for (u32 i = 0; r && r->id && i < r->size; ++i) {
      if (r->member[i] != me) continue;
      *leader = r->member[0] == me;
      return (i32)r->size;
    }
  }
  return 0;
}

static FfQuestHost ff_town_host(FfTownCtx *x) {
  return (FfQuestHost){x, ff_town_qh_level, ff_town_qh_job, ff_town_qh_sex, ff_town_qh_gold, ff_town_qh_exp_percent,
                       ff_town_qh_item_count, ff_town_qh_skill_level, ff_town_qh_empty_slots, ff_town_qh_create_item,
                       ff_town_qh_remove_item, ff_town_qh_add_gold, ff_town_qh_add_exp, ff_town_qh_add_skill_points,
                       ff_town_qh_random, ff_town_qh_event, ff_town_qh_tutorial, ff_town_qh_party};
}


static u32 ff_town_pack_max(u32 item) {
  const FfItemProp *p = ff_item_prop(item);
  return p ? (u32)p->pack_max : 1;
}

// CNpcChecker::IsCloseNpc (npchecker.cpp:56) for the NPC the request names: it offers the menu and stands in reach
static b32 ff_town_npc_close(EcsWorld *w, u32 npc, u32 menu, v3 at) {
  b32 offers = menu == FF_MMI_DIALOG;
  v3 position;
  if (npc < FF_NPC_COUNT) {
    const FfNpc *n = &ff_npcs[npc];
    for (u32 m = 0; m < n->menu_count && !offers; ++m) offers = ff_npc_menus[n->first_menu + m].id == menu;
    position = n->position;
  } else {
    const FfTownEventNpcs *e = w ? ecs_resource_get(w, FfTownEventNpcs) : NULL;
    u32 k = npc - FF_NPC_COUNT;
    if (!e || k >= e->count) return false;
    const FfNpcCharacter *c = &ff_npc_characters[e->character[k]];
    for (u32 m = 0; m < c->menu_count && !offers; ++m) offers = ff_npc_character_menus[c->first_menu + m] == menu;
    position = e->position[k];
  }
  return offers && v3_distancesq(position, at) < FF_TOWN_MENU_RANGE_SQ;
}

// the character key of an NPC ff_town_npc_close found
static CString ff_town_npc_key(EcsWorld *w, u32 npc) {
  if (npc < FF_NPC_COUNT) return ff_npcs[npc].key;
  return ff_npc_characters[ecs_resource_get(w, FfTownEventNpcs)->character[npc - FF_NPC_COUNT]].key;
}

static b32 ff_town_quest_offered(u32 npc, u32 quest) {
  if (npc >= FF_NPC_COUNT) return false;
  const FfQuestSource *src = ff_quest_sources_of(ff_npcs[npc].key);
  for (u32 i = 0; src && i < src->count; ++i)
    if (ff_quest_source_ids[src->first + i] == quest) return true;
  return false;
}

// CDPSrvr::OnNPCBuff (DPSrvr.cpp:11117-11183) at the NPC the request names: it offers MMI_NPC_BUFF within
// MAX_LEN_MOVER_MENU, where v15 takes any buff NPC near (the approved departure), or nothing happens and nothing is said
// (:11128-11129). Each SetBuffSkill row in order: the level range (TID_GAME_NPCBUFF_LEVELLIMIT), ExpertLV..ExpertMax,
// an event buff's Assist blocker (TID_GAME_NPCBUFF_FAILED), then AddBuff for the row's time (:11131-11173). The maxima
// take the new parameters; the hit points stay where they are
static void ff_town_buff_rows(FfTownCtx *x, CString key) {
  FfCharacter *c = x->p.character;
  FfBuffs *bs = x->p.buffs;
  b32 cast = false;
  for (i32 i = 0; i < FF_NPC_BUFF_COUNT; ++i) {
    const FfNpcBuff *b = &ff_npc_buffs[i];
    if (!cstr_equal((CString)b->owner, key)) continue;
    if (c->level < b->min_level || c->level > b->max_level) {
      ff_town_feed(x->p.feed, FF_FEED_BUFF_LEVEL, b->id, i);
      continue;
    }
    if (b->level < b->expert_lv || b->level > b->expert_max) continue;
    if (b->blocked_by && ff_town_buff_held(bs, b->blocked_by)) {
      ff_town_feed(x->p.feed, FF_FEED_BUFF_FAILED, b->id, i);
      continue;
    }
    if (!ff_town_buff_add(bs, b->id, b->level, (u32)((u64)b->time_ms * 60 / 1000), x->tick)) continue;
    ff_town_feed(x->p.feed, FF_FEED_BUFF, b->id, b->level);
    cast = true;
  }
  if (cast) ff_town_max_hp(c, x->p.progress, x->p.gear, bs);
}

// an unknown index is acknowledged and changes nothing, as the unknown key is (DPSrvr.cpp:11123-11129)
static u32 ff_town_npc_buff(FfTownCtx *x, u32 npc) {
  if (ff_town_npc_close(x->world, npc, FF_MMI_NPC_BUFF, x->p.body->pos)) ff_town_buff_rows(x, ff_town_npc_key(x->world, npc));
  return 0;
}

// CDPSrvr::OnBuyItem (DPSrvr.cpp:2802-2929): vendor, IsCloseNpc, the stock row the vendor sells (GetAtId), its
// stack, what the Penya pays for (TID_GAME_LACKMONEY), then CreateItem (TID_GAME_LACKSPACE) before AddGold; shop
// rate 1.0 and no tax
static u32 ff_town_buy(FfTownCtx *x, u32 npc, u32 entry, i32 count) {
  if (count < 1 || npc >= FF_NPC_COUNT) return FF_TID_INVALID;
  if (!ff_town_npc_close(x->world, npc, FF_MMI_TRADE, x->p.body->pos)) return FF_TID_RANGE;
  const FfShopItem *it = entry < ARRAY_SIZE(ff_shop_items) ? &ff_shop_items[entry] : NULL;
  const FfItemProp *p = it && cstr_equal(it->npc, ff_npcs[npc].key) ? ff_item_prop(it->item) : NULL;
  if (!p) return FF_TID_INVALID;
  count = MIN(count, it->count);
  i32 cost = MAX(1, (i32)p->cost);
  count = MIN(count, x->p.purse->penya / cost);
  if (count <= 0) return FF_TID_LACKMONEY;
  if (!ff_town_create_item(x->p.purse, p->id, count)) return FF_TID_LACKSPACE;
  x->p.purse->penya -= cost * count;
  ff_town_feed(x->p.feed, FF_FEED_ITEM, p->id, count);
  ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, -cost * count);
  return 0;
}

// The accepted swing keeps its right-hand item through the last marker, including an equip that would displace it.
static u32 ff_town_locked_parts(const FfStride *t) {
  return t->flags & FF_STRIDE_SWING ? 1u << FF_PARTS_RWEAPON : 0;
}

static FfItemsWearer ff_town_wearer(FfTownCtx *x) {
  FfCharacter *c = x->p.character;
  FfProgress *g = x->p.progress;
  FfFighter f = ff_town_gear_fighter(c, g, x->p.gear, x->p.buffs);
  FfItemsWearer w = {.level = c->level, .job = c->job, .sex = c->sex, .now = x->now,
                     .locked_parts = ff_town_locked_parts(x->stride), .points = {&c->hp, &g->mp, &g->fp}};
  ff_combat_max_pools(&f, &w.max_points[0], &w.max_points[1], &w.max_points[2]);
  return w;
}

// ---------- the mover ----------

// the 16 ms movement steps (player_motion.h) one 60 Hz tick spends: 25 in every 24 ticks, the same on the server and
// in the owner's prediction. A swing's frame clock instead runs the server's four action steps a 15 Hz process
// (Mover.cpp:3813-3819, 3862), one each tick
static u32 ff_town_steps(NetTick tick) {
  return tick ? (u32)((u64)tick * 25 / 24 - ((u64)tick - 1) * 25 / 24) : 1;
}

static FfMotion ff_town_motion(const FfBody *b, const FfStride *t) {
  return (FfMotion){.pos = b->pos, .dest = t->dest, .angle = t->angle, .vy = t->vy, .move = t->move, .jump = t->jump,
                    .turn = t->turn, .ground = t->ground, .walk = (t->flags & FF_STRIDE_WALK) != 0,
                    .has_dest = (t->flags & FF_STRIDE_DEST) != 0, .dest_x = (t->flags & FF_STRIDE_DEST_X) != 0,
                    .dest_z = (t->flags & FF_STRIDE_DEST_Z) != 0, .jump_latch = (t->flags & FF_STRIDE_LATCH) != 0,
                    .locked = (t->flags & FF_STRIDE_LOCKED) != 0, .walk_count = t->walk_count};
}

static void ff_town_motion_keep(FfBody *b, FfStride *t, const FfMotion *m) {
  b->pos = m->pos;
  b->yaw = ff_motion_heading(m);
  t->dest = m->dest, t->angle = m->angle, t->vy = m->vy, t->move = m->move, t->jump = m->jump, t->turn = m->turn;
  t->ground = m->ground;
  t->walk_count = m->walk_count;
  t->flags = (t->flags & (FF_STRIDE_SWING | FF_STRIDE_SWING_END | FF_STRIDE_SWING_SKILL)) |
             (m->walk ? FF_STRIDE_WALK : 0) | (m->has_dest ? FF_STRIDE_DEST : 0) | (m->dest_x ? FF_STRIDE_DEST_X : 0) |
             (m->dest_z ? FF_STRIDE_DEST_Z : 0) | (m->jump_latch ? FF_STRIDE_LATCH : 0) |
             (m->locked ? FF_STRIDE_LOCKED : 0);
}

static FfSwing ff_town_swing_of(const FfStride *t) {
  const FfMotionDef *clip = t->clip ? &ff_motion_defs[t->clip - 1] : NULL;
  return (FfSwing){.active = (t->flags & FF_STRIDE_SWING) != 0, .end = (t->flags & FF_STRIDE_SWING_END) != 0,
                   .skill = (t->flags & FF_STRIDE_SWING_SKILL) != 0, .old = t->old, .frame = t->frame, .last = t->last,
                   .step = t->step, .pause = t->pause, .fired = t->fired, .marks = clip ? clip->marks : NULL,
                   .mark_count = clip ? clip->mark_count : 0};
}

static void ff_town_swing_keep(FfStride *t, const FfSwing *w) {
  t->flags = (t->flags & ~(FF_STRIDE_SWING | FF_STRIDE_SWING_END | FF_STRIDE_SWING_SKILL)) |
             (w->active ? FF_STRIDE_SWING : 0) | (w->end ? FF_STRIDE_SWING_END : 0) | (w->skill ? FF_STRIDE_SWING_SKILL : 0);
  t->old = w->old, t->frame = w->frame, t->last = w->last, t->step = w->step, t->pause = w->pause, t->fired = w->fired;
  if (!w->active) t->clip = 0;
}

// a marker reached: the server's tick lands it. A network swing holds the hit-stop as ff_play_impact does for a
// target it sends the strike for
static b32 ff_town_contact(void *context) {
  ++((FfStride *)context)->contacts;
  ++((FfStride *)context)->hits;
  return true;
}

// an accepted attack: the clip at its speed (CModel::SetMotion), and ATKn's STOP_TURN and STAND or a melee skill's
// cleared move state, facing the target with movement locked (ActionMoverMsg.cpp:640-648, 682-687, 748-754)
static void ff_town_swing_begin(FfStride *t, v3 at, v3 to, const FfMotionDef *clip, f32 speed, b32 skill) {
  FfSwing w = ff_swing_start(clip->marks, clip->mark_count, clip->frames, clip->rate, speed, skill);
  t->clip = (u32)(clip - ff_motion_defs) + 1;
  ff_town_swing_keep(t, &w);
  t->angle = ff_motion_angle(ff_motion_degree(at, to));
  t->turn = 0;
  t->flags |= FF_STRIDE_LOCKED;
  if (t->jump == FF_JUMP_NONE) t->move = FF_MOVE_STAND;
  t->started_clip[t->swings % FF_TOWN_SWINGS] = t->clip;
  t->started_speed[t->swings % FF_TOWN_SWINGS] = speed;
  ++t->swings;
  t->hits = 0;
}

// a REPLACE: standing still on the ground at the new place, nothing swung or followed. FfFlight keeps the ride it held,
// so one taken off afterwards still lands the mover (ff_flight_mount)
static void ff_town_stand(FfStride *t) {
  FfStride stand = {.angle = t->angle, .ground = 1, .flags = t->flags & FF_STRIDE_WALK, .click = t->click,
                    .walk_count = t->walk_count, .swings = t->swings, .contacts = t->contacts, .releases = t->releases};
  mem_cpy(stand.started_clip, t->started_clip, sizeof stand.started_clip);
  mem_cpy(stand.started_speed, t->started_speed, sizeof stand.started_speed);
  *t = stand;
}

// ActionMoverState.cpp:802-849 dispatches the next ATKn against the held target without a new approach/range test.
static b32 ff_town_chain(EcsWorld *world, FfStride *t, FfMotion *m, FfSwing *w, const FfCharacter *c,
                         const FfProgress *g, const FfGear *gear, const FfBuffs *buffs) {
  if (w->skill || t->combo < 0 || t->combo >= 3 || c->level < (t->combo == 0 ? 2 : t->combo == 1 ? 8 : 12) ||
      c->hp <= 0 || m->jump != FF_JUMP_NONE || !ff_town_gear_hand(gear) || t->target >= FF_SPAWN_POPULATION) return false;
  const FfTownMobs *ms = ecs_resource_get(world, FfTownMobs);
  const FfMob *mob = ms ? ecs_component_get(world, ms->entity[t->target], FfMob) : NULL;
  if (!mob || mob->state != FF_TOWN_MOB_ALIVE || mob->serial != t->serial) return false;
  // a rider's ATK1 ends with ResetState and chains nothing (_ProcessStateAttack2, ActionMoverState2.cpp:557-566)
  if (ff_town_flying(gear)) return false;
  const FfJobSpec *j = &ff_job_specs[0];
  CString token = (CString)(t->combo == 0 ? j->attack2_motion : t->combo == 1 ? j->attack3_motion : j->attack4_motion);
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, token);
  if (!clip || clip->duration <= 0 || clip->hit_time < 0) return false;
  FfFighter fighter = ff_town_gear_fighter(c, g, gear, buffs);
  ff_town_swing_begin(t, m->pos, mob->pos, clip, ff_combat_attack_speed(&fighter), false);
  ++t->combo;
  m->angle = t->angle, m->turn = 0, m->move = FF_MOVE_STAND;
  *w = ff_town_swing_of(t);
  ff_swing_hit(w, ff_town_contact, t);
  ff_swing_advance(w);
  return true;
}

// a flying avatar's tick: ControlFlying's commands, then each 16 ms step one ProcessAction in flight (ff_flight_step);
// a swing under way keeps its clock as on the ground. The ground mover's walk toggle and destination click are taken
// without effect, so a landing finds none pending
static void ff_town_fly(FfBody *b, FfStride *t, FfFlight *f, FfSwing *w, const FfInput *in, u32 held, u32 presses, i32 mouse_x,
                        i32 mouse_y, const FfItemProp *ride, u32 steps, u32 side) {
  u32 walks = in->walk_count - t->walk_count;
  if (walks && walks < 0x80000000u) t->walk_count = in->walk_count;
  if (held & FF_KEY_DEST) t->click = in->click;
  f->flight_attr = FF_ATTR_NONE;
  ff_flight_command(b, t, f, held, presses, mouse_x, mouse_y, side);
  for (u32 s = 0; s < steps; ++s) {
    ff_flight_step(b, t, f, ride, side);
    if (s == 0 && ff_swing_step(w, ff_town_contact, t) == FF_SWING_RELEASED) {
      ++t->releases;
      if (!w->skill) ff_swing_hit(w, ff_town_contact, t);
    }
  }
  ff_town_swing_keep(t, w);
}

// the ride the server has on the avatar's PARTS_RIDE, never a client's claim: IsFly holds while one is worn
// (OBJMSG_MODE_FLY on equip, MoverEquip.cpp:2574-2582)
static const FfItemProp *ff_town_ride(const FfGear *g) {
  return g->item[FF_PARTS_RIDE] ? ff_item_prop(g->item[FF_PARTS_RIDE]) : NULL;
}

// both sides, each tick: the avatar's mover in ff_play_step's order. The input's new destination is set (SetDestPos)
// and a destination it dropped stops the mover (ProcessMoveArrival, MoverMove.cpp:250-254); then each 16 ms step runs
// CMover::Process, the swing, and ControlPlayer's messages from the keys (WndWorld.cpp:8500-8557). A basic swing let go
// still reads the marker its last advance crossed (ActionMoverState.cpp:953-954, 1080-1088). The server runs it for
// every avatar, a client for the one it predicts
ecs_system(ff_town_stride, EcsIn(FfInput), EcsInOut(FfBody), EcsInOut(FfStride), EcsInOut(FfFlight), EcsOptional(NetPredicted),
           EcsIn(FfCharacter), EcsIn(FfProgress), EcsIn(FfGear), EcsIn(FfBuffs), EcsResIn(NetSimTime),
           ecs_deps(EcsExternIn(FfMob), EcsExternIn(FfTownMobs))) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  u32 steps = ff_town_steps(tick);
  FfMotionWorld authority = ff_motion_server_world(), prediction = ff_motion_predict_world();
  for (i32 i = 0; i < it->count; i++) {
    const NetPredicted *predicted = ecs_sys_get_component_optional(NetPredicted, i);
    if (!net_predicted_simulate(predicted, tick)) continue;
    const FfMotionWorld *movement = predicted ? &prediction : &authority;
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    FfBody *b = ecs_sys_get_component_mut(FfBody, i);
    FfStride *t = ecs_sys_get_component_mut(FfStride, i);
    FfFlight *f = ecs_sys_get_component_mut(FfFlight, i);
    const FfGear *gear = ecs_sys_get_component(FfGear, i);
    const FfItemProp *ride = ff_town_ride(gear);
    u32 ride_id = ride ? gear->item[FF_PARTS_RIDE] : 0;
    if (ride_id != f->flight_item) ff_flight_mount(b, t, f, ride_id);
    FfMotion m = ff_town_motion(b, t);
    FfSwing w = ff_town_swing_of(t);
    // a dead mover's action state refuses every move message (OBJSTA_DEAD, ActionMoverMsg.cpp ~963)
    b32 alive = ecs_sys_get_component(FfCharacter, i)->hp > 0;
    u32 held = alive ? in->keys : 0;
    const FfBuffs *buffs = ecs_sys_get_component(FfBuffs, i);
    // ProcessAniSpeed: a running ATKn advances at this tick's GetAttackSpeed, cursor, pause and markers kept
    // (Mover.cpp:3084-3097, 3862)
    if (w.active && !w.skill && t->clip) {
      FfFighter f = ff_town_gear_fighter(ecs_sys_get_component(FfCharacter, i), ecs_sys_get_component(FfProgress, i),
                                         ecs_sys_get_component(FfGear, i), buffs);
      w.step = ff_swing_rate(ff_motion_defs[t->clip - 1].rate, ff_combat_attack_speed(&f));
    }
    // each flight count is taken once, on the ground too, so a press there toggles nothing later
    u32 presses = in->flight_count - f->flight_count;
    if (presses >= 0x80000000u) presses = 0;
    else f->flight_count = in->flight_count;
    i32 mouse_x = (i32)(in->flight_mouse_x - f->flight_mouse_x), mouse_y = (i32)(in->flight_mouse_y - f->flight_mouse_y);
    f->flight_mouse_x = in->flight_mouse_x, f->flight_mouse_y = in->flight_mouse_y;
    if (ride) {
      ff_town_fly(b, t, f, &w, in, held, alive ? presses : 0, alive ? mouse_x : 0, alive ? mouse_y : 0, ride,
                  steps, predicted ? FF_COLL_PREDICT : FF_COLL_SERVER);
      continue;
    }
    u32 walks = in->walk_count - m.walk_count;
    b32 walk_poll = false;
    if (walks && walks < 0x80000000u) {
      m.walk_count = in->walk_count;
      walk_poll = (held & FF_KEY_WALK_POLL) != 0;
      if (alive && ((walks - walk_poll) & 1u)) m.walk = !m.walk;
    }
    if (!(held & FF_KEY_DEST)) {
      if (m.has_dest && m.jump == FF_JUMP_NONE) m.move = FF_MOVE_STAND;
      m.has_dest = false;
    } else if (in->click != t->click) {
      t->click = in->click;
      ff_motion_set_dest(&m, in->dest);
    }
    FfMotionInput keys = ff_motion_keys(held & FF_KEY_AHEAD, held & FF_KEY_BACK, held & FF_KEY_LEFT,
                                        held & FF_KEY_RIGHT, false, held & FF_KEY_JUMP);
    keys.clear = (held & FF_KEY_CLEAR) != 0;
    f32 speed = ff_town_run_speed(buffs);
    for (u32 s = 0; s < steps; ++s) {
      ff_motion_process(&m, speed, movement);
      m.died = m.blocked = false;
      if (s == 0 && ff_swing_step(&w, ff_town_contact, t) == FF_SWING_RELEASED) {
        ++t->releases;
        if (!w.skill && (!(held & FF_KEY_CHAIN) ||
            !ff_town_chain(it->world, t, &m, &w, ecs_sys_get_component(FfCharacter, i),
                           ecs_sys_get_component(FfProgress, i), ecs_sys_get_component(FfGear, i), buffs)))
          ff_swing_hit(&w, ff_town_contact, t);
      }
      keys.locked = (held & FF_KEY_LOCKED) || w.active;
      if (!s && walk_poll) m.walk = !m.walk;
      ff_motion_command(&m, keys);
      keys.clear = false;
    }
    ff_town_motion_keep(b, t, &m);
    ff_town_swing_keep(t, &w);
  }
}

// server: the ride comes off where the source takes it off by itself, CMover::UnequipRide into the bag when it has room
// (MoverEquip.cpp:2574-2582): a NOFLY cell this tick's flight met (ActionMoverCollision.cpp:99-104) and a death in
// flight (DoDie, Mover.cpp:5201-5202). The next mover tick lands the avatar (ff_flight_mount)
ecs_system(ff_town_flight_land, EcsInOut(FfGear), EcsInOut(FfPurse), EcsInOut(FfCharacter), EcsInOut(FfAvatar),
           EcsIn(FfFlight), EcsIn(FfProgress), EcsIn(FfBuffs)) {
  for (i32 i = 0; i < it->count; ++i) {
    FfGear *gear = ecs_sys_get_component_mut(FfGear, i);
    FfCharacter *c = ecs_sys_get_component_mut(FfCharacter, i);
    if (!ff_town_flying(gear) || (ecs_sys_get_component(FfFlight, i)->flight_attr != FF_ATTR_NOFLY && c->hp > 0)) continue;
    if (!ff_slots_unequip(ff_town_bag(ecs_sys_get_component_mut(FfPurse, i)), ff_town_worn(gear), FF_PARTS_RIDE)) continue;
    ff_town_max_hp(c, ecs_sys_get_component(FfProgress, i), gear, ecs_sys_get_component(FfBuffs, i));
    ecs_sys_get_component_mut(FfAvatar, i)->save_dirty = true;
  }
}

// a job skill's melee row in the play tables, NULL for one the port has none for
static const FfSkillSpec *ff_town_skill_spec(u32 id) {
  for (i32 i = 0; i < FF_SKILL_SPEC_COUNT; ++i)
    if (ff_skill_specs[i].id == id) return &ff_skill_specs[i];
  return NULL;
}

// STATE_BASEMOTION_MODE ends: no cast runs (SetStateNotMode, m_nReadyTime = 0, m_dwUseItemId = 0)
static void ff_town_cast_cancel(FfCast *c) { *c = (FfCast){0}; }

// the casts this server completes: a Town Blinkwing's and a named Blinkwing's whose dwWeaponType is Madrigal, the
// one world it hosts (DoUseItemBlinkWing, MoverSkill.cpp:1511-1512, 1790-1845); a board or a wing to another world
// keeps the earlier refusal until its own effect is ported
static b32 ff_town_wing(const FfItemProp *p) {
  return p && p->parts < 0 && p->kind2 == FF_IK2_BLINKWING && p->ready_ms &&
         (p->kind3 == FF_IK3_TOWNBLINKWING || (p->kind3 == FF_IK3_BLINKWING && p->weapon_type == FF_WI_WORLD_MADRIGAL));
}

// IsUseItemReadyTime and IsEquipAble both check the ride (Mover.cpp:2772-2819; MoverEquip.cpp:1490-1543); Neuz asks
// for none off the ground (WndManager.cpp:2739-2742).
static b32 ff_town_can_mount(const FfBody *body, const FfStride *stride, const FfCharacter *character, const FfGear *gear,
                             const FfItemProp *p) {
  return FF_WORLD_FLY && !gear->item[FF_PARTS_RIDE] && character->hp > 0 &&
         stride->ground && stride->move == FF_MOVE_STAND && stride->jump == FF_JUMP_NONE &&
         !(stride->flags & (FF_STRIDE_DEST | FF_STRIDE_SWING)) &&
         flyff_world_attribute(body->pos.x, body->pos.z) != FF_ATTR_NOFLY &&
         ff_item_fits(gear->item[FF_PARTS_RWEAPON], p, (FfItemsWearer){.level = character->level, .job = character->job, .sex = character->sex});
}

// UnequipRide calls EquipItem, including the attack/death and current-cell gates (MoverEquip.cpp:1707-1720, 1736, 2555-2581).
static b32 ff_town_can_dismount(const FfBody *body, const FfStride *stride, const FfCharacter *character) {
  u32 attr = flyff_world_attribute(body->pos.x, body->pos.z);
  return character->hp > 0 && !(stride->flags & FF_STRIDE_SWING) && attr != FF_ATTR_NOFLY && attr != FF_ATTR_NOWALK && attr != FF_ATTR_NOMOVE;
}

// UnequipRide's EquipItem(FALSE): the gates above, then the ride to the bag, a Vagrant ride removed
// (MoverEquip.cpp:2555-2581); also the forced dismount ActionMoverCollision.cpp:94 calls at the reverted position
static b32 ff_town_dismount(const FfBody *body, const FfStride *stride, const FfCharacter *character, FfPurse *purse,
                            FfGear *gear) {
  return ff_town_flying(gear) && ff_town_can_dismount(body, stride, character) &&
         ff_slots_unequip(ff_town_bag(purse), ff_town_worn(gear), FF_PARTS_RIDE);
}

enum { FF_SKILL_USE_NORMAL, FF_SKILL_USE_QUEUESTART, FF_SKILL_USE_QUEUEING }; // SUT_* (Mover.h:133-136)

// dwLinkKind against the hand (MoverSkill.cpp:470-569): an IK3_SHIELD skill reads the shield; an IK3_ENCHANTWEAPON one
// asks a held weapon with an element, which no item of this port carries (m_bItemResist NO_PROP); any other kind is
// the active hand's IK3
static u32 ff_town_skill_link(const FfGear *gear, const FfJobSkill *job) {
  if (job->link_kind < 0) return 0;
  if (job->link_kind == FF_IK3_ENCHANTWEAPON) return FF_TID_NOTELEWEAPON;
  const FfItemProp *p =
      job->link_kind == FF_IK3_SHIELD ? ff_item_prop(gear->item[FF_PARTS_SHIELD]) : ff_town_hold(gear);
  return p && p->kind3 == (u32)job->link_kind ? 0 : FF_TID_WRONGITEM;
}

// ff_play_begin on the server: a live mob of that spawn in the weapon's or the skill's reach and no attack in
// progress; for a job skill (skill: its index + 1) OnUseSkill's and DoUseSkill's checks in their order (DPSrvrLux.cpp:
// 46-99, MoverSkill.cpp:288-887), the FP spent as its clip starts. The swing then runs on the tick and each marker it
// reaches lands in ff_town_resolve
static u32 ff_town_attack(FfTownCtx *x, u32 slot, u32 serial, u32 skill, u32 use) {
  if (slot >= x->mobs->population || skill > FF_JOB_SKILL_COUNT) return FF_TID_INVALID;
  // SUT_QUEUESTART names the bar's first slot (CWndTaskBar::UseSkillQueue)
  if (use == FF_SKILL_USE_QUEUESTART && (!skill || x->p.bar->slot[0] != skill || x->p.bar->queue >= 0))
    return FF_TOWN_IGNORED;
  FfCharacter *c = x->p.character;
  FfProgress *g = x->p.progress;
  FfStride *t = x->stride;
  const FfJobSkill *job = skill ? &ff_job_skills[skill - 1] : NULL;
  const FfSkillSpec *k = job ? ff_town_skill_spec(job->id) : NULL;
  i32 learned = job ? g->skill[skill - 1] : 0;
  // a skill at level 0 or past its ExpertMax is dropped before anything answers (DPSrvrLux.cpp:74-75)
  if (job && (!k || learned < 1 || learned > job->expert_max)) return FF_TOWN_IGNORED;
  b32 flying = ff_town_flying(x->p.gear);
  // DoUseSkill refuses before testing the hand, reach, FP or MP (MoverSkill.cpp:288-296).
  if (job && flying) return FF_TOWN_IGNORED;
  const FfMob *m = ecs_component_get(x->world, x->mobs->entity[slot], FfMob);
  // DoUseSkill returns FALSE without a word for a dead caster or a target that is gone (MoverSkill.cpp:293-296, 337)
  if (!m || m->state != FF_TOWN_MOB_ALIVE || m->serial != serial) return job ? FF_TOWN_IGNORED : FF_TID_TARGET;
  // IsAttackAble keeps the client from sending at a mob of the other mode, and GetHitType fails its hit
  // (WndWorldControlPlayer.cpp:796; Mover.cpp:6612-6615; MoverAttack.cpp:1906-1907)
  if (!ff_combat_air_target(flying, &ff_mob_specs[m->spec])) return FF_TOWN_IGNORED;
  // a dead mover is in an action state, which refuses OBJMSG_ATKn (ActionMoverMsg.cpp:600-601); reach is the full 3D
  // distance (Obj.cpp:794-815)
  if (c->hp <= 0) return job ? FF_TOWN_IGNORED : FF_TID_INVALID;
  // a skill's dwLinkKind asks its IK3 of the hand (MoverSkill.cpp:470-569), and a skill naming a dwHanded takes only a
  // held item of that hold, the empty hand's NULL_ID refused too (:600-619; Mover.cpp:2949-2953); a basic swing needs a
  // hand this port resolves
  u32 link = job ? ff_town_skill_link(x->p.gear, job) : 0;
  if (link) return link;
  if (job && job->handed >= 0 && ff_town_hold(x->p.gear)->handed != job->handed) return FF_TID_WRONGITEM;
  if (!job && !ff_town_gear_hand(x->p.gear)) return FF_TID_HAND;
  // below dwReqDisLV DoUseSkill refuses without a word (MoverSkill.cpp:631-632); short of the dwReSkill1 prerequisite's
  // rank it sends the raw text "SkillLevel1 " (:638-646)
  if (job && c->level < job->req_level) return FF_TOWN_IGNORED;
  if (job && job->re_skill1 >= 0 && g->skill[job->re_skill1] < job->re_level1) return FF_TID_SKILLLEVEL1;
  v3 at = x->p.body->pos;
  if (!ff_combat_reach(at, m->pos, k ? k->reach : ff_job_specs[0].reach, ff_player_spec.radius, ff_mob_specs[m->spec].radius))
    return FF_TID_RANGE;

  // a skill's line again here: IntersectObjLine between the actor and the mob, both at +0.5 m (MoverMove.cpp:83-99,
  // 168-182). The client refuses a blocked line with TID_GAME_BLOCKTARGETING before it sends anything, and the server
  // drops it as silently as any other out-of-range request
  if (k) {
    v3 from = {at.x, at.y + .5f, at.z}, to = m->pos;
    to.y += .5f;
    f32 f;
    if (ff_collision_line(from, to, FF_COLL_SERVER, &f)) return FF_TID_RANGE;
  }
  const FfMotionDef *clip =
      ff_model_motion_def(ff_player_type, ff_player_spec.id, k ? (CString)k->motion : (CString)ff_job_specs[0].attack_motion);
  if (!clip || clip->duration <= 0 || clip->hit_time < 0) return FF_TID_INVALID;
  FfSkillSpec at_level = k ? ff_combat_skill_at(k, learned) : (FfSkillSpec){0};
  // the FP check comes before the motion is asked for (MoverSkill.cpp:730-746, 835); these skills cost no MP
  if (k && g->fp < MAX(0, at_level.fp)) return FF_TID_REQFP;
  if (k && g->mp < MAX(0, at_level.mp)) return FF_TID_SKILL;
  // an attack in progress or a jump refuses another (MoverMsg.cpp:427-445; WndWorld.cpp:6197-6205), a melee skill
  // with OBJMSG_MELEESKILL's -2 while any attack state holds (ActionMoverMsg.cpp:738-745)
  // a first-job cast running is an action state too (ActionMoverMsg.cpp:777-782)
  const FfSkillCasting *casting = ecs_component_get(x->world, x->self, FfSkillCasting);
  if ((t->flags & FF_STRIDE_SWING) || t->jump != FF_JUMP_NONE || (casting && casting->skill))
    return k ? FF_TOWN_IGNORED : FF_TID_TOOFAST;
  FfFighter f = ff_town_gear_fighter(c, g, x->p.gear, x->p.buffs);
  // the clip started: its FP is spent now, before its hit (MoverSkill.cpp:840-854)
  g->fp -= MAX(0, at_level.fp);
  g->mp -= MAX(0, at_level.mp);
  ff_town_swing_begin(t, at, m->pos, clip, k ? 1 : ff_combat_attack_speed(&f), k != NULL);
  t->target = slot, t->serial = serial, t->skill = (i32)skill, t->rank = learned, t->combo = 0;
  // the attacker's m_nAtkCnt = 1 on OBJMSG_ATK (ActionMoverMsg.cpp:685): IsAttackMode for ten seconds (Mover.cpp:9227-9233)
  x->p.avatar->atk_cnt = 1, x->p.avatar->battle_tick = (u32)x->tick;
  // SUT_QUEUESTART starts the Action Slot at its first slot against this mob (DPSrvrLux.cpp:84-87; m_idSetTarget)
  if (use == FF_SKILL_USE_QUEUESTART) {
    FfSkillBar *bar = x->p.bar;
    bar->queue = 0, bar->target = slot, bar->serial = serial, bar->approach = false;
  }
  return 0;
}

// OnEndSkillQueue (UserTaskBar.cpp:195-201): the bar stops and its command goes
static void ff_town_end_queue(FfSkillBar *bar) {
  bar->queue = -1;
  bar->approach = false;
}

// a live mob in this life, by its spawn slot
static const FfMob *ff_town_live(const FfTownCtx *x, u32 slot, u32 serial) {
  if (slot >= x->mobs->population) return NULL;
  const FfMob *m = ecs_component_get(x->world, x->mobs->entity[slot], FfMob);
  return m && m->state == FF_TOWN_MOB_ALIVE && m->serial == serial ? m : NULL;
}

// CUserTaskBar::SetNextSkill (UserTaskBar.cpp:203-242), as a melee skill's clip lets go (OnActEndMeleeSkill,
// MoverActEvent.cpp:2056-2068): the next slot's Action Points go first (6, 8, 11 and 30 for slots 1 to 4), then
// CMD_SetUseSkill. A command refused at once (a dead caster, a target gone: MoverMsg.cpp:176-180, 369-386) passes to the
// slot after it with its points still spent; an accepted one approaches its target (ff_town_arrive). An empty slot,
// the fifth or points that run short end the bar (OnEndSkillQueue, :195-201)
static void ff_town_next_skill(FfTownCtx *x) {
  FfSkillBar *bar = x->p.bar;
  x->p.avatar->save_dirty = true;
  while (bar->queue >= 0) {
    i32 at = ++bar->queue;
    i32 cost = at == 1 ? 6 : at == 2 ? 8 : at == 3 ? 11 : 30;
    i32 left = at < FF_TOWN_ACTION_SLOTS ? bar->action_point - cost : -1;
    if (left < 0 || !bar->slot[at]) {
      ff_town_end_queue(bar);
      return;
    }
    bar->action_point = left;
    // CMD_SetUseSkill answers a rider 0, as it does a dead caster (MoverMsg.cpp:176)
    if (ff_town_flying(x->p.gear) || x->p.character->hp <= 0 || !ff_town_live(x, bar->target, bar->serial)) continue;
    bar->approach = true;
    return;
  }
}

// the server's ProcessMoveArrival for the running slot's command, in the 15 Hz arrival test (MoverMove.cpp:279-325):
// out of the skill's reach it waits while its owner closes in; arrived with something in the line between them it
// says TID_GAME_BLOCKTARGETING, otherwise DoUseSkill. Any of these that starts no clip ends the bar, since nothing will
// chain on. A target that is gone drops the command (ProcessMove, MoverMove.cpp:400-412)
static void ff_town_arrive(FfTownCtx *x) {
  FfSkillBar *bar = x->p.bar;
  if (bar->queue < 0 || !bar->approach) return;
  // the queue's next CMD_SetUseSkill while an item's cast runs only cancels it (MoverMsg.cpp:182-208)
  if (x->p.cast->slot) {
    ff_town_cast_cancel(x->p.cast);
    ff_town_end_queue(bar);
    return;
  }
  const FfMob *m = ff_town_live(x, bar->target, bar->serial);
  const FfSkillSpec *k = ff_town_skill_spec(ff_job_skills[bar->slot[bar->queue] - 1].id);
  if (!m || !k || ff_town_flying(x->p.gear) || x->p.character->hp <= 0) {
    ff_town_end_queue(bar);
    return;
  }
  v3 at = x->p.body->pos;
  if (!ff_combat_reach(at, m->pos, k->reach, ff_player_spec.radius, ff_mob_specs[m->spec].radius)) return;
  bar->approach = false;
  v3 from = {at.x, at.y + .5f, at.z}, to = {m->pos.x, m->pos.y + .5f, m->pos.z};
  f32 f;
  u32 refused = ff_collision_line(from, to, FF_COLL_SERVER, &f) ? FF_TID_BLOCKTARGETING
                                                : ff_town_attack(x, bar->target, bar->serial, bar->slot[bar->queue],
                                                                 FF_SKILL_USE_QUEUEING);
  if (!refused) return;
  ff_town_end_queue(bar);
  if (refused != FF_TOWN_IGNORED) ff_town_feed(x->p.feed, FF_FEED_REFUSED, refused, FF_REQ_ATTACK);
}

// OnSkillTaskBar (DPSrvr.cpp:2125-2175) takes the five slots as sent; this server also holds them to the order
// CWndTaskBar::CheckAddSkill keeps (WndTaskBar.cpp:1665-1782), refuses an edit while the bar runs as SetSkillQueue does
// (:1786) and takes the whole bar or none of it (spec 05 §9.2)
static u32 ff_town_skill_bar(FfTownCtx *x, u32 packed) {
  if (x->p.bar->queue >= 0) return FF_TID_INVALID;
  FfSkillBar next = *x->p.bar;
  for (u32 i = 0; i < FF_TOWN_ACTION_SLOTS; ++i) next.slot[i] = (u8)((packed >> (6 * i)) & 63u);
  if (!ff_town_bar_fits(next.slot, x->p.progress->skill)) return FF_TID_INVALID;
  *x->p.bar = next;
  return 0;
}

// the markers the swing reached since the last tick, each a hit on its mob if it still lives that life
static void ff_town_contacts(FfTownCtx *x) {
  FfStride *t = x->stride;
  for (FfAvatar *a = x->p.avatar; a->contacts != t->contacts; ++a->contacts) {
    // GetHitType fails a hit across the flight line (MoverAttack.cpp:1906-1907; Mover.cpp:6612-6615)
    const FfMob *target = ff_town_live(x, t->target, t->serial);
    if (!target || !ff_combat_air_target(ff_town_flying(x->p.gear), &ff_mob_specs[target->spec]) ||
        x->fight->count == FF_TOWN_FIGHT) continue;
    // the damage message names the caster as attacker, which cancels its cast as it would the victim's
    // (DPClient.cpp:1811-1818)
    ff_town_cast_cancel(x->p.cast);
    // each hit marker of a melee skill's clip is an OnMeleeSkill with its own damage (ActionMoverState.cpp:632-657,
    // MoverActEvent.cpp:139-156): Brandish's three, Clean Hit's and Over Cutter's one
    FfTownHit hit = {.avatar = x->self, .mob = t->target, .serial = t->serial, .skill = t->skill, .rank = t->rank,
                     .first = !t->skill && t->combo == 0,
                     .force = t->skill && ff_job_skills[t->skill - 1].combo == FF_COMBO_FINISH, .angle = t->angle,
                     .fighter = ff_town_gear_fighter(x->p.character, x->p.progress, x->p.gear, x->p.buffs)};
    x->fight->hits[x->fight->count++] = hit;
    // an SRO_REGION skill (Burst Crack) is ApplySkillAround from the target: every other live mob whose sphere meets
    // the target's within the row's dwSkillRange takes the same skill, the attacker never (Ctrl.cpp:420-560, 1491-1505)
    const FfSkillSpec *k = t->skill ? ff_town_skill_spec(ff_job_skills[t->skill - 1].id) : NULL;
    for (u32 j = 0; k && k->range > 0 && j < x->mobs->population && x->fight->count < FF_TOWN_FIGHT; ++j) {
      const FfMob *m = j == t->target ? NULL : ecs_component_get(x->world, x->mobs->entity[j], FfMob);
      f32 near = ff_mob_specs[target->spec].radius;
      if (!m || m->state != FF_TOWN_MOB_ALIVE ||
          !ff_combat_reach(target->pos, m->pos, k->range, near, ff_mob_specs[m->spec].radius))
        continue;
      hit.mob = j, hit.serial = m->serial, hit.first = false;
      x->fight->hits[x->fight->count++] = hit;
    }
  }
  FfAvatar *a = x->p.avatar;
  if (a->releases == t->releases) return;
  a->releases = t->releases;
  if (t->combo && (t->flags & FF_STRIDE_SWING)) a->atk_cnt = 1, a->battle_tick = (u32)x->tick;
  if (t->skill && !(t->flags & FF_STRIDE_SWING) && x->p.bar->queue >= 0) ff_town_next_skill(x);
}


// ---------- parties: membership ----------

static EcsEntity ff_party_live(EcsWorld *w, EcsEntity e) { return e && ecs_entity_is_alive(w, e) ? e : 0; }

static u32 ff_party_slot(EcsWorld *w, EcsEntity e) {
  const FfAvatar *a = e ? ecs_component_get(w, e, FfAvatar) : NULL;
  return a ? a->slot + 1 : 0;
}

static i32 ff_party_index(const FfPartyRow *r, u32 who) {
  for (u32 i = 0; r && who && i < r->size; ++i)
    if (r->member[i] == who) return (i32)i;
  return -1;
}

// the party listing a character, the core's IsMember on m_uPartyId (party.cpp:115-141)
static FfPartyRow *ff_party_of(EcsWorld *w, const FfParties *ps, u32 who) {
  for (u32 k = 0; who && k < FF_PARTIES; ++k) {
    FfPartyRow *r = ecs_component_get_mut(w, ps->entity[k], FfPartyRow);
    if (r && r->id && ff_party_index(r, who) >= 0) return r;
  }
  return NULL;
}

static void ff_party_tell(EcsWorld *w, EcsEntity e, u32 kind, u32 a, i32 b) {
  FfFeed *f = ff_party_live(w, e) ? ecs_component_get_mut(w, e, FfFeed) : NULL;
  if (f) ff_town_feed(f, kind, a, b);
}

static void ff_party_tell_all(EcsWorld *w, const FfPartyRow *r, u32 event, i32 b) {
  for (u32 i = 0; i < r->size; ++i) ff_party_tell(w, r->avatar[i], FF_FEED_PARTY, event, b);
}

// AddPartyMember(NULL…): the character's view holds no party; an invite waiting on it stays
static void ff_party_unview(EcsWorld *w, EcsEntity e) {
  FfParty *v = ff_party_live(w, e) ? ecs_component_get_mut(w, e, FfParty) : NULL;
  if (v) *v = (FfParty){.invite_from = v->invite_from, .invite_level = v->invite_level, .invite_job = v->invite_job,
                        .invite_seq = v->invite_seq};
}

// CParty::Serialize to every member online (party.cpp:169-223), each one's level and job as last seen
static void ff_party_publish(EcsWorld *w, FfPartyRow *r) {
  FfParty view = {.id = r->id, .size = r->size, .level = r->level, .exp = r->exp, .point = r->point,
                  .share_item = r->share_item, .share_exp = r->share_exp};
  for (u32 i = 0; i < r->size; ++i) {
    const FfCharacter *c = ff_party_live(w, r->avatar[i]) ? ecs_component_get(w, r->avatar[i], FfCharacter) : NULL;
    if (c) r->level_of[i] = c->level, r->job_of[i] = c->job;
    view.member[i] = r->member[i], view.member_level[i] = r->level_of[i], view.member_job[i] = r->job_of[i];
    if (!r->avatar[i]) view.offline |= 1u << i;
  }
  b32 unborn = false;
  for (u32 i = 0; i < r->size; ++i) {
    FfParty *v = ff_party_live(w, r->avatar[i]) ? ecs_component_get_mut(w, r->avatar[i], FfParty) : NULL;
    // a member back this tick whose avatar the world has not made yet takes the view on a later tick
    unborn |= r->avatar[i] && !v;
    if (!v) continue;
    view.me = r->member[i], view.invite_from = v->invite_from, view.invite_level = v->invite_level, view.invite_seq = v->invite_seq;
    view.invite_job = v->invite_job;
    *v = view;
  }
  r->dirty = unborn;
}

// a member here whose level or job moved since its view was published
static b32 ff_party_moved(EcsWorld *w, const FfPartyRow *r) {
  for (u32 i = 0; i < r->size; ++i) {
    const FfCharacter *c = ff_party_live(w, r->avatar[i]) ? ecs_component_get(w, r->avatar[i], FfCharacter) : NULL;
    if (c && (c->level != r->level_of[i] || c->job != r->job_of[i])) return true;
  }
  return false;
}

static void ff_party_swap(FfPartyRow *r, u32 i, u32 j) {
  u32 member = r->member[i], away = r->away_since[i];
  EcsEntity avatar = r->avatar[i];
  i32 level = r->level_of[i], job = r->job_of[i];
  r->member[i] = r->member[j], r->avatar[i] = r->avatar[j], r->away_since[i] = r->away_since[j];
  r->level_of[i] = r->level_of[j], r->job_of[i] = r->job_of[j];
  r->member[j] = member, r->avatar[j] = avatar, r->away_since[j] = away, r->level_of[j] = level, r->job_of[j] = job;
}

// DeleteMember (party.cpp:143-161) and what the worlds tell (DPCoreClient.cpp:913-994): the ones after it move up;
// under two members the party is deleted, the last one hearing PARTYDESTROY (DPCacheSrvr.cpp:927-933); a leader who
// leaves is followed by the old second (:934-951)
static void ff_party_drop(EcsWorld *w, FfPartyRow *r, u32 at) {
  u32 gone = r->member[at];
  EcsEntity e = r->avatar[at];
  for (u32 i = at; i + 1 < r->size; ++i) ff_party_swap(r, i, i + 1);
  --r->size;
  r->member[r->size] = 0, r->avatar[r->size] = 0;
  ff_party_unview(w, e);
  ff_party_tell(w, e, FF_FEED_PARTY, FF_PARTY_EXIT, 0);
  if (r->size < 2) {
    ff_party_unview(w, r->avatar[0]);
    ff_party_tell(w, r->avatar[0], FF_FEED_PARTY, FF_PARTY_DESTROY, 0);
    *r = (FfPartyRow){0};
    return;
  }
  r->dirty = true;
  ff_party_tell_all(w, r, FF_PARTY_REMOVE, (i32)gone);
  if (at == 0) ff_party_tell_all(w, r, FF_PARTY_LEADER, (i32)r->member[0]);
}

// RemoveConnection (party.cpp:1191-1255; DPCoreClient.cpp:1022-1099): the member is away from this tick; a leader who
// goes hands the party to the first member still here, and a party with nobody here is deleted
static void ff_party_away(EcsWorld *w, FfPartyRow *r, u32 at, u32 tick) {
  r->avatar[at] = 0, r->away_since[at] = tick, r->dirty = true;
  ff_party_tell_all(w, r, FF_PARTY_OFFLINE, (i32)r->member[at]);
  if (at != 0) return;
  for (u32 j = 1; j < r->size; ++j) {
    if (!r->avatar[j]) continue;
    ff_party_swap(r, 0, j);
    return;
  }
  *r = (FfPartyRow){0};
}

// AddConnection (party.cpp:1165-1189; DPCoreClient.cpp:996-1020): a returning member is here again
static void ff_party_back(EcsWorld *w, FfParties *ps, u32 slot, EcsEntity e) {
  ps->avatar[slot] = e;
  FfPartyRow *r = ff_party_of(w, ps, slot + 1);
  if (!r) return;
  ff_party_tell_all(w, r, FF_PARTY_ONLINE, (i32)(slot + 1));
  i32 at = ff_party_index(r, slot + 1);
  r->avatar[at] = e, r->away_since[at] = 0;
  r->dirty = true;
}

// the regular party requests in the core's order (DPSrvr.cpp:9787-9840; DPCacheSrvr.cpp:720-1102). A refusal v15 sends
// the requester comes back as its own; one it sends the leader lands in the leader's feed; "silent" changes nothing
// client: the invite confirm (CWndPartyConfirm, DPClient.cpp:4483-4518) for the invite the server's view holds: it shows
// until this client answers that invite, so a pending invite shows on the first snapshot and a new one from the same
// leader shows again, with no feed entry needed
typedef struct {
  u32 answered; // the invite_seq this client last answered
} FfPartyConfirm;

static b32 ff_party_confirming(const FfPartyConfirm *c, const FfParty *v) {
  return v->invite_from && v->invite_seq != c->answered;
}

// a frame's answer to the confirm, 1 YES and 2 NO: only a frame that began with the confirm owning the input takes one,
// so the keys and click of the frame it arrives in stay with whoever owned them then
static u32 ff_party_confirm_key(const FfPartyConfirm *c, const FfParty *v, b32 held, b32 yes, b32 no) {
  if (!held || !ff_party_confirming(c, v)) return 0;
  return yes ? 1u : no ? 2u : 0u;
}

// YES joins, NO declines with reason 0 (WndParty.cpp CWndPartyConfirm::OnChildNotify)
static void ff_party_confirm_answer(FfPartyConfirm *c, const FfParty *v, FfTownAsks *asks, b32 yes) {
  if (ff_party_confirming(c, v) && ff_town_ask(asks, yes ? FF_REQ_PARTY_ACCEPT : FF_REQ_PARTY_DECLINE, 0, 0, 0, 0))
    c->answered = v->invite_seq;
}

#define FF_PARTY_BATTLE_TICKS 600u // attack mode's 150 world frames at 15 a second, as ticks (spec 04 §9)

static u32 ff_party_request(EcsWorld *w, FfParties *ps, EcsEntity self, const FfInput *in, u32 tick) {
  u32 me = ff_party_slot(w, self);
  FfPartyRow *mine = ff_party_of(w, ps, me);
  FfParty *view = ecs_component_get_mut(w, self, FfParty);
  switch (in->op) {
  case FF_REQ_PARTY_INVITE: {
    // the client's own checks, which the server repeats (WndWorld.cpp:11227-11247): only its leader adds, up to 8
    if (mine && mine->member[0] != me) return FF_TID_PARTY_LEADER;
    if (mine && mine->size + 1 > FF_PARTY_MEMBERS) return FF_TID_FULLPARTY3;
    EcsEntity to = ff_party_live(w, in->a <= FF_TOWN_ROSTER ? ps->avatar[in->a - 1] : 0);
    if (!to) return FF_TID_PARTY_OTHERSVR;
    FfPartyRow *theirs = ff_party_of(w, ps, in->a);
    if (theirs) return theirs == mine ? FF_TID_PARTY_EXISTCHR : FF_TID_PARTY_OTHER;
    // IsAttackMode (Mover.cpp:9227-9233) measured on ticks: a hit or swing 599 ticks back still refuses, 600 does not
    const FfAvatar *ta = ecs_component_get(w, to, FfAvatar);
    if (ta->atk_cnt && tick - ta->battle_tick < FF_PARTY_BATTLE_TICKS) return FF_TID_BATTLE_NOTPARTY;
    FfParty *invited = ecs_component_get_mut(w, to, FfParty);
    if (invited->invite_from) return 0;
    const FfCharacter *c = ecs_component_get(w, self, FfCharacter);
    invited->invite_from = me, invited->invite_level = c->level, invited->invite_job = c->job, ++invited->invite_seq;
    ff_party_tell(w, to, FF_FEED_PARTY, FF_PARTY_INVITED, (i32)me);
    return 0;
  }
  case FF_REQ_PARTY_ACCEPT: case FF_REQ_PARTY_DECLINE: {
    u32 from = view->invite_from;
    if (!from) return 0;
    view->invite_from = 0, view->invite_level = view->invite_job = 0;
    EcsEntity leader = ff_party_live(w, ps->avatar[from - 1]);
    if (!leader) return 0;
    // AddPartyRequestCancel names the invitee to the leader (User.cpp:1367; DPClient.cpp:4531-4578)
    if (in->op == FF_REQ_PARTY_DECLINE) {
      ff_party_tell(w, leader, FF_FEED_PARTY, in->a == 3 ? FF_PARTY_DENIED : FF_PARTY_DECLINED, (i32)me);
      return 0;
    }
    if (mine) {
      ff_party_tell(w, leader, FF_FEED_REFUSED, FF_TID_PARTY_DIFFERENT, (i32)in->op);
      return 0;
    }
    FfPartyRow *r = ff_party_of(w, ps, from);
    if (r) {
      u32 full = r->level <= 5 ? FF_TID_FULLPARTY1 : r->level <= 9 ? FF_TID_FULLPARTY2 : FF_TID_FULLPARTY3;
      u32 refused = r->member[0] != from ? FF_TID_PARTY_NOINVITE : r->size >= FF_PARTY_MEMBERS ? full : 0;
      if (refused) {
        ff_party_tell(w, leader, FF_FEED_REFUSED, refused, (i32)in->op);
        return 0;
      }
      // an add goes to every member, the newcomer too, each told JOIN1 of it (DPCoreClient.cpp:848-868;
      // DPClient.cpp:4418-4424)
      r->member[r->size] = me, r->avatar[r->size++] = self;
      ff_party_tell_all(w, r, FF_PARTY_JOIN1, (i32)me);
      r->dirty = true;
      return 0;
    }
    {
      // NewParty: a self-invite fails without a word (party.cpp:916-922)
      if (from == me) return 0;
      for (u32 k = 0; k < FF_PARTIES && !r; ++k) {
        FfPartyRow *free = ecs_component_get_mut(w, ps->entity[k], FfPartyRow);
        if (free && !free->id) r = free;
      }
      if (!r) return 0;
      *r = (FfPartyRow){.id = ++ps->next_id, .size = 2, .level = 1, .last_item = from};
      r->member[0] = from, r->avatar[0] = leader, r->member[1] = me, r->avatar[1] = self;
      // a new party: the leader is told PARTYCREATE and JOIN1, the member JOIN2 (DPClient.cpp:4377-4395)
      ff_party_tell(w, leader, FF_FEED_PARTY, FF_PARTY_CREATE, 0);
      ff_party_tell(w, leader, FF_FEED_PARTY, FF_PARTY_JOIN1, (i32)me);
    }
    ff_party_tell(w, self, FF_FEED_PARTY, FF_PARTY_JOIN2, (i32)from);
    r->dirty = true;
    return 0;
  }
  case FF_REQ_PARTY_LEAVE: case FF_REQ_PARTY_KICK: {
    if (!mine) return 0;
    u32 target = in->op == FF_REQ_PARTY_LEAVE ? me : in->a;
    if (target != me && mine->member[0] != me) return 0;
    i32 at = ff_party_index(mine, target);
    if (at < 0) return FF_TID_PARTY_DIFFERENT;
    ff_party_drop(w, mine, (u32)at);
    mine->dirty = true;
    return 0;
  }
  case FF_REQ_PARTY_LEADER: {
    if (!mine) return 0;
    if (in->a == me) return FF_TID_PARTY_MASTER;
    if (mine->member[0] != me) return 0;
    i32 at = ff_party_index(mine, in->a);
    if (at < 0) return FF_TID_PARTY_NOTMEMBER;
    if (!ff_party_live(w, mine->avatar[at])) return 0;
    ff_party_swap(mine, 0, (u32)at);
    ff_party_tell_all(w, mine, FF_PARTY_LEADER, (i32)in->a);
    mine->dirty = true;
    return 0;
  }
  case FF_REQ_PARTY_ITEM: case FF_REQ_PARTY_EXP:
    if (!mine) return FF_TID_PARTY_NONE;
    // the EXP mode applies only to an advanced party (DPCacheSrvr.cpp:1088-1096)
    if (mine->member[0] != me || in->op == FF_REQ_PARTY_EXP) return 0;
    mine->share_item = in->a;
    mine->dirty = true;
    return 0;
  default: return FF_TID_INVALID;
  }
}

// ---------- parties: a death's EXP ----------

// AddExperienceSolo's part (Mover.cpp:6168-6255): 70%, 40% or 10% at one to two, three to four, five or more levels
// above the mob, capped at the level's nLimitExp
static i64 ff_town_solo_exp(f32 value, i32 level, i32 mob_level, i64 cap) {
  i32 gap = level - mob_level;
  f64 exp = gap <= 0 ? (f64)value : (f64)value * (f64)(gap <= 2 ? .7f : gap <= 4 ? .4f : .1f);
  return (i64)MIN(exp, (f64)cap);
}

// GetExperienceReduceFactor (Mover.cpp:6441-6462) for the world server's LANG_ENG (WorldServer.rc:137-138)
static f32 ff_party_reduce(i32 mob_level, i32 max_level) {
  static const f32 factor[10] = {0.8f, 0.8f, 0.6f, 0.35f, 0.2f, 0.12f, 0.08f, 0.04f, 0.02f, 0.01f};
  i32 delta = max_level - mob_level;
  return delta <= 0 ? 1.0f : factor[MIN(delta, 9)];
}

// AddPartyMemberExperience / AddExperienceSolo's AddExperience (Mover.cpp:5819-5844; MoverParam.cpp:1054-1493): a
// level gained refills the pools
static void ff_party_award(EcsWorld *w, EcsEntity e, i64 exp) {
  FfCharacter *c = ecs_component_get_mut(w, e, FfCharacter);
  FfProgress *g = ecs_component_get_mut(w, e, FfProgress);
  FfFeed *f = ecs_component_get_mut(w, e, FfFeed);
  if (!c || !g || !f) return;
  i32 level = c->level;
  ff_town_gain(c, g, f, exp);
  if (c->level > level) ff_town_pools(c, g, ecs_component_get(w, e, FfGear), ecs_component_get(w, e, FfBuffs));
  ecs_component_get_mut(w, e, FfAvatar)->save_dirty = true;
}

static b32 ff_party_near(EcsWorld *w, EcsEntity e, v3 at, f32 range) {
  const FfBody *b = ff_party_live(w, e) ? ecs_component_get(w, e, FfBody) : NULL;
  return b && v3_distancesq(b->pos, at) < range * range;
}

// AddExperienceKillMember (Mover.cpp:6085-6168): the enemies by ascending OBJID (m_idEnemies is a map), each inside
// 64 m of the corpse taking its part of fExpValue; a party member's part pools the later in-range members' damage and
// is shared among the members inside 64 m of that member. A party of one there takes it as AddExperienceSolo
static void ff_party_kill(EcsWorld *w, const FfParties *ps, const FfTownKill *k) {
  const FfMobSpec *m = &ff_mob_specs[k->spec];
  if (k->total <= 0) return;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  EcsEntity *enemy = ALLOC_ARRAY(&ta.allocator, EcsEntity, FF_TOWN_ENEMIES);
  i32 *hit = ALLOC_ARRAY(&ta.allocator, i32, FF_TOWN_ENEMIES);
  EcsEntity *member = ALLOC_ARRAY(&ta.allocator, EcsEntity, FF_PARTY_MEMBERS);
  u32 n = 0;
  for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j) {
    if (k->hit[j] <= 0 || !k->enemy[j]) continue;
    u32 at = n++;
    for (; at > 0 && enemy[at - 1] > k->enemy[j]; --at) enemy[at] = enemy[at - 1], hit[at] = hit[at - 1];
    enemy[at] = k->enemy[j], hit[at] = k->hit[j];
  }
  // nExpValue * m_fExp_Rate (Mover.cpp:6006), both at 1 here
  f64 value = (f64)m->xp;
  for (u32 j = 0; j < n; ++j) {
    if (!enemy[j] || !ff_party_near(w, enemy[j], k->pos, FF_TOWN_SHARE_RANGE)) continue;
    FfPartyRow *r = ff_party_of(w, ps, ff_party_slot(w, enemy[j]));
    i32 pooled = hit[j];
    for (u32 q = j + 1; r && q < n; ++q) {
      if (!enemy[q]) continue;
      if (!ff_party_near(w, enemy[q], k->pos, FF_TOWN_SHARE_RANGE)) enemy[q] = 0;
      else if (ff_party_index(r, ff_party_slot(w, enemy[q])) >= 0) pooled += hit[q], enemy[q] = 0;
    }
    f32 person = (f32)(value * (f64)((f32)pooled / (f32)k->total));
    const FfCharacter *c = ecs_component_get(w, enemy[j], FfCharacter);
    i32 count = 0, total_level = 0, max_level = 0;
    // GetPartyMemberFind (Mover.cpp:6049-6083): online members inside 64 m of this one, in party order
    for (u32 i = 0; r && i < r->size; ++i) {
      if (!ff_party_near(w, r->avatar[i], ecs_component_get(w, enemy[j], FfBody)->pos, FF_TOWN_SHARE_RANGE)) continue;
      i32 level = ecs_component_get(w, r->avatar[i], FfCharacter)->level;
      member[count++] = r->avatar[i], total_level += level, max_level = MAX(max_level, level);
    }
    if (count < 2) {
      ff_party_award(w, enemy[j], ff_town_solo_exp(person, c->level, m->level, ff_level_specs[c->level].cap));
      continue;
    }
    // AddExperienceParty (Mover.cpp:6258-6294), GetPoint (party.cpp:260-298) and the core's OnAddPartyExp
    // (DPCoreSrvr.cpp:744-784): one step up the expParty row of its level, at PartyExpRate 1
    f64 exp = (f64)person * (f64)ff_party_reduce(m->level, max_level);
    if (total_level / count - m->level < 5 && r->level < FF_PARTY_LEVEL_MAX) {
      r->exp += (m->level / 25 + 1) * 10;
      if (r->exp >= ff_partylevel_specs[r->level].exp) {
        r->exp -= ff_partylevel_specs[r->level].exp;
        r->point += ff_partylevel_specs[r->level].point;
        ++r->level;
        ff_party_tell_all(w, r, FF_PARTY_LEVEL, r->level);
      }
      r->dirty = true;
    }
    // AddExperiencePartyLevel (Mover.cpp:6395-6438): the level-squared shares above nMaxLevel10
    i32 floor = MAX(max_level - 20, 0);
    f32 squares = 0;
    for (i32 i = 0; i < count; ++i) {
      f32 level = (f32)ecs_component_get(w, member[i], FfCharacter)->level;
      squares += level * level;
    }
    f32 add = (f32)((exp * 0.2f) * (count - 1));
    for (i32 i = 0; i < count; ++i) {
      i32 level = ecs_component_get(w, member[i], FfCharacter)->level;
      if (level <= floor) continue;
      i64 share = (i64)((exp + add) * (((f32)level * (f32)level) / squares));
      ff_party_award(w, member[i], MIN(share, ff_level_specs[level].cap));
    }
  }
  tctx_temp_allocator_end(ta);
}


typedef struct {
  u32 item;
  i32 amount;
  b32 scatter;
} FfTownDropRoll;

// CMover::DropItem's one loop (Mover.cpp:7718-7934; nloop stays 1 with no party mode or SCR_GET buff): the level
// gate xRandom(100) < nProbability, then the generator in order, propMoverEx's rows and then LoadDropEvent's level-range
// rows (Project.cpp:3612-3654). Every row draws GetAt's xRandom(3000000000) (Project.cpp:171-200): DropGold heads it
// and always passes (dwProbability 0xFFFFFFFF, :2862), then draws its amount and scales by nPenyaRate, nothing when that
// is 0 (:7858-7866); a DropItem row drops below dwProbability with xRandom(dwNumber) + 1 of it, and the loop ends once
// Maxitem counted rows have dropped (:7834-7853). Then each DropKind row (:7939-8072) picks one of its candidates,
// draws an ability option 0-10 and tries it and every lower one against m_adwExpDropLuck scaled by dwCorrectionValue,
// dropping one on the first pass; a RANK_SUPER mover stops after one. Ability options are not stored on items, here
// or on DropItem rows; the draws are. Returns the count written to out, in drop order: Penya as item 0
static u32 ff_town_loot(u64 *rng, i32 delta, const FfMobSpec *m, const FfMobDropSpec *rows, u32 row_count,
                        const FfMobKindSpec *kinds, u32 kind_count, i32 spec, FfTownDropRoll *out) {
  i32 chance = delta <= 1 ? 100 : delta == 2 ? 80 : delta <= 4 ? 60 : delta <= 7 ? 30 : 10;
  i32 rate = delta <= 2 ? 100 : delta <= 4 ? 80 : delta <= 7 ? 65 : 50;
  if ((i32)ff_town_roll(rng, 100) >= chance) return 0;
  u32 n = 0;
  // a mover whose propMoverEx block has no DropGold row has no gold row to draw
  if (m->gold_row) {
    ff_town_roll(rng, 3000000000u);
    i32 amount = m->gold_min + (m->gold_max > m->gold_min ? (i32)ff_town_roll(rng, (u32)(m->gold_max - m->gold_min)) : 0);
    amount = amount * rate / 100;
    if (amount > 0) out[n++] = (FfTownDropRoll){.amount = amount, .scatter = true};
  }
  i32 number = 0;
  for (u32 i = 0; i < row_count; ++i) {
    const FfMobDropSpec *d = &rows[i];
    if (d->spec != spec || ff_town_roll(rng, 3000000000u) >= d->probability) continue;
    out[n++] = (FfTownDropRoll){.item = d->item, .amount = (i32)ff_town_roll(rng, (u32)d->count) + 1, .scatter = true};
    // GenRandomOptItem on a weapon or armour: xRandom(i + 1) for the option and xRandom(3000000000) for its chance
    // (Project.cpp:4530-4542); the option itself is not ported, its draws are
    if (d->option && m->random_opts > 0) ff_town_roll(rng, (u32)m->random_opts), ff_town_roll(rng, 3000000000u);
    number += d->counted;
    if (number == m->max_item) break;
  }
  for (u32 i = 0; i < kind_count;) {
    u32 first = i;
    while (i < kind_count && kinds[i].spec == kinds[first].spec && kinds[i].kind == kinds[first].kind) ++i;
    if (kinds[first].spec != spec) continue;
    const FfMobKindSpec *c = &kinds[first + ff_town_roll(rng, i - first)];
    b32 dropped = false;
    for (i32 k = (i32)ff_town_roll(rng, 11); k >= 0 && !dropped; --k) {
      // (DWORD)(m_adwExpDropLuck[..][k] * ((float)dwCorrectionValue / 100.0f)) (Mover.cpp:7985-7986); bUnique needs a
      // party, which the town has none of
      u32 chance = (u32)((f32)ff_luck_specs[c->luck * 11 + k].chance * ((f32)m->correction / 100.0f));
      if (ff_town_roll(rng, 3000000000u) >= chance) continue;
      out[n++] = (FfTownDropRoll){.item = c->item, .amount = 1, .scatter = false}; // Mover.cpp:8049-8052
      if (c->option && m->random_opts > 0) ff_town_roll(rng, (u32)m->random_opts), ff_town_roll(rng, 3000000000u);
      dropped = true;
    }
    if (m->kind_once && dropped) break;
  }
  return n;
}

static i32 ff_town_quest_at(const FfQuestLog *l, u32 quest) {
  for (u32 j = 0; j < l->count; ++j)
    if (l->id[j] == quest) return (i32)j;
  return -1;
}

// every component of another avatar, for a death or a pickup that reaches its party
static FfTownParts ff_town_parts(EcsWorld *w, EcsEntity e) {
  return (FfTownParts){.body = ecs_component_get_mut(w, e, FfBody), .gear = ecs_component_get_mut(w, e, FfGear),
                       .character = ecs_component_get_mut(w, e, FfCharacter),
                       .progress = ecs_component_get_mut(w, e, FfProgress), .purse = ecs_component_get_mut(w, e, FfPurse),
                       .bank = ecs_component_get_mut(w, e, FfBank), .log = ecs_component_get_mut(w, e, FfQuestLog),
                       .feed = ecs_component_get_mut(w, e, FfFeed), .buffs = ecs_component_get_mut(w, e, FfBuffs),
                       .bar = ecs_component_get_mut(w, e, FfSkillBar), .avatar = ecs_component_get_mut(w, e, FfAvatar)};
}

// one avatar's part of a death after its EXP (ff_party_kill), in AttackArbiter.cpp:786-791 order: the drop if it is
// the loot owner (DropItemByDied, rolled at the level the EXP left it), then the quest kill counters if it killed
// (Mover.cpp:5288-5330)
static void ff_town_die(FfTownCtx *x, const FfTownKill *k, b32 loot, b32 killer) {
  const FfMobSpec *m = &ff_mob_specs[k->spec];
  FfCharacter *c = x->p.character;
  FfPartyRow *party = ff_party_of(x->world, x->parties, x->p.avatar->slot + 1);
  if (loot) {
    // the quest items first, by the drop owner's quests (QuestItemGenerator, Mover.cpp:7408-7525): one roll, then in a
    // party each member inside 64 m of the corpse on that quest step gets it (__IMPROVE_QUEST_INTERFACE, :7449-7497)
    FfQuestHost host = ff_town_host(x);
    for (u32 i = 0; i < FF_QUEST_DROP_COUNT; ++i) {
      const FfQuestDrop *d = &ff_quest_drops[i];
      i32 j = d->mover == m->id ? ff_town_quest_at(x->p.log, d->quest) : -1;
      if (j < 0 || x->p.log->state[j] != d->state) continue;
      i32 n = ff_quest_roll_count(&host, d);
      for (u32 g = 0; n && g < (party ? party->size : 1); ++g) {
        EcsEntity e = party ? party->avatar[g] : x->self;
        if (party && !ff_party_near(x->world, e, k->pos, FF_TOWN_SHARE_RANGE)) continue;
        FfTownCtx mx = *x;
        mx.self = e, mx.p = ff_town_parts(x->world, e);
        i32 at = ff_town_quest_at(mx.p.log, d->quest);
        if (at < 0 || mx.p.log->state[at] != d->state) continue;
        FfQuestHost give = ff_town_host(&mx);
        ff_quest_give_drop(&give, d, n);
        mx.p.avatar->save_dirty = true;
      }
    }
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownDropRoll *found = ALLOC_ARRAY(&ta.allocator, FfTownDropRoll, FF_MOBDROP_SPEC_COUNT + FF_MOBKIND_SPEC_COUNT + 1);
    u32 n = ff_town_loot(&x->p.avatar->rng, c->level - m->level, m, ff_mobdrop_specs, FF_MOBDROP_SPEC_COUNT,
                         ff_mobkind_specs, FF_MOBKIND_SPEC_COUNT, (i32)k->spec, found);
    for (u32 i = 0; i < n; ++i) {
      // bJJim: a RANK_SUPER or event mover's drop is anyone's (Mover.cpp:7797-7802, 7898-7902, 8027-8032)
      ff_town_drop(x, (FfGround){.item = found[i].item, .amount = found[i].amount, .owner = m->unowned ? 0 : x->self,
                                .mob = true, .pos = k->pos}, found[i].scatter);
    }
    tctx_temp_allocator_end(ta);
  }
  if (killer) {
    FfQuestLog *l = x->p.log;
    for (u32 i = 0; i < l->count; ++i) {
      const FfQuestProp *q = ff_quest_prop(l->id[i]);
      if (ff_quest_counts_kill(q, m->id, 0, l->kills0[i])) ++l->kills0[i];
      if (ff_quest_counts_kill(q, m->id, 1, l->kills1[i])) ++l->kills1[i];
      // a party quest (m_nBeginCondParty 2) counts for every member inside 64 m of the corpse on that quest, the killer
      // in a party only (Mover.cpp:5296-5318)
      for (u32 slot = 0; q && q->party == 2 && party && slot < 2; ++slot) {
        if (q->kill_npc[slot] != m->id) continue;
        for (u32 g = 0; g < party->size; ++g) {
          if (!ff_party_near(x->world, party->avatar[g], k->pos, FF_TOWN_SHARE_RANGE)) continue;
          FfQuestLog *ml = ecs_component_get_mut(x->world, party->avatar[g], FfQuestLog);
          i32 at = ff_town_quest_at(ml, l->id[i]);
          i16 *kills = at < 0 ? NULL : slot ? &ml->kills1[at] : &ml->kills0[at];
          if (!kills || *kills >= q->kill_num[slot]) continue;
          ++*kills;
          ecs_component_get_mut(x->world, party->avatar[g], FfAvatar)->save_dirty = true;
        }
      }
    }
  }
}

// the members inside 32 m of the picker, in party order (MoverEquip.cpp:2334-2341; MoverActEvent.cpp:2334-2352)
static u32 ff_party_around(EcsWorld *w, const FfPartyRow *r, v3 at, EcsEntity *out) {
  u32 n = 0;
  for (u32 i = 0; i < r->size; ++i)
    if (ff_party_near(w, r->avatar[i], at, FF_PARTY_LOOT_RANGE)) out[n++] = r->avatar[i];
  return n;
}

// PickupGold (MoverEquip.cpp:2304-2386): a party member's pick of a death's Penya is split evenly among the members
// around it, the rest to random(k) of them; anyone else keeps it all
static u32 ff_party_gold(FfTownCtx *x, FfPartyRow *r, const FfGround *g) {
  if (!r || !g->mob) {
    ff_town_gold_pick(&x->p.purse->penya, g->amount);
    ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, g->amount);
    return 0;
  }
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  EcsEntity *list = ALLOC_ARRAY(&ta.allocator, EcsEntity, FF_PARTY_MEMBERS);
  u32 k = ff_party_around(x->world, r, x->p.body->pos, list);
  i32 share = g->amount / (i32)k, rest = g->amount % (i32)k;
  for (u32 i = 0; share && i < k; ++i) {
    ff_town_gold_pick(&ecs_component_get_mut(x->world, list[i], FfPurse)->penya, share);
    ff_party_tell(x->world, list[i], FF_FEED_PENYA, 0, share);
    ecs_component_get_mut(x->world, list[i], FfAvatar)->save_dirty = true;
  }
  EcsEntity lucky = rest ? list[ff_town_crt_random(&x->ground->crt, k)] : 0;
  if (lucky) {
    ff_town_gold_pick(&ecs_component_get_mut(x->world, lucky, FfPurse)->penya, rest);
    ff_party_tell(x->world, lucky, FF_FEED_PENYA, 0, rest);
    ecs_component_get_mut(x->world, lucky, FfAvatar)->save_dirty = true;
  }
  tctx_temp_allocator_end(ta);
  return 0;
}

// SubLootDropMobParty (MoverActEvent.cpp:2320-2487): the share mode picks who among the members around the picker gets
// a death's item, mode 3 by xRandom (:2400-2403), and the party remembers that one whether or not its bag takes it; a
// full bag leaves it on the ground
static u32 ff_party_item(FfTownCtx *x, FfPartyRow *r, const FfGround *g) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  EcsEntity *list = ALLOC_ARRAY(&ta.allocator, EcsEntity, FF_PARTY_MEMBERS);
  u32 k = ff_party_around(x->world, r, x->p.body->pos, list);
  EcsEntity to = x->self;
  if (r->share_item == 1) {
    to = list[0];
    for (u32 i = 0; i < k; ++i)
      if (ff_party_slot(x->world, list[i]) == r->last_item) to = list[i + 1 < k ? i + 1 : 0], i = k;
  }
  if (r->share_item == 2 && ff_party_slot(x->world, list[0]) == r->member[0]) to = list[0];
  if (r->share_item == 3) to = list[ff_town_roll(&x->p.avatar->rng, k)];
  r->last_item = ff_party_slot(x->world, to);
  u32 refused = 0;
  if (!ff_town_create_item(ecs_component_get_mut(x->world, to, FfPurse), g->item, g->amount)) {
    if (to == x->self) refused = FF_TID_LACKSPACE;
    else ff_party_tell(x->world, to, FF_FEED_REFUSED, FF_TID_LACKSPACE, FF_REQ_PICKUP), refused = ~0u;
  } else {
    ecs_component_get_mut(x->world, to, FfAvatar)->save_dirty = true;
    for (u32 i = 0; i < k; ++i) {
      if (list[i] == to) ff_party_tell(x->world, to, FF_FEED_ITEM, g->item, g->amount);
      else ff_party_tell(x->world, list[i], FF_FEED_REAP_FROM, g->item, (i32)r->last_item);
    }
  }
  tctx_temp_allocator_end(ta);
  return refused;
}

// CUser::DoPickItem (User.cpp:7055) after CMover::IsLoot (MoverActEvent.cpp:2193-2236): a held item is only ever its
// holder's; another's drop is refused for SEC(7) unless its owner has left the world or the picker is in its party
static u32 ff_town_pickup(FfTownCtx *x, u32 serial) {
  for (u32 i = 0; serial && i < x->ground->entity.len; ++i) {
    EcsEntity e = x->ground->entity.items[i];
    FfGround *g = e ? ecs_component_get_mut(x->world, e, FfGround) : NULL;
    if (!g || g->serial != serial) continue;
    if (ff_town_ground_expired((u32)x->tick, g->drop_tick)) return FF_TID_INVALID;
    // the mover reaches the CItem as it reaches any object (IsRangeObj, Obj.cpp:794-815) at the item's mesh radius, from
    // where the server put it: the client draws it there and asks from the same reach (ff_play_coin_in_range)
    f32 radius = g->item ? ff_equipment_ground_radius(g->item) : ff_equipment_gold_radius(g->amount);
    if (!ff_combat_reach(x->p.body->pos, g->pos, 0, ff_player_spec.radius, radius)) return FF_TID_RANGE;
    if (g->holder && g->holder != x->p.avatar->slot + 1) return FF_TID_PRIORITY;
    FfPartyRow *party = ff_party_of(x->world, x->parties, x->p.avatar->slot + 1);
    b32 owned = g->owner && g->owner != x->self && ecs_component_get(x->world, g->owner, FfAvatar) &&
                ff_party_index(party, ff_party_slot(x->world, g->owner)) < 0;
    if (owned && ff_town_loot_locked((u32)x->tick, g->drop_tick)) return FF_TID_PRIORITY;
    // DoLoot (MoverActEvent.cpp:2576-2620): Penya, a death's item to a party, else the picker's bag
    u32 refused = 0;
    if (!g->item) refused = ff_party_gold(x, party, g);
    else if (party && g->mob) refused = ff_party_item(x, party, g);
    else if (!ff_town_create_item(x->p.purse, g->item, g->amount)) refused = FF_TID_LACKSPACE;
    else ff_town_feed(x->p.feed, FF_FEED_ITEM, g->item, g->amount);
    if (refused) return refused == ~0u ? 0 : refused;
    ecs_entity_destroy(x->world, e);
    x->ground->entity.items[i] = 0;
    return 0;
  }
  return FF_TID_INVALID;
}

// CDPSrvr::OnRevivalLodestar (DPSrvr.cpp:1059-1184) for Madrigal: only a dead character (IsDie, :1067), back at
// the revival point with the pools at fRate 0.2 of their maxima (__S_9_ADD, :1096 and :1124-1133). The experience
// SubDieDecExp takes (:1088) is not ported yet
// GetNearRevivalPos (worldmng.cpp:627-657): the key point of a non-chao revival rect the position lies in, else the
// non-chao Lodestar nearest by 3D squared distance truncated to long. A CRect holds its left and top edges; the glTF z
// is v15's negated
static v3 ff_town_revival_at(v3 at) {
  for (u32 i = 0; i < FF_REVIVAL_RECT_COUNT; ++i) {
    const FfRevivalRect *r = &ff_revival_rects[i];
    if (at.x >= r->xmin && at.x < r->xmax && at.z > r->zmin && at.z <= r->zmax) return (v3){r->x, r->y, r->z};
  }
  v3 best = ff_play_revival;
  i64 nearest = -1;
  for (u32 i = 0; i < FF_REVIVAL_SPEC_COUNT; ++i) {
    v3 p = {ff_revival_specs[i].x, ff_revival_specs[i].y, ff_revival_specs[i].z};
    i64 d = (i64)v3_distancesq(at, p);
    if (nearest < 0 || d < nearest) nearest = d, best = p;
  }
  return best;
}

// CWorld::GetRegionAttr(pos) & RA_SAFETY: a town region no monster follows into (AIMonster.cpp:1610-1615)
static b32 ff_town_safe(v3 at) {
  for (u32 i = 0; i < FF_SAFETY_RECT_COUNT; ++i) {
    const FfSafetyRect *r = &ff_safety_rects[i];
    if (at.x >= r->xmin && at.x < r->xmax && at.z > r->zmin && at.z <= r->zmax) return true;
  }
  return false;
}

// where a completed wing REPLACEs its user: a Town Blinkwing to the revival place, a named one to (dwItemAtkOrder1,
// 2, 3) (MoverSkill.cpp:1790-1845); the glTF z is v15's negated. False for a wing this server does not complete or a
// place on no prepared tile, which keeps the unported wing's refusal rather than saving a position over the void
static b32 ff_town_wing_to(const FfItemProp *p, v3 at, v3 *to) {
  if (!ff_town_wing(p)) return false;
  *to = p->kind3 == FF_IK3_TOWNBLINKWING ? ff_town_revival_at(at)
                                          : (v3){(f32)p->order[0], (f32)p->order[1], -(f32)p->order[2]};
  f32 ground;
  return flyff_world_height(to->x, to->z, &ground);
}

// a completed wing puts its user at the place ff_town_wing_to found, a named one facing SetAngle(dwItemAtkOrder4)
// (MoverSkill.cpp:1871)
static void ff_town_wing_land(const FfItemProp *p, v3 to, FfBody *b, FfStride *t) {
  ff_town_stand(t);
  b->pos = to;
  if (p->kind3 == FF_IK3_TOWNBLINKWING) return;
  t->angle = ff_motion_angle((f32)p->order[3]);
  b->yaw = t->angle * (M_PI / 180.0f);
}

static u32 ff_town_revive(FfTownCtx *x) {
  FfCharacter *c = x->p.character;
  FfProgress *g = x->p.progress;
  // a live character's request does nothing at all (DPSrvr.cpp:1067-1070)
  if (c->hp > 0) return 0;
  FfFighter f = ff_town_gear_fighter(c, g, x->p.gear, x->p.buffs);
  i32 hp, mp, fp;
  ff_combat_max_pools(&f, &hp, &mp, &fp);
  c->hp = (i32)(hp * 0.2f), g->mp = (i32)(mp * 0.2f), g->fp = (i32)(fp * 0.2f);
  x->p.body->pos = ff_town_revival_at(x->p.body->pos);
  ff_town_stand(x->stride);
  x->p.avatar->bank_npc = x->p.bank->open = 0;
  x->p.avatar->guard_until = x->tick + FF_TOWN_REVIVAL_GUARD * FF_TOWN_PROCESS;
  ff_town_feed(x->p.feed, FF_FEED_REVIVED, 0, 0);
  return 0;
}

// approved departure: the server compares at most one PIN a second for a character (v15 has no limit, DPSrvr.cpp:4034-4039);
// a faster attempt is ignored, with no refusal and no lockout. The roster keeps the clock across rejoins (ff_town_publish)
static b32 ff_town_pin_turn(FfTownCtx *x) {
  FfAvatar *a = x->p.avatar;
  if (a->pin_tick && x->tick - (a->pin_tick - 1) < FF_TOWN_PIN_TICKS) return false;
  a->pin_tick = x->tick + 1;
  return true;
}

// CDPSrvr::OnChangeBankPass (DPSrvr.cpp:3953-3987): the old PIN must match. It needs no banker and no session, leaves
// the session as it is, and the server keeps the new PIN (SendChangeBankPass, :3977)
static u32 ff_town_bank_pin(FfTownCtx *x, u32 old, u32 pin) {
  if (!ff_town_pin_turn(x)) return FF_TOWN_IGNORED;
  if (old != x->p.avatar->bank_pin) return FF_TID_BANK_PIN;
  x->p.avatar->bank_pin = pin, x->p.bank->locked = pin != 0;
  ff_town_feed(x->p.feed, FF_FEED_BANK_PIN, 0, 0);
  return 0;
}

// CDPSrvr::OnOpenBankWnd (DPSrvr.cpp:3198-3227) and OnConfirmBank (:3989-4038): a banker in reach and the PIN the
// server keeps (0000 unless changed, 1. Database.sql:12539), then CUser::m_bBank holds the session at that banker
static u32 ff_town_bank_open(FfTownCtx *x, u32 npc, u32 pin) {
  if (!ff_town_npc_close(x->world, npc, FF_MMI_BANKING, x->p.body->pos)) return FF_TID_RANGE;
  if (!ff_town_pin_turn(x)) return FF_TOWN_IGNORED;
  if (pin != x->p.avatar->bank_pin) return FF_TID_BANK_PIN;
  x->p.avatar->bank_npc = x->p.bank->open = npc + 1;
  return 0;
}

// a bank request's session: open at that banker and still in its reach
static b32 ff_town_bank_session(FfTownCtx *x, u32 npc) {
  return x->p.avatar->bank_npc && x->p.avatar->bank_npc == npc + 1 && ff_town_npc_close(x->world, npc, FF_MMI_BANKING, x->p.body->pos);
}

// the end NPC's #questEndComplete key, run once __EndQuest succeeded (ScriptHelper.cpp:873-878): a job instructor's
// translated ChangeJob + InitStat body (NpcScript.cpp:7218-7231), any other body has no gameplay
static void ff_town_quest_end_complete(FfTownCtx *x, u32 npc, const FfQuests *quests) {
  FfCharacter *c = x->p.character;
  FfProgress *g = x->p.progress;
  for (u32 i = 0; i < ARRAY_SIZE(ff_npc_job_changes); ++i) {
    const FfNpcJobChange *j = &ff_npc_job_changes[i];
    if (j->script < 0 || j->script != ff_npcs[npc].script || j->key != FF_NPC_KEY_QUEST_END_COMPLETE) continue;
    if (!ff_quest_complete(quests, ff_quest_id(j->quest)) || c->job != j->job || c->level != j->level) return;
    // AddChangeJob sets m_nJob and opens the job's skills at level 0, which nothing stores until they are learned
    // (MoverParam.cpp:1611-1630)
    c->job = j->to;
    // InitStat: the four stats back to 15 and m_nRemainGP = (level - 1) * 2 (ScriptLib.cpp:571-584)
    g->str = g->sta = g->dex = g->intl = 15;
    g->stat_points = (c->level - 1) * 2;
    // the plain stat setters write no pool, so HP, MP and FP stay over a lower maximum until the next pool write
    // (Mover.h:1144-1147; MoverParam.cpp:849-875, 889-908)
    ff_town_max_hp(c, g, x->p.gear, x->p.buffs);
    log_info("Flaris: % changes job to %", fmt_cstr(ff_npcs[npc].key), fmt_i32(c->job));
    return;
  }
}

// __QuestBeginYes / __QuestEndComplete (ScriptHelper.cpp:756-880) may refuse after an earlier grant.
static u32 ff_town_quest_request(FfTownCtx *x, const FfInput *in) {
  if (!ff_town_npc_close(x->world, in->a, FF_MMI_DIALOG, x->p.body->pos)) return FF_TID_RANGE;
  b32 begin = in->op == FF_REQ_QUEST_BEGIN;
  const FfQuestProp *prop = ff_quest_prop(in->b);
  if (!prop || (begin ? !ff_town_quest_offered(in->a, in->b) : !ff_quest_str_ieq(prop->end_character, ff_npcs[in->a].key)))
    return FF_TID_QUEST_CONDITION;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfQuests *quests = ALLOC(&ta.allocator, FfQuests);
  FfQuestPayment *pay = ALLOC(&ta.allocator, FfQuestPayment);
  FfTownCtx staged = *x;
  staged.payment = pay, staged.p.purse = &pay->purse;
  pay->purse = *x->p.purse, pay->rng = x->p.avatar->rng;
  pay->effects = dyn_arr_new_alloc(&ta.allocator, FfQuestEffect, 4);
  ff_town_quests_load(quests, x->p.log, ff_town_host(&staged));
  u32 refused = FF_TID_QUEST_CONDITION;
  if (begin ? ff_quest_begin_condition(quests, in->b) : ff_quest_end_condition(quests, in->b)) {
    b32 ok = begin ? ff_quest_run(quests, in->b) : ff_quest_end(quests, in->b, false, ff_town_pack_max);
    if (ok && ff_town_quests_store(quests, x->p.log)) {
      *x->p.purse = pay->purse, x->p.avatar->rng = pay->rng;
      i32 level = x->p.character->level;
      for (u32 i = 0; i < pay->effects.len; ++i) ff_town_quest_effect(x, pay->effects.items[i]);
      if (x->p.character->level > level) ff_town_pools(x->p.character, x->p.progress, x->p.gear, x->p.buffs);
      if (!begin) ff_town_quest_end_complete(x, in->a, quests);
      refused = 0;
    } else refused = FF_TID_QUEST_NOSPACE;
  }
  tctx_temp_allocator_end(ta);
  return refused;
}

// IsItemRedyTime (Mover.cpp:8577-8622) for an item with dwSkillReadyType: a second one while a cast runs says
// TID_PK_BLINK_LIMIT, else the cast starts and the item waits for it (DoUseItem, MoverSkill.cpp:1328-1331)
static u32 ff_town_cast_begin(FfCast *c, u32 slot, const FfItemProp *p, NetTick tick) {
  if (c->slot) return FF_TID_BLINK_LIMIT;
  *c = (FfCast){.slot = slot + 1, .item = p->id, .end = tick + p->ready_ms * 60 / 1000};
  return 0;
}

// one request, in the checks of its CDPSrvr handler; 0 when it happened, else the refusal
static u32 ff_town_request(FfTownCtx *x, const FfInput *in) {
  if (!ff_town_valid_payload(in)) return FF_TID_INVALID;
  v3 at = x->p.body->pos;
  switch (in->op) {
  case FF_REQ_BUY: return ff_town_buy(x, in->a, in->b, (i32)in->d);
  case FF_REQ_SELL: {
    if (!ff_town_npc_close(x->world, in->a, FF_MMI_TRADE, at)) return FF_TID_RANGE;
    u32 item = in->b < FF_TOWN_BAG ? x->p.purse->item[in->b] : 0;
    i32 before = x->p.purse->penya, n = ff_slots_sell(ff_town_bag(x->p.purse), &x->p.purse->penya, in->b, (i32)in->c);
    if (!n) return FF_TID_INVALID;
    ff_town_feed(x->p.feed, FF_FEED_ITEM, item, -n);
    ff_town_feed(x->p.feed, FF_FEED_PENYA, 0, x->p.purse->penya - before);
    return 0;
  }
  case FF_REQ_USE: {
    u32 item = in->a < FF_TOWN_BAG ? x->p.purse->item[in->a] : 0;
    const FfItemProp *p = ff_item_prop(item);
    // DoUseItem returns for a dead mover before anything else, and says nothing (MoverSkill.cpp:1275-1279)
    if (x->p.character->hp <= 0) return FF_TOWN_IGNORED;
    // timed uses (a ride, a wing this server completes) are cast in ff_town_cast_requests; another world's wing's or a
    // firework's own cast is not ported: refused, nothing taken or worn
    if (!p || p->ready_ms) return FF_TID_CANNOT_EQUIP;
    if (p->parts == FF_PARTS_RIDE && !ff_town_can_mount(x->p.body, x->stride, x->p.character, x->p.gear, p))
      return FF_TID_CANNOT_EQUIP;
    u32 limited = 0;
    FfItemsWearer w = ff_town_wearer(x);
    w.limited = &limited;
    if (!p || !ff_slots_use(ff_town_bag(x->p.purse), ff_town_worn(x->p.gear), x->p.purse->cool_until,
                            x->p.purse->maintain_until, in->a, w)) return FF_TID_CANNOT_EQUIP;
    // DoUseEquipmentItem toggles the part and its parameters, then UpdateParam, which writes no pool
    // (MoverEquip.cpp:2587-2608, 1765-1792; MoverParam.cpp:515-528); only the maximum follows the gear
    if (p->parts >= 0) ff_town_max_hp(x->p.character, x->p.progress, x->p.gear, x->p.buffs);
    // DoUseItemFood's AddDefinedText of the reduced heal (MoverSkill.cpp:3096-3108)
    for (u32 k = 0; k < 3; ++k)
      if (limited & (1u << k)) ff_town_feed(x->p.feed, FF_FEED_NOTICE, FF_TID_LIMITHP + k, FF_REQ_USE);
    ff_town_feed(x->p.feed, p->parts >= 0 ? FF_FEED_EQUIP : FF_FEED_USED, item, p->parts);
    return 0;
  }
  case FF_REQ_TAKE_OFF:
    if (in->a == FF_PARTS_RIDE && ff_town_flying(x->p.gear)) {
      if (!ff_town_can_dismount(x->p.body, x->stride, x->p.character)) return FF_TID_CANNOT_EQUIP;
      if (!ff_town_dismount(x->p.body, x->stride, x->p.character, x->p.purse, x->p.gear)) return FF_TID_LACKSPACE;
      ff_town_max_hp(x->p.character, x->p.progress, x->p.gear, x->p.buffs);
      return 0;
    }
    if (in->a < FF_TOWN_PARTS && (ff_town_locked_parts(x->stride) & (1u << in->a))) return FF_TID_CANNOT_EQUIP;
    if (in->a >= FF_TOWN_PARTS || !x->p.gear->item[in->a] ||
        !ff_slots_unequip(ff_town_bag(x->p.purse), ff_town_worn(x->p.gear), (i32)in->a)) return FF_TID_LACKSPACE;
    ff_town_max_hp(x->p.character, x->p.progress, x->p.gear, x->p.buffs);
    return 0;
  // the bank: only the character's own slot of the account's three; the other two belong to characters this roster
  // does not hold
  case FF_REQ_BANK_PUT: case FF_REQ_BANK_GET: {
    if (!ff_town_bank_session(x, in->a)) return FF_TID_BANK_CLOSED;
    if (in->b != 0) return FF_TID_INVALID;
    FfItemSlots bag = ff_town_bag(x->p.purse), bank = ff_town_bank_bag(x->p.bank);
    i32 n = in->op == FF_REQ_BANK_PUT ? ff_slots_bank_put(bag, bank, in->c, (i32)in->d) : ff_slots_bank_get(bag, bank, in->c, (i32)in->d);
    return n > 0 ? 0 : n < 0 ? FF_TID_SLOTFULL : FF_TID_INVALID;
  }
  // OnPutGoldBank and OnGetGoldBank (DPSrvr.cpp:3846, :3898)
  case FF_REQ_BANK_PENYA:
    if (!ff_town_bank_session(x, in->a)) return FF_TID_BANK_CLOSED;
    return in->b == 0 && ff_gold_transfer(&x->p.purse->penya, &x->p.bank->penya[0], (i32)in->c) ? 0 : FF_TID_INVALID;
  case FF_REQ_QUEST_BEGIN: case FF_REQ_QUEST_END:
    return ff_town_quest_request(x, in);
  case FF_REQ_ATTACK: {
    u32 refused = ff_town_attack(x, in->a, in->b, in->c, in->d ? FF_SKILL_USE_QUEUESTART : FF_SKILL_USE_NORMAL);
    if (!refused) x->p.feed->accepted_attack = in->seq;
    return refused;
  }
  case FF_REQ_SKILL_BAR: return ff_town_skill_bar(x, in->a);
  // OnEndSkillQueue (DPSrvr.cpp:7114-7119, UserTaskBar.cpp:195-201): a clip already playing still lands
  case FF_REQ_SKILL_STOP:
    ff_town_end_queue(x->p.bar);
    return 0;
  case FF_REQ_STATS: {
    // the words are OnModifyStatus's four ints (DPSrvr.cpp:10390)
    FfProgress *g = x->p.progress;
    i32 *const stat[FF_STAT_COUNT] = {&g->str, &g->sta, &g->dex, &g->intl};
    const i64 add[FF_STAT_COUNT] = {(i32)in->a, (i32)in->b, (i32)in->c, (i32)in->d};
    if (!ff_stats_spend(&g->stat_points, stat, add)) return FF_TID_INVALID;
    // OnModifyStatus writes the stats and GP and no pool (DPSrvr.cpp:10390-10409; User.cpp:2405-2415)
    ff_town_max_hp(x->p.character, g, x->p.gear, x->p.buffs);
    return 0;
  }
  case FF_REQ_SKILLS: {
    FfProgress *g = x->p.progress;
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    i32 *had = ALLOC_ARRAY(&ta.allocator, i32, FF_TOWN_SKILLS);
    i32 *level = ALLOC_ARRAY(&ta.allocator, i32, FF_TOWN_SKILLS);
    for (u32 i = 0; i < FF_TOWN_SKILLS; ++i) had[i] = level[i] = g->skill[i];
    const u32 word[4] = {in->a, in->b, in->c, in->d};
    for (u32 k = 0; k < 8; ++k) {
      u32 half = (word[k / 2] >> (16 * (k % 2))) & 0xffffu;
      if (half) level[(half >> 8) - 1] = (i32)(half & 0xffu);
    }
    b32 spent = ff_skills_spend(had, &g->skill_points, level, x->p.character->level, x->p.character->job);
    for (u32 i = 0; spent && i < FF_TOWN_SKILLS; ++i) g->skill[i] = (u8)had[i];
    tctx_temp_allocator_end(ta);
    if (!spent) return FF_TID_RESKILLPOINT;
    // the skill-point transaction writes levels and points, no pool (DPSrvr.cpp:3270-3324)
    ff_town_max_hp(x->p.character, g, x->p.gear, x->p.buffs);
    return 0;
  }
  // CDPSrvr::OnTutorialState (DPSrvr.cpp:11808-11824): the guide chapter the client reached, which v15 takes on the
  // client's word once it is signed with the character's name. Here it only rises, and never past the last chapter
  case FF_REQ_TUTORIAL:
    if (in->a > FF_TOWN_TUTORIAL_MAX) return FF_TID_INVALID;
    x->p.progress->tutorial = MAX(x->p.progress->tutorial, (i32)in->a);
    return 0;
  case FF_REQ_REVIVE: return ff_town_revive(x);
  case FF_REQ_BANK_OPEN: return ff_town_bank_open(x, in->a, in->b);
  // CDPSrvr::OnCloseBankWnd (DPSrvr.cpp:3253-3260)
  case FF_REQ_BANK_CLOSE: x->p.avatar->bank_npc = x->p.bank->open = 0; return 0;
  case FF_REQ_NPC_BUFF: return ff_town_npc_buff(x, in->a);
  case FF_REQ_BANK_PIN: return ff_town_bank_pin(x, in->a, in->b);
  default: return FF_TID_INVALID;
  }
}

#define FF_TOWN_PARTS_OF(i)                                                                                           \
  ((FfTownParts){.body = ecs_sys_get_component_mut(FfBody, i), .gear = ecs_sys_get_component_mut(FfGear, i),        \
                 .character = ecs_sys_get_component_mut(FfCharacter, i),                                            \
                 .progress = ecs_sys_get_component_mut(FfProgress, i), .purse = ecs_sys_get_component_mut(FfPurse, i), \
                 .bank = ecs_sys_get_component_mut(FfBank, i), .log = ecs_sys_get_component_mut(FfQuestLog, i),      \
                 .feed = ecs_sys_get_component_mut(FfFeed, i), .buffs = ecs_sys_get_component_mut(FfBuffs, i),         \
                 .bar = ecs_sys_get_component_mut(FfSkillBar, i), .avatar = ecs_sys_get_component_mut(FfAvatar, i)})

static i64 ff_town_ms(NetTick tick) { return (i64)tick * 1000 / 60; }

static f32 ff_town_xz(v3 a, v3 b) {
  f32 dx = a.x - b.x, dz = a.z - b.z;
  return dx * dx + dz * dz;
}

// one spawn as CRespawner::Spawn makes it (Respawn.cpp:500-655): a point of the row's rect dropped to the ground, HP
// at the rate, STATE_IDLE anchored where it stands; the row's aggressive share counts it, but only a prop of level 7
// or more ever attacks first (:620-633)
static void ff_town_spawn_mob(FfTownMobs *ms, const FfRates *rates, FfMob *m, FfMobBrain *b, u32 row, i32 counted_now,
                              i64 now) {
  const FfSpawnSpec *g = &ms->rows[row];
  const FfMobSpec *spec = &ff_mob_specs[m->spec];
  m->pos = (v3){g->xmin + (i32)ff_town_roll(&ms->rng, (u32)MAX(1, (i32)(g->xmax - g->xmin))), g->y,
                g->zmax - (i32)ff_town_roll(&ms->rng, (u32)MAX(1, (i32)(g->zmax - g->zmin)))};
  flyff_world_height(m->pos.x, m->pos.z, &m->pos.y);
  // a row of one with one attacker is always aggressive, else Madrigal's share of the row (Respawn.cpp:613-635)
  i32 most = g->count == 1 && g->attack_count == 1 ? counted_now + 1 : (i32)(g->count * rates->respawn * rates->aggressive);
  b32 counted = counted_now < most;
  ff_town_roll(&ms->rng, 1);
  *b = (FfMobBrain){.row = row, .anchor = m->pos, .hit_at = m->pos, .stuck_at = m->pos, .counted = counted,
                    .dice = (u32)ms->rng,
                    .active_attack = counted && spec->level >= 7, .tm_move = now, .tm_attack = now,
                    .tm_attack_delay = now, .tm_return = now};
  m->state = FF_TOWN_MOB_ALIVE, m->act = FF_TOWN_ACT_IDLE, m->speed = 1, m->target = 0, m->moving = false;
  m->max_hp = m->hp = (i32)(spec->hp * rates->hitpoint);
  m->death_force = false, m->death_angle = 0;
  ++m->serial;
}

// server: the fight lists start each tick empty. Once a second (timeoutRespawn, ThreadMng.cpp:327, 394-397) each row
// counts m_cbTime down; below zero it rolls the next wait, m_uTime * xRandom(50,150) / 100, and fills its empty slots up
// to the row, or up to half of it on every other fire (Respawn.cpp:425-486)
ecs_system(ff_town_mobs, EcsInOut(FfMob), EcsInOut(FfMobBrain), EcsResInOut(FfTownMobs), EcsResInOut(FfTownFight),
           EcsResInOut(FfTownAvatars), EcsResIn(FfRates), EcsResIn(NetSimTime)) {
  FfTownMobs *ms = ecs_sys_get_resource_mut(FfTownMobs);
  FfTownFight *fight = ecs_sys_get_resource_mut(FfTownFight);
  fight->count = fight->kill_count = 0;
  ecs_sys_get_resource_mut(FfTownAvatars)->count = 0;
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  if (tick % 60) return;
  const FfRates *rates = ecs_sys_get_resource(FfRates);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  i32 *by = ALLOC_ARRAY(&ta.allocator, i32, ms->population);
  for (u32 k = 0; k < ms->population; ++k) by[k] = -1;
  for (i32 i = 0; i < it->count; i++) {
    u32 slot = ecs_sys_get_component(FfMob, i)->slot;
    if (slot < ms->population) by[slot] = i;
  }
  u32 base = 0;
  for (u32 k = 0; k < ms->row_count; base += (u32)ms->rows[k].count, k++) {
    const FfSpawnSpec *g = &ms->rows[k];
    if (--ms->countdown[k] >= 0) continue;
    ms->countdown[k] = (i32)((i32)(g->seconds * (50 + (i32)ff_town_roll(&ms->rng, 100)) / 100) * rates->rebirth);
    i32 most = (i32)(g->count * rates->respawn), alive = 0, counted = 0;
    for (i32 j = 0; j < g->count; j++) {
      if (by[base + j] < 0 || ecs_sys_get_component(FfMob, by[base + j])->state == FF_TOWN_MOB_EMPTY) continue;
      ++alive;
      counted += ecs_sys_get_component(FfMobBrain, by[base + j])->counted;
    }
    i32 avail = (ms->half[k] ? most / 2 : most) - alive;
    ms->half[k] = !ms->half[k];
    for (i32 j = 0; j < g->count && avail > 0; j++) {
      i32 i = by[base + j];
      if (i < 0 || ecs_sys_get_component(FfMob, i)->state != FF_TOWN_MOB_EMPTY) continue;
      FfMobBrain *b = ecs_sys_get_component_mut(FfMobBrain, i);
      ff_town_spawn_mob(ms, rates, ecs_sys_get_component_mut(FfMob, i), b, k, counted, ff_town_ms(tick));
      counted += b->counted;
      --avail;
    }
  }
  tctx_temp_allocator_end(ta);
}

// server: a CItem past its MIN(3) leaves the ground (CItem::Process, Item.cpp:553) before any pickup is weighed
ecs_system(ff_town_ground, EcsResInOut(FfTownGround), EcsResIn(NetSimTime), ecs_deps(EcsExternIn(FfGround))) {
  FfTownGround *ground = ecs_sys_get_resource_mut(FfTownGround);
  u32 tick = (u32)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (u32 i = 0; i < ground->entity.len; ++i) {
    const FfGround *g = ground->entity.items[i] ? ecs_component_get(it->world, ground->entity.items[i], FfGround) : NULL;
    if (!g || !ff_town_ground_expired(tick, g->drop_tick)) continue;
    ecs_entity_destroy(it->world, ground->entity.items[i]);
    ground->entity.items[i] = 0;
  }
}


// GenResPoint at load (Respawn.cpp:92-120, 123-151): FF_TOWN_RESPOINTS integer points of the row's rect, left/top
// inclusive and each span at least one, skipping any whose cell is outside the world, NOWALK or NOMOVE; past
// MAX_FAIL_TO_RESPAWN 10000 misses the row is refused
static b32 ff_town_item_points(const FfItemSpawnSpec *g, u64 *rng, i32 *out) {
  i32 left = (i32)g->xmin, top = (i32)-g->zmax;
  i32 width = MAX(1, (i32)g->xmax - left), height = MAX(1, (i32)-g->zmin - top);
  for (u32 n = 0, fail = 0; n < FF_TOWN_RESPOINTS;) {
    i32 x = left + (i32)ff_town_roll(rng, (u32)width), z = top + (i32)ff_town_roll(rng, (u32)height);
    u32 attr = flyff_world_attribute((f32)x, -(f32)z);
    if (attr == FF_ATTR_NOWALK || attr == FF_ATTR_NOMOVE) {
      if (++fail > 10000) return false;
      continue;
    }
    out[2 * n] = x, out[2 * n + 1] = z, ++n;
  }
  return true;
}

// where a respawned item rests: GetPos's cached point at the row's Y (Respawn.cpp:123-135) raised a metre and dropped
// by GetUnderHeight, the first linked static object's mesh else the land (:597-604; WorldIntersect.cpp:283-320), then
// AddObj lifts a dynamic object to the bilinear land height (World.cpp:418-421, 1028-1042)
static v3 ff_town_item_rest(const FfItemSpawnSpec *g, const i32 *point) {
  v3 at = {(f32)point[0], g->y + 1.0f, -(f32)point[1]};
  f32 y, land;
  b32 on_land = flyff_world_land_height(at.x, at.z, &land);
  if (!ff_collision_under(at, FF_COLL_SERVER, &y)) y = on_land ? land : at.y;
  if (on_land && y < land) y = land;
  return (v3){at.x, y, at.z};
}

// server, after the ground expires: once a second each loaded row counts m_cbTime down and below zero rolls the next
// wait, m_uTime * xRandom(50,150) / 100. Only region index 0 takes Madrigal's rebirth and respawn rates; every row
// fills the missing count, or on every other fire max / 2 - (max - missing) (Respawn.cpp:425-486). A CItem freed by a
// pickup or by MIN(3) on the ground gives its slot back (~CItem's m_respawner.Increment, Item.cpp:485-494). A spawn is
// unheld, unowned and no death's (CItem::CItem, Item.cpp:459-475), m_nItemMin + xRandom(m_nItemMax - m_nItemMin + 1)
// at most dwPackMax, at a cached point picked by xRandom(0, 100) (Respawn.cpp:512-528, 554-556). The port holds a row's
// unscaled count of slots, so a rate above one cannot raise it past them
ecs_system(ff_town_items, EcsResInOut(FfTownItems), EcsResInOut(FfTownGround), EcsResIn(FfRates), EcsResIn(NetSimTime),
           ecs_deps(EcsExternIn(FfGround))) {
  FfTownItems *ts = ecs_sys_get_resource_mut(FfTownItems);
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  if (tick % 60) return;
  const FfRates *rates = ecs_sys_get_resource(FfRates);
  FfTownCtx x = {.world = it->world, .ground = ecs_sys_get_resource_mut(FfTownGround), .now = (f32)tick / 60.0f, .tick = tick};
  u32 base = 0;
  for (u32 k = 0; k < ts->row_count; base += (u32)ts->rows[k].count, k++) {
    const FfItemSpawnSpec *g = &ts->rows[k];
    if (!ts->loaded[k] || --ts->countdown[k] >= 0) continue;
    i32 live = 0;
    for (i32 j = 0; j < g->count; j++) {
      u32 s = base + (u32)j;
      EcsEntity e = ts->serial[s] && ts->at[s] < x.ground->entity.len ? x.ground->entity.items[ts->at[s]] : 0;
      const FfGround *on = e ? ecs_component_get(it->world, e, FfGround) : NULL;
      if (!on || on->serial != ts->serial[s]) ts->serial[s] = 0;
      live += ts->serial[s] != 0;
    }
    i16 time = (i16)(g->seconds * (50 + (i32)ff_town_roll(&ts->rng, 100)) / 100);
    i32 cb = 0;
    if (g->rated) {
      ts->countdown[k] = (i16)(time * rates->rebirth);
      f32 want = (f32)g->count * rates->respawn - (f32)live;
      if (want > 0) cb = (i16)want;
    } else {
      ts->countdown[k] = time;
      if (g->count - live > 0) cb = g->count - live;
    }
    if (ts->half[k]) cb = g->count / 2 - (g->count - cb);
    ts->half[k] = !ts->half[k];
    const FfItemProp *prop = ff_item_prop(g->item);
    for (i32 j = 0; j < g->count && cb > 0 && prop; j++) {
      u32 s = base + (u32)j;
      if (ts->serial[s]) continue;
      i32 amount = MIN(g->item_min + (i32)ff_town_roll(&ts->rng, (u32)(g->item_max - g->item_min + 1)), (i32)prop->pack_max);
      v3 pos = ff_town_item_rest(g, ts->point + 2 * (k * FF_TOWN_RESPOINTS + ff_town_roll(&ts->rng, FF_TOWN_RESPOINTS)));
      ts->serial[s] = ff_town_drop_at(&x, (FfGround){.item = g->item, .amount = amount, .pos = pos}, false, &ts->at[s]);
      --cb;
    }
  }
}

static void ff_town_ack(FfAvatar *a, FfFeed *feed, const FfInput *in, u32 refused) {
  if (refused == FF_TOWN_IGNORED) {
    a->applied = feed->ack = in->seq;
    return;
  }
  if (refused) ff_town_feed(feed, FF_FEED_REFUSED, refused, (i32)in->op);
  else a->save_dirty = true;
  a->applied = feed->ack = in->seq;
  feed->refused = refused;
}

ecs_system(ff_town_arrival, EcsIn(FfBody), EcsInOut(FfAvatar), EcsInOut(FfBank), EcsInOut(FfQuestLog), EcsResIn(FfTownEventNpcs)) {
  for (i32 i = 0; i < it->count; ++i) {
    v3 pos = ecs_sys_get_component(FfBody, i)->pos;
    u32 npc = ecs_sys_get_component(FfAvatar, i)->bank_npc;
    if (npc && !ff_town_npc_close(it->world, npc - 1, FF_MMI_BANKING, pos)) {
      ecs_sys_get_component_mut(FfAvatar, i)->bank_npc = 0;
      ecs_sys_get_component_mut(FfBank, i)->open = 0;
    }
    const FfQuestLog *l = ecs_sys_get_component(FfQuestLog, i);
    for (u32 j = 0; j < l->count; ++j) {
      if (l->patrol[j] || !ff_quest_at_patrol(ff_quest_prop(l->id[j]), 1, (i32)pos.x, (i32)-pos.z)) continue;
      ecs_sys_get_component_mut(FfQuestLog, i)->patrol[j] = 1;
      ecs_sys_get_component_mut(FfAvatar, i)->save_dirty = true;
    }
  }
}

ecs_system(ff_town_markers, EcsInOut(FfAvatar), EcsInOut(FfStride), EcsInOut(FfCharacter), EcsInOut(FfProgress),
           EcsInOut(FfGear), EcsInOut(FfBuffs), EcsInOut(FfBody), EcsInOut(FfFeed), EcsInOut(FfSkillBar), EcsInOut(FfCast),
           EcsResIn(FfTownMobs),
           EcsResInOut(FfTownFight), EcsResIn(NetSimTime), ecs_deps(EcsExternIn(FfMob), EcsExternIn(FfSkillCasting))) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  f32 now = (f32)tick / 60.0f;
  // the arrival test runs once a 15 Hz process: every fourth tick
  b32 arrival = tick % 4 == 0;
  for (i32 i = 0; i < it->count; ++i) {
    const FfAvatar *a = ecs_sys_get_component(FfAvatar, i);
    const FfStride *t = ecs_sys_get_component(FfStride, i);
    b32 approach = arrival && ecs_sys_get_component(FfSkillBar, i)->approach;
    if (a->contacts == t->contacts && a->releases == t->releases && !approach) continue;
    FfTownCtx x = {.world = it->world, .self = it->entities[i], .now = now, .tick = tick, .mobs = ecs_sys_get_resource(FfTownMobs),
                   .fight = ecs_sys_get_resource_mut(FfTownFight), .stride = ecs_sys_get_component_mut(FfStride, i),
                   .p = {.avatar = ecs_sys_get_component_mut(FfAvatar, i), .character = ecs_sys_get_component_mut(FfCharacter, i),
                         .progress = ecs_sys_get_component_mut(FfProgress, i), .gear = ecs_sys_get_component_mut(FfGear, i),
                         .buffs = ecs_sys_get_component_mut(FfBuffs, i), .body = ecs_sys_get_component_mut(FfBody, i),
                         .feed = ecs_sys_get_component_mut(FfFeed, i), .bar = ecs_sys_get_component_mut(FfSkillBar, i),
                         .cast = ecs_sys_get_component_mut(FfCast, i)}};
    ff_town_contacts(&x);
    if (approach) ff_town_arrive(&x);
  }
}

// CMover::Process runs ProcessBuff every 64 ticks at the avatar's own phase (Mover.cpp:3786-3790), where IBuff::Expire
// takes each buff whose time is over (buff.cpp:162-177); death takes them all in ff_town_died. Only the maxima follow:
// the hit points clamp on their next write
ecs_system(ff_town_buffs, EcsInOut(FfAvatar), EcsInOut(FfBuffs), EcsInOut(FfCharacter), EcsIn(FfProgress), EcsIn(FfGear),
           EcsResIn(NetSimTime)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    const FfAvatar *a = ecs_sys_get_component(FfAvatar, i);
    const FfBuffs *bs = ecs_sys_get_component(FfBuffs, i);
    if (!bs->count || (tick + a->buff_phase) % FF_TOWN_BUFF_CHECK) continue;
    FfBuffs kept = {0};
    for (u32 k = 0; k < bs->count; ++k) {
      if (!ff_town_buff_left(bs, k, tick)) continue;
      u32 n = kept.count++;
      kept.skill[n] = bs->skill[k], kept.level[n] = bs->level[k], kept.start[n] = bs->start[k], kept.total[n] = bs->total[k];
    }
    if (kept.count == bs->count) continue;
    *ecs_sys_get_component_mut(FfBuffs, i) = kept;
    ff_town_max_hp(ecs_sys_get_component_mut(FfCharacter, i), ecs_sys_get_component(FfProgress, i),
                   ecs_sys_get_component(FfGear, i), &kept);
    ecs_sys_get_component_mut(FfAvatar, i)->save_dirty = true;
  }
}

ecs_system(ff_town_requests, EcsIn(FfInput), EcsInOut(FfAvatar), EcsInOut(FfBody), EcsInOut(FfStride), EcsInOut(FfGear),
           EcsInOut(FfCharacter), EcsInOut(FfProgress), EcsInOut(FfPurse), EcsInOut(FfBank), EcsInOut(FfQuestLog),
           EcsInOut(FfFeed), EcsInOut(FfBuffs), EcsInOut(FfSkillBar), EcsResIn(NetSimTime),
           EcsResIn(FfTownMobs), EcsResIn(FfTownEventNpcs), ecs_deps(EcsExternIn(FfMob), EcsExternIn(FfParties), EcsExternIn(FfPartyRow),
                    EcsExternIn(FfSkillCasting))) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  f32 now = (f32)tick / 60.0f;
  for (i32 i = 0; i < it->count; ++i) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    if (in->op == FF_REQ_PICKUP || in->op == FF_REQ_SKILL_CAST ||
        (in->op >= FF_REQ_PARTY_INVITE && in->op <= FF_REQ_PARTY_EXP) ||
        !ff_town_requested(in, ecs_sys_get_component(FfAvatar, i)->applied))
      continue;
    FfTownCtx x = {.p = FF_TOWN_PARTS_OF(i), .world = it->world, .self = it->entities[i], .now = now, .tick = tick,
                   .mobs = ecs_sys_get_resource(FfTownMobs), .stride = ecs_sys_get_component_mut(FfStride, i)};
    u32 from = x.p.feed->seq;
    ff_town_ack(x.p.avatar, x.p.feed, in, ff_town_request(&x, in));
    for (u32 n = from; n != x.p.feed->seq; ++n) x.p.feed->req[n % FF_TOWN_FEED] = in->seq;
  }
}

// server: the requests an item's cast answers before the request system sees them, acknowledged here: a Town
// Blinkwing's USE starts the cast (IsItemRedyTime), and a cancel or an attack while one runs only cancels it, as the
// client's command does (IsAttackAble, Mover.cpp:6480-6489; CMD_SetUseSkill, MoverMsg.cpp:182-208)
ecs_system(ff_town_cast_requests, EcsIn(FfInput), EcsInOut(FfAvatar), EcsInOut(FfFeed), EcsInOut(FfCast), EcsIn(FfPurse),
           EcsIn(FfCharacter), EcsIn(FfBody), EcsIn(FfStride), EcsIn(FfGear), EcsResIn(NetSimTime)) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    FfAvatar *a = ecs_sys_get_component_mut(FfAvatar, i);
    if (!ff_town_requested(in, a->applied) || !ff_town_valid_payload(in)) continue;
    FfCast *c = ecs_sys_get_component_mut(FfCast, i);
    const FfItemProp *p = in->op == FF_REQ_USE ? ff_item_prop(ecs_sys_get_component(FfPurse, i)->item[in->a]) : NULL;
    // IsUseItemReadyTime refuses a rider every item with a ready time, after a running cast's TID_PK_BLINK_LIMIT
    // (Mover.cpp:2800-2823; SendDoUseItem, DPClient.cpp:10257). Only the client asks it, so the server holds it here
    b32 aloft = p && p->ready_ms && ff_town_flying(ecs_sys_get_component(FfGear, i));
    u32 answer = FF_TOWN_IGNORED;
    b32 ride = p && p->parts == FF_PARTS_RIDE && p->ready_ms;
    v3 to;
    if (aloft || ride || ff_town_wing_to(p, ecs_sys_get_component(FfBody, i)->pos, &to)) {
      // DoUseItem returns for a dead mover before anything else, and says nothing (MoverSkill.cpp:1275-1279)
      const FfCharacter *ch = ecs_sys_get_component(FfCharacter, i);
      if (ch->hp > 0) {
        if (aloft && !c->slot) answer = FF_TID_FLIGHT_NOUSE;
        else if (ride && !c->slot && !ff_town_can_mount(ecs_sys_get_component(FfBody, i), ecs_sys_get_component(FfStride, i), ch, ecs_sys_get_component(FfGear, i), p))
          answer = FF_TID_CANNOT_EQUIP;
        else answer = ff_town_cast_begin(c, in->a, p, tick);
      }
    } else if (in->op == FF_REQ_CAST_CANCEL || (in->op == FF_REQ_ATTACK && c->slot)) ff_town_cast_cancel(c);
    else continue;
    FfFeed *feed = ecs_sys_get_component_mut(FfFeed, i);
    u32 from = feed->seq;
    ff_town_ack(a, feed, in, answer);
    for (u32 n = from; n != feed->seq; ++n) feed->req[n % FF_TOWN_FEED] = in->seq;
  }
}

ecs_system(ff_town_pickups, EcsIn(FfInput), EcsInOut(FfAvatar), EcsInOut(FfFeed), EcsInOut(FfBody), EcsInOut(FfPurse), EcsIn(FfGear),
           EcsResIn(NetSimTime), EcsResInOut(FfTownGround), EcsResInOut(FfParties),
           ecs_deps(EcsExternInOut(FfGround), EcsExternInOut(FfPartyRow))) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    if (in->op != FF_REQ_PICKUP || !ff_town_requested(in, ecs_sys_get_component(FfAvatar, i)->applied)) continue;
    FfTownCtx x = {.world = it->world, .self = it->entities[i], .now = (f32)tick / 60.0f, .tick = tick,
                   .ground = ecs_sys_get_resource_mut(FfTownGround),
                   .parties = ecs_sys_get_resource_mut(FfParties),
                   .p = {.avatar = ecs_sys_get_component_mut(FfAvatar, i), .body = ecs_sys_get_component_mut(FfBody, i),
                         .purse = ecs_sys_get_component_mut(FfPurse, i), .feed = ecs_sys_get_component_mut(FfFeed, i)}};
    // CUser::OnMsgArrival returns for a flying user before IsLoot and DoLoot, telling nothing (User.cpp:7044-7047)
    if (ff_town_flying(ecs_sys_get_component(FfGear, i))) ff_town_ack(x.p.avatar, x.p.feed, in, FF_TOWN_IGNORED);
    else ff_town_ack(x.p.avatar, x.p.feed, in, ff_town_valid_payload(in) ? ff_town_pickup(&x, in->a) : FF_TID_INVALID);
  }
}

// ---------- first-job skill casts ----------

// a job skill's propSkillAdd row at a learned level (GetAddSkillProp, Project.cpp:884-900)
static const FfJobSkillRank *ff_town_skill_rank(u32 index, i32 level) {
  for (i32 i = 0; i < FF_JOB_SKILL_RANK_COUNT; ++i)
    if (ff_job_skill_ranks[i].skill == index && ff_job_skill_ranks[i].rank == level) return &ff_job_skill_ranks[i];
  return NULL;
}

// the clips of a skill whose cast this port runs, NULL for any other
static const FfSkillCastSpec *ff_town_skill_motions(u32 id) {
  for (i32 i = 0; i < FF_SKILLCAST_SPEC_COUNT; ++i)
    if (ff_skillcast_specs[i].id == id) return &ff_skillcast_specs[i];
  return NULL;
}

// the stat a refer formula reads: GetSta, GetDex or GetInt with their DST parameters; DST_STR has no case and reads 0
// (MoverActEvent.cpp:173-178, 370-375)
static i32 ff_town_refer_stat(const FfFighter *f, i32 stat) {
  switch (stat) {
  case 1: return f->stamina + f->adj_sta;
  case 2: return f->dexterity + f->adj_dex;
  case 3: return f->intelligence + f->adj_int;
  default: return 0;
  }
}

// SubReferTime and the RT_HEAL amount (MoverActEvent.cpp:166-190, 366-380): dwReferValue / 10 of the caster's stat
// plus the row's dwSkillLvl times a fiftieth of it, for each refer of that kind, each cut to a DWORD
static i32 ff_town_refer(const FfJobSkillCast *c, const FfJobSkillRank *r, const FfFighter *f, i32 target) {
  i32 sum = 0;
  for (u32 n = 0; n < 2; ++n) {
    if (c->refer_target[n] != target) continue;
    f32 stat = (f32)ff_town_refer_stat(f, c->refer_stat[n]);
    sum += (i32)(u32)((c->refer_value[n] / 10.0f) * stat + (f32)r->row_level * (stat / 50.0f));
  }
  return sum;
}

// a skill's buff row at a learned level, and its index in the feed's row space after the NPC buffs
static i32 ff_town_skill_buff(u32 id, i32 level) {
  for (i32 i = 0; i < FF_SKILL_BUFF_COUNT; ++i)
    if (ff_skill_buffs[i].id == id && ff_skill_buffs[i].level == level) return FF_NPC_BUFF_COUNT + i;
  return -1;
}

static b32 ff_town_is_heal(const FfJobSkill *job) { return cstr_equal((CString)job->symbol, "SI_ASS_HEAL_HEALING"); }

// ticks from a clip's start at speed 1 to its first marker, and to its end, on the swing's clock
static u32 ff_town_clip_hit_ticks(const FfMotionDef *clip) {
  FfSwing w = ff_swing_start(clip->marks, clip->mark_count, clip->frames, clip->rate, 1, true);
  for (u32 n = 0; n < 600; ++n) {
    i32 key = (i32)w.frame;
    for (u32 i = 0; i < w.mark_count; ++i)
      if (w.marks[i].key == key && w.old < w.marks[i].frame && w.marks[i].frame <= w.frame) return n;
    ff_swing_advance(&w);
  }
  return 600;
}

static u32 ff_town_clip_end_ticks(const FfMotionDef *clip) {
  FfSwing w = ff_swing_start(clip->marks, clip->mark_count, clip->frames, clip->rate, 1, false);
  u32 n = 0;
  for (; n < 600 && !w.end; ++n) ff_swing_advance(&w);
  return n;
}

static const FfMotionDef *ff_town_player_clip(CString token) {
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, token);
  return clip && clip->frames > 0 ? clip : NULL;
}

// when the cast lands. A KT_MAGIC raises its arm on dwUseMotion, holds the next motion until m_nCastingTime has
// passed, then lets go on the third, whose marker is OnMagicSkill; m_nCastingTime is the row's dwCastingTime in SEC1
// counts, 15 a second on the world server, times four (MoverSkill.cpp:255-266; ActionMoverMsg.cpp:775-801;
// ActionMoverState.cpp:686-713). A count of 0 skips to the third motion (MoverSkill.cpp:830-831) and starts in
// OBJSTA_ATK_MAGICSKILL (ActionMoverMsg.cpp:788-800). A KT_SKILL plays dwUseMotion alone and lands on its marker
// (MoverSkill.cpp:769-828)
static b32 ff_town_cast_ticks(const FfJobSkillCast *c, const FfJobSkillRank *r, const FfSkillCastSpec *m, u32 *ticks) {
  const FfMotionDef *raise = ff_town_player_clip((CString)m->motion), *fire = ff_town_player_clip((CString)m->fire);
  if (!raise || !fire || !fire->mark_count) return false;
  if (c->type == FF_KT_SKILL) {
    *ticks = ff_town_clip_hit_ticks(fire);
    return true;
  }
  u32 casting = (u32)(i32)((r->casting_ms / 1000.0f) * 15) * 4;
  *ticks = (casting ? MAX(ff_town_clip_end_ticks(raise), casting) : 0) + ff_town_clip_hit_ticks(fire);
  return true;
}

// a KT_MAGIC skill is a BUFF_SKILL: DoUseSkill refuses it on a target holding it at a higher level (MoverSkill.cpp:
// 571-596)
static b32 ff_town_buff_above(const FfBuffs *bs, u32 skill, i32 level) {
  for (u32 i = 0; i < bs->count; ++i)
    if (bs->skill[i] == skill && bs->level[i] > level) return true;
  return false;
}

// OnUseSkill for a first-job buff or heal (DPSrvrLux.cpp:46-99) with DoUseSkill's checks in their order
// (MoverSkill.cpp:288-887); a refused cast answers with its text or, where v15 says nothing, FF_TOWN_IGNORED. A
// KT_SKILL's FP goes as its motion starts (:840-849); a KT_MAGIC's MP goes when it lands (MoverActEvent.cpp:566-578)
static u32 ff_town_skill_begin(EcsWorld *w, const FfParties *ps, EcsEntity self, const FfInput *in, u32 tick) {
  u32 index = in->a - 1;
  const FfJobSkill *job = &ff_job_skills[index];
  const FfJobSkillCast *c = &ff_job_skill_casts[index];
  FfProgress *g = ecs_component_get_mut(w, self, FfProgress);
  const FfCharacter *ch = ecs_component_get(w, self, FfCharacter);
  i32 level = g->skill[index];
  const FfJobSkillRank *r = ff_town_skill_rank(index, level);
  const FfSkillCastSpec *m = ff_town_skill_motions(job->id);
  // a skill at level 0 or past its ExpertMax is dropped before anything answers (DPSrvrLux.cpp:74-75); so are the
  // melee skills, which FF_REQ_ATTACK swings, and every skill whose cast this port does not run
  if (level < 1 || level > job->expert_max || !r || !m || c->exe == FF_EXT_MELEEATK || c->exe == FF_EXT_OTHER)
    return FF_TOWN_IGNORED;
  FfSkillCasting *cast = ecs_component_get_mut(w, self, FfSkillCasting);
  const FfStride *t = ecs_component_get(w, self, FfStride);
  const FfGear *gear = ecs_component_get(w, self, FfGear);
  // a dead or flying caster, a running cast or swing: IsDie, IsFly, IsAction's -2 (MoverSkill.cpp:293-294;
  // ActionMoverMsg.cpp:777-782)
  if (ch->hp <= 0 || ff_town_flying(gear) || cast->skill || (t->flags & FF_STRIDE_SWING)) return FF_TOWN_IGNORED;
  EcsEntity target = in->b ? ff_party_live(w, ps->avatar[in->b - 1]) : self;
  const FfCharacter *tc = target ? ecs_component_get(w, target, FfCharacter) : NULL;
  // a target gone, and a Heal on a dead one, end it without a word (MoverSkill.cpp:337-345)
  if (!tc || (ff_town_is_heal(job) && tc->hp <= 0)) return FF_TOWN_IGNORED;
  const FfBuffs *tb = ecs_component_get(w, target, FfBuffs);
  // the target's event buff from an NPC refuses its Assist twin, said to the target (MoverSkill.cpp:373-383)
  for (u32 i = 0; i < tb->count; ++i)
    for (i32 k = 0; k < FF_NPC_BUFF_COUNT; ++k)
      if (ff_npc_buffs[k].id == tb->skill[i] && ff_npc_buffs[k].blocked_by == job->id) {
        i32 row = ff_town_skill_buff(job->id, level);
        if (row >= 0) ff_town_feed(ecs_component_get_mut(w, target, FfFeed), FF_FEED_BUFF_FAILED, job->id, row);
        return FF_TOWN_IGNORED;
      }
  // another's target: never a WUI_NOW or EXT_SELFCHGPARAMET skill (MoverSkill.cpp:405-411), and only within the
  // dwAttackRange reach the client walks into first (MoverMsg.cpp:140-150; Obj.cpp:794-815)
  if (target != self) {
    if (c->now || c->exe == FF_EXT_SELFCHGPARAMET) return FF_TOWN_IGNORED;
    v3 at = ecs_component_get(w, self, FfBody)->pos, to = ecs_component_get(w, target, FfBody)->pos;
    if (!ff_combat_reach(at, to, c->range, ff_player_spec.radius, ff_player_spec.radius)) return FF_TID_RANGE;
  }
  u32 link = ff_town_skill_link(gear, job);
  if (link) return link;
  if (c->type == FF_KT_MAGIC && ff_town_buff_above(tb, job->id, level)) return FF_TID_DONOTUSEBUFF;
  if (job->handed >= 0 && ff_town_hold(gear)->handed != job->handed) return FF_TID_WRONGITEM;
  if (ch->level < job->req_level) return FF_TOWN_IGNORED;
  if (job->re_skill1 >= 0 && g->skill[job->re_skill1] < job->re_level1) return FF_TID_SKILLLEVEL1;
  if (job->re_skill2 >= 0 && g->skill[job->re_skill2] < job->re_level2) return FF_TID_SKILLLEVEL2;
  // the reuse delay (:681-695) is not run: no skill this port casts has a dwCooldown
  if (r->cooldown_ms > 0) return FF_TOWN_IGNORED;
  // KT_SKILL: FP, then any MP; KT_MAGIC: MP (:699-807)
  if (c->type == FF_KT_SKILL && g->fp < r->fp) return FF_TID_REQFP;
  if (g->mp < r->mp) return FF_TID_SKILL;
  u32 ticks;
  if (!ff_town_cast_ticks(c, r, m, &ticks)) return FF_TID_INVALID;
  if (c->type == FF_KT_SKILL) g->fp -= r->fp, g->mp -= r->mp;
  *cast = (FfSkillCasting){.skill = in->a, .level = (u32)level, .target = target, .land = tick + ticks};
  return 0;
}

// OnMagicSkill or OnMeleeSkill at the cast's marker (MoverActEvent.cpp:471-578): a target gone or a Heal's target dead
// ends it with nothing spent; else ApplySkill on the target (Ctrl.cpp:1080-1260), then a KT_MAGIC spends its MP,
// floored at 0 (IncManaPoint)
static void ff_town_skill_land(EcsWorld *w, EcsEntity self, FfSkillCasting *casting, u32 tick) {
  FfSkillCasting held = *casting, *cast = &held;
  *casting = (FfSkillCasting){0};
  u32 index = cast->skill - 1;
  const FfJobSkill *job = &ff_job_skills[index];
  const FfJobSkillCast *c = &ff_job_skill_casts[index];
  const FfJobSkillRank *r = ff_town_skill_rank(index, (i32)cast->level);
  EcsEntity target = ff_party_live(w, cast->target);
  FfCharacter *tc = target ? ecs_component_get_mut(w, target, FfCharacter) : NULL;
  if (!r || !tc || (ff_town_is_heal(job) && tc->hp <= 0)) return;
  FfProgress *g = ecs_component_get_mut(w, self, FfProgress);
  FfFighter f = ff_town_gear_fighter(ecs_component_get(w, self, FfCharacter), g, ecs_component_get(w, self, FfGear),
                                     ecs_component_get(w, self, FfBuffs));
  FfBuffs *tb = ecs_component_get_mut(w, target, FfBuffs);
  const FfProgress *tg = ecs_component_get(w, target, FfProgress);
  const FfGear *tgear = ecs_component_get(w, target, FfGear);
  if (r->heal) {
    // DST_HP: nAdjParamVal plus the RT_HEAL refer, up to the target's maximum (MoverActEvent.cpp:366-401)
    i32 add = r->heal + ff_town_refer(c, r, &f, FF_RT_HEAL);
    if (add > 0) tc->hp = MIN(tc->max_hp, tc->hp + add);
  } else if (r->skill_time_ms >= 0) {
    // AddBuff for dwSkillTime plus SubReferTime's RT_TIME, in milliseconds (Ctrl.cpp:1149-1187)
    u32 ms = (u32)r->skill_time_ms + (u32)ff_town_refer(c, r, &f, FF_RT_TIME);
    if (!ff_town_buff_add(tb, job->id, (i32)cast->level, (u32)((u64)ms * 60 / 1000), tick)) return;
    ff_town_max_hp(tc, tg, tgear, tb);
  }
  if (c->type == FF_KT_MAGIC) g->mp = MAX(0, g->mp - r->mp);
  ecs_component_get_mut(w, self, FfAvatar)->save_dirty = true;
  ecs_component_get_mut(w, target, FfAvatar)->save_dirty = true;
}

// server: each avatar's first-job cast request in entity order, then its cast's landing; one may heal or buff another
ecs_system(ff_town_skill_casts, EcsIn(FfInput), EcsInOut(FfAvatar), EcsInOut(FfFeed), EcsInOut(FfSkillCasting),
           EcsResIn(FfParties), EcsResIn(NetSimTime),
           ecs_deps(EcsExternInOut(FfProgress), EcsExternInOut(FfCharacter), EcsExternInOut(FfBuffs),
                    EcsExternIn(FfBody), EcsExternIn(FfGear), EcsExternIn(FfStride))) {
  const FfParties *ps = ecs_sys_get_resource(FfParties);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    FfAvatar *a = ecs_sys_get_component_mut(FfAvatar, i);
    if (in->op != FF_REQ_SKILL_CAST || !ff_town_requested(in, a->applied)) continue;
    u32 refused = FF_TID_INVALID;
    if (ff_town_valid_payload(in)) refused = ff_town_skill_begin(it->world, ps, it->entities[i], in, tick);
    ff_town_ack(a, ecs_sys_get_component_mut(FfFeed, i), in, refused);
  }
  for (i32 i = 0; i < it->count; ++i) {
    FfSkillCasting *cast = ecs_sys_get_component_mut(FfSkillCasting, i);
    if (!cast->skill) continue;
    // a caster that died lets its cast go (OnMagicSkill's m_oaAct is no longer OBJACT_USESKILL)
    if (ecs_component_get(it->world, it->entities[i], FfCharacter)->hp <= 0) *cast = (FfSkillCasting){0};
    else if ((i32)(tick - cast->land) >= 0) ff_town_skill_land(it->world, it->entities[i], cast, tick);
  }
}

// server: each avatar's party request in entity order; one may change another's party, invite or feed
ecs_system(ff_town_party, EcsIn(FfInput), EcsInOut(FfAvatar), EcsInOut(FfFeed), EcsInOut(FfParty), EcsIn(FfCharacter),
           EcsResInOut(FfParties), EcsResIn(NetSimTime), ecs_deps(EcsExternInOut(FfPartyRow))) {
  FfParties *ps = ecs_sys_get_resource_mut(FfParties);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    FfAvatar *a = ecs_sys_get_component_mut(FfAvatar, i);
    if (in->op < FF_REQ_PARTY_INVITE || in->op > FF_REQ_PARTY_EXP || !ff_town_requested(in, a->applied)) continue;
    u32 refused = ff_town_valid_payload(in) ? ff_party_request(it->world, ps, it->entities[i], in, tick) : FF_TID_INVALID;
    ff_town_ack(a, ecs_sys_get_component_mut(FfFeed, i), in, refused);
  }
}

// server: the core's one-second party worker drops a member away for more than 600 s (party.cpp:1100-1141); every
// tick each party's view goes to its members online, so a level or job they gained shows
ecs_system(ff_town_party_clock, EcsInOut(FfPartyRow), EcsResIn(NetSimTime),
           ecs_deps(EcsExternInOut(FfParty), EcsExternInOut(FfFeed), EcsExternIn(FfCharacter))) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    FfPartyRow *r = ecs_sys_get_component_mut(FfPartyRow, i);
    for (u32 j = 1; r->id && tick % FF_PARTY_CLOCK == 0 && j < r->size;) {
      if (r->avatar[j] || tick - r->away_since[j] <= FF_PARTY_TIMEOUT) ++j;
      else ff_party_drop(it->world, r, j);
    }
    if (r->id && (r->dirty || ff_party_moved(it->world, r))) ff_party_publish(it->world, r);
  }
}

// one world process of an avatar (Mover.cpp:3529-3530, 3872-3873, 8384-8405): the revival guard counts down, attack
// mode ages, and standing outside it recovers every NEXT_TICK_RECOVERYSTAND (Mover.h:112) while attack mode keeps
// pushing that clock; a dead character's ProcessRecovery returns at once, so its clock stands still (:8167-8169)
ecs_system(ff_town_recover, EcsInOut(FfAvatar), EcsInOut(FfCharacter), EcsInOut(FfProgress), EcsIn(FfGear), EcsIn(FfBuffs),
           EcsResIn(NetSimTime)) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  if (tick % FF_TOWN_PROCESS) return;
  f64 now = (f64)tick / 60.0;
  for (i32 i = 0; i < it->count; ++i) {
    FfAvatar *a = ecs_sys_get_component_mut(FfAvatar, i);
    if (a->atk_cnt) ++a->atk_cnt;
    FfCharacter *c = ecs_sys_get_component_mut(FfCharacter, i);
    if (c->hp <= 0) continue;
    if (a->atk_cnt && a->atk_cnt < FF_TOWN_ATTACK_PROCESSES) {
      a->recovery_at = now + 3;
      continue;
    }
    if (now <= a->recovery_at) continue;
    a->recovery_at = now + 3;
    FfProgress *g = ecs_sys_get_component_mut(FfProgress, i);
    FfFighter f = ff_town_gear_fighter(c, g, ecs_sys_get_component(FfGear, i), ecs_sys_get_component(FfBuffs, i));
    i32 hp, mp, fp;
    ff_combat_max_pools(&f, &hp, &mp, &fp);
    ff_combat_recovery(&f, hp, mp, fp, &c->hp, &g->mp, &g->fp);
    c->max_hp = hp;
    a->save_dirty = true;
  }
}

static b32 ff_town_living(EcsWorld *w, EcsEntity e) {
  const FfCharacter *c = e && ecs_entity_is_alive(w, e) ? ecs_component_get(w, e, FfCharacter) : NULL;
  return c && c->hp > 0;
}

// RemoveAllEnemies on one ledger: a dead or departed avatar's damage leaves its entry and the total, a hole for the next
static void ff_mob_prune(EcsWorld *w, FfMobEnemies *e) {
  for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j) {
    if (!e->hit[j] || ff_town_living(w, e->enemy[j])) continue;
    e->total -= e->hit[j];
    e->hit[j] = 0, e->enemy[j] = 0;
  }
}

// CMover::ProcessActionPoint in each 15 Hz process (Mover.cpp:3407-3441, 3945-3946), every fourth tick here: past
// 3000 ms since the last gain the bar gains (int)(elapsed / 3000 * 2) to 100, and its clock restarts
ecs_system(ff_town_action_points, EcsInOut(FfAvatar), EcsInOut(FfSkillBar), EcsIn(FfCharacter), EcsResIn(NetSimTime)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  if (tick % 4) return;
  for (i32 i = 0; i < it->count; ++i) {
    // only a live mover's process gets here (IsLive, Mover.cpp:3945-3946); its clock runs on while it lies dead
    if (ecs_sys_get_component(FfCharacter, i)->hp <= 0) continue;
    const FfAvatar *a = ecs_sys_get_component(FfAvatar, i);
    if (!a->point_tick) {
      ecs_sys_get_component_mut(FfAvatar, i)->point_tick = tick + 1;
      continue;
    }
    f32 elapsed = (f32)(tick - (a->point_tick - 1)) * 1000.0f / 60.0f;
    if (elapsed <= 3000.0f) continue;
    FfSkillBar *bar = ecs_sys_get_component_mut(FfSkillBar, i);
    FfAvatar *w = ecs_sys_get_component_mut(FfAvatar, i);
    w->point_tick = tick + 1;
    if (bar->action_point >= 100) continue;
    bar->action_point = MIN(100, bar->action_point + (i32)(elapsed / 3000.0f * 2.0f));
    w->save_dirty = true;
  }
}

// a hit of the first basic swing, OBJSTA_ATK1, that took HP gains an Action Point to 100: OnAttackMelee credits it
// after a positive OnDamage (MoverActEvent.cpp:1542-1547, 1655-1667), never for a miss or a target already dead
ecs_system(ff_town_hit_points, EcsInOut(FfAvatar), EcsInOut(FfSkillBar), EcsResIn(FfTownFight)) {
  const FfTownFight *f = ecs_sys_get_resource(FfTownFight);
  if (!f->count) return;
  for (i32 i = 0; i < it->count; ++i)
    for (u32 k = 0; k < f->count; ++k) {
      const FfTownHit *h = &f->hits[k];
      FfSkillBar *bar = ecs_sys_get_component_mut(FfSkillBar, i);
      if (h->avatar != it->entities[i] || !h->first || !h->landed || bar->action_point >= 100) continue;
      ++bar->action_point;
      ecs_sys_get_component_mut(FfAvatar, i)->save_dirty = true;
    }
}

// a finisher's killing blow flings a mover that can fly by attack; any other dies where it stands (DoDie,
// ActionMoverMsg.cpp:953-965; SendDamageForce, ActionMover.cpp:456-464; CanFlyByAttack, MoverAttack.cpp:141-154)
static b32 ff_town_flung(const FfTownHit *h, const FfMobSpec *spec) { return h->force && spec->fly_by_attack; }

// one swing's damage, its dice drawn from the fight's one stream: a melee skill at its learned level, one power roll and
// no critical (GetMeleeSkillPower, ApplyDPC: MoverAttack.cpp:1459-1539, 1569-1608), or a basic hit
static i32 ff_town_swing(FfTownFight *f, FfTownHit *h, const FfMobSpec *spec) {
  h->fighter.seed = f->dice;
  i32 damage = h->skill ? ff_combat_skill_damage(&h->fighter, ff_town_skill_spec(ff_job_skills[h->skill - 1].id), h->rank, spec)
                        : ff_combat_basic(&h->fighter, spec);
  f->dice = h->fighter.seed;
  return damage;
}

// ff_play_strike on the server: this tick's swings against each mob in request order, every one drawing from the one
// advancing stream; each landed hit joins the mob's enemies, and a death records who it rewards
ecs_system(ff_town_resolve, EcsInOut(FfMob), EcsInOut(FfMobEnemies), EcsInOut(FfMobBrain), EcsResInOut(FfTownFight),
           EcsResIn(NetSimTime), ecs_deps(EcsExternIn(FfCharacter))) {
  FfTownFight *f = ecs_sys_get_resource_mut(FfTownFight);
  if (!f->count) return;
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    FfMob *m = ecs_sys_get_component_mut(FfMob, i);
    FfMobEnemies *e = ecs_sys_get_component_mut(FfMobEnemies, i);
    FfMobBrain *b = ecs_sys_get_component_mut(FfMobBrain, i);
    for (u32 k = 0; k < f->count; k++) {
      FfTownHit *h = &f->hits[k];
      if (h->mob != m->slot || h->serial != m->serial || m->state != FF_TOWN_MOB_ALIVE) continue;
      // the damage is what the mob had left at most before it is anyone's share (AttackArbiter.cpp:687-698), so the
      // enemies' record and its total are the HP the hits took (OnAttacked :212-224, AddEnemy MoverAttack.cpp:1689)
      i32 rolled = ff_town_swing(f, h, &ff_mob_specs[m->spec]);
      // a mob walking home takes nothing: OnAfterDamage turns the hit into a 0 AF_MISS, and its AI ignores it
      // (AttackArbiter.cpp:424-428; AIMonster.cpp:485-488)
      if (b->returning) rolled = 0, h->fighter.flags = FF_AF_MISS;
      i32 damage = MIN(rolled, m->hp);
      // every resolved swing is an outcome the viewers see, a miss or a block to nothing included (ATTACK_INFO flags)
      const FfAvatar *who = ecs_component_get(it->world, h->avatar, FfAvatar);
      u32 at = m->strike_seq++ % FF_MOB_STRIKES;
      m->strike_avatar[at] = who ? who->slot + 1 : 0, m->strike_damage[at] = damage, m->strike_flags[at] = h->fighter.flags;
      // AIMSG_DAMAGE for every hit past CheckValidDamageMsg, a miss excepted (AttackArbiter.cpp:287-291; ActionMoverMsg.cpp:835)
      if (!(h->fighter.flags & FF_AF_MISS) && !b->damaged) b->damaged = h->avatar;
      if (!damage) continue;
      h->landed = true;
      if (e->serial != m->serial) *e = (FfMobEnemies){.serial = m->serial};
      // its own entry, else the first free one: a death or a departure leaves holes (ff_town_forget)
      u32 n = FF_TOWN_ENEMIES;
      for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j) n = e->hit[j] && e->enemy[j] == h->avatar ? j : n;
      for (u32 j = 0; j < FF_TOWN_ENEMIES && n == FF_TOWN_ENEMIES; ++j) n = e->hit[j] ? n : j;
      if (n < FF_TOWN_ENEMIES) e->enemy[n] = h->avatar, e->hit[n] += damage;
      e->total += damage;
      m->hp -= damage;
      ++m->hits;
      if (m->hp > 0) continue;
      m->state = FF_TOWN_MOB_CORPSE;
      m->moving = false, m->target = 0;
      b->died_tick = tick, b->striking = false, b->target = 0;
      m->death_force = ff_town_flung(h, &ff_mob_specs[m->spec]);
      m->death_angle = h->angle;
      if (f->kill_count == FF_TOWN_FIGHT) continue;
      // one who left since the last tick's RemoveAllEnemies shares nothing (User.cpp:4072)
      ff_mob_prune(it->world, e);
      // GetMaxEnemyHitID (Mover.cpp:4994-5005) walks m_idEnemies, a map by OBJID, keeping a strictly larger share: of
      // equal shares the lowest OBJID wins, here the lowest avatar entity
      FfTownKill *kill = &f->kills[f->kill_count++];
      *kill = (FfTownKill){.killer = h->avatar, .loot = h->avatar, .spec = m->spec, .pos = m->pos, .total = e->total};
      for (u32 j = 0, top = 0; j < FF_TOWN_ENEMIES; ++j) {
        kill->enemy[j] = e->enemy[j], kill->hit[j] = e->hit[j];
        if ((u32)e->hit[j] > top || (top && (u32)e->hit[j] == top && e->enemy[j] < kill->loot))
          top = (u32)e->hit[j], kill->loot = e->enemy[j];
      }
    }
  }
}

// ---------- the mobs' AI ----------

// what a mob reads beyond its own row; every write is to its row, so the mobs think on every lane at once
typedef struct {
  EcsWorld *world;
  const FfRates *rates;
  const FfTownAvatars *avatars;
  NetTick tick;
  i64 now;
} FfMobCtx;

// the avatar a mob chases while it still plays and lives (IsValidObj and IsLive, AIMonster.cpp:1573-1608)
static const FfBody *ff_mob_quarry(const FfMobCtx *x, EcsEntity e) {
  if (!e || !ecs_entity_is_alive(x->world, e)) return NULL;
  const FfCharacter *c = ecs_component_get(x->world, e, FfCharacter);
  const FfBody *b = ecs_component_get(x->world, e, FfBody);
  return c && b && c->hp > 0 ? b : NULL;
}

// a mob and an avatar fight only in the same mode: the bFlying row against IsFly (AIMonster.cpp:1619-1629;
// MoverAttack.cpp:1909-1922 without __JHMA_VER_8_6, VersionCommon.h)
static b32 ff_mob_can_hit(const FfMobCtx *x, const FfMobSpec *spec, EcsEntity avatar) {
  const FfGear *gear = ecs_component_get(x->world, avatar, FfGear);
  return gear && ff_combat_air_target(ff_town_flying(gear), spec);
}

// DoReturnToBegin: the target let go, homeward at 2.66 and immune until within 7 m of the anchor (AIMonster.cpp:286-299)
static void ff_mob_go_home(const FfMobCtx *x, FfMob *m, FfMobBrain *b) {
  b->returning = b->has_dest = true, b->arrived = false;
  b->dest = b->anchor, b->target = 0, b->tm_return = x->now;
  m->act = FF_TOWN_ACT_RETURN, m->speed = FF_TOWN_HOMEWARD, m->target = 0;
}

// STATE_IDLE after a lost target, without DoReturnToBegin: home only past RANGE_MOVE, else SetStop(0) where it stands
// with the HP it has, so its next process may wander (AIMonster.cpp:462-474, 1573-1608)
static void ff_mob_idle(const FfMobCtx *x, FfMob *m, FfMobBrain *b) {
  b->target = 0, b->has_dest = false, b->tm_move = x->now;
  m->act = FF_TOWN_ACT_IDLE, m->speed = 1, m->target = 0;
  if (ff_town_xz(m->pos, b->anchor) > FF_TOWN_RANGE_MOVE * FF_TOWN_RANGE_MOVE) ff_mob_go_home(x, m, b);
}

// MoveToDst on the avatar, then STATE_RAGE's INIT: twice the speed, and the first swing has no delay
// (AIMonster.cpp:156-172, 2063-2071)
static void ff_mob_rage(const FfMobCtx *x, FfMob *m, FfMobBrain *b, EcsEntity who) {
  const FfAvatar *a = ecs_component_get(x->world, who, FfAvatar);
  b->target = who, b->has_dest = false, b->arrived = false, b->stuck_at = m->pos;
  b->tm_attack = x->now + FF_TOWN_RAGE_MS, b->tm_attack_delay = x->now;
  m->act = FF_TOWN_ACT_RAGE, m->speed = FF_TOWN_CHASE, m->target = a ? a->slot + 1 : 0;
}

static FfFighter ff_mob_defender(const FfMobCtx *x, EcsEntity e) {
  return ff_town_gear_fighter(ecs_component_get(x->world, e, FfCharacter), ecs_component_get(x->world, e, FfProgress),
                              ecs_component_get(x->world, e, FfGear), ecs_component_get(x->world, e, FfBuffs));
}

// GetAtkMethod_Near's deathblow odds, 1 in this many: int(HP% / 4.5) with HP% MulDiv-rounded (AIMonster.cpp:1195-1225,
// MoverParam.cpp:2939-2945); 0 is no deathblow
static i32 ff_mob_deathblow_odds(i32 hp, i32 max_hp) {
  i32 percent = (i32)(((i64)hp * 100 + max_hp / 2) / MAX(1, max_hp));
  return (i32)(percent / 4.5f);
}

// GetAtkMethod_Near (AIMonster.cpp:1195-1225): its split, then the deathblow at 1 in int(HP% / 4.5); method 1 under the
// belligerence's share (BELLI_MELEE2X 60, BELLI_MELEE 80), else 2
static u32 ff_mob_method(const FfMob *m, FfMobBrain *b) {
  u32 split = ff_xrandom(&b->dice, 100);
  i32 odds = ff_mob_deathblow_odds(m->hp, m->max_hp);
  return odds > 0 && ff_xrandom(&b->dice, (u32)odds) == 0 ? 3 : split < (u32)ff_mob_specs[m->spec].near_split ? 1 : 2;
}

// DoAttack (AIMonster.cpp:1259-1307, 1370-1382): methods 1 and 2 send OBJMSG_ATK1, which rolls the hit at the swing's
// start (ActionMoverMsg.cpp:685-697); the deathblow plays its item's ATK3 and never misses. The hit lands at the clip's
// hit frame, which the prepare guarantees for both (play_data.py)
static void ff_mob_attack(const FfMobCtx *x, FfMob *m, FfMobBrain *b, const FfMobSpec *spec, u32 method, v3 to) {
  FfFighter d = ff_mob_defender(x, b->target);
  b->strike_hit = method == 3 || (i32)ff_xrandom(&b->dice, 100) < ff_mob_hit_rate(spec, &d);
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type, spec->id, (CString)(method == 3 ? spec->attack3_motion : "MTI_ATK1"));
  b->striking = true, b->strike_method = method, b->strike_target = b->target, b->go_target = true;
  b->strike_tick = x->tick + (u32)(clip->hit_time * 60.0f + 0.5f);
  m->swing_seq++, m->swing_method = method;
  m->yaw = m_atan2f(to.x - m->pos.x, to.z - m->pos.z);
  b->tm_attack = x->now + FF_TOWN_RAGE_MS;
  b->tm_attack_delay = x->now + spec->reattack_ms - 1000 + ff_xrandom(&b->dice, 2000);
}

// the swing's hit frame: ATK1 reaches a live target only inside 10 m (OnAttackMelee, MoverActEvent.cpp:1503-1572,
// 1648-1657); the deathblow's OnAttackSP asks only that its target still live (:1868-1898). It takes a miss or
// ff_mob_hit with ATK1's item, or ATK3's for the deathblow; ff_town_struck delivers it this tick
static void ff_mob_strike(const FfMobCtx *x, FfMob *m, FfMobBrain *b, const FfMobSpec *spec) {
  b->striking = false;
  EcsEntity e = b->strike_target;
  const FfBody *q = ff_mob_quarry(x, e);
  if (!q || !ff_mob_can_hit(x, spec, e)) return;
  if (b->strike_method != 3 && !ff_combat_reach(q->pos, m->pos, 10.0f, ff_player_spec.radius, spec->radius)) return;
  b->landed_tick = x->tick, b->landed_on = e, b->landed_damage = 0, b->landed_flags = FF_AF_MISS;
  if (!b->strike_hit) return;
  FfFighter d = ff_mob_defender(x, e);
  b32 blow = b->strike_method == 3;
  b->landed_damage = ff_mob_hit_by(spec, blow ? spec->atk3_min : spec->atk_min, blow ? spec->atk3_max : spec->atk_max,
                                   x->rates->monster_hit, ff_mob_berserk(spec, m->hp, m->max_hp), &d, &b->dice,
                                   &b->landed_flags);
}

// one ProcessAI (AIMonster.cpp:311-572, 1561-1787, 2055-2199): the messages since the last one, then the state's move
static void ff_mob_think(const FfMobCtx *x, FfMob *m, FfMobBrain *b, FfMobEnemies *e) {
  const FfMobSpec *spec = &ff_mob_specs[m->spec];
  u32 *dice = &b->dice;
  EcsEntity hurt = b->damaged;
  b->damaged = 0;
  if (b->arrived) {
    // AIMSG_ARRIVAL: a wander rests 5000 + xRandom(1000) ms, a walk home xRandom(1000) (AIMonster.cpp:520-528)
    b->arrived = false;
    b->tm_move = x->now + (b->returning ? 0 : 5000) + ff_xrandom(dice, 1000);
  }
  if (m->act != FF_TOWN_ACT_RAGE) {
    if (b->returning) {
      if (ff_town_xz(m->pos, b->anchor) > FF_TOWN_RANGE_HOME * FF_TOWN_RANGE_HOME) {
        if (x->now - b->tm_return >= FF_TOWN_RETURN_MS) m->pos = b->anchor, b->tm_return = x->now;
        return;
      }
      // IsInRange(7): DoReturnToBegin(FALSE), whole again with no enemies at normal speed, then AIMSG_ARRIVAL stops it
      // where it stands (AIMonster.cpp:300-310, 334-338, 520-528)
      b->returning = b->has_dest = false;
      m->hp = m->max_hp, m->act = FF_TOWN_ACT_IDLE, m->speed = 1, m->moving = false;
      *e = (FfMobEnemies){0};
      b->tm_move = x->now + 5000 + ff_xrandom(dice, 1000);
    }
    if (hurt && ecs_entity_is_alive(x->world, hurt)) {
      ff_mob_rage(x, m, b, hurt);
      b->hit_at = m->pos;
      return;
    }
    // the generic scan, only for an aggressive mob: the first live avatar inside m_nAttackFirstRange (AIMonster.cpp:429-430;
    // ScanTarget, AIInterface.cpp:166-256)
    if (b->active_attack && spec->scan >= 1 && spec->scan <= 10) {
      for (u32 k = 0; k < x->avatars->count; ++k) {
        const FfBody *q = ff_mob_quarry(x, x->avatars->entity[k]);
        if (!q || v3_distancesq(q->pos, m->pos) >= (f32)(spec->scan * spec->scan)) continue;
        // ScanTarget passes over a rider for a ground mob (AIInterface.cpp:233-243)
        if (!ff_mob_can_hit(x, spec, x->avatars->entity[k])) continue;
        ff_mob_rage(x, m, b, x->avatars->entity[k]);
        return;
      }
    }
    // IsEndStop, then MoveToRandom(STATE_IDLE) (AIMonster.cpp:140-143, 174-217)
    if (x->now <= b->tm_move || b->has_dest) return;
    v3 to = m->pos;
    to.x += (f32)((i32)ff_xrandom(dice, 21) - 10);
    to.z += (f32)((i32)ff_xrandom(dice, 21) - 10);
    if (ff_town_xz(to, b->anchor) <= FF_TOWN_RANGE_MOVE * FF_TOWN_RANGE_MOVE) b->dest = to, b->has_dest = true;
    else if (ff_town_xz(m->pos, b->anchor) > FF_TOWN_RANGE_MOVE * FF_TOWN_RANGE_MOVE) ff_mob_go_home(x, m, b);
    return;
  }
  if (hurt) {
    // DAMAGE in rage: a moving mob not yet committed to its target turns on the attacker at 1 in 2, and MoveToDst's
    // SetTarget is the target this process chases; m_nRunawayHP is 0 and there is no helper AI (AIMonster.cpp:156-171,
    // 2103-2140)
    if (m->moving && !b->go_target) {
      if (ff_xrandom(dice, 2) == 0 && hurt != b->target && ecs_entity_is_alive(x->world, hurt)) {
        const FfAvatar *a = ecs_component_get(x->world, hurt, FfAvatar);
        b->target = hurt, m->target = a ? a->slot + 1 : 0, m->speed = FF_TOWN_CHASE;
      }
      b->go_target = true;
    }
    b->hit_at = m->pos;
  }
  const FfBody *quarry = ff_mob_quarry(x, b->target);
  if (!quarry) {
    // ScanTargetNext(15) looks only at the lost target's party, which this port has none of
    ff_mob_idle(x, m, b);
    return;
  }
  // A target taking off breaks a ground mob's chase, even at the same height (AIMonster.cpp:1609-1629).
  if (ff_town_safe(quarry->pos) || !ff_mob_can_hit(x, spec, b->target)) {
    ff_mob_go_home(x, m, b);
    return;
  }
  if (x->now > b->tm_attack) {
    b->tm_attack = x->now + FF_TOWN_RAGE_MS;
    if (ff_town_xz(m->pos, b->stuck_at) <= FF_TOWN_STUCK * FF_TOWN_STUCK && spec->speed * m->speed > 0) m->pos = quarry->pos;
    b->stuck_at = m->pos;
  }
  if (ff_town_xz(m->pos, b->anchor) > FF_TOWN_LEASH_BEGIN * FF_TOWN_LEASH_BEGIN ||
      ff_town_xz(m->pos, b->hit_at) > FF_TOWN_LEASH_DAMAGE * FF_TOWN_LEASH_DAMAGE) {
    ff_mob_go_home(x, m, b);
    return;
  }
  // SubAttackChance draws its method on every due process, then attacks only in reach (AIMonster.cpp:1353-1382)
  if (x->now > b->tm_attack_delay) {
    u32 method = ff_mob_method(m, b);
    if (ff_combat_reach(m->pos, quarry->pos, spec->attack_range, spec->radius, ff_player_spec.radius))
      ff_mob_attack(x, m, b, spec, method, quarry->pos);
  }
}

// one ProcessMovePattern step: fSpeed, halved for AII_MONSTER at creation (CreateObj.cpp:644-651), times the speed
// factor, toward the chased avatar until it is in reach, or toward the wander or home point until arrival; a step from
// standing is AIMSG_BEGINMOVE, which uncommits it from its target (AIMonster.cpp:2181)
static void ff_mob_step(const FfMobCtx *x, FfMob *m, FfMobBrain *b, const FfMobSpec *spec) {
  b32 was = m->moving;
  m->moving = false;
  v3 goal;
  if (m->act == FF_TOWN_ACT_RAGE) {
    const FfBody *q = ff_mob_quarry(x, b->target);
    if (!q || b->striking || ff_combat_reach(m->pos, q->pos, spec->attack_range, spec->radius, ff_player_spec.radius)) return;
    goal = q->pos;
  } else if (b->has_dest) {
    goal = b->dest;
  } else {
    return;
  }
  v3 from = m->pos;
  flyff_ground_step(&m->pos, goal, spec->speed * m->speed);
  m->moving = ff_town_xz(from, m->pos) > 0;
  if (m->moving && !was) b->go_target = false;
  if (goal.x != from.x || goal.z != from.z) m->yaw = m_atan2f(goal.x - from.x, goal.z - from.z);
  if (m->act != FF_TOWN_ACT_RAGE && (!m->moving || ff_town_xz(m->pos, goal) < 1e-6f)) b->has_dest = false, b->arrived = true;
}

// server: the avatars the mobs can see this tick
ecs_system(ff_town_census, EcsIn(FfAvatar), EcsWith(FfBody), EcsResInOut(FfTownAvatars)) {
  FfTownAvatars *v = ecs_sys_get_resource_mut(FfTownAvatars);
  for (i32 i = 0; i < it->count && v->count < FF_TOWN_PLAYERS; ++i) v->entity[v->count++] = it->entities[i];
}

// server: every mob's action step each tick and its AI each world process; a corpse is OBJSTA_DEAD for 180 steps, then
// disappears and is deleted on step 241, giving its row the slot back (ActionMoverState.cpp:540-579, Respawn.cpp:345-370)
ecs_system(ff_town_mob_ai, EcsInOut(FfMob), EcsInOut(FfMobBrain), EcsInOut(FfMobEnemies), EcsResIn(FfRates),
           EcsResIn(FfTownAvatars), EcsResIn(NetSimTime),
           ecs_deps(EcsExternIn(FfBody), EcsExternIn(FfCharacter), EcsExternIn(FfProgress), EcsExternIn(FfGear),
                    EcsExternIn(FfAvatar), EcsExternIn(FfBuffs))) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  FfMobCtx x = {.world = it->world, .rates = ecs_sys_get_resource(FfRates), .avatars = ecs_sys_get_resource(FfTownAvatars),
                .tick = tick, .now = ff_town_ms(tick)};
  for (i32 i = 0; i < it->count; i++) {
    FfMob *m = ecs_sys_get_component_mut(FfMob, i);
    FfMobBrain *b = ecs_sys_get_component_mut(FfMobBrain, i);
    const FfMobSpec *spec = &ff_mob_specs[m->spec];
    if (m->state == FF_TOWN_MOB_CORPSE || m->state == FF_TOWN_MOB_DISAPPEAR) {
      u32 steps = (u32)(tick - b->died_tick);
      if (steps >= FF_TOWN_GONE_STEPS) m->state = FF_TOWN_MOB_EMPTY;
      else if (steps >= FF_TOWN_CORPSE_STEPS) m->state = FF_TOWN_MOB_DISAPPEAR;
      continue;
    }
    if (m->state != FF_TOWN_MOB_ALIVE) continue;
    if (tick % FF_TOWN_PROCESS == 0) ff_mob_think(&x, m, b, ecs_sys_get_component_mut(FfMobEnemies, i));
    if (b->striking && (i32)(tick - b->strike_tick) >= 0) ff_mob_strike(&x, m, b, spec);
    ff_mob_step(&x, m, b, spec);
  }
}

// every effect of a character's death (DoDie, Mover.cpp:5131-5470): it stands where it fell, out of attack mode, no
// item or EXP lost, RemoveCommonBuffs takes every buff and the maxima follow (:5381-5385), and its feed names the mob
static void ff_town_died(FfAvatar *a, FfFeed *f, FfStride *t, FfCharacter *c, const FfProgress *g, const FfGear *gear,
                         FfBuffs *bs, u32 mob) {
  ff_town_stand(t);
  if (bs->count) *bs = (FfBuffs){0}, ff_town_max_hp(c, g, gear, bs);
  a->atk_cnt = 0;
  ++a->deaths;
  a->save_dirty = true;
  ff_town_feed(f, FF_FEED_DEATH, mob, 0);
}

// server: OnDamageMsgW on each avatar a hit frame reached this tick, in spawn-slot order (AttackArbiter.cpp:212-262,
// 287-291): nothing lands inside the revival guard (MoverAttack.cpp:1762, 1822); a miss changes nothing; a hit takes at
// least 1 and at most the HP left, stops a run or walk where it is (OBJMSG_STAND, AttackArbiter.cpp:220-227;
// ActionMoverMsg.cpp:108-125) and turns attack mode on (OnDamaged, :753) unless it kills (OnDied, :764)
ecs_system(ff_town_struck, EcsInOut(FfCharacter), EcsInOut(FfFeed), EcsInOut(FfAvatar), EcsInOut(FfStride),
           EcsInOut(FfBuffs), EcsInOut(FfCast), EcsIn(FfProgress), EcsIn(FfGear), EcsResIn(FfTownMobs), EcsResIn(NetSimTime), ecs_deps(EcsExternIn(FfMobBrain))) {
  const FfTownMobs *ms = ecs_sys_get_resource(FfTownMobs);
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    FfCharacter *c = ecs_sys_get_component_mut(FfCharacter, i);
    FfAvatar *a = ecs_sys_get_component_mut(FfAvatar, i);
    FfFeed *feed = ecs_sys_get_component_mut(FfFeed, i);
    FfStride *t = ecs_sys_get_component_mut(FfStride, i);
    for (u32 k = 0; k < ms->population; ++k) {
      const FfMobBrain *b = ecs_component_get(it->world, ms->entity[k], FfMobBrain);
      if (!b || b->landed_tick != tick || b->landed_on != it->entities[i]) continue;
      if (c->hp <= 0 || (i32)(tick - a->guard_until) < 0) continue;
      i32 damage = b->landed_flags & FF_AF_MISS ? 0 : MIN(MAX(b->landed_damage, 1), c->hp);
      ff_town_feed(feed, FF_FEED_STRUCK, k | (b->landed_flags & 0xffffu) << 16, damage);
      // a damage message to the casting player cancels its cast, a miss included (DPClient.cpp:1810-1818)
      ff_town_cast_cancel(ecs_sys_get_component_mut(FfCast, i));
      if (!damage) continue;
      if (t->move == FF_MOVE_FORWARD || t->move == FF_MOVE_BACK) t->move = FF_MOVE_STAND;
      // MinusHP, then EndPVP's SetPointParam(DST_HP) clamps to the maximum (AttackArbiter.cpp:212-225, 687-697;
      // Mover.cpp:5428-5434; MoverParam.cpp:899-908): HP left over a lower maximum by InitStat comes down to it
      c->hp = MIN(c->hp - damage, c->max_hp);
      a->save_dirty = true;
      if (c->hp > 0) a->atk_cnt = 1, a->battle_tick = (u32)tick;
      else ff_town_died(a, feed, t, c, ecs_sys_get_component(FfProgress, i), ecs_sys_get_component(FfGear, i),
                        ecs_sys_get_component_mut(FfBuffs, i), k);
    }
  }
}

// server: each running item cast. Death ends it (DoDie, Mover.cpp:5184-5190), and so does a move, a jump or a
// destination, which the client cancels on (ControlPlayer's fCastCancel, WndWorldControlPlayer.cpp:330-341, 421-560;
// and a cast begun on the move, DPClient.cpp:12343-12354). Otherwise CUser::Process completes it at the first process
// past m_nReadyTime and DoUseItem runs again on the same item: a wing is spent and REPLACEs the user to the world's
// revival place or the named wing's own (User.cpp:382-411; DoUseItemBlinkWing, MoverSkill.cpp:1732-1875)
ecs_system(ff_town_casts, EcsInOut(FfCast), EcsInOut(FfPurse), EcsInOut(FfBody), EcsInOut(FfStride), EcsInOut(FfFeed),
           EcsInOut(FfAvatar), EcsInOut(FfCharacter), EcsInOut(FfGear), EcsIn(FfProgress), EcsIn(FfBuffs), EcsResIn(NetSimTime)) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; ++i) {
    FfCast *c = ecs_sys_get_component_mut(FfCast, i);
    if (!c->slot) continue;
    FfPurse *u = ecs_sys_get_component_mut(FfPurse, i);
    // the cast holds its stack's object id: a stack that left the bag (sold, banked) is gone for good, even when the
    // same item later fills that slot; a stack only made smaller stays (GetAtId, User.cpp:389-398)
    if (c->slot != FF_TOWN_CAST_LOST && (u->item[c->slot - 1] != c->item || u->count[c->slot - 1] < 1)) c->slot = FF_TOWN_CAST_LOST;
    FfBody *b = ecs_sys_get_component_mut(FfBody, i);
    FfStride *t = ecs_sys_get_component_mut(FfStride, i);
    FfMotion m = ff_town_motion(b, t);
    if (ecs_sys_get_component(FfCharacter, i)->hp <= 0 || m.move != FF_MOVE_STAND || m.jump != FF_JUMP_NONE || m.has_dest) {
      ff_town_cast_cancel(c);
      continue;
    }
    if (tick % FF_TOWN_PROCESS || (i32)(tick - c->end) < 0) continue;
    FfFeed *feed = ecs_sys_get_component_mut(FfFeed, i);
    u32 slot = c->slot - 1, item = c->item;
    ff_town_cast_cancel(c);
    const FfItemProp *p = ff_item_prop(item);
    v3 to;
    if (slot >= FF_TOWN_BAG || u->item[slot] != item || u->count[slot] < 1 || !p) {
      ff_town_feed(feed, FF_FEED_REFUSED, FF_TID_BLINK_LIMIT, FF_REQ_USE);
      continue;
    }
    if (p->parts == FF_PARTS_RIDE) {
      FfGear *gear = ecs_sys_get_component_mut(FfGear, i);
      FfCharacter *ch = ecs_sys_get_component_mut(FfCharacter, i);
      if (!ff_town_can_mount(b, t, ch, gear, p) || !ff_slots_equip(ff_town_bag(u), ff_town_worn(gear), slot,
          (FfItemsWearer){.level = ch->level, .job = ch->job, .sex = ch->sex})) {
        ff_town_feed(feed, FF_FEED_REFUSED, FF_TID_CANNOT_EQUIP, FF_REQ_USE);
        continue;
      }
      ff_town_max_hp(ch, ecs_sys_get_component(FfProgress, i), gear, ecs_sys_get_component(FfBuffs, i));
      ff_town_feed(feed, FF_FEED_EQUIP, item, FF_PARTS_RIDE);
    } else {
      if (!ff_town_wing_to(p, b->pos, &to)) {
        ff_town_feed(feed, FF_FEED_REFUSED, FF_TID_BLINK_LIMIT, FF_REQ_USE);
        continue;
      }
      // dwLimitLevel1 above the level: TID_GAME_USINGNOTLEVEL and nothing spent (MoverSkill.cpp:1783-1788)
      if (p->limit_level >= 0 && ecs_sys_get_component(FfCharacter, i)->level < p->limit_level) {
        ff_town_feed(feed, FF_FEED_REFUSED, FF_TID_USINGNOTLEVEL, FF_REQ_USE);
        continue;
      }
      ff_slots_take(ff_town_bag(u), slot, 1);
      ff_town_wing_land(p, to, b, t);
      ff_town_feed(feed, FF_FEED_USED, item, -1);
    }
    ecs_sys_get_component_mut(FfAvatar, i)->save_dirty = true;
  }
}

// server: RemoveAllEnemies for each avatar that died or left, on the tick it did: its damage leaves every ledger and
// total, so it neither wins nor shares a later death, and no mob answers its last hit; RemoveEnemy clears the hit
// object of a swing in flight and the chase, and AIMSG_DSTDIE drops the target, so no later life inherits them
// (Mover.cpp:5052-5103, 5270-5284; AIMonster.cpp:2156-2172, 2344-2350; User.cpp:4072)
ecs_system(ff_town_forget, EcsInOut(FfMob), EcsInOut(FfMobEnemies), EcsInOut(FfMobBrain), ecs_deps(EcsExternIn(FfCharacter))) {
  for (i32 i = 0; i < it->count; ++i) {
    FfMob *m = ecs_sys_get_component_mut(FfMob, i);
    FfMobBrain *b = ecs_sys_get_component_mut(FfMobBrain, i);
    ff_mob_prune(it->world, ecs_sys_get_component_mut(FfMobEnemies, i));
    if (b->damaged && !ff_town_living(it->world, b->damaged)) b->damaged = 0;
    if (b->strike_target && !ff_town_living(it->world, b->strike_target)) b->strike_target = 0;
    if (b->target && !ff_town_living(it->world, b->target)) b->target = 0, m->target = 0, m->speed = 1, m->moving = false;
  }
}

// server: the deaths one at a time in the order they fell (AttackArbiter.cpp:786-814): SubExperience to every enemy in
// range by its damage share, DropItemByDied to the top damage dealer (the killer when that one has gone), the killer
// out of attack mode, then DoDie's quest kill to the killer; a later death sees the levels an earlier one gave
ecs_system(ff_town_credit, EcsResIn(FfTownFight), EcsResInOut(FfTownGround), EcsResIn(NetSimTime), EcsResInOut(FfParties),
           ecs_deps(EcsExternInOut(FfAvatar), EcsExternInOut(FfBody), EcsExternInOut(FfGear), EcsExternInOut(FfCharacter),
                    EcsExternInOut(FfProgress), EcsExternInOut(FfPurse), EcsExternInOut(FfBank), EcsExternInOut(FfQuestLog),
                    EcsExternInOut(FfFeed), EcsExternInOut(FfBuffs), EcsExternInOut(FfSkillBar), EcsExternInOut(FfParty),
                    EcsExternInOut(FfGround), EcsExternInOut(FfPartyRow))) {
  const FfTownFight *f = ecs_sys_get_resource(FfTownFight);
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  FfTownCtx x = {.world = it->world, .now = (f32)tick / 60.0f, .tick = tick, .ground = ecs_sys_get_resource_mut(FfTownGround),
                 .parties = ecs_sys_get_resource_mut(FfParties)};
  for (u32 k = 0; k < f->kill_count; k++) {
    const FfTownKill *kill = &f->kills[k];
    ff_party_kill(it->world, x.parties, kill);
    EcsEntity owner = ecs_component_get(it->world, kill->loot, FfAvatar) ? kill->loot : kill->killer;
    b32 killer_here = ecs_component_get(it->world, kill->killer, FfAvatar) != NULL;
    if (ecs_component_get(it->world, owner, FfAvatar)) {
      x.self = owner, x.p = ff_town_parts(it->world, owner);
      ff_town_die(&x, kill, true, false);
      x.p.avatar->save_dirty = true;
    }
    if (!killer_here) continue;
    x.self = kill->killer, x.p = ff_town_parts(it->world, kill->killer);
    x.p.avatar->atk_cnt = 0;
    ff_town_die(&x, kill, false, true);
    x.p.avatar->save_dirty = true;
  }
}

ecs_system(ff_town_publish, EcsInOut(FfAvatar), EcsIn(FfBody), EcsIn(FfGear), EcsIn(FfCharacter), EcsIn(FfProgress),
           EcsIn(FfPurse), EcsIn(FfBank), EcsIn(FfQuestLog), EcsIn(FfBuffs), EcsIn(FfSkillBar), EcsResInOut(FfRoster),
           EcsResIn(FfTownSide)) {
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  NetcodeServer *srv = ecs_sys_get_resource(FfTownSide)->srv;
  for (i32 i = 0; i < it->count; ++i) {
    const FfAvatar *a = ecs_sys_get_component(FfAvatar, i);
    const FfBody *b = ecs_sys_get_component(FfBody, i);
    if (srv) netcode_server_set_view(srv, a->connection, b->pos, 400.0f);
    if (a->slot >= roster->count) continue;
    FfTownSave *s = &roster->saves[a->slot];
    s->body = *b, s->pin_tick = MAX(s->pin_tick, a->pin_tick);
    if (!a->save_dirty) continue;
    s->gear = *ecs_sys_get_component(FfGear, i), s->character = *ecs_sys_get_component(FfCharacter, i);
    s->progress = *ecs_sys_get_component(FfProgress, i), s->purse = *ecs_sys_get_component(FfPurse, i);
    s->bank = *ecs_sys_get_component(FfBank, i), s->bank.open = 0, s->quests = *ecs_sys_get_component(FfQuestLog, i);
    s->buffs = *ecs_sys_get_component(FfBuffs, i), s->skill_bar = *ecs_sys_get_component(FfSkillBar, i);
    s->rng = a->rng, s->bank_pin = a->bank_pin;
    ecs_sys_get_component_mut(FfAvatar, i)->save_dirty = false;
  }
}

// the slot of a saved character by its owner, or the roster's count when there is none
static u32 ff_town_find(const FfRoster *r, u32 kind, const NetcodeIdentity *who, u64 guest) {
  for (u32 k = 0; k < r->count; ++k) {
    const FfTownSave *s = &r->saves[k];
    if (s->kind != kind) continue;
    if (kind == FF_TOWN_KEY_GUEST ? s->guest == guest
                                  : cstr_equal_len((const char *)s->player, s->player_len, (const char *)who->player.value, (u32)who->player.len))
      return k;
  }
  return r->count;
}

// a session's character: the saved one of that owner, else a new Vagrant in a free slot; 0 or why not
static u32 ff_town_bind(FfRoster *r, u32 kind, const NetcodeIdentity *who, u64 guest, u32 connection, f64 now, u32 *out) {
  u32 slot = ff_town_find(r, kind, who, guest);
  if (slot < r->count && r->saves[slot].live) return FF_TID_BUSY;
  if (slot == r->count) {
    slot = 0;
    while (slot < r->count && r->saves[slot].kind != FF_TOWN_KEY_NONE) ++slot;
    if (slot == FF_TOWN_ROSTER) return FF_TID_FULL;
    FfTownSave *s = &r->saves[slot];
    ff_town_new(s);
    s->kind = kind, s->guest = guest;
    if (kind == FF_TOWN_KEY_PLAYER) s->player_len = (u32)who->player.len, mem_cpy(s->player, who->player.value, s->player_len);
    u64 seed = 0;
    if (!os_random_bytes(&seed, sizeof seed)) seed = guest ^ fnv1a_hash_64_n((const char *)s->player, s->player_len);
    s->rng = seed | 1u;
    r->count = MAX(r->count, slot + 1);
  }
  FfTownSave *s = &r->saves[slot];
  if (s->relative) {
    for (u32 k = 0; k < 4; ++k) s->purse.cool_until[k] = (f32)(now + s->purse.cool_until[k]);
    for (u32 k = 0; k < 2; ++k) s->purse.maintain_until[k] = (f32)(now + s->purse.maintain_until[k]);
    s->relative = false;
  }
  if (s->buffs_paused) {
    for (u32 k = 0; k < s->buffs.count; ++k)
      s->buffs.start[k] = (u32)(now * 60.0 + 0.5), s->buffs.total[k] = MIN(s->buffs.total[k], FF_TOWN_BUFF_LOAD_MAX);
    s->buffs_paused = false;
  }
  s->live = true, s->connection = connection;
  *out = slot;
  return 0;
}

// m_nCount = xRandom(128) as the mover is made (Mover.cpp:232), drawn from the one xRand stream every spawn advances;
// ProcessBuff runs where (tick + phase) % 64 == 0
static u32 ff_town_buff_phase(FfTownFight *f) {
  u64 next = f->dice;
  u32 phase = ff_town_roll(&next, 128) % FF_TOWN_BUFF_CHECK;
  f->dice = (u32)next;
  return phase;
}

// the avatar a bound session plays: every component of its saved character
static EcsEntity ff_town_spawn(EcsWorld *w, NetcodeServer *srv, const FfRoster *roster, FfTownFight *fight, u32 slot,
                               u32 applied, f64 now) {
  const FfTownSave *s = &roster->saves[slot];
  EcsEntity e = ecs_entity_create(w);
  ecs_component_set(w, e, FfBody, s->body);
  ecs_component_set(w, e, FfGear, s->gear);
  ecs_component_set(w, e, FfCharacter, s->character);
  ecs_component_set(w, e, FfProgress, s->progress);
  ecs_component_set(w, e, FfPurse, s->purse);
  ecs_component_set(w, e, FfCast, {0});
  ecs_component_set(w, e, FfSkillCasting, {0});
  FfBank bank = s->bank;
  bank.open = 0, bank.locked = s->bank_pin != 0;
  ecs_component_set(w, e, FfBank, bank);
  ecs_component_set(w, e, FfQuestLog, s->quests);
  ecs_component_set(w, e, FfBuffs, s->buffs);
  ecs_component_set(w, e, FfParty, {0});
  FfSkillBar bar = {.action_point = s->skill_bar.action_point, .queue = -1};
  mem_cpy(bar.slot, s->skill_bar.slot, sizeof bar.slot);
  ecs_component_set(w, e, FfSkillBar, bar);
  ecs_component_set(w, e, FfFeed, {.ack = applied});
  ecs_component_set(w, e, FfIdentity, {.slot = slot + 1});
  FfBody body = s->body;
  FfStride stride = {0};
  FfMotion m = ff_motion_start(body.pos, body.yaw);
  ff_town_motion_keep(&body, &stride, &m);
  ecs_component_set(w, e, FfStride, stride);
  ecs_component_set(w, e, FfFlight, {0});
  ecs_component_set(w, e, FfInput, {.seq = applied});
  // a new mover's m_dwTickRecoveryStand is one interval out (Mover.cpp:421)
  ecs_component_set(w, e, FfAvatar, {.connection = s->connection, .slot = slot, .applied = applied, .rng = s->rng,
                                     .recovery_at = now + 3, .bank_pin = s->bank_pin, .pin_tick = s->pin_tick, .buff_phase = ff_town_buff_phase(fight)});
  ecs_component_set(w, e, NetGhost, {.type = NET_GHOST_ID(FfAvatarGhost), .owner = NET_OWNER(s->connection)});
  if (srv) netcode_server_set_view(srv, s->connection, s->body.pos, 400.0f);
  log_info("Flaris: connection % plays character % (level %, % Penya)", fmt_u32(s->connection), fmt_u32(slot),
           fmt_i32(s->character.level), fmt_i32(s->purse.penya));
  return e;
}

// a connection that has no character yet: it names its guest key, or hears why it cannot play
static void ff_town_session(EcsWorld *w, u32 connection, u32 refused) {
  EcsEntity e = ecs_entity_create(w);
  ecs_component_set(w, e, FfSession, {.state = refused ? FF_SESSION_REFUSED : FF_SESSION_PENDING, .refused = refused});
  ecs_component_set(w, e, FfInput, {0});
  ecs_component_set(w, e, FfAvatar, {.connection = connection});
  ecs_component_set(w, e, NetGhost, {.type = NET_GHOST_ID(FfSessionGhost), .owner = NET_OWNER(connection)});
  if (refused) log_warn("Flaris: connection % cannot play (reason %)", fmt_u32(connection), fmt_u32(refused));
}

// server: a verified player plays its character at once; anyone else first names a guest key
ecs_system(ff_town_join, EcsIn(NetConnection), EcsWith(NetConnectionJoined), EcsResInOut(FfRoster), EcsResIn(FfTownSide),
           EcsResInOut(FfTownFight), EcsResIn(NetSimTime), EcsResInOut(FfParties),
           ecs_deps(EcsExternInOut(FfPartyRow), EcsExternInOut(FfParty), EcsExternInOut(FfFeed), EcsExternIn(FfCharacter))) {
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  NetcodeServer *srv = ecs_sys_get_resource(FfTownSide)->srv;
  f64 now = (f64)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step) / 60.0;
  for (i32 i = 0; i < it->count; i++) {
    const NetConnection *c = ecs_sys_get_component(NetConnection, i);
    NetcodeIdentity who = {0};
    if (!srv || !netcode_server_identity(srv, c->id, &who) || !who.player.len) {
      ff_town_session(it->world, c->id, 0);
      continue;
    }
    u32 slot = 0, refused = ff_town_bind(roster, FF_TOWN_KEY_PLAYER, &who, 0, c->id, now, &slot);
    if (refused) ff_town_session(it->world, c->id, refused);
    else ff_party_back(it->world, ecs_sys_get_resource_mut(FfParties), slot,
                       ff_town_spawn(it->world, srv, roster, ecs_sys_get_resource_mut(FfTownFight), slot, 0, now));
  }
}

// server: a waiting session's FF_REQ_GUEST binds the character saved under that key, or a new one
ecs_system(ff_town_claim, EcsIn(FfInput), EcsIn(FfAvatar), EcsInOut(FfSession), EcsResInOut(FfRoster), EcsResIn(FfTownSide),
           EcsResInOut(FfTownFight), EcsResIn(NetSimTime), EcsResInOut(FfParties),
           ecs_deps(EcsExternInOut(FfPartyRow), EcsExternInOut(FfParty), EcsExternInOut(FfFeed), EcsExternIn(FfCharacter))) {
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  NetcodeServer *srv = ecs_sys_get_resource(FfTownSide)->srv;
  f64 now = (f64)net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step) / 60.0;
  for (i32 i = 0; i < it->count; i++) {
    const FfInput *in = ecs_sys_get_component(FfInput, i);
    FfSession *session = ecs_sys_get_component_mut(FfSession, i);
    if (session->state != FF_SESSION_PENDING || !ff_town_requested(in, 0) || in->op != FF_REQ_GUEST) continue;
    u32 connection = ecs_sys_get_component(FfAvatar, i)->connection;
    u64 guest = ff_town_valid_payload(in) ? ((u64)in->b << 32 | in->a) : 0;
    u32 slot = 0, refused = guest ? ff_town_bind(roster, FF_TOWN_KEY_GUEST, NULL, guest, connection, now, &slot) : FF_TID_KEY;
    if (refused) {
      session->state = FF_SESSION_REFUSED, session->refused = refused;
      log_warn("Flaris: connection % cannot play (reason %)", fmt_u32(connection), fmt_u32(refused));
      continue;
    }
    ff_party_back(it->world, ecs_sys_get_resource_mut(FfParties), slot,
                  ff_town_spawn(it->world, srv, roster, ecs_sys_get_resource_mut(FfTownFight), slot, in->seq, now));
    ecs_entity_destroy(it->world, it->entities[i]);
  }
}

// server: a leaving connection's character is already saved by the tick; it is written at the next frame. The
// netcode destroys the ghosts the connection owned. A character that leaves dead is saved alive at the Lodestar with
// fRate 0.8 of its HP, and MP and FP raised to 0.8 of their maxima only if lower (DestroyPlayer, User.cpp:4004-4048)
static void ff_town_logout_revive(FfTownSave *s) {
  if (s->character.hp > 0) return;
  FfFighter f = ff_town_gear_fighter(&s->character, &s->progress, &s->gear, &s->buffs);
  i32 hp, mp, fp;
  ff_combat_max_pools(&f, &hp, &mp, &fp);
  s->character.hp = (i32)(hp * 0.8f);
  s->progress.mp = MAX(s->progress.mp, (i32)(mp * 0.8f));
  s->progress.fp = MAX(s->progress.fp, (i32)(fp * 0.8f));
  s->body.pos = ff_town_revival_at(s->body.pos);
}

ecs_system(ff_town_leave, EcsIn(NetConnection), EcsWith(NetConnectionLeft), EcsResInOut(FfRoster), EcsResIn(NetSimTime),
           EcsResInOut(FfParties), ecs_deps(EcsExternInOut(FfPartyRow), EcsExternInOut(FfFeed))) {
  FfRoster *roster = ecs_sys_get_resource_mut(FfRoster);
  FfParties *ps = ecs_sys_get_resource_mut(FfParties);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    const NetConnection *c = ecs_sys_get_component(NetConnection, i);
    for (u32 k = 0; k < roster->count; ++k) {
      FfTownSave *s = &roster->saves[k];
      if (!s->live || s->connection != c->id) continue;
      ff_town_logout_revive(s);
      s->live = false, roster->due = true;
      for (u32 j = 0; j < s->buffs.count; ++j) s->buffs.total[j] = ff_town_buff_left(&s->buffs, j, tick), s->buffs.start[j] = 0;
      s->buffs_paused = true;
      ps->avatar[k] = 0;
      FfPartyRow *r = ff_party_of(it->world, ps, k + 1);
      if (r) ff_party_away(it->world, r, (u32)ff_party_index(r, k + 1), tick);
      log_info("Flaris: connection % left; character % kept (level %, % Penya)", fmt_u32(c->id), fmt_u32(k),
               fmt_i32(s->character.level), fmt_i32(s->purse.penya));
    }
  }
}

// both worlds' simulate: the server joins, spawns, moves and ticks avatars, resolves their swings and credits the
// deaths; a client predicts its own avatar's mover
static void ff_town_schedule(EcsWorld *w, b32 server) {
  if (server) {
    ecs_schedule_single(w, ff_town_leave);  // release roster slots
    ecs_schedule_single(w, ff_town_join);   // assign identities and create ghosts
    ecs_schedule_single(w, ff_town_claim);  // claim each saved character once
    ecs_schedule_single(w, ff_town_mobs);   // advance the shared spawn waves
    ecs_schedule_single(w, ff_town_ground); // expire the ground registry before pickups
    ecs_schedule_single(w, ff_town_items);  // refill the region's item rows into the freed ground
    ecs_schedule(w, ff_town_buffs);         // ProcessBuff before the mover and the swing clock (Mover.cpp:3786-3807)
  }
  ecs_schedule(w, ff_town_stride);
  if (!server) return;
  ecs_schedule(w, ff_town_arrival);
  ecs_schedule_single(w, ff_town_markers); // append reached markers in order before a request can change its target
  ecs_schedule(w, ff_town_cast_requests); // before the request system, which skips what it acknowledged
  ecs_schedule_single(w, ff_town_party);   // a request may change other members' parties, before swings, quests and loot
  ecs_schedule_single(w, ff_town_skill_casts); // a cast may heal or buff another avatar
  ecs_schedule(w, ff_town_requests);
  ecs_schedule(w, ff_town_recover);
  ecs_schedule(w, ff_town_action_points);
  ecs_schedule_single(w, ff_town_resolve); // one ordered damage ledger and dice stream
  ecs_schedule(w, ff_town_hit_points);     // the Action Points of the landed first swings
  ecs_schedule_single(w, ff_town_credit);  // create the deaths' ground entities in reward order
  ecs_schedule_single(w, ff_town_pickups); // award each ground entity to only one claimant, by this tick's parties
  ecs_schedule_single(w, ff_town_census);  // the avatar list every mob reads
  ecs_schedule(w, ff_town_mob_ai);
  ecs_schedule(w, ff_town_struck);
  ecs_schedule(w, ff_town_flight_land); // after this tick's flight collision and deaths
  ecs_schedule(w, ff_town_casts);
  ecs_schedule(w, ff_town_forget);
  ecs_schedule_single(w, ff_town_party_clock); // after every change this tick, the members' views
  ecs_schedule_single(w, ff_town_publish); // consolidate dirty avatars into the shared roster and connection views
}

// --roster <file>, else roster.bin in this user's app data for the game, else beside the process
static CString ff_town_roster_path(u32 argc, const char *const *argv, Allocator *a) {
  for (u32 i = 0; i + 1 < argc; ++i)
    if (cstr_equal((CString)argv[i], "--roster")) return str_to_cstr(str_format(a, "%", fmt_cstr((CString)argv[i + 1])), a);
  char *dir = ALLOC_ARRAY(a, char, 1024);
  u32 n = os_app_data_dir("flaris", dir, 1000);
  CString path = n ? str_to_cstr(str_format(a, "%/roster.hzt", fmt_cstr(dir)), a) : "flaris-roster.hzt";
  CString legacy = n ? str_to_cstr(str_format(a, "%/roster.bin", fmt_cstr(dir)), a) : "flaris-roster.bin";
  if (!os_file_exists(path) && !os_file_exists(ff_town_beside(path, ".bak", a)) &&
      (os_file_exists(legacy) || os_file_exists(ff_town_beside(legacy, ".bak", a)))) return legacy;
  return path;
}

// the server world's resources and its mobs: one ghost per slot of the respawn rows, empty until its row first fires
static b32 ff_town_server_init_rows(EcsWorld *w, Allocator *al, CString roster_path, const FfSpawnSpec *rows, u32 row_count) {
  u32 population = 0;
  for (u32 k = 0; k < row_count; ++k) population += (u32)MAX(0, rows[k].count);
  if (population > FF_SPAWN_POPULATION) {
    log_error("Flaris: % spawn slots, past the % a request can name", fmt_u32(population), fmt_u32(FF_SPAWN_POPULATION));
    return false;
  }
  if (!ff_coll_ready) ff_collision_init();
  ecs_resource_set(w, FfRoster, {.saves = ALLOC_ARRAY(al, FfTownSave, FF_TOWN_ROSTER), .path = roster_path});
  if (!ff_town_roster_read(ecs_resource_get_mut(w, FfRoster), al)) return false;
  ecs_resource_set(w, FfTownSide, {0});
  ecs_resource_set(w, FfTownEventNpcs, {0});
  u32 dice = 0x5eed5eedu;
  os_random_bytes(&dice, sizeof dice);
  ecs_resource_set(w, FfTownFight, {.dice = dice});
  ecs_resource_set(w, FfRates, {.monster_hit = 1, .hitpoint = 1, .aggressive = 0.2f, .respawn = 1, .rebirth = 1});
  ecs_resource_set(w, FfTownAvatars, {0});
  EcsEntity *entity = ALLOC_ARRAY(al, EcsEntity, MAX(1u, population));
  u32 slot = 0;
  for (u32 k = 0; k < row_count; k++) {
    const FfSpawnSpec *g = &rows[k];
    for (i32 j = 0; j < g->count; j++, slot++) {
      entity[slot] = ecs_entity_create(w);
      ecs_component_set(w, entity[slot], FfMob, {.pos = {g->x, g->y, g->z}, .slot = slot, .spec = (u32)g->spec,
                                                .max_hp = ff_mob_specs[g->spec].hp, .speed = 1});
      ecs_component_set(w, entity[slot], FfMobEnemies, {0});
      ecs_component_set(w, entity[slot], FfMobBrain, {.row = k});
      ecs_component_set(w, entity[slot], NetGhost, {.type = NET_GHOST_ID(FfMobGhost)});
    }
  }
  u64 seed = 0x6d6f6273ull;
  os_random_bytes(&seed, sizeof seed);
  ecs_resource_set(w, FfTownMobs, {.entity = entity, .rows = rows, .row_count = row_count, .population = population,
                                   .countdown = ALLOC_ARRAY(al, i32, MAX(1u, row_count)),
                                   .half = ALLOC_ARRAY(al, b32, MAX(1u, row_count)), .rng = seed});
  u32 items = 0, item_rows = FF_ITEMSPAWN_SPEC_COUNT;
  for (u32 k = 0; k < item_rows; ++k) items += (u32)MAX(0, ff_itemspawn_specs[k].count);
  u64 item_seed = 0x6974656dull;
  os_random_bytes(&item_seed, sizeof item_seed);
  FfTownItems ts = {.rows = ff_itemspawn_specs, .row_count = item_rows, .population = items,
                    .serial = ALLOC_ARRAY(al, u32, MAX(1u, items)), .at = ALLOC_ARRAY(al, u32, MAX(1u, items)),
                    .point = ALLOC_ARRAY(al, i32, 2 * FF_TOWN_RESPOINTS * MAX(1u, item_rows)),
                    .loaded = ALLOC_ARRAY(al, b32, MAX(1u, item_rows)), .countdown = ALLOC_ARRAY(al, i32, MAX(1u, item_rows)),
                    .half = ALLOC_ARRAY(al, b32, MAX(1u, item_rows)), .rng = item_seed};
  for (u32 k = 0; k < item_rows; ++k) {
    ts.loaded[k] = ff_town_item_points(&ts.rows[k], &ts.rng, ts.point + 2 * FF_TOWN_RESPOINTS * k);
    if (!ts.loaded[k]) log_warn("Flaris: item row % found no respawn points", fmt_u32(k));
  }
  ecs_resource_set(w, FfTownItems, ts);
  // the world server never calls srand, so rand() starts from the C library's seed of 1
  ecs_resource_set(w, FfTownGround, {.entity = dyn_arr_new_alloc(al, EcsEntity, 64), .crt = 1});
  FfParties parties = {.avatar = ALLOC_ARRAY(al, EcsEntity, FF_TOWN_ROSTER)};
  for (u32 k = 0; k < FF_PARTIES; ++k) {
    parties.entity[k] = ecs_entity_create(w);
    ecs_component_set(w, parties.entity[k], FfPartyRow, {0});
  }
  ecs_resource_set(w, FfParties, parties);
  return true;
}

static b32 ff_town_server_init(EcsWorld *w, Allocator *al, CString roster_path) {
  return ff_town_server_init_rows(w, al, roster_path, ff_spawn_specs, FF_SPAWN_SPEC_COUNT);
}

// server, main lane after the simulate stage: the roster to disk when a character left, every half minute while
// anyone plays, and again after a failed write
static void ff_town_server_frame(EcsWorld *w) {
  FfRoster *r = ecs_resource_get_mut(w, FfRoster);
  const NetSimTime *time = ecs_resource_get(w, NetSimTime);
  if (!r || !time || !r->path || r->broken) return;
  f64 now = (f64)net_sim_tick(time, 0) / 60.0;
  b32 live = false;
  for (u32 i = 0; i < r->count && !live; ++i) live = r->saves[i].live;
  if ((r->due || (live && now >= r->saved_at + FF_TOWN_ROSTER_SECONDS)) && now >= r->retry_at) ff_town_roster_write(r, now);
}

// server, main lane at exit: every character to disk, then the roster's lock is let go
static void ff_town_server_shutdown(EcsWorld *w) {
  FfRoster *r = ecs_resource_get_mut(w, FfRoster);
  const NetSimTime *time = ecs_resource_get(w, NetSimTime);
  if (!r) return;
  for (u32 i = 0; i < r->count; ++i) {
    if (r->saves[i].live) ff_town_logout_revive(&r->saves[i]);
    r->saves[i].live = false;
  }
  if (r->path && !r->broken) ff_town_roster_write(r, time ? (f64)net_sim_tick(time, 0) / 60.0 : r->saved_at);
  if (r->lock.handle) os_file_lock_release(&r->lock);
}

#endif
