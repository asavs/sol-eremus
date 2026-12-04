#ifndef FLYFF_BUFFS_H
#define FLYFF_BUFFS_H

// NPC buffs: CDPSrvr::OnNPCBuff casts the clicked NPC's SetBuffSkill rows (character.inc) on the player, and
// CBuffMgr keeps, refreshes and expires the buffs. Only the stat and max-pool parameters are applied. This is the solo
// session's table; network play's buffs are the server's FfBuffs (town.h).

#include "private/build.inc"

enum { FF_BUFF_MAX = 16, FF_BUFF_RANGE_SQ = 1024 };

typedef struct {
  const FfNpcBuff *spec;
  i32 level;
  u32 total_ms;
  f64 inst_ms;
} FfBuff;

typedef struct {
  FfBuff items[FF_BUFF_MAX];
  i32 count;
  f64 now_ms;
} FfPlayBuffs;

// CMover::SetDestParam / ResetDestParam for the parameters the session models (MoverParam.cpp:2746 GetParam)
static void ff_buff_params(FfPlay *p, const FfNpcBuff *b, i32 sign) {
  for (i32 i = 0; i < 2; ++i) {
    i32 v = sign * b->adj[i];
    switch (b->dst[i]) {
      case FF_BDST_STR: p->adj_str += v; break;
      case FF_BDST_STA: p->adj_sta += v; break;
      case FF_BDST_DEX: p->adj_dex += v; break;
      case FF_BDST_INT: p->adj_int += v; break;
      case FF_BDST_HP_MAX: p->adj_hp_max += v; break;
      case FF_BDST_MP_MAX: p->adj_mp_max += v; break;
      case FF_BDST_FP_MAX: p->adj_fp_max += v; break;
      default: break;
    }
  }
}

// IBuff::GetRemain (buff.cpp:61)
static u32 ff_buff_remain(const FfPlayBuffs *bs, const FfBuff *b) {
  f64 elapsed = bs->now_ms - b->inst_ms;
  return elapsed >= (f64)b->total_ms ? 0 : b->total_ms - (u32)elapsed;
}

static void ff_buff_remove(FfPlayBuffs *bs, FfPlay *p, i32 i) {
  ff_buff_params(p, bs->items[i].spec, -1);
  log_info("Flaris: buff % removed", fmt_cstr(bs->items[i].spec->symbol));
  for (i32 j = i; j + 1 < bs->count; ++j) bs->items[j] = bs->items[j + 1];
  --bs->count;
  ff_play_pools(p, false);
}

// CBuffMgr::AddBuff with Overwrite (buff.cpp:659,720): the same level adds time (IBuff::AddTotal keeps the
// larger of the new total and what remains, then restarts the clock), a higher level replaces, a lower one is ignored
static b32 ff_buffs_add(FfPlayBuffs *bs, FfPlay *p, const FfNpcBuff *spec, i32 level, u32 total_ms) {
  for (i32 i = 0; i < bs->count; ++i) {
    FfBuff *old = &bs->items[i];
    if (old->spec->id != spec->id) continue;
    if (old->level > level) return false;
    if (old->level == level) {
      old->total_ms = MAX(total_ms, ff_buff_remain(bs, old));
      old->inst_ms = bs->now_ms;
      return false;
    }
    ff_buff_remove(bs, p, i);
    break;
  }
  if (bs->count >= FF_BUFF_MAX) return false;
  bs->items[bs->count++] = (FfBuff){spec, level, total_ms, bs->now_ms};
  ff_buff_params(p, spec, 1);
  ff_play_pools(p, false);
  return true;
}

static b32 ff_buff_has(const FfPlayBuffs *bs, u32 skill) {
  for (i32 i = 0; i < bs->count; ++i)
    if (bs->items[i].spec->id == skill) return true;
  return false;
}

static b32 ff_buff_owner(const char *a, const char *b) {
  while (*a && *a == *b) ++a, ++b;
  return *a == *b;
}

// ---------- server half ----------

// CDPSrvr::OnNPCBuff (DPSrvr.cpp:11117); the distance test is CNpcChecker::IsCloseNpc (npchecker.cpp:56,
// MAX_LEN_MOVER_MENU 1024 squared units). The cast overrides dwSkillTime with the NPC's time and clears the
// skill's RT_TIME refer target, so the duration is exactly SetBuffSkill's.
static i32 ff_buffs_npc(FfPlayBuffs *bs, FfPlay *p, const char *key, v3 npc, v3 player) {
  if (v3_distancesq(npc, player) >= (f32)FF_BUFF_RANGE_SQ) {
    log_info("Flaris: npc buff refused, % m from the NPC", fmt_i32((i32)m_sqrtf(v3_distancesq(npc, player))));
    return 0;
  }
  i32 cast = 0;
  for (i32 i = 0; i < FF_NPC_BUFF_COUNT; ++i) {
    const FfNpcBuff *b = &ff_npc_buffs[i];
    if (!ff_buff_owner(b->owner, key)) continue;
    if (p->level < b->min_level || p->level > b->max_level) {
      log_info("Flaris: npc buff % needs level %-% (TID_GAME_NPCBUFF_LEVELLIMIT)", fmt_cstr(b->symbol),
               fmt_i32(b->min_level), fmt_i32(b->max_level));
      continue;
    }
    if (b->level < b->expert_lv || b->level > b->expert_max) continue;
    if (b->blocked_by && ff_buff_has(bs, b->blocked_by)) {
      log_info("Flaris: npc buff % skipped, a stronger buff is active (TID_GAME_NPCBUFF_FAILED)", fmt_cstr(b->symbol));
      continue;
    }
    ff_buffs_add(bs, p, b, b->level, b->time_ms);
    ++cast;
  }
  log_info("Flaris: npc buff % cast % buffs, % active", fmt_cstr(key), fmt_i32(cast), fmt_i32(bs->count));
  return cast;
}

// CBuffMgr::Process / IBuff::Expire (buff.cpp:167): a buff whose time is over is removed and its parameters reset
static void ff_buffs_tick(FfPlayBuffs *bs, FfPlay *p, f32 dt) {
  bs->now_ms += (f64)dt * 1000.0;
  for (i32 i = bs->count - 1; i >= 0; --i)
    if (bs->now_ms - bs->items[i].inst_ms >= (f64)bs->items[i].total_ms) ff_buff_remove(bs, p, i);
}

#endif
