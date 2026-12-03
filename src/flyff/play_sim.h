#ifndef FLYFF_PLAY_SIM_H
#define FLYFF_PLAY_SIM_H

#include "combat.h"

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
  u32 impacts_seen; // remote: the server's hit count last animated
} FfPlayMob;

typedef struct FfPlayCoin {
  struct FfPlayCoin *next;
  u64 serial;
  u32 item; // 0: Penya
  FfModelInstance model;
  v3 pos;
  i32 amount;
  f32 expires;
  b32 asked; // remote: a pickup request is out for it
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
      b32 assist;
      u32 seed;
    };
  };
  i32 target, hp, mp, fp, max_hp, max_mp, max_fp, stat_points, skill_points;
  i32 attack_min, attack_max, defense;
  i64 xp, next_xp, earned_xp;
  b32 clean_hit;
  i32 job, sex; // the character's, as the quest and item rules read them
  b32 remote; // the server owns the mobs, the pools and every hit: the sim only animates what it replicates
  f32 server_time; // remote: the server's seconds, which a replicated drop's expiry counts in
  void (*on_strike)(void *context, i32 mob, u32 serial, i32 slot);
  u32 weapon_id, motion_seq, kills, impacts;
  v3 position;
  CString player_motion;
  f32 motion_speed, motion_end, attack_ready, impact_at, time, recovery_at, safe_until;
  i32 pending_slot, pending_target;
  u32 pending_serial;
  f32 cooldowns[2], region_due[FF_SPAWN_SPEC_COUNT];
  b32 half_wave[FF_SPAWN_SPEC_COUNT];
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
  const FfJobSpec *job = ff_job_specs + (s->assist != 0);
  i32 sta = ff_play_stat(s,1);
  i32 core = (i32)((2*s->level+sta/2)/2.8f-4+(sta-14)*job->defense);
  return core+(s->armor_min+(s->armor_max-s->armor_min)/2)/4+s->adj_def;
}

static void ff_play_pools(FfPlay *s, b32 refill) {
  ff_combat_max_pools(&s->fighter, &s->max_hp, &s->max_mp, &s->max_fp);
  s->hp = refill ? s->max_hp : MIN(s->hp,s->max_hp);
  s->mp = refill ? s->max_mp : MIN(s->mp,s->max_mp);
  s->fp = refill ? s->max_fp : MIN(s->fp,s->max_fp);
}

static i32 ff_play_cap(const FfPlay *s) {
  return MIN(s->assist ? 60 : 15, FF_LEVEL_SPEC_COUNT-1);
}

// CMover::SetDestParamEquip / ResetDestParamEquip for the right hand: a bare hand has no weapon ability
static void ff_play_weapon(FfPlay *s, i32 lo, i32 hi) {
  const FfJobSpec *job = ff_job_specs + (s->assist != 0);
  i32 stat = (i32)((ff_play_stat(s,0)-(s->assist ? 10 : 12))*job->weapon + s->level*(s->assist ? 1.2f : 1.1f));
  s->weapon_min = lo;
  s->weapon_max = hi;
  s->attack_min = 2*lo+stat;
  s->attack_max = 2*hi+stat;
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
  s->weapon_min = ff_job_specs[assist != 0].atk_min;
  s->weapon_max = ff_job_specs[assist != 0].atk_max;
  s->next_xp = s->level < ff_play_cap(s) ? ff_level_specs[s->level+1].xp : 0;
  s->pending_slot = s->target = -1;
  ff_play_weapon(s, s->weapon_min, s->weapon_max);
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






static i32 ff_play_basic(FfPlay *s, const FfMobSpec *m, b32 npc) { return ff_combat_basic(&s->fighter, m, npc); }
static i32 ff_play_skill_damage(FfPlay *s, const FfSkillSpec *k, const FfMobSpec *m) {
  return ff_combat_skill_damage(&s->fighter, k, k->rank, m);
}
static f32 ff_play_attack_speed(const FfPlay *s) { return ff_combat_attack_speed(&s->fighter); }

static b32 ff_play_in_range(const FfPlay *s, i32 slot, v3 player) {
  if (slot < 0 || slot > 2 || s->target < 0 || (u32)s->target >= s->count) return false;
  const FfPlayMob *m = &s->mobs[s->target];
  return ff_play_targetable(m) && ff_play_reach(player,m->pos,
      slot ? ff_skill_specs[slot-1].reach : ff_job_specs[s->assist != 0].reach,ff_player_spec.radius,m->spec->radius);
}

static b32 ff_play_movement_locked(const FfPlay *s) {
  return s->hp <= 0 || s->attack_ready > s->time;
}

static b32 ff_play_action(FfPlay *s, i32 slot) {
  if (ff_play_movement_locked(s) || !ff_play_in_range(s,slot,s->position)) return false;
  const FfSkillSpec *k = slot ? &ff_skill_specs[slot-1] : NULL;
  if (k && (s->level<k->level || (slot==2 && !s->assist) || (slot==1 && s->assist) ||
            s->fp<MAX(0,k->fp) || s->mp<MAX(0,k->mp) || s->cooldowns[slot-1]>s->time)) return false;
  CString token = (CString)(k ? k->motion : ff_job_specs[s->assist != 0].attack_motion);
  const FfMotionDef *clip = ff_model_motion_def(ff_player_type,ff_player_spec.id,token);
  if (!clip || clip->duration<=0 || clip->hit_time<0) return false;
  if (slot==1 && !s->clean_hit) return false;
  if (k && !s->remote) {
    s->fp -= MAX(0,k->fp);
    s->mp -= MAX(0,k->mp);
    s->cooldowns[slot-1] = s->time + MAX(0,k->cooldown_ms)*.001f;
  }
  s->player_motion = token;
  s->motion_speed = k ? 1 : ff_play_attack_speed(s);
  s->attack_ready = s->motion_end = s->time + clip->duration/s->motion_speed;
  s->impact_at = s->time + clip->hit_time/s->motion_speed;
  s->pending_slot = slot;
  s->pending_target = s->target;
  s->pending_serial = s->mobs[s->target].serial;
  ++s->motion_seq;
  ff_play_emit(s,ff_player_spec.id,FF_CUE_ATTACK,token,ff_player_spec.id);
  return true;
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

// the clock a coin's expiry counts in: the server's in network play, the sim's otherwise
static f32 ff_play_coin_clock(const FfPlay *s) { return s->remote ? s->server_time : s->time; }

// a Penya pile or item where the server put it and until when it keeps it; it stands on the ground the client draws (the
// server has no terrain), so it waits until that terrain is loaded: false until then
static b32 ff_play_place_coin(FfPlay *s, u64 serial, u32 item, i32 amount, v3 pos, f32 expires) {
  if (!flyff_world_height(pos.x,pos.z,&pos.y)) return false;
  FfPlayCoin *coin=ALLOC_ARRAY(s->allocator,FfPlayCoin,1);
  *coin=(FfPlayCoin){.next=s->coins,.serial=serial,.item=item,.amount=amount,.expires=expires,.pos=pos};
  s->coins=coin;
  return true;
}

static b32 ff_play_coin_live(const FfPlay *s, const FfPlayCoin *c) {
  return c->model.count && c->amount > 0 && ff_play_coin_clock(s) <= c->expires;
}

static b32 ff_play_coin_in_range(const FfPlay *s, const FfPlayCoin *c) {
  f32 radius = c->item ? ff_equipment_ground_radius(c->item) : ff_equipment_gold_radius(c->amount);
  return ff_play_reach(s->position,c->pos,0,ff_player_spec.radius,radius);
}

static b32 ff_play_take_coin(FfPlay *s, FfPlayCoin *c) {
  if (!c || ff_play_movement_locked(s) || !ff_play_coin_live(s,c) || !ff_play_coin_in_range(s,c) ||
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
    if (ff_play_coin_clock(s)>c->expires || !c->amount) {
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
}

static void ff_play_impact(FfPlay *s) {
  i32 slot = s->pending_slot;
  s->pending_slot = -1;
  FfPlayMob *target = &s->mobs[s->pending_target];
  if (target->serial!=s->pending_serial || !ff_play_targetable(target)) return;
  if (s->on_strike) {
    s->on_strike(s->cue_context, s->pending_target, target->serial, slot);
    return;
  }
  if (slot!=2) {
    ff_play_strike(s,target,slot ? &ff_skill_specs[slot-1] : NULL);
    return;
  }
  const FfSkillSpec *k = &ff_skill_specs[slot-1];
  v3 anchor = target->pos;
  for (u32 i=0;i<s->count;i++) {
    FfPlayMob *m = &s->mobs[i];
    if (ff_play_targetable(m) && ff_play_reach(anchor,m->pos,k->range,target->spec->radius,m->spec->radius))
      ff_play_strike(s,m,k);
  }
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
    if (s->attack_ready<=s->time) ff_play_player_reaction(s,"MTI_DMG1");
    ff_play_emit(s,ff_player_spec.id,FF_CUE_HIT,s->attack_ready<=s->time ? s->player_motion : NULL,m->spec->id);
  }
}

// what a revival clears of the player's presentation; network play gets the pools and the place from the server
static void ff_play_revived(FfPlay *s) {
  s->pending_slot = s->target = -1;
  s->player_motion = NULL;
  s->attack_ready = s->time;
}

static void ff_play_revive(FfPlay *s) {
  if (s->hp>0) return;
  ff_play_revived(s);
  ff_play_weapon(s, s->weapon_min, s->weapon_max);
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
                .position=ff_play_start,.recovery_at=3};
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

static void ff_play_walk(FfPlayMob *m, v3 to, f32 factor, f32 dt) {
  f32 dx=to.x-m->pos.x, dz=to.z-m->pos.z;
  m->moving = flyff_ground_step(&m->pos,to,m->spec->speed*factor*dt);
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
  if (!s->remote) ff_play_population(s);
  if (s->pending_slot>=0 && s->time>=s->impact_at) ff_play_impact(s);
  if (s->player_motion && s->hp>0 && s->time>=s->motion_end) s->player_motion=NULL;
  for (u32 i=0;i<s->count;i++) {
    if (!s->remote) ff_play_brain(s,&s->mobs[i],dt);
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
