// The client crowd as ECS systems: every ghost with a body and a look is tracked in parallel, near ones take a skinned body or join the main lane's list, mid and far ones write their parts straight into the instance buffers

// any lane: a ghost that leaves the near tier (or the body's range) gives its skinned body back; the body parks itself in mv_body_drive
hz_internal void mv_track_unbody(MvCrowdView *v, MvTrack *t) {
  if (!t->body)
    return;
  if (t->body_i)
    v->pool->owner[t->body_i - 1u] = 0;
  t->body = 0;
  t->body_i = 0;
  t->dressed = 0;
  t->flags = 0;
}

// any lane: the ghost takes a parked body of the slot (an atomic pop, no structural change), or asks the main lane for a new one when the slot has none parked
hz_internal void mv_track_lend(MvCrowdView *v, EcsEntity owner, MvTrack *t, u32 slot) {
  MvBodyPool *p = v->pool;
  u32 k = atomic_u32_add_eval(&p->taken[slot], 1u) - 1u;
  t->body = slot + 1u;
  t->body_i = 0;
  if (k < p->free_n[slot]) {
    u32 i = p->free[slot][p->free_n[slot] - 1u - k];
    p->owner[i] = owner;
    p->lend[i]++;
    t->body_i = i + 1u;
    return;
  }
  u32 w = atomic_u32_add_eval(&p->want_n, 1u) - 1u;
  if (w < MV_BODY_MAX)
    p->want[w] = (MvBodyWant){.owner = owner, .slot = slot};
}

// any lane: the ghost's pooled body exists, instanced and with its animation layer
hz_internal b32 mv_body_ready(EcsWorld *w, const MvCrowdView *v, const MvTrack *t) {
  if (!t->body_i)
    return false;
  EcsEntity be = v->pool->ent[t->body_i - 1u];
  return ecs_component_get(w, be, EcsModelInstance) != NULL && ecs_component_get(w, be, EcsAnimationLayer) != NULL;
}

force_inline EcsEntity mv_body_entity(const MvCrowdView *v, const MvTrack *t) { return t->body_i ? v->pool->ent[t->body_i - 1u] : 0; }

// any lane: the body of `slot` a ghost wears this frame: given back when its slot changed, it is not usable or `leave` holds, taken when `enter` holds; true on the frame it is taken
hz_internal b32 mv_track_body(MvCrowdView *v, EcsEntity e, MvTrack *t, u32 slot, b32 usable, b32 enter, b32 leave) {
  if (t->body && (t->body != slot + 1u || !usable || leave))
    mv_track_unbody(v, t);
  if (!t->body && usable && enter) {
    mv_track_lend(v, e, t, slot);
    return true;
  }
  if (t->body && !t->body_i) // the slot had none parked last frame
    mv_track_lend(v, e, t, slot);
  return false;
}

// any lane: the colours a body just taken still needs (entity 0: a tier body painted as it is)
hz_internal void mv_track_dress(MvCrowdDraw *c, EcsEntity e, u32 slot, u32 key) {
  u32 dk = atomic_u32_add_eval(&c->dress_n, 1u) - 1u;
  if (dk < MV_BODY_MAX)
    c->dress[dk] = (MvDressReq){.entity = e, .slot = slot, .key = key};
}

// one tracking component for each entity of the iterator, set as a block
hz_internal void mv_track_attach_all(EcsIter *it, MvTrack init) {
  Allocator *al = ecs_cmd_allocator(it->world);
  u32 n = (u32)it->count;
  MvTrack *rows = ALLOC_ARRAY_NO_ZERO(al, MvTrack, n);
  EcsEntity *ents = ALLOC_ARRAY_NO_ZERO(al, EcsEntity, n);
  for (u32 k = 0; k < n; k++) {
    rows[k] = init;
    ents[k] = it->entities[k];
  }
  EcsSetBlockColumn col = {.component = ecs_component_ensure(it->world, sizeof(MvTrack), _Alignof(MvTrack), "MvTrack"), .data = rows};
  ecs_set_block(it->world, &(EcsSetBlockDesc){.entities = ents, .count = n, .columns = &col, .column_count = 1});
}

#define MV_FIGHT_HEAR_M 18.0f
#define MV_VEL_TAU 0.12f // seconds the travel direction is smoothed over: a strafe is chosen from where the body goes, not one frame's step

// the clip and phase a near ghost's skinned body plays this frame: a fall, a swim, a jump, a cast, a swing, the eight-way walk or jog
// against its facing, its state (a walker at the mob edge spars with guards between), its idle; one-shots (jump start and land, swings, the spell's enter and shoot) restart with their action
hz_internal void mv_track_clip(MvTrack *t, const MvBody *b, const MvUnit *un, const MvCrowdView *v, u32 class_id, u32 id, f32 et, u32 seq, b32 dead, b32 entering) {
  f32 now = v->now;
  u32 slot = t->body - 1u;
  const f32 *len = v->bodies->len[slot];
  if (entering || v->dt <= 0.0f) {
    t->vel = (v2){0.0f, 0.0f};
  } else {
    f32 k = 1.0f - m_expf(-v->dt / MV_VEL_TAU);
    v2 raw = {(b->pos.x - t->vel_at.x) / v->dt, (b->pos.z - t->vel_at.z) / v->dt};
    t->vel = (v2){t->vel.x + (raw.x - t->vel.x) * k, t->vel.y + (raw.y - t->vel.y) * k};
  }
  t->vel_at = b->pos;
  b32 swimming = (b->flags & MV_BODY_SWIM) != 0, moving = (b->flags & MV_BODY_MOVING) != 0 && !swimming;
  u32 st = mv_state_of(b);
  b32 walking = (b->flags & MV_BODY_WALK) != 0;
  b32 down = dead || (st == MV_STATE_SLEEP && !moving); // a death or a sleep: the fall plays once and holds
  b32 grounded = (b->flags & MV_BODY_GROUNDED) != 0 || swimming || down;
  if (!grounded && !t->aloft)
    t->aloft = 1, t->air_t0 = now;
  else if (grounded && t->aloft) {
    t->aloft = 0, t->land_t0 = now;
    if (!entering)
      mv_sev_push(v->sev, MV_SEV_LAND, 0u, b->pos);
  }
  u32 swing = un ? (un->flags >> MV_UNIT_SWING_SHIFT) & 0xffu : 0u;
  if (entering)
    t->swing_seen = swing, t->swing_t0 = -100.0f, t->land_t0 = -100.0f;
  else if (swing != t->swing_seen)
    t->swing_seen = swing, t->swing_t0 = now, t->swing_k++;
  b32 casting = un && un->cast_ability;
  b32 warrior = class_id != MV_MAGE; // a warrior carries the shield: it holds it up standing and running
  if (casting && !t->casting) {
    t->cast_t0 = now;
    t->cast_ab = un->cast_ability;
    if (!entering)
      mv_sev_push(v->sev, MV_SEV_CAST, t->cast_ab == MV_AB_ICE_SHARD ? 2u : 1u, b->pos);
  }
  t->casting = casting;
  if (!entering && t->swing_t0 == now) // a swing or a spell let go began this frame
    mv_sev_push(v->sev, MV_SEV_SWING, warrior ? 0u : t->cast_ab == MV_AB_ICE_SHARD ? 2u : 1u, b->pos);
  u32 swing_clip = warrior ? MVC_SWORD_A + t->swing_k % 3u : MVC_SPELL_SHOOT;
  u32 act = 0;
  f32 act_t0 = 0.0f;
  t->rate = 1.0f;
  if (down) {
    t->clip = MVC_DEATH;
  } else if (swimming) {
    t->clip = (b->flags & MV_BODY_MOVING) ? MVC_SWIM : MVC_SWIM_IDLE; // `moving` excludes swimmers (no walk, no steps); the stroke still needs it
  } else if (t->aloft) {
    b32 rising = now - t->air_t0 < len[MVC_JUMP_START];
    t->clip = rising ? MVC_JUMP_START : MVC_JUMP_LOOP;
    if (rising)
      act = MVC_JUMP_START, act_t0 = t->air_t0;
  } else if (!moving && now - t->land_t0 < len[MVC_JUMP_LAND]) {
    t->clip = act = MVC_JUMP_LAND, act_t0 = t->land_t0;
  } else if (casting && !moving) {
    b32 entering_cast = now - t->cast_t0 < len[MVC_SPELL_ENTER];
    t->clip = entering_cast ? MVC_SPELL_ENTER : MVC_SPELL_IDLE;
    if (entering_cast)
      act = MVC_SPELL_ENTER, act_t0 = t->cast_t0;
  } else if (!moving && now - t->swing_t0 < len[swing_clip]) {
    t->clip = act = swing_clip, act_t0 = t->swing_t0;
  } else if (moving) {
    f32 speed = v2_length(t->vel);
    if (speed < 0.3f)
      speed = walking ? MV_PLAYER_WALK_MS : MV_PLAYER_RUN_MS; // the first frames of a start: forward until the body has travelled
    u32 sector = v2_length(t->vel) < 0.3f ? 0u : mv_travel_sector(t->vel, b->yaw);
    t->clip = walking ? mv_walk_dirs[sector] : (sector == 0u && warrior) ? MVC_SHIELD_SPRINT : mv_jog_dirs[sector];
    t->rate = mv_clip_rate(slot, t->clip, speed, t->height);
  } else if (st == MV_STATE_FIGHT) { // a walker at the mob edge: a swing, A B C in turn, then a guard of its own length, so no two walkers swing as one
    u32 spar = warrior ? MVC_SWORD_A + t->swing_k % 3u : MVC_SPELL_SHOOT; // a mage at the edge casts between its guards
    f32 swing_len = len[spar], guard = 0.3f + 1.1f * (f32)((id * 2654435761u + t->swing_k * 40503u) >> 24) / 255.0f;
    if (entering || now - t->swing_t0 >= swing_len + guard) {
      t->swing_t0 = entering ? now - swing_len - guard * (f32)(id % 7u) / 7.0f : now; // one first seen sparring is mid-guard, not mid-swing
      t->swing_k += entering ? 0u : 1u;
      v3 d = v3_sub(b->pos, v->eye);
      if (!entering && v3_dot(d, d) < MV_FIGHT_HEAR_M * MV_FIGHT_HEAR_M) // the mob edge's sparring is heard only close by: it would hiss all over the village
        mv_sev_push(v->sev, MV_SEV_SWING, (warrior ? 0u : 1u) | MV_SEV_SPAR, b->pos);
    }
    spar = warrior ? MVC_SWORD_A + t->swing_k % 3u : MVC_SPELL_SHOOT;
    if (now - t->swing_t0 < len[spar])
      t->clip = act = spar, act_t0 = t->swing_t0;
    else
      t->clip = warrior ? MVC_SHIELD_IDLE : MVC_SPELL_IDLE;
  } else if (st) {
    t->clip = mv_body_clip(slot, 0.0f, t->height, st, false, false, &t->rate);
  } else {
    t->clip = warrior ? MVC_SHIELD_IDLE : MVC_IDLE;
  }
  b32 emote = !down && !st && !moving && !t->aloft && !act && et < 1.6f && seq;
  u32 emote_id = (b->flags >> MV_BODY_EMOTE_ID_SHIFT) & 0x3fu;
  t->gesture = emote && t->body <= MV_BODY_SLOTS ? 1u + emote_id : 0u; // over the idle clip
  if (emote && t->body > MV_BODY_SLOTS)
    t->clip = emote_id == MV_EMOTE_WAVE ? MVC_TALK : MVC_INTERACT; // a tier body plays its own talk and interact clips
  t->gesture_t = et;
  if (down && !t->seen_dead)
    t->die_t0 = entering ? now - 10.0f : now; // a body first seen down lies at the end of its fall
  t->seen_dead = down;
  t->once = down || act;
  t->start = down ? now - t->die_t0 : act ? now - act_t0 : 0.0f;
  if (down && t->die_t0 != t->shot_key) {
    t->shot_key = t->die_t0;
    t->shot++;
  }
  if (act && (act != t->act || act_t0 != t->act_t0))
    t->shot++; // a new jump, landing, cast or swing replays its clip from its start
  t->act = act;
  t->act_t0 = act_t0;
  t->phase = (f32)(id % 97u) * 0.173f;
}

// the near ghost for the main lane: the pose its procedural figure takes, from the body's flags
hz_internal MvNearEntry mv_near_entry(const MvBody *b, const MvLook *lk, const NetGhost *g, u32 class_id, f32 now, f32 et, u32 seq) {
  b32 swimming = (b->flags & MV_BODY_SWIM) != 0;
  u32 st = mv_state_of(b);
  MvNearEntry n = {.feet = b->pos, .pos = b->pos, .yaw = b->yaw, .look = lk->v, .owner = g->owner, .class_id = class_id, .moving = (b->flags & MV_BODY_MOVING) != 0 && !swimming};
  if (st == MV_STATE_WAVE || st == MV_STATE_CHEER)
    n.emote = (st == MV_STATE_WAVE ? MV_EMOTE_WAVE : MV_EMOTE_CHEER) + 1u;
  else if (st)
    n.emote = MV_EMOTE_DANCE + st;
  else if (et < 1.6f && seq)
    n.emote = ((b->flags >> MV_BODY_EMOTE_ID_SHIFT) & 0x3fu) + 1u;
  if (swimming) {
    n.emote = MV_EMOTE_SWIM + 1u;
    n.feet.y += 1.05f; // the body rides the surface, not the bed
  }
  n.phase = now * ((b->flags & MV_BODY_WALK) ? 7.0f : 11.0f) + (f32)g->owner * 2.0f + (f32)g->id;
  return n;
}

// any lane: one ghost's tracking for this frame (`w` takes the structural commands); the system and the test's serial reference both call it
hz_internal void mv_track_one(EcsWorld *w, MvCrowdView *v, EcsEntity e, MvTrack *t, const MvBody *b, const MvLook *lk, const NetGhost *g, const MvUnit *un) {
  MvCrowdDraw *c = v->draw;
  u32 id = g->id;
  NetTick upd = 0;
  u32 tier = un ? (u32)NETCODE_TIER_NEAR : (u32)netcode_client_ghost_tier(v->nc, id, &upd);
  if (id >= MV_MAX_GHOSTS || tier == NETCODE_TIER_NONE) {
    mv_track_unbody(v, t);
    return;
  }
  u32 class_id = un ? un->class_id : mv_look_class(lk);
  v3 pos = b->pos;
  if (tier == NETCODE_TIER_NEAR) {
    u32 seq = (b->flags >> MV_BODY_EMOTE_SEQ_SHIFT) & 0xffu;
    if (seq != t->emote_seq) {
      t->emote_seq = seq;
      t->emote_start = v->now;
    }
    f32 et = v->now - t->emote_start;
    b32 dead = un && (un->flags & MV_UNIT_DEAD);
    if (v->hide_own && g->owner == 1u) {
      mv_track_unbody(v, t);
      return;
    }
    u32 female = (lk->v >> 2) & 1u;
    // a player of either class wears only the hero body, on its own clips, painted as it is (the procedural figure until it is resident); walkers wear the walker bodies
    u32 slot = un ? MV_TIER_SLOT(female ? MVT_HERO_F : MVT_HERO_M) : mv_body_slot(class_id, female);
    v3 d = v3_sub(pos, v->hero);
    f32 d2 = d.x * d.x + d.y * d.y + d.z * d.z;
    b32 entering = mv_track_body(v, e, t, slot, v->bodies->ready[slot], d2 <= MV_HUMAN_BODY_NEAR_M * MV_HUMAN_BODY_NEAR_M, d2 > MV_HUMAN_BODY_LEAVE_M * MV_HUMAN_BODY_LEAVE_M);
    if (entering) {
      MvAppearance ap = mv_appearance(lk);
      t->dressed = slot >= MV_HERO_SLOT; // a tier body is painted as it is
      t->height = ap.height / (ap.female ? 0.94f : 1.0f); // the female bodies are modelled at 0.94 already
      mv_track_dress(c, slot >= MV_HERO_SLOT ? 0 : e, slot, (u32)ap.vest | (u32)ap.legs << 8 | (u32)ap.skin << 16 | (u32)ap.sleeve << 24);
    }
    if (t->body)
      mv_track_clip(t, b, un, v, class_id, id, et, seq, dead, entering);
    f32 shadow_m = t->shadow ? MV_WALKER_SHADOW_LEAVE_M : MV_WALKER_SHADOW_M;
    t->shadow = un || d2 <= shadow_m * shadow_m;
    b32 shown = t->body && t->dressed && mv_body_ready(w, v, t); // the static figure draws until the body is instanced, posed and dressed
    t->flags = shown ? MV_TRK_SHOWN : 0u;
    atomic_u32_add_eval(&v->drawn[NETCODE_TIER_NEAR], 1u);
    u32 k = atomic_u32_add_eval(&c->near_n, 1u) - 1u;
    if (k < MV_NEAR_MAX) {
      c->listed[k] = mv_near_entry(b, lk, g, class_id, v->now, et, seq);
      if (dead) // the procedural figure lies as a sleeper
        c->listed[k].emote = MV_EMOTE_SLEEP + 1u, c->listed[k].moving = false;
      c->listed[k].skinned = shown;
      c->listed[k].slot = t->body ? t->body - 1u : slot;
      c->listed[k].entity = e;
      c->listed[k].body = mv_body_entity(v, t);
    }
    return;
  }
  mv_track_unbody(v, t);
  if (!mv_crowd_seen(v->planes, (v3){pos.x, pos.y + 0.9f, pos.z}, 3.0f))
    return;
  b32 fresh = t->stamp && t->stamp + 1u == v->frame; // tracked last frame: its step is real motion
  f32 dx = pos.x - t->last.x, dz = pos.z - t->last.z;
  if (dx != 0.0f || dz != 0.0f || !fresh) {
    if (fresh && dx * dx + dz * dz > 4.0e-6f) {
      t->yaw = m_atan2f(dx, dz);
      t->trig = (v4){m_sinf(t->yaw), m_cosf(t->yaw), m_sinf(0.5f * t->yaw), m_cosf(0.5f * t->yaw)};
    } else if (!t->stamp) {
      t->yaw = (f32)(lk->v & 0xffu) * 0.0245f;
      t->trig = (v4){m_sinf(t->yaw), m_cosf(t->yaw), m_sinf(0.5f * t->yaw), m_cosf(0.5f * t->yaw)};
    }
  }
  if (fresh)
    t->speed += (m_minf(m_sqrtf(dx * dx + dz * dz) / m_maxf(v->dt, 1.0e-4f), 8.0f) - t->speed) * m_minf(v->dt * 6.0f, 1.0f);
  else
    t->speed = 0.0f;
  t->last = pos;
  t->stamp = v->frame;
  MvAppearance ap = mv_appearance(lk);
  MvPut put = {.d = c};
  mv_crowd_lod(&put, pos, t->trig, &ap, class_id, mv_state_of(b), t->speed, v->now * 9.0f + (f32)id, 1.0f);
  atomic_u32_add_eval(&v->drawn[tier], 1u);
}

// parallel, client: tracks every ghost with a body and a look; near ones go to the main lane's list (or take a skinned body), mid and far ones put their parts into the instance buffers with atomic slot reservations
ecs_system(mv_crowd_track, EcsInOut(MvTrack), EcsIn(MvBody), EcsIn(MvLook), EcsIn(NetGhost), EcsOptional(MvUnit), EcsResInOut(MvCrowdView),
           ecs_deps(EcsExternIn(EcsModelInstance), EcsExternIn(EcsAnimationLayer))) {
  MvCrowdView *v = ecs_sys_get_resource_mut(MvCrowdView);
  for (i32 i = 0; i < it->count; i++)
    mv_track_one(it->world, v, it->entities[i], ecs_sys_get_component_mut(MvTrack, i), ecs_sys_get_component(MvBody, i), ecs_sys_get_component(MvLook, i), ecs_sys_get_component(NetGhost, i),
                 ecs_sys_get_component_optional(MvUnit, i));
}

// parallel, client: every mob gets its tracking component once
ecs_system(mv_mob_attach, EcsWith(MvMobUnit), EcsWith(MvMobPath), EcsNot(MvNpcUnit), EcsNot(MvTrack)) {
  mv_track_attach_all(it, (MvTrack){.atk_t0 = -1000.0f, .hit_t0 = -1000.0f, .die_t0 = -1000.0f});
}

#define MV_CRITTER_CALL_M 28.0f // a critter this near the camera calls about once in four of these windows
#define MV_CRITTER_CALL_S 5.0f
#define MV_MOB_BODY_NEAR_M 60.0f // a mob with a skinned model takes it this close and keeps it to the leave distance
#define MV_MOB_BODY_LEAVE_M 70.0f

// parallel, client: the mobs at the interpolation tick; the ones in reach of the camera take their skinned model, the rest go to the main lane's figure builder
ecs_system(mv_wolf_collect, EcsInOut(MvTrack), EcsIn(MvMobPath), EcsIn(MvMobUnit), EcsResInOut(MvCrowdView), ecs_deps(EcsExternIn(EcsModelInstance), EcsExternIn(EcsAnimationLayer))) {
  MvCrowdView *v = ecs_sys_get_resource_mut(MvCrowdView);
  MvCrowdDraw *c = v->draw;
  for (i32 i = 0; i < it->count; i++) {
    const MvMobPath *path = ecs_sys_get_component(MvMobPath, i);
    const MvMobUnit *u = ecs_sys_get_component(MvMobUnit, i);
    MvTrack *t = ecs_sys_get_component_mut(MvTrack, i);
    if (u->state == MV_MOB_GONE) {
      mv_track_unbody(v, t);
      continue;
    }
    u32 family = u->family % MV_FAMILIES;
    v3 pos = mv_path_pos_f(v->terrain, path, v->draw_tick, v->draw_frac);
    f32 yaw = mv_path_yaw(path, v->draw_tick);
    b32 moving = path->speed_cms != 0u && net_tick_since(v->draw_tick, mv_path_end(path)) < 0, dead = u->state == MV_MOB_DEAD;
    if (dead && t->seen_dead && t->body)
      pos = t->last; // a corpse is pinned where it first lay, whatever the path says
    FfFigure figure = ff_mob_figure(u->monster_id);
    u32 slot = figure == FF_FIG_COUNT ? mv_creature_slot(family) : UINT32_MAX;
    b32 usable = slot != UINT32_MAX && v->bodies->ready[slot];
    v3 d = v3_sub(pos, v->eye);
    f32 d2 = d.x * d.x + d.y * d.y + d.z * d.z;
    b32 entering = mv_track_body(v, it->entities[i], t, slot, usable, d2 <= MV_MOB_BODY_NEAR_M * MV_MOB_BODY_NEAR_M && mv_crowd_seen(v->planes, (v3){pos.x, pos.y + 0.5f, pos.z}, 1.5f),
                                 d2 > MV_MOB_BODY_LEAVE_M * MV_MOB_BODY_LEAVE_M);
    f32 speed = (f32)path->speed_cms * 0.01f;
    const MvCreatureSpec *sp = slot != UINT32_MAX ? &mv_creature_specs[slot - MV_BODY_SLOTS] : NULL;
    if ((sp || figure != FF_FIG_COUNT) && u->strike_tick && u->strike_tick != t->strike_key) {
      t->strike_key = u->strike_tick; // the bite resolves at that tick: the clip starts so its contact lands there
      t->atk_t0 = v->now + ((f32)net_tick_since(u->strike_tick, v->draw_tick) - v->draw_frac) / (f32)MV_TICK_HZ - (sp ? sp->contact : 0.16f);
      u32 h = (u->strike_tick ^ path->home_ref * 0x9e3779b9u) * 0x85ebca6bu;
      if (((h ^ (h >> 15)) * 0xc2b2ae35u >> 28) < 9u) // most bites, not every one, come with a snarl
        mv_sev_push(v->sev, MV_SEV_MOB_VOICE, family, pos);
    }
    if (dead && !t->seen_dead && t->alive_seen)
      mv_sev_push(v->sev, MV_SEV_MOB_DIE, family, pos);
    t->alive_seen |= !dead;
    if (!dead && mv_family_critter(family) && d2 < MV_CRITTER_CALL_M * MV_CRITTER_CALL_M) { // a hen, a sheep or a cow near the camera calls now and then
      f32 off = (f32)(path->home_ref % 97u) * 0.0731f * MV_CRITTER_CALL_S, k1 = m_floorf((v->now + off) / MV_CRITTER_CALL_S), k0 = m_floorf((v->now - v->dt + off) / MV_CRITTER_CALL_S);
      if (k1 != k0 && (((u32)k1 ^ path->home_ref) * 2654435761u >> 30) == 0u)
        mv_sev_push(v->sev, MV_SEV_MOB_VOICE, family, pos);
    }
    f32 size = mv_families[family].size, rate = 1.0f, start = t->phase, ca = v->now - t->atk_t0, ch = v->now - t->hit_t0, key = 0.0f;
    if (dead && !t->seen_dead)
      t->die_t0 = t->body && !entering ? v->now : v->now - 10.0f; // a corpse first seen lying shows the end of the death
    t->seen_dead = dead;
    f32 cd = v->now - t->die_t0;
    u32 clip = MVC_IDLE;
    b32 once = false, acts = sp && sp->acts;
    if (acts && dead) {
      clip = MVC_DEATH, once = true, start = m_minf(cd, sp->death_s), key = t->die_t0;
    } else if (acts && ca >= 0.0f && ca < sp->attack_s && !dead) {
      clip = MVC_SWORD_ATTACK, once = true, start = ca, key = t->atk_t0;
    } else if (acts && ch >= 0.0f && ch < sp->hit_s && !dead) {
      clip = MVC_HIT, once = true, start = ch, key = t->hit_t0;
    } else if (moving && !dead) {
      b32 run = acts && speed >= 3.0f;
      clip = run ? MVC_SPRINT : MVC_WALK;
      rate = sp ? m_minf(speed / ((run ? sp->run_ms : sp->walk_ms) * size), 3.2f) : 1.0f; // capped: a clip slower than the chase would blur
    }
    if (once && key != t->shot_key) {
      t->shot_key = key;
      t->shot++;
    }
    if (entering) {
      t->height = mv_families[family].size * (family == MV_FAM_CAT ? 10.0f / 3.0f : 1.0f); // the cat model stands 0.3 m and the scale is relative to it: 0.4 m result
      t->phase = (f32)(path->home_ref % 97u) * 0.173f;
      mv_track_dress(c, it->entities[i], slot, family);
    }
    if (t->body) {
      t->clip = clip;
      t->rate = rate;
      t->once = once;
      t->start = start;
    }
    t->last = pos;
    t->yaw = yaw;
    b32 shown = t->body && t->dressed && mv_body_ready(it->world, v, t); // the figure draws until the body is posed and dressed
    t->shadow = 1u;
    t->flags = (shown ? MV_TRK_SHOWN : 0u) | (dead ? MV_TRK_DEAD : 0u) | (acts ? MV_TRK_ACTS : 0u);
    if (figure != FF_FIG_COUNT) {
      if (c->figures.buf[0] && mv_crowd_seen(v->planes, (v3){pos.x, pos.y + 0.78f, pos.z}, 1.65f)) {
        f32 phase = v->now * (u->state == MV_MOB_COMBAT ? 14.0f : 9.0f) + (f32)(path->home_ref % 127u) * 1.7f;
        f32 attack = m_maxf(0, 1.0f - m_absf(ca - 0.16f) / 0.16f);
        f32 hit = m_clampf(1.0f - ch / 0.20f, 0, 1);
        ff_figure_pose(&c->figures, figure, u, pos, yaw, phase, moving, attack, hit);
      }
      continue;
    }
    u32 k = atomic_u32_add_eval(&c->wolf_n, 1u) - 1u;
    if (k >= MV_SPAWN_COUNT)
      continue;
    c->wolves[k] = (MvMobEntry){.pos = pos, .yaw = yaw, .kind = family, .moving = moving, .dead = dead, .skinned = shown, .entity = it->entities[i], .body = mv_body_entity(v, t),
                                .phase = v->now * (u->state == MV_MOB_COMBAT ? 14.0f : 9.0f) + (f32)path->home_ref * 1.7f};
  }
}


// the look and cloth of an NPC: guards and the marshal wear the guard's kit, trades and trainers their own cloth, everyone else the seeded villager's
hz_internal MvAppearance mv_npc_appearance(const MvNpcRow *row, u32 *class_id, u32 *female) {
  MvLook lk = {.v = row->look};
  b32 guard = row->kind == MV_NPC_GUARD || row->kind == MV_NPC_MARSHAL;
  lk.v = guard ? (lk.v & ~7u) : lk.v; // guards are warrior men
  MvAppearance ap = mv_appearance(&lk);
  *class_id = mv_look_class(&lk);
  *female = (lk.v >> 2) & 1u;
  switch (row->kind) {
  case MV_NPC_GUARD: ap.vest = CL_NAVY; ap.sleeve = CL_GREY; ap.legs = CL_GREY; break;
  case MV_NPC_MARSHAL: ap.vest = CL_BLUE; ap.sleeve = CL_WHITE; ap.legs = CL_NAVY; break;
  case MV_NPC_VENDOR: ap.vest = CL_ORANGE; ap.sleeve = CL_TAN; ap.legs = CL_BROWN; break;
  case MV_NPC_INN: ap.vest = CL_WHITE; ap.sleeve = CL_WHITE; ap.legs = CL_BROWN; break;
  case MV_NPC_TRAINER: ap.vest = CL_PURPLE; ap.sleeve = CL_ROSE; ap.legs = CL_NAVY; break;
  case MV_NPC_QUEST: ap.vest = CL_GREEN; ap.sleeve = CL_TAN; ap.legs = CL_PANTS; break;
  default: break;
  }
  if (row->kind == MV_NPC_CHILD)
    ap.height = (*female ? 0.94f : 1.0f) * 0.64f;
  else if (row->kind == MV_NPC_MARSHAL)
    ap.height *= 1.08f;
  return ap;
}

// parallel, client: every NPC gets its tracking component once
ecs_system(mv_npc_attach, EcsWith(MvNpcUnit), EcsWith(MvMobPath), EcsNot(MvTrack)) { mv_track_attach_all(it, (MvTrack){0}); }

// parallel, client: the NPCs at the interpolation tick; the ones in reach of the camera take a skinned body dressed in their kit, the rest go to the main lane's figure builder
ecs_system(mv_npc_collect, EcsInOut(MvTrack), EcsIn(MvMobPath), EcsIn(MvNpcUnit), EcsResInOut(MvCrowdView), ecs_deps(EcsExternIn(EcsModelInstance), EcsExternIn(EcsAnimationLayer))) {
  MvCrowdView *v = ecs_sys_get_resource_mut(MvCrowdView);
  MvCrowdDraw *c = v->draw;
  for (i32 i = 0; i < it->count; i++) {
    const MvMobPath *path = ecs_sys_get_component(MvMobPath, i);
    u32 id = ecs_sys_get_component(MvNpcUnit, i)->id % MV_NPC_COUNT;
    const MvNpcRow *row = &mv_npcs[id];
    MvTrack *t = ecs_sys_get_component_mut(MvTrack, i);
    v3 pos = mv_path_pos_f(v->terrain, path, v->draw_tick, v->draw_frac);
    t->last = pos;
    t->yaw = path->yaw;
    b32 moving = path->speed_cms != 0u && net_tick_since(v->draw_tick, mv_path_end(path)) < 0;
    u32 class_id, female;
    MvAppearance ap = mv_npc_appearance(row, &class_id, &female);
    b32 horse = row->kind == MV_NPC_HORSE;
    u32 slot = horse ? MV_SLOT_HORSE : mv_body_slot(class_id, female);
    if (!horse && mv_npc_tier[id] != MVT_NONE && v->bodies->ready[MV_TIER_SLOT(mv_npc_tier[id])])
      slot = MV_TIER_SLOT(mv_npc_tier[id]); // a named NPC wears its tier body on its own clips, painted as it is
    v3 d = v3_sub(pos, v->hero);
    f32 d2 = d.x * d.x + d.y * d.y + d.z * d.z;
    b32 entering = mv_track_body(v, it->entities[i], t, slot, v->bodies->ready[slot], d2 <= MV_HUMAN_BODY_NEAR_M * MV_HUMAN_BODY_NEAR_M, d2 > MV_HUMAN_BODY_LEAVE_M * MV_HUMAN_BODY_LEAVE_M);
    if (entering) {
      t->dressed = slot >= MV_HERO_SLOT; // a tier body is painted as it is
      t->height = horse ? 1.3f : ap.height / (female ? 0.94f : 1.0f);
      t->phase = (f32)(id % 97u) * 0.173f;
      mv_track_dress(c, slot >= MV_HERO_SLOT ? 0 : it->entities[i], slot, horse ? MV_FAMILIES + (row->look & 1u) : (u32)ap.vest | (u32)ap.legs << 8 | (u32)ap.skin << 16 | (u32)ap.sleeve << 24);
    }
    if (t->body)
      t->clip = mv_body_clip(slot, (f32)path->speed_cms * 0.01f, t->height, 0, moving, true, &t->rate);
    b32 shown = t->body && t->dressed && mv_body_ready(it->world, v, t); // the figure draws until the body is posed and dressed
    t->shadow = 1u;
    t->flags = shown ? MV_TRK_SHOWN : 0u;
    u32 k = atomic_u32_add_eval(&c->npc_n, 1u) - 1u;
    if (k >= MV_NPC_COUNT)
      continue;
    c->npcs[k] = (MvMobEntry){.pos = pos, .yaw = path->yaw, .kind = row->kind, .look = row->look, .id = id, .moving = moving, .phase = v->now * 7.0f + (f32)row->look, .skinned = shown, .slot = t->body ? t->body - 1u : slot, .entity = it->entities[i], .body = mv_body_entity(v, t)};
  }
}

// parallel, client: the skinned body of a near ghost follows its pose; it runs before the transform and renderer schedules, so a body never draws a frame behind
#define MV_STEP_HEAR_M 30.0f // a body farther than this from the camera raises no footsteps

// a near human body's heel strikes: the settled clip's phase crossed one of its contacts (mv_clip_gait.h) since last frame
hz_internal void mv_body_steps(MvBodyOf *bo, u32 clip, AnimationLayer *ly, u32 slot, v3 feet, b32 running, const MvCrowdView *cv) {
  i32 row = mv_gait_row(slot);
  if (row < 0 || !cv->sev || ly->current_index >= animation_layer_state_count(ly)) {
    bo->step_clip = UINT32_MAX;
    return;
  }
  const AnimationState *st = animation_layer_state(ly, ly->current_index);
  const MvClipSteps *cs = &mv_clip_steps[row][clip];
  if (!cs->n || !st->animation || st->animation->length <= 0.0f || m_absf(st->animation->length - cv->bodies->len[slot][clip]) > 1.0e-3f) { // mid-crossfade the settled state is still the last clip
    bo->step_clip = UINT32_MAX;
    return;
  }
  f32 len = st->animation->length, ph = st->loop ? (st->time - len * m_floorf(st->time / len)) / len : m_clampf(st->time / len, 0.0f, 1.0f);
  v3 d = v3_sub(feet, cv->eye);
  if (bo->step_clip == clip && ph != bo->step_ph && v3_dot(d, d) < MV_STEP_HEAR_M * MV_STEP_HEAR_M) {
    b32 crossed = false;
    for (u32 k = 0; k < cs->n; k++) {
      f32 at = cs->at[k];
      crossed |= ph > bo->step_ph ? (at > bo->step_ph && at <= ph) : (at > bo->step_ph || at <= ph); // the second: the loop wrapped or the clip restarted
    }
    if (crossed) // one a frame: two contacts in one frame are a hitch, not two feet
      mv_sev_push(cv->sev, MV_SEV_STEP, running ? 1u : 0u, feet);
  }
  bo->step_ph = ph;
  bo->step_clip = clip;
}

// a parked body's layer plays nothing, so the pose and skin systems pass it by; the clip of its next ghost snaps in as a first one
force_inline void mv_body_park_layer(AnimationLayer *l) {
  l->states.len = 0;
  l->current_index = 0;
  l->transition.active = false;
  l->trigger_pending = false;
  l->inertia_active = false;
}

// any lane: the ghost a pooled body is lent to, or NULL once that ghost gave it back or is gone
hz_internal const MvTrack *mv_body_owner(EcsWorld *w, const MvBodyPool *p, u32 index, EcsEntity *owner) {
  *owner = p->owner[index];
  if (!*owner || !ecs_entity_is_alive(w, *owner))
    return NULL;
  const MvTrack *t = ecs_component_get(w, *owner, MvTrack);
  return t && t->body_i == index + 1u ? t : NULL;
}

// parallel, client: each pooled body follows the ghost wearing it, or parks (hidden, its clip stopped, given back to its slot's stack after the flush); it runs before the transform and renderer schedules, so a body never draws a frame behind
ecs_system(mv_body_drive, EcsInOut(MvBodyOf), EcsInOut(WorldTransform), EcsInOut(EcsVisibility), EcsInOut(EcsAnimationRef), EcsOptional(EcsAnimationLayer), EcsResIn(AssetSystem), EcsResIn(MvCrowdView),
           ecs_deps(EcsExternIn(MvTrack), EcsExternIn(MvBody))) {
  const AssetSystem *assets = ecs_sys_get_resource(AssetSystem);
  const MvCrowdView *cv = ecs_sys_get_resource(MvCrowdView);
  const MvBodies *bodies = cv->bodies;
  MvBodyPool *pool = cv->pool;
  for (i32 i = 0; i < it->count; i++) {
    MvBodyOf *bo = ecs_sys_get_component_mut(MvBodyOf, i);
    EcsAnimationLayer *al = ecs_sys_get_component_optional_mut(EcsAnimationLayer, i);
    EcsEntity owner = 0;
    const MvTrack *t = mv_body_owner(it->world, pool, bo->index, &owner);
    if (!t) {
      if (bo->lend) {
        bo->lend = 0;
        ecs_sys_get_component_mut(EcsVisibility, i)->visible = false;
        if (al)
          mv_body_park_layer(&al->layer);
        u32 k = atomic_u32_add_eval(&pool->back_n, 1u) - 1u;
        if (k < MV_BODY_MAX)
          pool->back[k] = bo->index;
      }
      continue;
    }
    if (bo->lend != pool->lend[bo->index]) { // lent to a new ghost: its clip starts from nothing
      bo->lend = pool->lend[bo->index];
      bo->playing = 0xffu;
      bo->shot_done = t->shot;
      bo->step_clip = UINT32_MAX;
    }
    const MvBody *b = ecs_component_get(it->world, owner, MvBody);
    u32 slot = t->body - 1u;
    v3 feet = b ? b->pos : t->last; // a player's ghost, or an NPC whose pose its collect system stored
    f32 yaw = b ? b->yaw : t->yaw;
    if (b && (b->flags & MV_BODY_SWIM))
      feet.y += 1.35f; // the swim clips sink the hips: this lifts the head and shoulders out of the water
    WorldTransform *xf = ecs_sys_get_component_mut(WorldTransform, i);
    xf->position = feet;
    b32 dead = (t->flags & MV_TRK_DEAD) != 0 && !(t->flags & MV_TRK_ACTS); // a creature with a death clip lies down in it
    xf->rotation = quat_from_euler((v3){0.0f, yaw, dead ? 1.4f : 0.0f}); // a corpse lies on its side
    if (dead)
      xf->position.y += 0.1f * t->height;
    xf->scale = (v3){t->height, t->height, t->height};
    b32 shown = (t->flags & MV_TRK_SHOWN) != 0;
    if (ecs_sys_get_component(EcsVisibility, i)->visible != shown)
      ecs_sys_get_component_mut(EcsVisibility, i)->visible = shown;
    if (ecs_sys_get_component(EcsVisibility, i)->casts_shadow != (t->shadow != 0u))
      ecs_sys_get_component_mut(EcsVisibility, i)->casts_shadow = t->shadow != 0u;
    HzHandleT(AnimationBlobAsset) clip = bodies->clip[slot][t->clip];
    if (bo->playing != t->clip)
      ecs_sys_get_component_mut(EcsAnimationRef, i)->animation = blob_asset_ref_from_handle(AnimationBlobAsset, clip);
    if (!al)
      continue;
    if (bo->playing != t->clip || t->shot != bo->shot_done) {
      AnimationBlobAsset *blob = asset_get(assets, clip, AnimationBlobAsset);
      if (blob && (t->shot != bo->shot_done || !animation_layer_has_animation(&al->layer, blob)))
        animation_layer_play_ex(&al->layer, blob, ANIM_TRANSITION_CROSSFADE, t->once ? 0.08f : 0.2f, 1.0f, !t->once, t->once ? t->start : t->phase);
      bo->playing = t->clip;
      bo->shot_done = t->shot;
    }
    animation_layer_set_speed(&al->layer, t->rate);
    mv_body_steps(bo, t->clip, &al->layer, slot, feet, b && !(b->flags & MV_BODY_WALK) && (b->flags & MV_BODY_MOVING), cv);
  }
}

// parallel, client: every ghost with a body and a look gets its tracking component, once, as one set block per task
ecs_system(mv_track_attach, EcsWith(MvBody), EcsWith(MvLook), EcsWith(NetGhost), EcsNot(MvTrack)) { mv_track_attach_all(it, (MvTrack){0}); }
