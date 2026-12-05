#ifndef FLYFF_PLAY_SIM_H
#define FLYFF_PLAY_SIM_H

#include "combat.h"
#include "player_motion.h"

enum { FF_CUE_ATTACK, FF_CUE_HIT, FF_CUE_DIE, FF_CUE_LEVEL };
// a remote corpse lies through the server's OBJSTA_DEAD (CORPSE) and OBJSTA_DISAPPEAR (DISAPPEAR) until the server frees
// its slot (ActionMoverState.cpp:531-579); a local one goes EMPTY when its death clip ends
enum { FF_MOB_EMPTY, FF_MOB_IDLE, FF_MOB_CHASE, FF_MOB_RETURN, FF_MOB_CORPSE, FF_MOB_DISAPPEAR };
enum { FF_PLAY_FOLLOW = -2 };

typedef struct {
  FfModelInstance model;
  const FfMobSpec *spec;
  CString name, motion;
  v3 pos;
  i32 region, state, level, hp, max_hp;
  u32 serial;
  f32 heading, motion_at, motion_end; // motion_at: when the playing clip started on the sim clock
  b32 moving, swinging, restart;
  u32 impacts_seen; // remote: the server's hit count last animated
  u32 strikes_seen; // remote: the server's strike sequence last played
  u32 swings_seen;  // remote: the server's swing count last played
  v3 fly, fly_v;    // remote: a force death's flight off pos and its m_vDelta in metres a 16 ms step
  b32 flung;        // remote: in that flight, OBJSTA_DMG_FLY
} FfPlayMob;

typedef struct FfPlayCoin {
  struct FfPlayCoin *next;
  u64 serial;
  u32 item; // 0: Penya
  FfModelInstance model;
  v3 pos;
  i32 amount;
  f32 expires;   // the sim's clock: when it leaves the ground
  u32 drop_tick; // remote: the server tick it fell, which it outlasts by ticks
  u32 ticks;
  b32 asked; // remote: a pickup request is out for it
  u32 request; // its ticket once queued
  b32 seen;  // remote: the server still has it this frame
} FfPlayCoin;

typedef struct {
  FfPlayMob *mobs;
  FfPlayCoin *coins;
  u64 coin_serial;
  Allocator *allocator;
  u32 count;
  u32 picked[8], picked_count; // coin serials taken since the runtime last turned them into requests
  union {
    FfFighter fighter; // what the combat formulas read
    struct {
      i32 level, strength, stamina, dexterity, intelligence;
      i32 adj_str, adj_sta, adj_dex, adj_int, adj_hp_max, adj_mp_max, adj_fp_max;
      i32 weapon_min, weapon_max, armor_min, armor_max, adj_def;
      FfHand hand;
      u32 seed;
    };
  };
  i32 target, hp, mp, fp, max_hp, max_mp, max_fp, stat_points, skill_points;
  i32 attack_min, attack_max, defense;
  i64 xp, next_xp, earned_xp;
  b32 clean_hit;
  b32 assist; // the local sim's Assist training loadout: never a network character's job or hand
  // network play: the learned level of each shortcut's job skill, as the server holds it
  i32 slot_rank[FF_SKILL_SPEC_COUNT + 1];
  i32 queue_slot;   // network play: the shortcut whose next request starts the Action Slot, 0 none
  b32 bar_running;  // network play: the server runs the Action Slot, whose commands auto-attack never replaces
  i32 job, sex; // the character's, as the quest and item rules read them
  b32 remote; // the server owns the mobs, the pools and every hit: the sim only animates what it replicates
  b32 casting, cast_cancel; // remote: the server's item cast runs; a command was spent on cancelling it
  f32 server_time; // remote: the server's seconds
  u32 server_tick; // remote: the server's tick, which a replicated drop's age counts in
  u32 weapon_id, motion_seq, kills, impacts;
  v3 position;
  CString player_motion;
  f32 motion_speed, motion_end, time, recovery_at, safe_until;
  // remote: the struck reaction on its own clock beside the server's swing, and fell when this client saw the death
  // happen, so MTI_DIE1 plays from its start instead of lying at its last frame
  CString reaction;
  f32 reaction_end;
  b32 fell;
  // seeks the clip a mob's model just (re)started to a time into it; NULL leaves it at its start
  void (*pose_at)(EcsWorld *w, FfModelInstance *model, f32 seconds);
  // the swing's frame clock; chain is the held button or auto-attack the end of a basic swing reads, and combo the
  // ATK1..ATK4 in the chain (ActionMoverState.cpp:802-831)
  FfSwing swing;
  b32 chain;
  i32 combo;
  // remote: the pose's frame, which holds swing_hold steps at each melee skill hit the server swing passes
  f32 shown_frame;
  i32 swing_hold;
  // next_action is m_dwNextSkill, a shortcut slot reserved while an attack plays (-1 none), and cmd the command
  // ProcessMove runs on reaching cmd_target (SetCmd: -1 none, 0 melee, 1-2 skill slots). cmd_target is the destination
  // object m_idDest (-1 none), which outlives a spent command; dest_slot picks its arrival range
  i32 next_action, cmd, cmd_target, dest_slot; // cmd FF_PLAY_FOLLOW: follow cmd_target and stop in dest_slot's reach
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
  f32 cooldowns[FF_SKILL_SPEC_COUNT];
  void (*on_cue)(void *context, u32 mover_id, i32 cue, CString motion, u32 attacker);
  void *cue_context;
} FfPlay;

static u32 ff_play_roll(FfPlay *s, u32 bound) { return ff_fighter_roll(&s->fighter, bound); }

static f32 ff_play_xz(v3 a, v3 b) {
  f32 dx = a.x-b.x, dz = a.z-b.z;
  return dx*dx + dz*dz;
}

static b32 ff_play_reach(v3 a, v3 b, f32 range, f32 ra, f32 rb) { return ff_combat_reach(a, b, range, ra, rb); }

static b32 ff_play_targetable(const FfPlayMob *m) {
  return m->hp > 0 && m->model.count && m->state != FF_MOB_RETURN;
}

static void ff_play_emit(FfPlay *s, u32 mover, i32 cue, CString token, u32 attacker) {
  if (s->on_cue) s->on_cue(s->cue_context, mover, cue, token, attacker);
}

static i32 ff_play_stat(const FfPlay *s, i32 stat) { return ff_fighter_stat(&s->fighter, stat); }

// CMover::CalcDefenseCore (MoverAttack.cpp:573) with GetDefenseByItem(FALSE): the status window's defense
static i32 ff_play_defense(const FfPlay *s) {
  const FfJobSpec *job = ff_fighter_job(&s->fighter);
  i32 sta = ff_play_stat(s,1);
  i32 core = (i32)((2*s->level+sta/2)/2.8f-4+(sta-14)*job->defense);
  return core+(s->armor_min+(s->armor_max-s->armor_min)/2)/4+s->adj_def;
}

// a network client's currents are the server's, above the maxima until its next write included: only the maxima are its own
static void ff_play_pools(FfPlay *s, b32 refill) {
  ff_combat_max_pools(&s->fighter, &s->max_hp, &s->max_mp, &s->max_fp);
  if (s->remote) return;
  s->hp = refill ? s->max_hp : MIN(s->hp,s->max_hp);
  s->mp = refill ? s->max_mp : MIN(s->mp,s->max_mp);
  s->fp = refill ? s->max_fp : MIN(s->fp,s->max_fp);
}

// GetJobString's row (MoverParam.cpp:353-359): the job the character sheet and the parity trace name
static const FfJobSpec *ff_play_job(const FfPlay *s) { return ff_job_spec(s->job); }

// IsBaseJob (MoverParam.cpp:372-375): the Vagrant is etc.inc's one JTYPE_BASE job
static b32 ff_play_base_job(const FfPlay *s) { return s->job == (i32)ff_job_specs[0].id; }

static i32 ff_play_cap(const FfPlay *s) {
  return MIN(ff_play_base_job(s) ? 15 : 60, FF_LEVEL_SPEC_COUNT-1);
}

// the status window's attack: GetHitMinMax over the active hand (MoverAttack.cpp:424-438)
static void ff_play_attack_range(FfPlay *s) {
  i32 stat = ff_fighter_weapon_atk(&s->fighter);
  s->attack_min = 2*s->weapon_min+stat;
  s->attack_max = 2*s->weapon_max+stat;
}

// CMover::SetDestParamEquip / ResetDestParamEquip for the right hand: its ability range and the rest of its row
static void ff_play_weapon(FfPlay *s, i32 lo, i32 hi, FfHand hand) {
  s->weapon_min = lo;
  s->weapon_max = hi;
  s->hand = hand;
  ff_play_attack_range(s);
}

static void ff_play_preset(FfPlay *s, b32 assist) {
  if (s->time > 0 || (assist && FF_LEVEL_SPEC_COUNT <= 28)) return;
  s->assist = assist;
  s->job = s->fighter.job = (i32)ff_job_specs[assist != 0].id;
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
  const FfJobSpec *held = &ff_job_specs[assist != 0];
  ff_play_weapon(s, held->atk_min, held->atk_max, ff_job_hand(held));
  s->defense = ff_play_defense(s);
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






static i32 ff_play_basic(FfPlay *s, const FfMobSpec *m) { return ff_combat_basic(&s->fighter, m); }
static i32 ff_play_skill_damage(FfPlay *s, const FfSkillSpec *k, const FfMobSpec *m) {
  return ff_combat_skill_damage(&s->fighter, k, k->rank, m);
}

static f32 ff_play_attack_speed(const FfPlay *s) { return ff_combat_attack_speed(&s->fighter); }

// CModel::FrameMove adds m_fPerSlerp 0.5 times m_fAniSpeed a client frame, so the clip's seconds count 30 motion
// frames and its last key is frame m_nFrameMax-1 (Model.cpp:13-55, Bone.cpp:462, ActionMoverMsg.cpp:660-661)
static void ff_play_swing_start(FfPlay *s, const FfMotionDef *clip, f32 speed, i32 slot) {
  s->swing = ff_swing_start(clip->marks,clip->mark_count,clip->frames,clip->rate,speed,slot!=0);
  s->swing.hold = true;
}

static CString ff_play_attack_motion(const FfPlay *s) {
  const FfJobSpec *j = &ff_job_specs[s->assist != 0];
  const char *combo[4] = {j->attack_motion,j->attack2_motion,j->attack3_motion,j->attack4_motion};
  return (CString)combo[s->combo];
}

static b32 ff_play_reaches(const FfPlay *s, i32 slot, i32 target, v3 player) {
  if (slot < 0 || slot > FF_SKILL_SPEC_COUNT || target < 0 || (u32)target >= s->count) return false;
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
  if (slot < 0 || slot > FF_SKILL_SPEC_COUNT) return false;
  // past Clean Hit a skill is the server's alone: known once it says the character learned it, which its job and
  // level gated; the local sim knows its preset's Clean Hit and Burst Crack
  if ((slot >= 2 && s->remote) ? s->slot_rank[slot] < 1 : slot >= 3) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  if (k && (s->level<k->level || (!s->remote && ((slot==2 && !s->assist) || (slot==1 && s->assist))))) return false;
  if (slot==1 && !s->clean_hit && s->skill_points<1) return false;
  CString token = k ? (CString)k->motion : (CString)ff_job_specs[s->assist != 0].attack_motion;
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  return clip && clip->duration>0 && clip->hit_time>=0;
}

// SetSkillQueue and the taskbar's drop take a skill only at a learned level of 1 or more that CheckSkill passes
// (WndTaskBar.cpp:1806-1813, 1917-1924): the server's level in network play, the sim's own Clean Hit and preset else
static b32 ff_play_learned(const FfPlay *s, i32 slot) {
  if (slot < 1 || slot > FF_SKILL_SPEC_COUNT || !ff_play_known(s, slot)) return false;
  if (s->remote) return s->slot_rank[slot] >= 1;
  return slot == 1 ? s->clean_hit : slot == 2;
}

// known, with the resources and cooldown to use it now
static b32 ff_play_ready(const FfPlay *s, i32 slot) {
  if (!ff_play_known(s,slot)) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  return !k || (s->fp>=MAX(0,k->fp) && s->mp>=MAX(0,k->mp) && s->cooldowns[slot-1]<=s->time);
}

// starts the action on target; facing and contact keep that accepted target whatever is selected later
static b32 ff_play_begin(FfPlay *s, i32 slot, i32 target) {
  if (s->remote || ff_play_movement_locked(s) || target < 0 || (u32)target >= s->count || s->mobs[target].hp <= 0 ||
      !ff_play_ready(s,slot)) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  if (!k) s->combo = 0;
  CString token = k ? (CString)k->motion : ff_play_attack_motion(s);
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  if (!clip || clip->duration<=0 || clip->hit_time<0) return false;
  if (slot==1 && !s->clean_hit) return false;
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
  // an attack command while an item's cast runs only cancels the cast (IsAttackAble, Mover.cpp:6480-6489)
  if (s->casting) {
    s->cast_cancel = true;
    return;
  }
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
  // CMD_SetUseSkill cancels a running item cast and ends there, before the target is looked at (MoverMsg.cpp:182-208)
  if (s->casting) {
    s->cast_cancel = true;
    return true;
  }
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
    if (!slot && s->remote && s->request_slot < 0 && !ff_play_movement_locked(s)) {
      s->request_slot = 0;
      s->request_target = target;
      s->request_serial = s->cmd_serial;
    } else if (!slot && !s->remote) ff_play_attack(s,slot,target);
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
  m->motion_at = s->time;
  m->motion_end = s->time+(clip ? clip->duration : 0);
  m->restart = true;
}

// a mob's death as the client shows it (DoDie, ActionMoverMsg.cpp:953-965, main-server build): a force death plays
// MTI_DMGFLY and DoDamageFly(the killer's angle, 145, 0.25) throws it (ActionMover.cpp:445-452), any other falls in
// MTI_DIE1
static void ff_play_mob_death(FfPlay *s, FfPlayMob *m, b32 force, f32 angle) {
  m->fly = (v3){0};
  m->flung = force;
  if (!force) {
    ff_play_mob_motion(s, m, "MTI_DIE1");
    return;
  }
  ff_play_mob_motion(s, m, "MTI_DMGFLY");
  f32 xz = angle * (M_PI / 180.0f), y = 145.0f * (M_PI / 180.0f), level = m_sinf(y) * 0.25f;
  // native heading 0 looks down -z, the port's down +z (ff_motion_degree), so z keeps cos's sign
  m->fly_v = (v3){m_sinf(xz) * level, -m_cosf(y) * 0.25f, m_cosf(xz) * level};
}

// one 16 ms step of that flight (ActionMover.cpp:212-215, 279-330): gravity takes 0.005 a step down to -0.5, the
// external force carries it level undiminished, and once it comes down onto the ground it lies in MTI_DMGDIE
// (ActionMoverState.cpp:478-497)
static void ff_play_fling(FfPlay *s, FfPlayMob *m) {
  if (!m->flung) return;
  m->fly_v.y = m_maxf(m->fly_v.y - 0.005f, -0.5f);
  m->fly = v3_add(m->fly, m->fly_v);
  f32 ground = m->pos.y;
  flyff_world_height(m->pos.x + m->fly.x, m->pos.z + m->fly.z, &ground);
  if (m->fly_v.y > 0 || m->pos.y + m->fly.y > ground) return;
  m->fly.y = ground - m->pos.y;
  m->flung = false;
  ff_play_mob_motion(s, m, "MTI_DMGDIE");
}

// one 16 ms step of the remote pose: the server never holds a melee skill at its hit, the client does for 4 steps
// (ActionMoverState.cpp:656-658 is __CLIENT), so the pose stops there, then runs at twice the clip's rate until it
// meets the server's frame again
static void ff_play_present_swing(FfPlay *s) {
  if (!s->swing.active || !s->swing.skill) {
    s->shown_frame = s->swing.frame, s->swing_hold = 0;
    return;
  }
  if (s->swing_hold > 0) --s->swing_hold;
  else s->shown_frame = m_minf(s->shown_frame + 2 * s->swing.step, s->swing.frame);
}

static b32 ff_play_mob_dead(const FfPlayMob *m) { return m->state == FF_MOB_CORPSE || m->state == FF_MOB_DISAPPEAR; }

// remote: one mob slot as the server's newest snapshot holds it. phase is FF_MOB_IDLE, CHASE or RETURN while it lives,
// then FF_MOB_CORPSE and FF_MOB_DISAPPEAR; strike_damage is its ring of strike_ring resolved strikes
typedef struct {
  v3 pos;
  f32 heading;
  i32 phase, hp, max_hp;
  u32 serial, hits, swing_seq, swing_method, strike_seq, strike_ring;
  b32 moving, death_force;
  f32 death_angle;
  const i32 *strike_damage;
} FfPlayMobSaid;

// remote: the slot follows the server's phase and animation only draws it. A death seen happen plays ff_play_mob_death
// with its cue (OBJMSG_DIE, ActionMoverMsg.cpp:953-966); a spawn first seen dead lies at that clip's last frame, as ANILOOP_CONT
// leaves it (ActionMoverState.cpp:531-533), through both phases
static void ff_play_mob_said(FfPlay *s, FfPlayMob *m, const FfPlayMobSaid *d) {
  b32 dead = d->phase == FF_MOB_CORPSE || d->phase == FF_MOB_DISAPPEAR;
  i32 slot = (i32)(m - s->mobs);
  if (m->serial != d->serial || m->state == FF_MOB_EMPTY) {
    m->serial = d->serial, m->state = d->phase;
    m->pos = d->pos, m->heading = d->heading;
    m->hp = d->hp, m->max_hp = d->max_hp, m->impacts_seen = d->hits, m->strikes_seen = d->strike_seq;
    m->swings_seen = d->swing_seq;
    m->motion = NULL, m->restart = true, m->moving = m->swinging = m->flung = false;
    m->fly = (v3){0};
    if (dead) {
      ff_play_mob_motion(s, m, "MTI_DIE1");
      m->motion_at -= m->motion_end - s->time;
      m->motion_end = s->time;
    }
    return;
  }
  m->pos = d->pos, m->heading = d->heading, m->moving = !dead && d->moving;
  m->hp = d->hp, m->max_hp = d->max_hp;
  if (!dead) m->state = d->phase;
  // the server's newest swing: OBJMSG_ATK1 for methods 1 and 2, the deathblow's ATK3 (AIMonster.cpp:1259-1307)
  if (d->swing_seq != m->swings_seen && !dead) {
    CString token = (CString)(d->swing_method == 3 ? m->spec->attack3_motion : "MTI_ATK1");
    ff_play_mob_motion(s, m, token);
    m->swinging = m->motion != NULL;
    ff_play_emit(s, m->spec->id, FF_CUE_ATTACK, m->motion, m->spec->id);
  }
  m->swings_seen = d->swing_seq;
  // each strike the server resolved since the last snapshot, oldest first: a landed one plays the damage motion unless
  // it was the killing blow; a miss or a block to nothing plays nothing
  u32 from = d->strike_seq - m->strikes_seen > d->strike_ring ? d->strike_seq - d->strike_ring : m->strikes_seen;
  for (u32 q = from; q != d->strike_seq; ++q) {
    if (d->strike_damage[q % d->strike_ring] <= 0) continue;
    if (!dead) ff_play_mob_motion(s, m, "MTI_DMG1");
    ff_play_emit(s, m->spec->id, FF_CUE_HIT, dead ? NULL : m->motion, ff_player_spec.id);
  }
  m->strikes_seen = d->strike_seq;
  m->impacts_seen = d->hits;
  if (!dead) return;
  if (!ff_play_mob_dead(m)) {
    m->swinging = false;
    ff_play_mob_death(s, m, d->death_force, d->death_angle);
    ff_play_emit(s, m->spec->id, FF_CUE_DIE, m->motion, ff_player_spec.id);
    if (s->target == slot) s->target = -1;
  }
  m->state = d->phase;
}

// remote: the server's ghost for the slot went EMPTY or out of relevance, which is the only end of a remote corpse
static void ff_play_mob_lost(FfPlayMob *m) {
  m->state = FF_MOB_EMPTY;
  m->motion = NULL;
  m->moving = m->swinging = false;
}

// remote: a struck reaction on its own clock, which the swing the server's stride holds outranks
static void ff_play_player_hurt(FfPlay *s, CString token) {
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  s->reaction = clip ? token : NULL;
  s->reaction_end = s->time+(clip ? clip->duration : 0);
  ++s->motion_seq;
}

static void ff_play_player_reaction(FfPlay *s, CString token) {
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  s->player_motion = clip ? token : NULL;
  s->motion_speed = 1;
  s->motion_end = s->time+(clip ? clip->duration : 0);
  ++s->motion_seq;
}

// a coin still on the ground: a replicated one by the server's whole ticks since it fell, unsigned so a wrap keeps the
// server's count (ff_town_ground_expired), the sim's own by its clock
static b32 ff_play_coin_lasts(const FfPlay *s, const FfPlayCoin *c) {
  return s->remote ? s->server_tick - c->drop_tick <= c->ticks : s->time <= c->expires;
}

// a Penya pile or item exactly where the server put it and until when it keeps it: its mesh may appear later, its place
// and reach do not change
static FfPlayCoin *ff_play_place_coin(FfPlay *s, u64 serial, u32 item, i32 amount, v3 pos, f32 expires) {
  FfPlayCoin *coin=ALLOC_ARRAY(s->allocator,FfPlayCoin,1);
  *coin=(FfPlayCoin){.next=s->coins,.serial=serial,.item=item,.amount=amount,.expires=expires,.pos=pos};
  s->coins=coin;
  return coin;
}

static b32 ff_play_coin_live(const FfPlay *s, const FfPlayCoin *c) {
  return c->amount > 0 && ff_play_coin_lasts(s, c);
}

static b32 ff_play_coin_in_range(const FfPlay *s, const FfPlayCoin *c) {
  f32 radius = c->item ? ff_equipment_ground_radius(c->item) : ff_equipment_gold_radius(c->amount);
  return ff_play_reach(s->position,c->pos,0,ff_player_spec.radius,radius);
}

static b32 ff_play_take_coin(FfPlay *s, FfPlayCoin *c) {
  if (!c || c->asked || ff_play_movement_locked(s) || !ff_play_coin_live(s,c) || !ff_play_coin_in_range(s,c) ||
      s->picked_count == ARRAY_SIZE(s->picked)) return false;
  s->picked[s->picked_count++] = (u32)c->serial;
  if (s->remote) c->asked = true;
  else c->amount = 0;
  return true;
}

static b32 ff_play_pickup(FfPlay *s) {
  if (ff_play_movement_locked(s)) return false;
  FfPlayCoin *best=NULL;
  f32 dist=0;
  for (FfPlayCoin *c=s->coins;c;c=c->next) {
    if (!ff_play_coin_live(s,c) || c->asked || !ff_play_coin_in_range(s,c)) continue;
    f32 d=v3_distancesq(s->position,c->pos);
    if (!best || d<dist) { best=c; dist=d; }
  }
  return ff_play_take_coin(s,best);
}

static void ff_play_coins(FfPlay *s,EcsWorld *w,AssetSystem *assets) {
  FfPlayCoin **link=&s->coins;
  while (*link) {
    FfPlayCoin *c=*link;
    if (!ff_play_coin_lasts(s,c) || !c->amount) {
      *link=c->next;
      ff_model_release(w,assets,&c->model);
      ALLOC_FREE(s->allocator,c);
      continue;
    }
    if (ff_play_xz(s->position,c->pos)>192*192) {
      if (c->model.count) ff_model_release(w,assets,&c->model);
    } else if (!c->model.count) {
      Transform tr = {.position=c->pos,.rotation=quat_identity(),.scale=V3_ONE};
      if (c->item) ff_equipment_ground_spawn(w,assets,c->item,tr,&c->model);
      else ff_equipment_gold_spawn(w,assets,c->amount,tr,&c->model);
    }
    link=&c->next;
  }
}

static void ff_play_strike(FfPlay *s, FfPlayMob *m, const FfSkillSpec *k) {
  i32 damage = k ? ff_play_skill_damage(s,k,m->spec) : ff_play_basic(s,m->spec);
  m->state = FF_MOB_CHASE;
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
  m->moving = false;
  ff_play_mob_motion(s,m,"MTI_DIE1");
  ff_play_emit(s,m->spec->id,FF_CUE_DIE,m->motion,ff_player_spec.id);
  if (s->target>=0 && &s->mobs[s->target]==m) s->target = -1;
  ++s->kills;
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

// what a revival clears of the player's presentation; network play gets the pools and the place from the server
static void ff_play_revived(FfPlay *s) {
  s->pending_slot = s->target = -1;
  s->player_motion = s->reaction = NULL;
  s->swing.active = s->fell = false;
}

static void ff_play_revive(FfPlay *s) {
  if (s->hp>0) return;
  ff_play_revived(s);
  ff_play_attack_range(s);
  s->defense = ff_play_defense(s);
  s->position = ff_play_revival;
  s->hp = MAX(1,s->max_hp/5);
  s->mp = s->max_mp/5;
  s->fp = s->max_fp/5;
  s->safe_until = s->time+5;
  s->recovery_at = s->time+3;
}

static void ff_play_init(FfPlay *s, AssetSystem *assets) {
  *s = (FfPlay){.allocator=&assets->allocator,.count=FF_SPAWN_POPULATION,.seed=1,
                .position=ff_play_start,.recovery_at=3,.next_action=-1,.cmd=-1,.cmd_target=-1,.request_slot=-1,
                .skill_timer_at=1};
  s->mobs = ALLOC_ARRAY(&assets->allocator,FfPlayMob,s->count);
  u32 base=0;
  for (i32 k=0;k<FF_SPAWN_SPEC_COUNT;k++) {
    const FfSpawnSpec *g = &ff_spawn_specs[k];
    for (i32 j=0;j<g->count;j++,base++) {
      const FfMobSpec *spec = &ff_mob_specs[g->spec];
      s->mobs[base] = (FfPlayMob){.spec=spec,.region=k,.max_hp=spec->hp,.level=spec->level,
          .name=(CString)spec->name};
    }
  }
  ff_play_preset(s,false);
}

static void ff_play_display(FfPlay *s, FfPlayMob *m, EcsWorld *w, AssetSystem *assets) {
  if (!s->remote && m->state==FF_MOB_CORPSE && s->time>=m->motion_end) m->state=FF_MOB_EMPTY;
  b32 dead=ff_play_mob_dead(m);
  if (!dead && m->motion && s->time>=m->motion_end) m->motion=NULL, m->swinging=false;
  if (m->state==FF_MOB_EMPTY || ff_play_xz(s->position,m->pos)>192*192) {
    if (m->model.count) ff_model_release(w,assets,&m->model);
    return;
  }
  f32 size=m->spec->scale;
  Transform tr={.position=v3_add(m->pos,m->fly),.rotation=quat_rotate_y(m->heading),.scale={size,size,size}};
  if (!m->model.count) {
    if (!ff_model_spawn_binding(w,assets,ff_player_type,m->spec->id,-1,tr,&m->model)) return;
    m->restart=true;
  }
  ff_model_set_transform(w,&m->model,tr);
  CString token=m->motion ? m->motion : m->moving ? "MTI_RUN" : "MTI_STAND";
  if (ff_model_play(w,assets,&m->model,token,!m->motion,m->restart)!=1) return;
  // a corpse's model that (re)starts its death clip picks it up where the sim clock has it, its last frame at most
  if (m->restart && dead && m->motion && s->pose_at)
    s->pose_at(w,&m->model,m_minf(s->time-m->motion_at,m->motion_end-m->motion_at));
  m->restart=false;
}

static void ff_play_tick(FfPlay *s,EcsWorld *w,AssetSystem *assets,v3 player,f32 dt) {
  s->position=player;
  dt=m_clampf(dt,0,.10f);
  s->time+=dt;
  if (!s->remote) {
    ff_play_swing(s);
    if (s->player_motion && s->hp>0 && !s->swing.active && s->time>=s->motion_end) s->player_motion=NULL;
  } else ff_play_present_swing(s);
  for (u32 i=0;i<s->count;i++) {
    if (s->remote) ff_play_fling(s,&s->mobs[i]);
    ff_play_display(s,&s->mobs[i],w,assets);
  }
  ff_play_coins(s,w,assets);
  if (!s->remote && s->hp>0 && s->time>=s->recovery_at) {
    ff_combat_recovery(&s->fighter,s->max_hp,s->max_mp,s->max_fp,&s->hp,&s->mp,&s->fp);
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
