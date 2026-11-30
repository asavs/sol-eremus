// Wolves: scene ghosts that walk as splines on both sides, and the server's brain that steers them

#define MV_SCENE_MOBS 0x4d5657304d4f42ull
#define MV_MOB_STABLE_BASE 1000ull
#define MV_PLAYERS_MAX MV_MAX_CONNECTIONS // one avatar per connection
#define MV_THINK_TICKS 6u
#define MV_PATH_LEAD 30u     // a walk a client may see late starts this many ticks ahead, so every viewer has it before it begins
#define MV_CORPSE_TICKS (60u * MV_TICK_HZ)
#define MV_LEASH_M (30.0f * MV_YD)
#define MV_MOB_STAND_M 1.3f // how close a wolf stands to its prey
#define MV_MOB_REACH_M 2.2f // a wolf bites within this
#define MV_SOCIAL_YD 10.0f    // a mob in combat calls same-family neighbours this close
#define MV_SOCIAL_DELAY_S 1.5f
#define MV_AI_RANGE 120.0f   // a mob thinks only while a player is this close

typedef enum MvHitKind {
  MV_HIT_ABILITY = 0, // an avatar's ability or swing on a mob
  MV_HIT_MOB_SWING,   // a mob's bite on an avatar
  MV_HIT_INTERACT,    // an avatar loots a corpse
  MV_HIT_XP,          // reward: amount experience
  MV_HIT_RAGE,        // reward: amount rage
  MV_HIT_LOOT,        // reward: the loot
  MV_HIT_VOID,        // a swing from a mob that died in the same window
} MvHitKind;

// one effect waiting for the batch tick: sorted by the source's ghost id so every window resolves in one order
typedef struct MvHit {
  EcsEntity src, dst;
  u32 key, seq, ord, kind, ability, tick, strike, dst_gid;
  u32 src_level, src_class;
  i32 amount;
  v3 src_pos;
} MvHit;

typedef struct MvFfCredit {
  EcsEntity actor;
  u32 damage;
} MvFfCredit;

typedef struct MvFfPractice {
  EcsEntity actor;
  MvUnit unit;
  MvPurse purse;
} MvFfPractice;

typedef struct MvFfField {
  EcsEntity mobs[MV_SPAWN_COUNT];
  MvFfCredit credit[MV_SPAWN_COUNT][MV_PLAYERS_MAX];
  MvFfPractice practice[MV_PLAYERS_MAX];
} MvFfField;

typedef struct MvFight {
  MvFfField *field;
  MvHit *hits;
  u32 count, cap, seq, tick;
  b32 sorted;
} MvFight;
ECS_COMPONENT_TYPEDEF(MvFight);

// the server's mob state: home, timers and what it does about damage over time
typedef struct MvMobBrain {
  MvMobPath truth; // where the wolf really is going; the replicated path is a copy of it
  v3 home, last_hit;
  u32 damage_total, return_tick;
  b32 practice_pull;
  u32 wander_m;     // wander radius, metres
  u32 seed;
  u32 next_think;
  u32 next_wander;
  u32 wandering;    // on a wander segment: the replicated state stays idle, so a stroll costs no state change
  u32 swing_next;
  u32 respawn_tick;
  u32 respawn_ticks;
  u32 stun_until;
  u32 slow_until;
  u32 swing_seq;   // the wolf's own action counter
  u32 deaths;
  u32 dot_ability;
  i32 dot_each;
  u32 dot_left;
  u32 dot_next;
  EcsEntity dot_src;
  u32 social_at;         // tick a neighbour's call for help is answered (0 = none)
  EcsEntity social_target;
  u32 swing_set, swing_req_seq, swing_dst_gid; // a bite the AI asked for this tick: mv_mob_swings moves it to the fight list
  EcsEntity swing_dst;
} MvMobBrain;
ECS_COMPONENT_TYPEDEF(MvMobBrain);

// the avatars the mob AI looks at, gathered once a tick
typedef struct MvPlayers {
  u32 count;
  EcsEntity e[MV_PLAYERS_MAX];
  u32 ghost[MV_PLAYERS_MAX];
  u32 conn[MV_PLAYERS_MAX];
  v3 pos[MV_PLAYERS_MAX];
  u32 alive[MV_PLAYERS_MAX];
  u32 level[MV_PLAYERS_MAX];
  EcsEntity talk[MV_PLAYERS_MAX]; // the NPC a player has a window open with, 0 none
} MvPlayers;
ECS_COMPONENT_TYPEDEF(MvPlayers);

#define MV_WANDER_CMS 229u // 2.5 yd/s

// a stroll: home, two points round it that the seed picks, and home again; every viewer derives the same corners from the table
typedef struct MvStroll {
  v2 w[4];
  f32 len[3];
  f32 total;
} MvStroll;

hz_internal MvStroll mv_stroll_of(const MvMobPath *p) {
  const MvSpawnRow *row = &mv_spawns[(p->home_ref - 1u) % MV_SPAWN_COUNT];
  f32 wander = (f32)(u32)((f32)row->wander_yd * MV_YD);
  MvStroll s;
  s.w[0] = s.w[3] = (v2){mv_grid(row->x, MV_GRID), mv_grid(row->z, MV_GRID)};
  for (u32 k = 1; k <= 2u; k++) {
    u32 r = mv_hash((u64)(p->plan >> 1) * 0x9e3779b97f4a7c15ull + k * 5u);
    f32 ang = (f32)(r & 0xffffu) / 65535.0f * 2.0f * M_PI;
    f32 rad = wander * (0.3f + 0.7f * (f32)((r >> 16) & 0xffffu) / 65535.0f);
    f32 lim = MV_PLAY_HALF - MV_RIM_RUN - 1.0f; // a stroll never climbs the rim
    s.w[k] = (v2){mv_grid(m_clampf(s.w[0].x + m_sinf(ang) * rad, -lim, lim), MV_GRID), mv_grid(m_clampf(s.w[0].y + m_cosf(ang) * rad, -lim, lim), MV_GRID)};
  }
  s.total = 0.0f;
  for (u32 k = 0; k < 3u; k++) {
    f32 dx = s.w[k + 1u].x - s.w[k].x, dz = s.w[k + 1u].y - s.w[k].y;
    s.len[k] = m_sqrtf(dx * dx + dz * dz);
    s.total += s.len[k];
  }
  return s;
}

// where along a stroll's corners `d` metres of walking stands, and the leg's facing
hz_internal v2 mv_stroll_at(const MvStroll *s, f32 d, f32 *yaw) {
  u32 leg = 0;
  while (leg < 2u && d > s->len[leg]) {
    d -= s->len[leg];
    leg++;
  }
  f32 k = s->len[leg] < 1.0e-4f || d >= s->len[leg] ? 1.0f : d / s->len[leg];
  v2 a = s->w[leg], b = s->w[leg + 1u];
  if (yaw)
    *yaw = m_atan2f(b.x - a.x, b.y - a.y);
  return (v2){a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k};
}

hz_internal f32 mv_path_walked(const MvMobPath *p, u32 tick, f32 frac) {
  f32 since = (f32)net_tick_since(tick, p->start_tick) + frac;
  return since <= 0.0f ? 0.0f : since * (f32)p->speed_cms * (0.01f / (f32)MV_TICK_HZ);
}

hz_internal f32 mv_path_yaw(const MvMobPath *p, u32 tick) {
  if (!p->plan)
    return p->yaw;
  MvStroll s = mv_stroll_of(p);
  f32 yaw = p->yaw;
  mv_stroll_at(&s, mv_path_walked(p, tick, 0.0f), &yaw);
  return mv_grid(yaw, MV_ANGLE_GRID);
}

// where a mob stands on its segment `frac` of a tick after `tick`; every viewer evaluates the same lerp
hz_internal v3 mv_path_pos_f(const MvTerrain *t, const MvMobPath *p, u32 tick, f32 frac) {
  if (p->speed_cms == 0u)
    return p->from;
  if (p->plan) {
    MvStroll s = mv_stroll_of(p);
    v2 at = mv_stroll_at(&s, mv_path_walked(p, tick, frac), NULL);
    return (v3){at.x, mv_terrain_y(t, at.x, at.y), at.y};
  }
  f32 dx = p->to.x - p->from.x, dz = p->to.y - p->from.z;
  f32 len = m_sqrtf(dx * dx + dz * dz);
  f32 s = mv_path_walked(p, tick, frac);
  f32 k = len < 1.0e-4f || s >= len ? 1.0f : s / len;
  f32 x = p->from.x + dx * k, z = p->from.z + dz * k;
  return (v3){x, mv_terrain_y(t, x, z), z};
}

hz_internal v3 mv_path_pos(const MvTerrain *t, const MvMobPath *p, u32 tick) { return mv_path_pos_f(t, p, tick, 0.0f); }

// the tick a segment is walked to its end
hz_internal u32 mv_path_end(const MvMobPath *p) {
  if (p->speed_cms == 0u)
    return p->start_tick;
  f32 len;
  if (p->plan) {
    len = mv_stroll_of(p).total;
  } else {
    f32 dx = p->to.x - p->from.x, dz = p->to.y - p->from.z;
    len = m_sqrtf(dx * dx + dz * dz);
  }
  return net_tick_add(p->start_tick, (u32)(len * 100.0f * (f32)MV_TICK_HZ / (f32)p->speed_cms + 0.999f));
}

hz_internal f32 mv_flat_dist(v3 a, v3 b) {
  f32 dx = a.x - b.x, dz = a.z - b.z;
  return m_sqrtf(dx * dx + dz * dz);
}

// a new straight segment from `from` to `to` starting now
hz_internal void mv_path_go(const MvTerrain *t, MvMobPath *p, v3 from, v3 to, f32 speed_m_s, u32 tick) {
  f32 dx = to.x - from.x, dz = to.z - from.z;
  p->from = mv_grid3((v3){from.x, mv_terrain_y(t, from.x, from.z), from.z}, MV_GRID);
  p->to = (v2){mv_grid(to.x, MV_GRID), mv_grid(to.z, MV_GRID)};
  p->plan = 0;
  p->start_tick = tick;
  p->speed_cms = speed_m_s > 0.0f ? (u32)(speed_m_s * 100.0f + 0.5f) : 0u;
  if (dx * dx + dz * dz > 1.0e-6f)
    p->yaw = mv_grid(m_atan2f(dx, dz), MV_ANGLE_GRID);
}

hz_internal i32 mv_mob_hp(u32 family, u32 level) {
  const MvFamilyDef *f = &mv_families[family];
  if (f->level_max <= f->level_min)
    return f->hp_min;
  f32 k = (f32)(level - f->level_min) / (f32)(f->level_max - f->level_min);
  return (i32)(m_lerpf((f32)f->hp_min, (f32)f->hp_max, k) + 0.5f);
}

#include "mv_ff_spawns.c"
hz_internal void mv_mobs_spawn(EcsWorld *w, const MvTerrain *t, b32 server, EcsEntity *out) {
  b32 flyff = ecs_resource_get(w, MvSide)->flyff;
  MvFfField *field = server && flyff ? ecs_resource_get(w, MvFight)->field : NULL;
  for (u32 k = 0; k < MV_SPAWN_COUNT; k++) {
    const MvSpawnRow *row = &mv_spawns[k];
    u32 h = mv_hash((u64)k * 0x9e3779b97f4a7c15ull + 77u);
    u32 level = row->level_min + (row->level_max > row->level_min ? h % (u32)(row->level_max - row->level_min + 1) : 0u);
    i32 hp = mv_mob_hp(row->family, level);
    v2 xz = {row->x, row->z};
    u32 family = row->family, monster_id = 0u;
    b32 aggressive = false;
    if (flyff) {
      mv_ff_spawn(k, &xz, &monster_id, &family, &aggressive);
      const FFMonster *m = ff_monster(monster_id);
      assert(m && family < MV_FAMILIES);
      hp = m->base_hp;
      level = (u32)m->level;
      aggressive = aggressive && level >= 7u;
    }
    v3 pos = mv_grid3((v3){xz.x, mv_terrain_y(t, xz.x, xz.y), xz.y}, MV_GRID);
    f32 yaw = mv_grid(((f32)((h >> 8) & 0xffffu) / 65535.0f - 0.5f) * 2.0f * M_PI, MV_ANGLE_GRID);
    if (flyff && k == 0u)
      yaw = M_PI;
    EcsEntity e = ecs_entity_create(w);
    ecs_component_set(w, e, MvMobPath, {.from = pos, .to = {pos.x, pos.z}, .start_tick = 0, .speed_cms = 0, .yaw = yaw, .home_ref = k + 1u});
    ecs_component_set(w, e, MvMobUnit, {.family = family, .level = level, .hp = hp, .hp_max = hp, .state = MV_MOB_IDLE, .monster_id = monster_id, .aggressive = aggressive});
    ecs_component_set(w, e, MvFeed, {0});
    ecs_component_set(w, e, EcsStableId, {MV_MOB_STABLE_BASE + k});
    ecs_component_set(w, e, NetGhost, {.type = NET_GHOST_ID(MvMobGhost)});
    if (server)
      ecs_component_set(w, e, MvMobBrain,
                        {.truth = (MvMobPath){.from = pos, .to = {pos.x, pos.z}, .yaw = yaw, .home_ref = k + 1u}, .home = pos, .wander_m = (u32)((f32)row->wander_yd * MV_YD), .seed = h, .respawn_ticks = (u32)row->respawn_s * MV_TICK_HZ, .next_think = 1u + (h % MV_THINK_TICKS),
                         .next_wander = 120u + h % 600u});
    if (field)
      field->mobs[k] = e;
    out[k] = e;
  }
}

ecs_system(mv_players_clear, EcsResInOut(MvPlayers)) {
  ecs_sys_get_resource_mut(MvPlayers)->count = 0;
}

// server, once a tick: who the wolves can see
ecs_system(mv_players_gather, EcsIn(MvBody), EcsIn(MvUnit), EcsIn(NetGhost), EcsIn(MvInput), EcsResInOut(MvPlayers)) {
  MvPlayers *p = ecs_sys_get_resource_mut(MvPlayers);
  assert_msg(p->count + (u32)it->count <= MV_PLAYERS_MAX, "mv_players_gather: more avatars than connections");
  for (i32 i = 0; i < it->count; i++) {
    const NetGhost *g = ecs_sys_get_component(NetGhost, i);
    if (!g->owner || g->owner > MV_PLAYERS_MAX)
      continue;
    p->e[p->count] = it->entities[i];
    p->ghost[p->count] = g->id;
    p->conn[p->count] = g->owner - 1u;
    p->pos[p->count] = ecs_sys_get_component(MvBody, i)->pos;
    p->alive[p->count] = (ecs_sys_get_component(MvUnit, i)->flags & MV_UNIT_DEAD) == 0u;
    p->level[p->count] = ecs_sys_get_component(MvUnit, i)->level;
    const MvInput *in = ecs_sys_get_component(MvInput, i);
    p->talk[p->count] = (in->buttons & MV_BTN_TALK) ? in->target : 0;
    p->count++;
  }
}

hz_internal i32 mv_player_index(const MvPlayers *p, EcsEntity e) {
  for (u32 k = 0; k < p->count; k++)
    if (p->e[k] == e)
      return (i32)k;
  return -1;
}

// the avatar of a connection, -1 without one
hz_internal i32 mv_player_of_conn(const MvPlayers *p, u32 conn) {
  for (u32 k = 0; k < p->count; k++)
    if (p->conn[k] == conn)
      return (i32)k;
  return -1;
}

hz_internal void mv_mob_reset(const MvTerrain *t, MvMobPath *p, MvMobUnit *u, MvMobBrain *b, u32 tick) {
  mv_path_go(t, p, b->home, b->home, 0.0f, tick);
  u->hp = u->hp_max;
  u->state = MV_MOB_IDLE;
  u->target = 0;
  u->tapped_by = 0;
  u->die_tick = 0;
  b->dot_left = 0;
  b->damage_total = 0;
  b->swing_set = 0;
  u->loot_copper = 0;
  mem_zero(u->loot_count, sizeof(u->loot_count));
  mem_zero(u->loot_item, sizeof(u->loot_item));
  b->wandering = 0;
  b->social_at = 0;
  b->next_think = tick + 1u;
  b->next_wander = tick + 120u + b->seed % 600u;
}

typedef struct MvCaller {
  u32 family;
  v3 pos;
  EcsEntity target;
} MvCaller;

#define MV_CALLERS_MAX 512u

// the mobs in combat that call neighbours, gathered once a tick for the parallel AI
typedef struct MvCallers {
  u32 count;
  MvCaller c[MV_CALLERS_MAX];
} MvCallers;
ECS_COMPONENT_TYPEDEF(MvCallers);

// server, once a tick: who is calling for help (one list for every wolf; a single system owns the resource write)
ecs_system(mv_mob_callers, EcsIn(MvMobUnit), EcsIn(MvMobBrain), EcsResInOut(MvCallers), EcsResIn(MvSide), EcsResIn(NetSimTime)) {
  MvCallers *cl = ecs_sys_get_resource_mut(MvCallers);
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  cl->count = 0;
  for (i32 i = 0; i < it->count && cl->count < MV_CALLERS_MAX; i++) {
    const MvMobUnit *cu = ecs_sys_get_component(MvMobUnit, i);
    if (!cu->monster_id && cu->state == MV_MOB_COMBAT && cu->target && mv_families[cu->family].detect_yd > 0.0f)
      cl->c[cl->count++] = (MvCaller){.family = cu->family, .pos = mv_path_pos(t, &ecs_sys_get_component(MvMobBrain, i)->truth, tick), .target = cu->target};
  }
}

// server, parallel: the wolves think ten times a second; movement is a new segment only when the plan changes; a bite is a request on the brain
ecs_system(mv_mob_ai, EcsInOut(MvMobPath), EcsInOut(MvMobUnit), EcsInOut(MvMobBrain), EcsIn(NetGhost), EcsResIn(NetSimTime),
           EcsResIn(MvPlayers), EcsResIn(MvCallers), EcsResIn(MvSide)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  const MvPlayers *pl = ecs_sys_get_resource(MvPlayers);
  const MvCallers *cl = ecs_sys_get_resource(MvCallers);
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  // a mob thinks every MV_THINK_TICKS at its own phase, so the window right after a batch tick holds exactly one think of each: a bite asked for in it resolves on the next batch, 18 to 23 ticks later, which is the lead the attack clip needs
  b32 batch = (tick - 1u) % MV_BATCH_TICKS < MV_THINK_TICKS;
  u32 strike_at = tick - tick % MV_BATCH_TICKS + MV_BATCH_TICKS;
  for (i32 i = 0; i < it->count; i++) {
    MvMobUnit *u = ecs_sys_get_component_mut(MvMobUnit, i);
    MvMobBrain *b = ecs_sys_get_component_mut(MvMobBrain, i);
    MvMobPath *p = &b->truth;
    const MvFamilyDef *fam = &mv_families[u->family];
    if (u->state == MV_MOB_DEAD || u->state == MV_MOB_GONE) {
      if (net_tick_since(tick, b->respawn_tick) >= 0)
        mv_mob_reset(t, p, u, b, tick);
      else if (u->state == MV_MOB_DEAD && net_tick_since(tick, net_tick_add(u->die_tick, MV_CORPSE_TICKS)) >= 0)
        u->state = MV_MOB_GONE;
      continue;
    }
    if (net_tick_since(tick, b->next_think) < 0)
      continue;
    b->next_think = tick + MV_THINK_TICKS;
    v3 pos = mv_path_pos(t, p, tick);
    f32 home_d = mv_flat_dist(pos, b->home);
    const FFMonster *ff = u->monster_id ? ff_monster(u->monster_id) : NULL;
    f32 speed = ff ? ff->move_factor * 30.0f : fam->run_yd_s * MV_YD;
    if (u->state == MV_MOB_EVADE) {
      if (ff && (home_d <= 7.0f || net_tick_since(tick, b->return_tick) >= 0)) {
        mv_mob_reset(t, p, u, b, tick);
      } else if (net_tick_since(tick, mv_path_end(p)) >= 0) {
        u->state = MV_MOB_IDLE;
        u->hp = u->hp_max;
        b->next_wander = tick + 120u + mv_hash(b->seed + tick) % 600u;
      }
      continue;
    }
    if (u->state == MV_MOB_COMBAT) {
      i32 pi = mv_player_index(pl, u->target);
      f32 anchor = mv_flat_dist(pos, b->last_hit);
      if (pi < 0 || !pl->alive[pi] || (ff ? ff_should_return(home_d * home_d, anchor * anchor, false) : home_d > MV_LEASH_M)) {
        u->state = MV_MOB_EVADE;
        u->target = 0;
        u->tapped_by = 0;
        b->dot_left = 0;
        b->return_tick = tick + MV_TICKS(20);
        b->swing_set = 0;
        b->damage_total = 0;
        mv_path_go(t, p, pos, b->home, speed * (ff ? 2.66f : 1.5f), tick);
        continue;
      }
      if (net_tick_since(tick, b->stun_until) < 0) {
        if (p->speed_cms != 0u)
          mv_path_go(t, p, pos, pos, 0.0f, tick);
        continue;
      }
      v3 tp = pl->pos[pi];
      f32 d = mv_flat_dist(pos, tp);
      if (d > MV_MOB_REACH_M) {
        f32 ang = m_atan2f(b->home.x - tp.x, b->home.z - tp.z) + (f32)((i32)(mv_hash(b->seed) % 5u) - 2) * 0.55f; // each mob keeps its own place round the player
        v3 to = {tp.x + m_sinf(ang) * MV_MOB_STAND_M, 0.0f, tp.z + m_cosf(ang) * MV_MOB_STAND_M};
        if (p->speed_cms == 0u || mv_flat_dist((v3){p->to.x, 0.0f, p->to.y}, to) > 1.0f) {
          b32 slowed = net_tick_since(tick, b->slow_until) < 0;
          mv_path_go(t, p, pos, to, speed * (ff ? 2.0f : 1.0f) * (slowed ? 0.6f : 1.0f), tick);
        }
      } else if (p->speed_cms != 0u) {
        mv_path_go(t, p, pos, pos, 0.0f, tick);
      }
      if (d <= MV_MOB_REACH_M + 0.6f) {
        f32 yaw = m_atan2f(tp.x - pos.x, tp.z - pos.z);
        p->yaw = mv_grid(yaw, MV_ANGLE_GRID);
      }
      if ((ff || batch) && d <= MV_MOB_REACH_M + 0.6f && net_tick_since(tick, b->swing_next) >= 0) {
        b->swing_set = 1u;
        u->strike_tick = ff ? tick : strike_at;
        b->swing_req_seq = b->swing_seq++;
        b->swing_dst = u->target;
        b->swing_dst_gid = pl->ghost[pi];
        b->swing_next = tick + (ff ? (u32)m_imax(1, ff->reattack_ms - 1000 + (i32)(mv_hash(b->seed ^ b->swing_seq) % 2000u)) * MV_TICK_HZ / 1000u : MV_TICKS(fam->swing_s));
      }
      continue;
    }
    // idle or wandering: asleep unless a player is near, else look for prey, else stroll
    f32 nearest = 1.0e9f;
    for (u32 k = 0; k < pl->count; k++)
      nearest = m_minf(nearest, mv_flat_dist(pos, pl->pos[k]));
    if (nearest > MV_AI_RANGE && !ecs_sys_get_resource(MvSide)->awake_all)
      continue;
    if (b->social_at && net_tick_since(tick, b->social_at) >= 0) {
      b->social_at = 0;
      i32 ci = mv_player_index(pl, b->social_target);
      if (ci >= 0 && pl->alive[ci]) {
        u->state = MV_MOB_COMBAT;
        b->wandering = 0;
        u->target = b->social_target;
        b->swing_next = tick + 30u;
        continue;
      }
    } else if (!ff && !b->social_at) {
      for (u32 k = 0; k < cl->count; k++)
        if (cl->c[k].family == u->family && mv_flat_dist(pos, cl->c[k].pos) <= MV_SOCIAL_YD * MV_YD) {
          b->social_at = tick + MV_TICKS(MV_SOCIAL_DELAY_S);
          b->social_target = cl->c[k].target;
          break;
        }
    }
    i32 prey = -1;
    for (u32 k = 0; k < pl->count && (ff ? u->aggressive : fam->detect_yd > 0.0f); k++) {
      f32 d = mv_flat_dist(pos, pl->pos[k]);
      f32 radius = m_maxf(fam->detect_yd - ((f32)pl->level[k] - (f32)u->level), 5.0f) * MV_YD;
      if (pl->alive[k] && (ff ? ff_can_aggro(u->aggressive, ff->attack_first_wu, v3_distancesq(pos, pl->pos[k])) : d < radius)) {
        prey = (i32)k;
        break;
      }
    }
    if (prey >= 0) {
      u->state = MV_MOB_COMBAT;
      b->wandering = 0;
      u->target = pl->e[prey];
      b->last_hit = pos;
      b->swing_next = tick + 30u;
      continue;
    }
    if (b->wandering && net_tick_since(tick, mv_path_end(p)) >= 0) {
      b->wandering = 0;
      b->next_wander = tick + 240u + mv_hash(b->seed ^ tick) % 600u;
    }
    if (u->state == MV_MOB_IDLE && !b->wandering && b->wander_m && net_tick_since(tick, b->next_wander) >= 0) {
      u32 seed = (mv_hash(((u64)b->seed << 32) ^ tick) & 0x7fffffffu) | 1u;
      p->from = (v3){b->home.x, b->home.y, b->home.z};
      p->to = (v2){b->home.x, b->home.z};
      if (ff) {
        f32 angle = (f32)(seed & 65535u) * (2.0f * M_PI / 65536.0f);
        v3 dest = {b->home.x + 2.2f * m_sinf(angle), 0, b->home.z + 2.2f * m_cosf(angle)};
        mv_path_go(t, p, pos, dest, speed * 0.5f, tick);
        b->wandering = 1;
        continue;
      }
      p->plan = seed << 1;
      p->speed_cms = MV_WANDER_CMS;
      p->start_tick = tick + MV_PATH_LEAD;
      b->wandering = 1;
    }
  }
  for (i32 i = 0; i < it->count; i++)
    *ecs_sys_get_component_mut(MvMobPath, i) = ecs_sys_get_component(MvMobBrain, i)->truth;
}

// server, once a tick: the bites the AI asked for join the shared fight list (a single system owns the list)
ecs_system(mv_mob_swings, EcsInOut(MvMobBrain), EcsIn(MvMobUnit), EcsIn(NetGhost), EcsResInOut(MvFight), EcsResIn(NetSimTime)) {
  MvFight *fight = ecs_sys_get_resource_mut(MvFight);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    const MvMobBrain *rb = ecs_sys_get_component(MvMobBrain, i);
    if (!rb->swing_set || ecs_sys_get_component(MvMobUnit, i)->monster_id)
      continue;
    MvMobBrain *b = ecs_sys_get_component_mut(MvMobBrain, i);
    b->swing_set = 0u;
    if (fight->count >= fight->cap)
      continue;
    const MvMobUnit *u = ecs_sys_get_component(MvMobUnit, i);
    fight->hits[fight->count++] = (MvHit){.src = it->entities[i], .dst = b->swing_dst, .key = ecs_sys_get_component(NetGhost, i)->id, .seq = b->swing_req_seq, .ord = fight->seq++,
                                          .dst_gid = b->swing_dst_gid, .kind = MV_HIT_MOB_SWING, .tick = tick, .src_level = u->level, .src_class = u->family};
  }
}
