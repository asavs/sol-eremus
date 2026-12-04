#ifndef FLYFF_COMBAT_H
#define FLYFF_COMBAT_H

// The fight formulas of MoverAttack.cpp and MoverParam.cpp over one fighter's numbers: the server and the client sim
// share them

#include "play_data.h"

typedef struct FfFighter {
  i32 level, strength, stamina, dexterity, intelligence;
  i32 adj_str, adj_sta, adj_dex, adj_int, adj_hp_max, adj_mp_max, adj_fp_max;
  i32 weapon_min, weapon_max, armor_min, armor_max, adj_def;
  b32 assist;
  u32 seed;     // xRand's g_next (xUtil.h:14-23): the caller keeps one stream advancing across swings
  b32 critical; // AF_CRITICAL: the last basic hit rolled a critical (MoverAttack.cpp:1355-1357)
  u32 flags;    // the last hit's ATTACK_INFO::dwAtkFlags (ActionMover.h:27-45)
  i32 adj_speed, adj_attack_speed, adj_block_melee, adj_hitrate; // DST_SPEED, DST_ATTACKSPEED, DST_BLOCK_MELEE, DST_ADJ_HITRATE
} FfFighter;

enum {
  FF_AF_GENERIC = 0x1, FF_AF_MISS = 0x2, FF_AF_MELEESKILL = 0x10, FF_AF_CRITICAL = 0xc0, FF_AF_BLOCKING = 0x1000,
  FF_AF_FLYING = 0x10000000,
};

// xRandom(bound) over xRand's g_next (xUtil.h:14-23, xUtil.cpp:45)
static u32 ff_xrandom(u32 *seed, u32 bound) {
  *seed = *seed * 1103515245u + 12345u;
  return *seed % bound;
}

static u32 ff_fighter_roll(FfFighter *s, u32 bound) { return ff_xrandom(&s->seed, bound); }

// CMover::GetStr/GetSta/GetDex/GetInt read base + buff parameter (MoverParam.cpp:2746); stat is FF_STAT_* order
static i32 ff_fighter_stat(const FfFighter *s, i32 stat) {
  return stat==0 ? s->strength+s->adj_str : stat==1 ? s->stamina+s->adj_sta : stat==2 ? s->dexterity+s->adj_dex : s->intelligence+s->adj_int;
}

static b32 ff_combat_reach(v3 a, v3 b, f32 range, f32 ra, f32 rb) {
  f32 limit = rb * .8f;
  limit += ra * .8f + (range == 0 ? 1 : range);
  return v3_distancesq(a,b) < limit*limit;
}

// GetMaxHitPoint / GetMaxManaPoint / GetMaxFatiguePoint; DST_HP_MAX is added after the cast (MoverParam.cpp:2788)
static void ff_combat_max_pools(const FfFighter *s, i32 *hp, i32 *mp, i32 *fp) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  f32 l = (f32)s->level, sta = (f32)ff_fighter_stat(s,1), intel = (f32)ff_fighter_stat(s,3);
  *hp = (i32)((j->hp*l*.5f)*((l+1)*.25f)*(1+sta/50)+sta*10+80)+s->adj_hp_max;
  *mp = (i32)((2*l+8*intel)*j->mp+22+intel*j->mp)+s->adj_mp_max;
  *fp = (i32)((2*l+6*sta)*j->fp+sta*j->fp)+s->adj_fp_max;
}

// the three-second recovery of HP, MP and FP while standing (CMover::ProcessRecovery)
static void ff_combat_recovery(const FfFighter *s, i32 max_hp, i32 max_mp, i32 max_fp, i32 *hp, i32 *mp, i32 *fp) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  f32 l = (f32)s->level;
  i32 h = (i32)(l/3+max_hp/(500*l)+ff_fighter_stat(s,1)*j->hp_recovery);
  i32 m = (i32)((1.5f*l+max_mp/(500*l)+ff_fighter_stat(s,3)*j->mp_recovery)*.2f);
  i32 f = (i32)((2*l+max_fp/(500*l)+ff_fighter_stat(s,1)*j->fp_recovery)*.2f);
  *hp = MIN(max_hp,*hp+(i32)(h-h*.1f));
  *mp = MIN(max_mp,*mp+(i32)(m-m*.1f));
  *fp = MIN(max_fp,*fp+(i32)(f-f*.1f));
}

static i32 ff_combat_final(i32 damage, i32 delta) {
  f32 factor = delta > 0 ? m_cosf(3.1415926535f * MIN(delta,15) / 32) : 1;
  return MAX(1,(i32)(damage * factor));
}

static i32 ff_combat_scaled(i32 value, i32 bp) {
  return (i32)(((i64)value * bp + 5000)/10000);
}

// CEventLua's attack and defense terms: GetAttackPower and GetDefensePower (EventFunc.lua:419-428, 438-447) start
// their sums at 1, so with no event running a player still gets +1 attack after the ATK multiplier (CalcATK,
// AttackArbiter.cpp:337-340) and +1 defense after the DEF multiplier (CalcDefense, MoverAttack.cpp:518-521); a monster
// gets neither
#define FF_EVENT_LUA_POWER 1

// a player's basic hit on a monster (GetAttackResult, GetHitPower, PostCalcGeneric; MoverAttack.cpp:241-281, 1348-1457)
static i32 ff_combat_basic(FfFighter *s, const FfMobSpec *m) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  i32 la = s->level, ld = m->level;
  i32 dex = ff_fighter_stat(s,2);
  f32 chance = (1.6f*dex/(dex+m->er))*1.5f*(1.2f*la/(la+ld))*100;
  s->flags = FF_AF_GENERIC;
  // GetAttackResult adds GetAdjHitRate to the truncated rate before the [MIN_HR, 96] clamp (MoverAttack.cpp:273-278)
  i32 rate = (i32)chance + s->adj_hitrate;
  if ((i32)ff_fighter_roll(s,100) >= MAX(20, MIN(96, rate))) return s->flags = FF_AF_MISS, 0;
  i32 stat = (i32)((ff_fighter_stat(s,0)-(s->assist ? 10 : 12))*j->weapon + s->level*(s->assist ? 1.2f : 1.1f));
  i32 lo = 2*s->weapon_min+stat, hi = 2*s->weapon_max+stat;
  s->critical = (i32)ff_fighter_roll(s,100) < (i32)((dex/10)*j->critical);
  if (s->critical) {
    lo = (i32)(lo*(la<=ld ? 1.1f : 1.2f));
    hi = (i32)(hi*(la<=ld ? 1.4f : 2.f));
    s->flags |= FF_AF_CRITICAL;
    // bFlyByAttack: xRandom(100) < 15 against a mob that CanFlyByAttack (MoverAttack.cpp:1385-1392)
    if ((i32)ff_fighter_roll(s,100) < 15) s->flags |= FF_AF_FLYING;
  }
  i32 power = ff_combat_scaled(lo + (hi>lo ? (i32)ff_fighter_roll(s,(u32)(hi-lo)) : 0),m->pc_atk_bp) + FF_EVENT_LUA_POWER;
  i32 core = (i32)((2*ld+m->sta/2)/2.8f-4+(m->sta-14))+m->armor/4;
  i32 d = MAX(0,power-ff_combat_scaled(MAX(0,core),m->pc_atk_bp));
  if (d > 0) {
    i32 roll = (i32)ff_fighter_roll(s,100);
    // GetBlockFactor below 1 marks AF_BLOCKING (PostCalcGeneric, MoverAttack.cpp:1428-1436)
    if (roll >= 95) d /= 10, s->flags |= FF_AF_BLOCKING;
    else if (roll>5 && (m->er-ld)/2>roll) d /= 5, s->flags |= FF_AF_BLOCKING;
  }
  // no damage takes the critical and flying flags back (:1451-1455)
  if (!d) s->flags &= ~(u32)(FF_AF_CRITICAL | FF_AF_FLYING);
  return ff_combat_final(d,ld-la);
}

// CMover::GetAttackResult for a monster on a player (MoverAttack.cpp:241-281): it hits when xRandom(100) is under this
static i32 ff_mob_hit_rate(const FfMobSpec *m, const FfFighter *d) {
  i32 la = m->level, ld = d->level, parry = ff_fighter_stat(d,2)/2;
  f32 chance = (1.5f*m->hr/(m->hr+parry))*2*(.5f*la/(la+.3f*ld))*100;
  return (i32)m_clampf((f32)(i32)chance,20,96);
}

// One monster hit on a player at its hit frame: GetHitPower (MoverAttack.cpp:1348-1417), CalcDefense with the event
// script's +1 (514-522) and PostCalcGeneric with the NPC floor (1419-1457). lo and hi are GetHitMinMax of the swing's
// attack item, rate GetATKMultiplier. dice are raw xRand values taken in v15 order (critical, the fly-by a critical
// draws, attack, defense item, block); *used says how many it read, so the caller's stream advances by exactly those
static i32 ff_mob_hit(const FfMobSpec *m, i32 lo, i32 hi, f32 rate, const FfFighter *d, const u32 *dice, u32 *used,
                      u32 *flags) {
  const FfJobSpec *j = &ff_job_specs[d->assist != 0];
  i32 la = m->level, ld = d->level, dex = ff_fighter_stat(d,2), sta = ff_fighter_stat(d,1);
  u32 n = 0;
  *flags = FF_AF_GENERIC;
  if ((i32)(dice[n++] % 100) < m->dex/10) {
    lo = (i32)(lo*(la<=ld ? 1.1f : 1.4f));
    hi = (i32)(hi*(la<=ld ? 1.4f : 1.8f));
    *flags |= FF_AF_CRITICAL;
    ++n; // bFlyByAttack is drawn and ignored against a player (MoverAttack.cpp:1385-1392)
  }
  i32 power = (i32)(ff_combat_scaled(lo + (hi>lo ? (i32)(dice[n++] % (u32)(hi-lo)) : 0),m->npc_atk_bp)*rate);
  if (la>ld) power = (i32)(power*(1+.05f*(la-ld)));
  i32 core = (i32)((2*ld+sta/2)/2.8f-4+(sta-14)*j->defense);
  i32 item = d->armor_min+(d->armor_max>d->armor_min ? (i32)(dice[n++] % (u32)(d->armor_max-d->armor_min)) : 0);
  i32 dmg = MAX(0,power-ff_combat_scaled(MAX(0,core)+item/4+d->adj_def+FF_EVENT_LUA_POWER,m->pc_def_bp));
  if (dmg > 0) {
    i32 roll = (i32)(dice[n++] % 80);
    if (roll >= 75) dmg = (i32)(dmg*.1f), *flags |= FF_AF_BLOCKING;
    else if (roll > 5) {
      f32 diff = ld/((ld+la)*15.f)+m_minf(10,(dex+m->dex+2)*(dex-m->dex)/800.f);
      if (roll < (i32)(dex/8.f*j->block+m_maxf(0,diff))) dmg = 0, *flags |= FF_AF_BLOCKING;
    }
  }
  dmg = MAX(dmg,(i32)(power*.1f));
  if (!dmg) *flags &= ~(u32)(FF_AF_CRITICAL | FF_AF_FLYING);
  *used = n;
  return ff_combat_final(dmg,ld-la);
}

// AddSkillProp at the learned level (MoverAttack.cpp:1474): that level's ability range and costs, the level as rank
static FfSkillSpec ff_combat_skill_at(const FfSkillSpec *k, i32 level) {
  FfSkillSpec r = *k;
  for (i32 i = 0; i < FF_SKILLRANK_SPEC_COUNT; ++i) {
    const FfSkillRankSpec *n = &ff_skillrank_specs[i];
    if (n->skill == k->id && n->rank == level) r.rank = n->rank, r.min = n->min, r.max = n->max, r.fp = n->fp, r.mp = n->mp;
  }
  return r;
}

// GetMeleeSkillPower (MoverAttack.cpp:1459-1538) at the learned level
static i32 ff_combat_skill_damage(FfFighter *s, const FfSkillSpec *skill, i32 level, const FfMobSpec *m) {
  FfSkillSpec at_level = ff_combat_skill_at(skill, level);
  const FfSkillSpec *k = &at_level;
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  i32 str = ff_fighter_stat(s,0);
  i32 ref = (i32)(k->refer/10.f*str+k->rank*(str/50.f));
  i32 lo = ((s->weapon_min+5*(k->min+j->add_skill_min)+ref-20)*(16+k->rank))/13;
  i32 hi = ((s->weapon_max+5*(k->max+j->add_skill_max)+ref-20)*(16+k->rank))/13;
  i32 power = lo+(i32)ff_fighter_roll(s,(u32)MAX(1,hi-lo+1))+FF_EVENT_LUA_POWER;
  s->flags = FF_AF_MELEESKILL;
  return ff_combat_final(MAX(0,power-(i32)(m->armor/7.f+1)),m->level-s->level);
}

// GetAttackSpeed and GetAttackSpeedPlusValue (MoverAttack.cpp:69-85, 156-189)
static f32 ff_combat_attack_speed(const FfFighter *s) {
  static const f32 plus[18] = {.08f,.16f,.24f,.32f,.40f,.48f,.56f,.64f,.72f,.80f,.88f,.96f,1.04f,1.12f,1.20f,
                               1.30f,1.38f,1.50f};
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  i32 a = (i32)(j->speed+j->weapon_speed*(4.0f*(f32)ff_fighter_stat(s,2)+(f32)s->level/8.0f)-3.0f);
  if (187.5f <= (f32)a) a = 187;
  f32 speed = 50.0f/(200.f-(f32)a)/2.0f+plus[MAX(0,MIN(17,a/10))];
  speed += (f32)s->adj_attack_speed/1000.0f;
  return m_clampf(speed,.1f,2);
}

#endif
