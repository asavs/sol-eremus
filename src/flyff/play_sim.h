#ifndef FLYFF_PLAY_SIM_H
#define FLYFF_PLAY_SIM_H

#include "player_motion.h"
#include "private/play.inc"

enum { FF_CUE_ATTACK, FF_CUE_HIT, FF_CUE_DIE, FF_CUE_LEVEL };
enum { FF_MOB_EMPTY, FF_MOB_IDLE, FF_MOB_CHASE, FF_MOB_RETURN, FF_MOB_CORPSE };

typedef struct {
  FfModelInstance model;
  const FfMobSpec *spec;
  CString name, motion;
  v3 pos, home, damage_anchor, destination;
  i32 region, state, level, hp, max_hp;
  u32 serial;
  f32 heading, motion_end, attack_ready, impact_at, pause_until, return_start;
  b32 aggressive, moving, pending, swinging, restart;
} FfPlayMob;

typedef struct FfPlayCoin {
  struct FfPlayCoin *next;
  u64 serial;
  FfModelInstance model;
  v3 pos;
  i32 amount;
  f32 expires;
} FfPlayCoin;

typedef struct {
  FfPlayMob *mobs;
  FfPlayCoin *coins;
  u64 coin_serial;
  Allocator *allocator;
  u32 count, seed, scatter_seed;
  i32 penya;
  i32 target, level, hp, mp, fp, max_hp, max_mp, max_fp, stat_points, skill_points;
  i32 strength, stamina, dexterity, intelligence;
  i32 attack_min, attack_max, defense;
  i64 xp, next_xp, earned_xp;
  b32 assist, clean_hit;
  u32 weapon_id, motion_seq, kills, impacts;
  v3 position;
  CString player_motion;
  f32 motion_speed, motion_end, time, recovery_at, safe_until;
  // the swing's frame clock; chain is the held button or auto-attack the end of a basic swing reads, and combo the
  // ATK1..ATK4 in the chain (ActionMoverState.cpp:802-831)
  FfSwing swing;
  b32 chain;
  i32 combo;
  // next_action is m_dwNextSkill, a shortcut slot reserved while an attack plays (-1 none), and cmd the command
  // ProcessMove runs on reaching cmd_target (SetCmd: -1 none, 0 melee, 1-2 skill slots). cmd_target is the destination
  // object m_idDest (-1 none), which outlives a spent command; dest_slot picks its arrival range
  i32 next_action, cmd, cmd_target, dest_slot;
  u32 cmd_serial;
  i32 pending_slot, pending_target;
  u32 pending_serial;
  // facing is the SetAngle(GetDegree) an accepted attack or chained ATKn made toward its target, for the mover to
  // take once (face); it is not re-aimed while the swing plays (ActionMoverMsg.cpp:645-648, 682-687)
  f32 facing;
  b32 face;
  // jumping is IsActJump as the last step left it; request_* is the skill a REQ_USESKILL request asked for, which
  // starts only when accepted (OnUseSkill, DPClient.cpp:3843-3860); skill_timer_at is m_SkillTimer's 1 s pacing
  // (Mover.cpp:509), which a key release stops (skill_timer_stop, WndWorld.cpp:7734, 7756); line_blocked is
  // IntersectObjLine between the actors at +0.5 m, given cue_context
  b32 jumping, skill_timer_stop;
  f32 skill_timer_at;
  i32 request_slot, request_target;
  u32 request_serial;
  b32 (*line_blocked)(void *context, v3 from, v3 to);
  f32 cooldowns[2], region_due[FF_SPAWN_SPEC_COUNT];
  b32 half_wave[FF_SPAWN_SPEC_COUNT];
  void (*on_cue)(void *context, u32 mover_id, i32 cue, CString motion, u32 attacker);
  void *cue_context;
} FfPlay;

static u32 ff_play_roll(FfPlay *s, u32 bound) {
  s->seed = s->seed * 1103515245u + 12345u;
  return s->seed % bound;
}

static f32 ff_play_xz(v3 a, v3 b) {
  f32 dx = a.x-b.x, dz = a.z-b.z;
  return dx*dx + dz*dz;
}

static b32 ff_play_reach(v3 a, v3 b, f32 range, f32 ra, f32 rb) {
  f32 limit = rb * .8f;
  limit += ra * .8f + (range == 0 ? 1 : range);
  return v3_distancesq(a,b) < limit*limit;
}

static b32 ff_play_targetable(const FfPlayMob *m) {
  return m->hp > 0 && m->model.count && m->state != FF_MOB_RETURN;
}

static void ff_play_emit(FfPlay *s, u32 mover, i32 cue, CString token, u32 attacker) {
  if (s->on_cue) s->on_cue(s->cue_context, mover, cue, token, attacker);
}

static void ff_play_pools(FfPlay *s, b32 refill) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  f32 l = (f32)s->level, sta = (f32)s->stamina, intel = (f32)s->intelligence;
  s->max_hp = (i32)((j->hp*l*.5f)*((l+1)*.25f)*(1+sta/50)+sta*10+80);
  s->max_mp = (i32)((2*l+8*intel)*j->mp+22+intel*j->mp);
  s->max_fp = (i32)((2*l+6*sta)*j->fp+sta*j->fp);
  s->hp = refill ? s->max_hp : MIN(s->hp,s->max_hp);
  s->mp = refill ? s->max_mp : MIN(s->mp,s->max_mp);
  s->fp = refill ? s->max_fp : MIN(s->fp,s->max_fp);
}

static i32 ff_play_cap(const FfPlay *s) {
  return MIN(s->assist ? 60 : 15, FF_LEVEL_SPEC_COUNT-1);
}

static void ff_play_preset(FfPlay *s, b32 assist) {
  if (s->time > 0 || (assist && FF_LEVEL_SPEC_COUNT <= 28)) return;
  s->assist = assist;
  s->level = assist ? 28 : 1;
  s->strength = s->dexterity = s->stamina = s->intelligence = 15;
  s->stat_points = s->skill_points = 0;
  if (assist) {
    for (i32 i=2;i<=s->level;i++) s->stat_points += ff_level_specs[i].points;
    s->strength += s->stat_points/2;
    s->stamina += s->stat_points - s->stat_points/2;
    s->stat_points = 0;
  }
  s->xp = s->earned_xp = 0;
  s->weapon_id = ff_job_specs[assist != 0].item_id;
  s->next_xp = s->level < ff_play_cap(s) ? ff_level_specs[s->level+1].xp : 0;
  s->pending_slot = s->target = -1;
  const FfJobSpec *job = ff_job_specs + (s->assist != 0);
  i32 stat = (i32)((s->strength-(s->assist ? 10 : 12))*job->weapon + s->level*(s->assist ? 1.2f : 1.1f));
  s->attack_min = 2*job->atk_min+stat;
  s->attack_max = 2*job->atk_max+stat;
  s->defense = (i32)((2*s->level+s->stamina/2)/2.8f-4+(s->stamina-14)*job->defense);
  s->player_motion = NULL;
  s->motion_speed = 1;
  s->clean_hit = false;
  ff_play_pools(s,true);
}

static b32 ff_play_allocate(FfPlay *s, i32 stat) {
  if (s->hp <= 0 || s->stat_points < 1 || stat < 0 || stat > 3) return false;
  if (stat==0) ++s->strength;
  if (stat==1) ++s->stamina;
  if (stat==2) ++s->dexterity;
  if (stat==3) ++s->intelligence;
  --s->stat_points;
  ff_play_pools(s,false);
  return true;
}

static void ff_play_gain(FfPlay *s, i64 amount) {
  if (amount <= 0 || s->level >= ff_play_cap(s)) return;
  s->earned_xp += amount;
  s->xp += amount;
  while (s->next_xp > 0 && s->xp >= s->next_xp) {
    s->xp -= s->next_xp;
    ++s->level;
    s->stat_points += ff_level_specs[s->level].points;
    s->skill_points += 2 + (s->level-1)/20;
    s->next_xp = s->level < ff_play_cap(s) ? ff_level_specs[s->level+1].xp : 0;
    if (!s->next_xp) s->xp = 0;
    ff_play_pools(s,true);
    ff_play_emit(s,ff_player_spec.id,FF_CUE_LEVEL,NULL,0);
  }
}

static i32 ff_play_final(i32 damage, i32 delta) {
  f32 factor = delta > 0 ? m_cosf(3.1415926535f * MIN(delta,15) / 32) : 1;
  return MAX(1,(i32)(damage * factor));
}

static i32 ff_play_scaled(i32 value, i32 bp) {
  return (i32)(((i64)value * bp + 5000)/10000);
}

static i32 ff_play_basic(FfPlay *s, const FfMobSpec *m, b32 npc) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  i32 la = npc ? m->level : s->level, ld = npc ? s->level : m->level;
  i32 h = npc ? m->hr : s->dexterity, e = npc ? s->dexterity/2 : m->er;
  f32 chance = npc ? (1.5f*h/(h+e))*2*(.5f*la/(la+.3f*ld))*100
                   : (1.6f*h/(h+e))*1.5f*(1.2f*la/(la+ld))*100;
  if ((i32)ff_play_roll(s,100) >= (i32)m_clampf(chance,20,96)) return 0;
  i32 stat = (i32)((s->strength-(s->assist ? 10 : 12))*j->weapon + s->level*(s->assist ? 1.2f : 1.1f));
  i32 lo = npc ? m->atk_min : 2*j->atk_min+stat, hi = npc ? m->atk_max : 2*j->atk_max+stat;
  i32 crit = npc ? m->dex/10 : (i32)((s->dexterity/10)*j->critical);
  if ((i32)ff_play_roll(s,100) < crit) {
    lo = (i32)(lo*(la<=ld ? 1.1f : npc ? 1.4f : 1.2f));
    hi = (i32)(hi*(la<=ld ? 1.4f : npc ? 1.8f : 2.f));
    ff_play_roll(s,100);
  }
  i32 bp = npc ? m->npc_atk_bp : m->pc_atk_bp;
  i32 power = ff_play_scaled(lo + (hi>lo ? (i32)ff_play_roll(s,(u32)(hi-lo)) : 0),bp);
  if (npc && la>ld) power = (i32)(power*(1+.05f*(la-ld)));
  i32 sta = npc ? s->stamina : m->sta;
  i32 core = (i32)((2*ld+sta/2)/2.8f-4+(sta-14)*(npc ? j->defense : 1))+(npc ? 0 : m->armor/4);
  i32 d = MAX(0,power-ff_play_scaled(MAX(0,core),bp));
  if (d > 0) {
    i32 roll = (i32)ff_play_roll(s,npc ? 80 : 100);
    if (roll >= (npc ? 75 : 95)) d /= 10;
    else if (roll>5 && npc) {
      f32 diff = ld/((ld+la)*15.f)+m_minf(10,(s->dexterity+m->dex+2)*(s->dexterity-m->dex)/800.f);
      if (roll < (i32)(s->dexterity/8.f*j->block+m_maxf(0,diff))) d=0;
    } else if (roll>5 && (m->er-ld)/2>roll) d /= 5;
  }
  return ff_play_final(npc ? MAX(d,power/10) : d,ld-la);
}

static i32 ff_play_skill_damage(FfPlay *s, const FfSkillSpec *k, const FfMobSpec *m) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  i32 ref = (i32)(k->refer/10.f*s->strength+k->rank*(s->strength/50.f));
  i32 lo = ((j->atk_min+5*(k->min+j->add_skill_min)+ref-20)*(16+k->rank))/13;
  i32 hi = ((j->atk_max+5*(k->max+j->add_skill_max)+ref-20)*(16+k->rank))/13;
  i32 power = lo+(i32)ff_play_roll(s,(u32)MAX(1,hi-lo+1));
  return ff_play_final(MAX(0,power-(i32)(m->armor/7.f+1)),m->level-s->level);
}

// GetAttackSpeed and GetAttackSpeedPlusValue (MoverAttack.cpp:69-85, 156-189)
static f32 ff_play_attack_speed(const FfPlay *s) {
  static const f32 plus[18] = {.08f,.16f,.24f,.32f,.40f,.48f,.56f,.64f,.72f,.80f,.88f,.96f,1.04f,1.12f,1.20f,
                               1.30f,1.38f,1.50f};
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  i32 a = (i32)(j->speed+j->weapon_speed*(4.0f*(f32)s->dexterity+(f32)s->level/8.0f)-3.0f);
  if (187.5f <= (f32)a) a = 187;
  f32 speed = 50.0f/(200.f-(f32)a)/2.0f+plus[MAX(0,MIN(17,a/10))];
  return m_clampf(speed,.1f,2);
}

// CModel::FrameMove adds m_fPerSlerp 0.5 times m_fAniSpeed a client frame, so the clip's seconds count 30 motion
// frames and its last key is frame m_nFrameMax-1 (Model.cpp:13-55, Bone.cpp:462, ActionMoverMsg.cpp:660-661)
static void ff_play_swing_start(FfPlay *s, const FfMotionDef *clip, f32 speed, i32 slot) {
  s->swing = ff_swing_start(clip->marks,clip->mark_count,clip->frames,clip->rate,speed,slot!=0);
}

static CString ff_play_attack_motion(const FfPlay *s) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  const char *combo[4] = {j->attack_motion,j->attack2_motion,j->attack3_motion,j->attack4_motion};
  return (CString)combo[s->combo];
}

static b32 ff_play_reaches(const FfPlay *s, i32 slot, i32 target, v3 player) {
  if (slot < 0 || slot > 2 || target < 0 || (u32)target >= s->count) return false;
  const FfPlayMob *m = &s->mobs[target];
  return ff_play_reach(player,m->pos,
      slot ? ff_skill_specs[slot-1].reach : ff_job_specs[s->assist != 0].reach,ff_player_spec.radius,m->spec->radius);
}

static b32 ff_play_in_range(const FfPlay *s, i32 slot, v3 player) {
  return s->target >= 0 && (u32)s->target < s->count && ff_play_targetable(&s->mobs[s->target]) &&
         ff_play_reaches(s,slot,s->target,player);
}

static b32 ff_play_movement_locked(const FfPlay *s) {
  return s->hp <= 0 || s->swing.active;
}

// the shortcut is known: level, job, a learnable Clean Hit and its clip (GetSkill, WndManager.cpp:6813)
static b32 ff_play_known(const FfPlay *s, i32 slot) {
  if (slot < 0 || slot > 2) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  if (k && (s->level<k->level || (slot==2 && !s->assist) || (slot==1 && s->assist))) return false;
  if (slot==1 && !s->clean_hit && s->skill_points<1) return false;
  CString token = k ? (CString)k->motion : (CString)ff_job_specs[s->assist != 0].attack_motion;
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  return clip && clip->duration>0 && clip->hit_time>=0;
}

// known, with the resources and cooldown to use it now
static b32 ff_play_ready(const FfPlay *s, i32 slot) {
  if (!ff_play_known(s,slot)) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  return !k || (s->fp>=MAX(0,k->fp) && s->mp>=MAX(0,k->mp) && s->cooldowns[slot-1]<=s->time);
}

// starts the action on target; facing and contact keep that accepted target whatever is selected later
static b32 ff_play_begin(FfPlay *s, i32 slot, i32 target) {
  if (ff_play_movement_locked(s) || target < 0 || (u32)target >= s->count || s->mobs[target].hp <= 0 ||
      !ff_play_ready(s,slot)) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  if (!k) s->combo = 0;
  CString token = k ? (CString)k->motion : ff_play_attack_motion(s);
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  if (slot==1 && !s->clean_hit) {
    if (s->skill_points<1) return false;
    --s->skill_points;
    s->clean_hit = true;
  }
  if (k) {
    s->fp -= MAX(0,k->fp);
    s->mp -= MAX(0,k->mp);
    s->cooldowns[slot-1] = s->time + MAX(0,k->cooldown_ms)*.001f;
  }
  s->player_motion = token;
  s->motion_speed = k ? 1 : ff_play_attack_speed(s);
  ff_play_swing_start(s,clip,s->motion_speed,slot);
  s->pending_slot = slot;
  s->pending_target = target;
  s->pending_serial = s->mobs[target].serial;
  s->facing = ff_motion_degree(s->position,s->mobs[target].pos);
  s->face = true;
  ++s->motion_seq;
  ff_play_emit(s,ff_player_spec.id,FF_CUE_ATTACK,token,ff_player_spec.id);
  return true;
}

// DoAttackMelee in reach: the basic attack starts on arrival, without a request (MoverMove.cpp:186-204)
static b32 ff_play_attack(FfPlay *s, i32 slot, i32 target) {
  return target >= 0 && (u32)target < s->count && ff_play_reaches(s,slot,target,s->position) &&
         ff_play_begin(s,slot,target);
}

// the local stand-in for OnUseSkill: the requested skill starts when its request is accepted, never on arrival
// (DPClient.cpp:3843-3860); a vanished target or a skill no longer usable starts nothing. Returns true if it started.
static b32 ff_play_accept(FfPlay *s) {
  i32 slot = s->request_slot, target = s->request_target;
  if (slot < 0) return false;
  s->request_slot = -1;
  return (u32)target < s->count && s->mobs[target].serial == s->request_serial && ff_play_begin(s,slot,target);
}

// SetDestObj and SetCmd on the selected target: the command runs when a later world update finds it in reach
// (MoverMsg.cpp:427-445)
static void ff_play_command(FfPlay *s, i32 slot) {
  if (s->target < 0 || (u32)s->target >= s->count) return;
  s->cmd = s->dest_slot = slot;
  s->cmd_target = s->target;
  s->cmd_serial = s->mobs[s->target].serial;
}

// UseSkillShortCut over CMD_SetUseSkill (WndManager.cpp:6809-6846; MoverMsg.cpp:172-182): a known skill with no focus
// or a monster in focus; an attack in progress refuses the command before anything else is checked, which reserves
// the skill as the next one, tried again after each world update (WndWorld.cpp:8503-8517), focus or not; a jump or
// death refuses it; otherwise it needs a live target and becomes the command. FP, MP and the cooldown are not checked
// here (MoverMsg.cpp:172-206): the approach and the request go ahead and acceptance denies them (MoverSkill.cpp:707-746).
// Returns false when refused.
static b32 ff_play_use(FfPlay *s, i32 slot) {
  s->next_action = -1;
  if (!ff_play_known(s,slot)) return false;
  if (s->swing.active) {
    s->next_action = slot;
    return true;
  }
  if (s->jumping || s->hp <= 0 || s->target < 0 || (u32)s->target >= s->count ||
      !ff_play_targetable(&s->mobs[s->target])) return false;
  ff_play_command(s,slot);
  return true;
}

// ProcessMove with a destination object: a vanished target drops it and stops; out of reach it is followed; in reach
// ProcessMoveArrival runs in place of any movement message (MoverMove.cpp:400-425; Mover.cpp:3792-3795). A basic attack
// starts there (l.186-204). A skill is skipped while m_SkillTimer runs (unless a key release stopped it), gives up the
// reservation when an object blocks the line between the actors 0.5 m up, and otherwise sends one request, clears the
// destination and stops (l.80-99, 168-182); with no command the destination is cleared and the mover stops
// (l.250-254). The common SetCmd(OBJACT_NONE) spends the command whatever happened (l.256-262), so a rejected skill
// keeps its destination object: the move state runs on without a TURNMOVE that step, the next update in reach stops,
// and a target that has left reach is followed without a new request.
enum { FF_ARRIVE_NONE, FF_ARRIVE_STOP, FF_ARRIVE_HOLD };
static i32 ff_play_arrive(FfPlay *s, v3 player) {
  i32 slot = s->cmd, target = s->cmd_target;
  if (target < 0) return FF_ARRIVE_NONE;
  if ((u32)target >= s->count || s->mobs[target].serial != s->cmd_serial || s->hp <= 0 ||
      !ff_play_targetable(&s->mobs[target])) {
    s->cmd = s->cmd_target = -1;
    return FF_ARRIVE_STOP;
  }
  if (!ff_play_reaches(s,s->dest_slot,target,player)) return FF_ARRIVE_NONE;
  s->position = player;
  s->cmd = -1;
  if (slot <= 0) {
    s->cmd_target = -1;
    if (!slot) ff_play_attack(s,slot,target);
    return FF_ARRIVE_STOP;
  }
  if (!s->skill_timer_stop && s->time < s->skill_timer_at) return FF_ARRIVE_HOLD;
  v3 from = {player.x, player.y + .5f, player.z}, to = s->mobs[target].pos;
  to.y += .5f;
  if (s->line_blocked && s->line_blocked(s->cue_context, from, to)) {
    s->next_action = -1;
    return FF_ARRIVE_HOLD;
  }
  if (s->request_slot < 0) {
    s->request_slot = slot;
    s->request_target = target;
    s->request_serial = s->cmd_serial;
  }
  if (!s->skill_timer_stop) s->skill_timer_at = s->time + 1;
  s->cmd_target = -1;
  return FF_ARRIVE_STOP;
}

static void ff_play_mob_motion(FfPlay *s, FfPlayMob *m, CString token) {
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,m->spec->id,token);
  m->motion = clip ? token : NULL;
  m->motion_end = s->time+(clip ? clip->duration : 0);
  m->restart = true;
}

static void ff_play_player_reaction(FfPlay *s, CString token) {
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  s->player_motion = clip ? token : NULL;
  s->motion_speed = 1;
  s->motion_end = s->time+(clip ? clip->duration : 0);
  ++s->motion_seq;
}

static f32 ff_play_drop_offset(FfPlay *s) {
  s->scatter_seed=s->scatter_seed*214013u+2531011u;
  return (f32)((s->scatter_seed>>16)&32767u)*(2.f/32767.f)-1;
}

static void ff_play_drop_gold(FfPlay *s, FfPlayMob *m, i32 delta) {
  i32 chance=delta<=1 ? 100 : delta==2 ? 80 : delta<=4 ? 60 : delta<=7 ? 30 : 10;
  if ((i32)ff_play_roll(s,100)>=chance) return;
  i32 min=m->spec->gold_min, max=m->spec->gold_max;
  i32 amount=min+(max>min ? (i32)ff_play_roll(s,(u32)(max-min)) : 0);
  amount=amount*(delta<=2 ? 100 : delta<=4 ? 80 : delta<=7 ? 65 : 50)/100;
  if (!amount) return;
  v3 pos=m->pos;
  pos.x+=ff_play_drop_offset(s);
  pos.z-=ff_play_drop_offset(s);
  if (!flyff_world_height(pos.x,pos.z,&pos.y)) return;
  FfPlayCoin *coin=ALLOC_ARRAY(s->allocator,FfPlayCoin,1);
  *coin=(FfPlayCoin){.next=s->coins,.serial=++s->coin_serial,.amount=amount,.expires=s->time+180,.pos=pos};
  s->coins=coin;
}

static b32 ff_play_coin_live(const FfPlay *s, const FfPlayCoin *c) {
  return c->model.count && c->amount > 0 && s->time <= c->expires;
}

static b32 ff_play_coin_in_range(const FfPlay *s, const FfPlayCoin *c) {
  return ff_play_reach(s->position,c->pos,0,ff_player_spec.radius,ff_equipment_gold_radius(c->amount));
}

static b32 ff_play_take_coin(FfPlay *s, FfPlayCoin *c) {
  if (!c || ff_play_movement_locked(s) || !ff_play_coin_live(s,c) ||
      !ff_play_coin_in_range(s,c) || c->amount > 2147483647-s->penya) return false;
  s->penya += c->amount;
  c->amount = 0;
  return true;
}

static b32 ff_play_pickup(FfPlay *s) {
  if (ff_play_movement_locked(s)) return false;
  FfPlayCoin *best=NULL;
  f32 dist=0;
  for (FfPlayCoin *c=s->coins;c;c=c->next) {
    if (!ff_play_coin_live(s,c) || !ff_play_coin_in_range(s,c)) continue;
    f32 d=v3_distancesq(s->position,c->pos);
    if (!best || d<dist) { best=c; dist=d; }
  }
  return ff_play_take_coin(s,best);
}

static void ff_play_coins(FfPlay *s,EcsWorld *w,AssetSystem *assets) {
  FfPlayCoin **link=&s->coins;
  while (*link) {
    FfPlayCoin *c=*link;
    if (s->time>c->expires || !c->amount) {
      *link=c->next;
      ff_model_release(w,assets,&c->model);
      ALLOC_FREE(s->allocator,c);
      continue;
    }
    if (ff_play_xz(s->position,c->pos)>192*192) {
      if (c->model.count) ff_model_release(w,assets,&c->model);
    } else if (!c->model.count) {
      ff_equipment_gold_spawn(w,assets,c->amount,(Transform){.position=c->pos,.rotation=quat_identity(),.scale=V3_ONE},&c->model);
    }
    link=&c->next;
  }
}

static void ff_play_strike(FfPlay *s, FfPlayMob *m, const FfSkillSpec *k) {
  i32 damage = k ? ff_play_skill_damage(s,k,m->spec) : ff_play_basic(s,m->spec,false);
  m->state = FF_MOB_CHASE;
  m->damage_anchor = m->pos;
  s->recovery_at = s->time+13;
  if (!damage) return;
  ++s->impacts;
  m->hp -= MIN(damage,m->hp);
  if (m->hp>0) {
    if (!m->swinging) ff_play_mob_motion(s,m,"MTI_DMG1");
    ff_play_emit(s,m->spec->id,FF_CUE_HIT,m->swinging ? NULL : m->motion,ff_player_spec.id);
    return;
  }
  ff_play_emit(s,m->spec->id,FF_CUE_HIT,NULL,ff_player_spec.id);
  m->state = FF_MOB_CORPSE;
  m->pending = m->moving = false;
  ff_play_mob_motion(s,m,"MTI_DIE1");
  ff_play_emit(s,m->spec->id,FF_CUE_DIE,m->motion,ff_player_spec.id);
  if (s->target>=0 && &s->mobs[s->target]==m) s->target = -1;
  ++s->kills;
  i32 delta = s->level-m->level;
  ff_play_drop_gold(s,m,delta);
  if (v3_distancesq(s->position,m->pos)<64*64) {
    f64 fraction = delta<=0 ? 1 : delta<=2 ? .7 : delta<=4 ? .4 : .1;
    i64 award = (i64)(m->spec->xp*fraction);
    ff_play_gain(s,MIN(award,ff_level_specs[s->level].cap));
  }
}

// true on contact: the client's OnDamageMsgC answers 1 for any valid live target whatever the server's damage roll
// turns out to be (ActionMoverDmg.cpp:54-60, 118-121), and that answer is OnAttackMelee's success
// (MoverActEvent.cpp:1542-1547, 1587, 1655-1658)
static b32 ff_play_impact(FfPlay *s) {
  i32 slot = s->pending_slot;
  // the accepted target, valid and alive, whatever is selected now or whether it is walking home
  // (ActionMoverState.cpp:1080-1088, ActionMoverDmg.cpp:54-60)
  if (slot < 0 || (u32)s->pending_target >= s->count) return false;
  FfPlayMob *target = &s->mobs[s->pending_target];
  if (target->serial!=s->pending_serial || target->hp<=0) return false;
  if (slot!=2) {
    ff_play_strike(s,target,slot ? &ff_skill_specs[slot-1] : NULL);
    return true;
  }
  const FfSkillSpec *k = &ff_skill_specs[slot-1];
  v3 anchor = target->pos;
  for (u32 i=0;i<s->count;i++) {
    FfPlayMob *m = &s->mobs[i];
    if (ff_play_targetable(m) && ff_play_reach(anchor,m->pos,k->range,target->spec->radius,m->spec->radius))
      ff_play_strike(s,m,k);
  }
  return true;
}


static b32 ff_play_contact(void *context) {
  return ff_play_impact(context);
}

// The swing for one step. When a basic swing ends while the button is held or auto-attack is on, a player of the
// required level chains ATK2 (level 2), ATK3 (8) and ATK4 (12) at the same live target on the end step itself, and
// FrameMove advances the new motion in that step (ActionMoverState.cpp:802-831, Mover.cpp:3862).
static void ff_play_swing(FfPlay *s) {
  if (s->hp<=0) s->swing.active = false;
  if (ff_swing_step(&s->swing,ff_play_contact,s)!=FF_SWING_RELEASED) return;
  b32 basic = !s->swing.skill;
  static const i32 chain_level[3] = {2, 8, 12};
  const FfPlayMob *m = &s->mobs[s->pending_target];
  // a reserved shortcut ends the chain (l.827-831); without a chain the reset state still checks the marker the
  // last advance crossed (l.953-954, 1080-1088)
  if (!basic || !s->chain || s->next_action>=0 || s->combo>=3 || s->level<chain_level[s->combo] ||
      (u32)s->pending_target>=s->count || m->serial!=s->pending_serial || m->hp<=0) {
    if (basic) ff_swing_hit(&s->swing,ff_play_contact,s);
    s->pending_slot = -1;
    s->player_motion = NULL;
    return;
  }
  s->pending_slot = -1;
  s->player_motion = NULL;
  ++s->combo;
  CString token = ff_play_attack_motion(s);
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  if (!clip || clip->duration<=0 || clip->hit_time<0) return;
  s->player_motion = token;
  s->motion_speed = ff_play_attack_speed(s);
  ff_play_swing_start(s,clip,s->motion_speed,0);
  s->pending_slot = 0;
  s->facing = ff_motion_degree(s->position,m->pos);
  s->face = true;
  ++s->motion_seq;
  ff_play_emit(s,ff_player_spec.id,FF_CUE_ATTACK,token,ff_player_spec.id);
  // the new ATKn is installed in the old end-frame branch with old/current at -1/0, and its own marker is read before
  // its first FrameMove (l.827-849, 953-954, 1080-1088; Mover.cpp:3819, 3862)
  ff_swing_hit(&s->swing,ff_play_contact,s);
  ff_swing_advance(&s->swing);
}

static void ff_play_receive(FfPlay *s, FfPlayMob *m) {
  m->pending = false;
  if (s->hp<=0 || m->hp<=0 || m->state!=FF_MOB_CHASE || s->time<s->safe_until ||
      !ff_play_reach(s->position,m->pos,10,ff_player_spec.radius,m->spec->radius)) return;
  i32 damage = ff_play_basic(s,m->spec,true);
  s->recovery_at = s->time+13;
  if (!damage) return;
  s->hp -= MIN(damage,s->hp);
  if (s->hp<=0) {
    ff_play_emit(s,ff_player_spec.id,FF_CUE_HIT,NULL,m->spec->id);
    s->pending_slot = s->target = -1;
    ff_play_player_reaction(s,"MTI_DIE1");
    ff_play_emit(s,ff_player_spec.id,FF_CUE_DIE,s->player_motion,m->spec->id);
  } else {
    if (!s->swing.active) ff_play_player_reaction(s,"MTI_DMG1");
    ff_play_emit(s,ff_player_spec.id,FF_CUE_HIT,!s->swing.active ? s->player_motion : NULL,m->spec->id);
  }
}

static void ff_play_revive(FfPlay *s) {
  if (s->hp>0) return;
  s->pending_slot = s->target = -1;
  const FfJobSpec *job = ff_job_specs + (s->assist != 0);
  i32 stat = (i32)((s->strength-(s->assist ? 10 : 12))*job->weapon + s->level*(s->assist ? 1.2f : 1.1f));
  s->attack_min = 2*job->atk_min+stat;
  s->attack_max = 2*job->atk_max+stat;
  s->defense = (i32)((2*s->level+s->stamina/2)/2.8f-4+(s->stamina-14)*job->defense);
  s->player_motion = NULL;
  s->swing.active = false;
  s->position = ff_play_revival;
  s->hp = MAX(1,s->max_hp/5);
  s->mp = s->max_mp/5;
  s->fp = s->max_fp/5;
  s->safe_until = s->time+5;
  s->recovery_at = s->time+3;
}

static void ff_play_init(FfPlay *s, AssetSystem *assets) {
  *s = (FfPlay){.allocator=&assets->allocator,.count=FF_SPAWN_POPULATION,.seed=1,.scatter_seed=1,
                .position=ff_play_start,.recovery_at=3,.next_action=-1,.cmd=-1,.cmd_target=-1,.request_slot=-1,
                .skill_timer_at=1};
  s->mobs = ALLOC_ARRAY(&assets->allocator,FfPlayMob,s->count);
  u32 base=0;
  for (i32 k=0;k<FF_SPAWN_SPEC_COUNT;k++) {
    const FfSpawnSpec *g = &ff_spawn_specs[k];
    for (i32 j=0;j<g->count;j++,base++) {
      const FfMobSpec *spec = &ff_mob_specs[g->spec];
      s->mobs[base] = (FfPlayMob){.spec=spec,.region=k,.max_hp=spec->hp,.level=spec->level,
          .name=(CString)spec->name,.aggressive=spec->level>=7 &&
          (j<(i32)(g->count*.2f) || (g->count==1 && g->attack_count==1))};
    }
  }
  ff_play_preset(s,false);
}

static void ff_play_population(FfPlay *s) {
  u32 base=0;
  for (i32 k=0;k<FF_SPAWN_SPEC_COUNT;k++) {
    const FfSpawnSpec *g = &ff_spawn_specs[k];
    if (s->time>=s->region_due[k]) {
      s->region_due[k] = s->time + 1 + (i32)(g->seconds*(50+(i32)ff_play_roll(s,100))/100);
      i32 avail = s->half_wave[k] ? g->count/2 : g->count;
      s->half_wave[k] = !s->half_wave[k];
      for (i32 j=0;j<g->count;j++) avail -= s->mobs[base+j].state!=FF_MOB_EMPTY;
      for (i32 j=0;j<g->count && avail>0;j++) {
        FfPlayMob *m = &s->mobs[base+j];
        if (m->state!=FF_MOB_EMPTY) continue;
        v3 p = {g->xmin+(i32)ff_play_roll(s,(u32)MAX(1,(i32)(g->xmax-g->xmin))),0,
                g->zmax-(i32)ff_play_roll(s,(u32)MAX(1,(i32)(g->zmax-g->zmin)))};
        if (!flyff_world_height(p.x,p.z,&p.y)) continue;
        m->state = FF_MOB_IDLE;
        m->pos = m->home = m->destination = m->damage_anchor = p;
        m->motion = NULL;
        m->restart = true;
        m->moving = m->pending = m->swinging = false;
        m->hp = m->max_hp;
        m->attack_ready = m->pause_until = s->time;
        m->heading = 0;
        ++m->serial;
        --avail;
      }
    }
    base += (u32)g->count;
  }
}

// propMover fSpeed is metres a 16 ms step, so dt seconds cover dt / FF_STEP_SECONDS steps
static void ff_play_walk(FfPlayMob *m, v3 to, f32 factor, f32 dt) {
  f32 dx=to.x-m->pos.x, dz=to.z-m->pos.z;
  m->moving = flyff_ground_step(&m->pos,to,m->spec->speed*factor*dt/FF_STEP_SECONDS);
  if (m->moving) m->heading = m_atan2f(dx,dz);
}

static void ff_play_brain(FfPlay *s,FfPlayMob *m,f32 dt) {
  if (m->state==FF_MOB_EMPTY || m->state==FF_MOB_CORPSE) return;
  m->moving = false;
  if (m->pending && s->time>=m->impact_at) ff_play_receive(s,m);
  if (m->motion && s->time>=m->motion_end) {
    m->motion=NULL;
    m->swinging=false;
  }
  if (m->state==FF_MOB_IDLE && m->aggressive && m->spec->scan>=1 && m->spec->scan<=10 && s->hp>0 &&
      v3_distancesq(s->position,m->pos)<m->spec->scan*m->spec->scan) {
    m->state=FF_MOB_CHASE;
    m->damage_anchor=m->pos;
  }
  if (m->state==FF_MOB_CHASE && (s->hp<=0 || ff_play_xz(m->pos,m->home)>150*150 ||
      ff_play_xz(m->pos,m->damage_anchor)>120*120)) {
    m->state=FF_MOB_RETURN;
    m->pending=m->swinging=false;
    m->motion=NULL;
    m->return_start=s->time;
  }
  if (m->state==FF_MOB_RETURN) {
    if (s->time-m->return_start>=20) m->pos=m->home;
    if (ff_play_xz(m->pos,m->home)<=7*7) {
      m->state=FF_MOB_IDLE;
      m->hp=m->max_hp;
      m->destination=m->damage_anchor=m->pos;
      m->pause_until=s->time+ff_play_roll(s,1000)*.001f;
    } else ff_play_walk(m,m->home,2.66f,dt);
    return;
  }
  if (m->state==FF_MOB_IDLE) {
    if (s->time<m->pause_until) return;
    if (ff_play_xz(m->pos,m->destination)<.0001f) {
      v3 to=m->pos;
      to.x+=(i32)ff_play_roll(s,21)-10;
      to.z+=(i32)ff_play_roll(s,21)-10;
      if (ff_play_xz(m->home,to)>30*30 || !flyff_world_height(to.x,to.z,&to.y)) return;
      m->destination=to;
    }
    ff_play_walk(m,m->destination,1,dt);
    if (!m->moving || ff_play_xz(m->pos,m->destination)<.0001f) {
      m->destination=m->pos;
      m->pause_until=s->time+5+ff_play_roll(s,1000)*.001f;
    }
    return;
  }
  if (m->swinging) return;
  if (!ff_play_reach(m->pos,s->position,m->spec->attack_range,m->spec->radius,ff_player_spec.radius)) {
    ff_play_walk(m,s->position,2,dt);
    return;
  }
  if (s->time<m->attack_ready) return;
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,m->spec->id,"MTI_ATK1");
  if (!clip || clip->duration<=0 || clip->hit_time<0) return;
  m->heading=m_atan2f(s->position.x-m->pos.x,s->position.z-m->pos.z);
  m->attack_ready=s->time+.001f*(m->spec->reattack_ms-1000+(i32)ff_play_roll(s,2000));
  m->pending=m->swinging=true;
  m->impact_at=s->time+clip->hit_time;
  ff_play_mob_motion(s,m,"MTI_ATK1");
  ff_play_emit(s,m->spec->id,FF_CUE_ATTACK,m->motion,m->spec->id);
}

static void ff_play_display(FfPlay *s, FfPlayMob *m, EcsWorld *w, AssetSystem *assets) {
  if (m->state==FF_MOB_CORPSE && s->time>=m->motion_end) m->state=FF_MOB_EMPTY;
  if (m->state==FF_MOB_EMPTY || ff_play_xz(s->position,m->pos)>192*192) {
    if (m->model.count) ff_model_release(w,assets,&m->model);
    return;
  }
  f32 size=m->spec->scale;
  Transform tr={.position=m->pos,.rotation=quat_rotate_y(m->heading),.scale={size,size,size}};
  if (!m->model.count && !ff_model_spawn_binding(w,assets,ff_player_type,m->spec->id,-1,tr,&m->model)) return;
  ff_model_set_transform(w,&m->model,tr);
  CString token=m->motion ? m->motion : m->moving ? "MTI_RUN" : "MTI_STAND";
  if (ff_model_play(w,assets,&m->model,token,!m->motion,m->restart)==1) m->restart=false;
}

static void ff_play_tick(FfPlay *s,EcsWorld *w,AssetSystem *assets,v3 player,f32 dt) {
  s->position=player;
  dt=m_clampf(dt,0,.10f);
  s->time+=dt;
  ff_play_population(s);
  ff_play_swing(s);
  if (s->player_motion && s->hp>0 && !s->swing.active && s->time>=s->motion_end) s->player_motion=NULL;
  for (u32 i=0;i<s->count;i++) {
    ff_play_brain(s,&s->mobs[i],dt);
    ff_play_display(s,&s->mobs[i],w,assets);
  }
  ff_play_coins(s,w,assets);
  if (s->hp>0 && s->time>=s->recovery_at) {
    const FfJobSpec *j=&ff_job_specs[s->assist!=0];
    f32 l=(f32)s->level;
    i32 h=(i32)(l/3+s->max_hp/(500*l)+s->stamina*j->hp_recovery);
    i32 m=(i32)((1.5f*l+s->max_mp/(500*l)+s->intelligence*j->mp_recovery)*.2f);
    i32 f=(i32)((2*l+s->max_fp/(500*l)+s->stamina*j->fp_recovery)*.2f);
    s->hp=MIN(s->max_hp,s->hp+(i32)(h-h*.1f));
    s->mp=MIN(s->max_mp,s->mp+(i32)(m-m*.1f));
    s->fp=MIN(s->max_fp,s->fp+(i32)(f-f*.1f));
    s->recovery_at=s->time+3;
  }
}

static void ff_play_destroy(FfPlay *s,EcsWorld *w,AssetSystem *assets) {
  for (u32 i=0;i<s->count;i++) ff_model_release(w,assets,&s->mobs[i].model);
  if (s->mobs) ALLOC_FREE(&assets->allocator,s->mobs);
  while (s->coins) {
    FfPlayCoin *c=s->coins;
    s->coins=c->next;
    ff_model_release(w,assets,&c->model);
    ALLOC_FREE(s->allocator,c);
  }
  *s=(FfPlay){0};
}

#endif
