// FlyFF authority: intents enter here; combat, pickup and advancement run only on the host.
#define MV_FF_RADIUS 1.25f

hz_internal void mv_ff_award_stack(void *context, FFAward award) {
  MvMobUnit *corpse = context;
  if (!award.item_id) {
    corpse->loot_copper += (u32)award.quantity;
    return;
  }
  for (u32 i = 0; i < MV_LOOT_SLOTS; i++) {
    if (!corpse->loot_item[i]) {
      corpse->loot_item[i] = (u16)award.item_id;
      corpse->loot_count[i] = (u8)award.quantity;
      return;
    }
  }
}

hz_internal void mv_ff_xp(EcsWorld *w, EcsEntity e, i64 amount, u32 tick) {
  if (amount <= 0)
    return;
  MvUnit *u = ecs_component_get_mut(w, e, MvUnit);
  MvPurse *p = ecs_component_get_mut(w, e, MvPurse);
  MvFeed *feed = ecs_component_get_mut(w, e, MvFeed);
  FFProgress gain = ff_gain_xp((FFProgress){(i32)u->level, p->xp, (i32)p->stat_points, (i32)p->skill_points}, amount, u->job);
  p->xp = (u32)gain.xp;
  p->stat_points = (u32)gain.stat_points;
  p->skill_points = (u32)gain.skill_points;
  mv_feed_push(feed, 0, 0, (i32)amount, MV_RES_XP, tick);
  if ((u32)gain.level > u->level) {
    u->level = (u32)gain.level;
    mv_ff_pools(u, p, true);
    mv_feed_push(feed, 0, 0, gain.level, MV_RES_LEVEL, tick);
  }
}

hz_internal void mv_ff_impact(EcsWorld *w, const MvTerrain *t, const MvPlayers *players, MvFfField *field,
                              EcsEntity attacker, u32 conn, FFPlayerStats stats, u32 seq, u32 skill, u32 row, v3 pos, u32 tick) {
  EcsEntity e = field->mobs[row];
  MvMobUnit *u = ecs_component_get_mut(w, e, MvMobUnit);
  const FFMonster *m = ff_monster(u->monster_id);
  if (!m || u->state == MV_MOB_DEAD || u->state == MV_MOB_GONE || u->state == MV_MOB_EVADE)
    return;
  MvMobBrain *b = ecs_component_get_mut(w, e, MvMobBrain);
  if (b->damage_total && b->practice_pull != (stats.job_id == 3u))
    return;
  FFRolls rng = {.state = mv_hash(((u64)seq << 32) ^ b->seed ^ ((u64)conn << 16))};
  FFHit hit = ff_player_attack(stats, m, skill, 1, &rng);
  MvFeed *feed = ecs_component_get_mut(w, e, MvFeed);
  u32 ab = skill ? MV_FF_FEED_SKILL + skill : 0u;
  i32 damage = m_imin(hit.damage, u->hp);
  mv_feed_push(feed, attacker, ab, damage, hit.hit ? (hit.critical ? MV_RES_CRIT : MV_RES_HIT) : MV_RES_MISS, tick);
  if (!hit.hit || damage <= 0)
    return;
  MvFfCredit *ledger = field->credit[row];
  if (!b->damage_total) {
    b->practice_pull = stats.job_id == 3u;
    mem_zero(ledger, sizeof(field->credit[row]));
  }
  if (ledger[conn].actor != attacker)
    ledger[conn] = (MvFfCredit){.actor = attacker};
  ledger[conn].damage += (u32)damage;
  b->damage_total += (u32)damage;
  b->last_hit = pos;
  if (u->state != MV_MOB_COMBAT) {
    u->state = MV_MOB_COMBAT;
    u->target = attacker;
    b->wandering = 0;
    b->swing_next = tick + MV_TICKS(0.5f);
  }
  u->hp -= damage;
  if (u->hp > 0)
    return;
  u->state = MV_MOB_DEAD;
  u->die_tick = tick;
  u->target = 0;
  b->swing_set = 0;
  b->respawn_tick = tick + b->respawn_ticks;
  mv_path_go(t, &b->truth, pos, pos, 0, tick);
  *ecs_component_get_mut(w, e, MvMobPath) = b->truth;
  mv_feed_push(feed, attacker, ab, damage, MV_RES_KILL, tick);
  u32 best = 0;
  i32 owner_level = stats.level;
  u->tapped_by = attacker;
  for (u32 i = 0; i < players->count; i++) {
    EcsEntity claimant = players->e[i];
    const MvFfCredit *entry = &ledger[players->conn[i]];
    if (entry->actor != claimant || !entry->damage)
      continue;
    const MvUnit *unit = ecs_component_get(w, claimant, MvUnit);
    i32 level = (i32)unit->level;
    if (entry->damage > best) {
      best = entry->damage;
      owner_level = level;
      u->tapped_by = claimant;
    }
    if (!(unit->flags & MV_UNIT_DEAD))
      mv_ff_xp(w, claimant, ff_kill_xp(level, m->level, m->base_xp, entry->damage, b->damage_total,
                                      v3_distancesq(ecs_component_get(w, claimant, MvBody)->pos, pos)), tick);
  }
  FFRolls drops = {.state = mv_hash(((u64)b->seed << 32) ^ ++b->deaths)};
  ff_roll_loot(m, owner_level, &drops, mv_ff_award_stack, u);
}

hz_internal u32 mv_ff_cast(EcsWorld *w, const MvTerrain *terrain, const MvPlayers *players, MvFfField *field,
                           u32 pi, EcsEntity target, u32 slot, u32 tick, b32 release) {
  EcsEntity e = players->e[pi];
  MvUnit *u = ecs_component_get_mut(w, e, MvUnit);
  MvCaster *cs = ecs_component_get_mut(w, e, MvCaster);
  if (slot > 3u || (u->flags & MV_UNIT_DEAD))
    return MV_ERR_INVALID;
  u32 skill = mv_ff_skill_id(u->job, slot);
  const FFSkill *def = slot ? ff_skill(skill) : NULL;
  const FFSkillRank *rank = slot ? ff_rank(skill, 1) : NULL;
  if (slot && (!def || !rank || def->requires_level > (i32)u->level))
    return MV_ERR_NOT_READY;
  if (net_tick_since(cs->gcd_end, tick) > 0 || (slot && net_tick_since(cs->cd_end[slot - 1], tick) > 0))
    return MV_ERR_NOT_READY;
  if (!target || !ecs_entity_is_alive(w, target))
    return MV_ERR_NO_TARGET;
  const MvMobUnit *dst = ecs_component_get(w, target, MvMobUnit);
  const MvMobPath *path = ecs_component_get(w, target, MvMobPath);
  if (!dst || !dst->monster_id || !path || !path->home_ref || path->home_ref > MV_SPAWN_COUNT ||
      field->mobs[path->home_ref - 1] != target || dst->state >= MV_MOB_EVADE)
    return MV_ERR_INVALID;
  const MvMobBrain *brain = ecs_component_get(w, target, MvMobBrain);
  if (brain->damage_total && brain->practice_pull != (u->job == 3u))
    return MV_ERR_INVALID;
  v3 anchor = mv_path_pos(terrain, path, tick);
  MvBody *body = ecs_component_get_mut(w, e, MvBody);
  if (!ff_in_reach(v3_distancesq(body->pos, anchor), 2.0f, MV_FF_RADIUS, MV_FF_RADIUS))
    return MV_ERR_RANGE;
  if (rank && (u->fp < m_imax(0, rank->fp) || u->mp < m_imax(0, rank->mp)))
    return MV_ERR_POWER;
  if (!release && rank && rank->loaded_cast_ms > 0) {
    cs->cast_start = tick;
    u->cast_ability = slot;
    u->cast_end = tick + ((u32)rank->loaded_cast_ms * MV_TICK_HZ + 999u) / 1000u;
    return 0;
  }
  FFPlayerStats stats = mv_ff_stats(u, ecs_component_get(w, e, MvPurse));
  if (rank) {
    u->fp -= m_imax(0, rank->fp);
    u->mp -= m_imax(0, rank->mp);
    cs->cd_end[slot - 1] = tick + (u32)m_imax(0, rank->loaded_cooldown_ms) * MV_TICK_HZ / 1000u;
  }
  // The placeholder sword/knuckle contacts use a one-second base motion, scaled by the job and weapon.
  u32 paced = rank ? (u32)m_imax(600, rank->combo_ms) * MV_TICK_HZ / 1000u : MV_TICKS(1.0f / m_maxf(0.1f, ff_motion_speed(stats)));
  cs->gcd_end = tick + paced;
  cs->swing_next = cs->gcd_end;
  mv_swing_bump(u);
  mv_combat_touch(u, cs, tick);
  u32 seq = ++cs->action_seq;
  u32 target_row = path->home_ref - 1u;
  if (!rank || rank->radius_wu <= 0 || skill != 105u) {
    mv_ff_impact(w, terrain, players, field, e, players->conn[pi], stats, seq, skill, target_row, anchor, tick);
    return 0;
  }
  for (u32 i = 0; i < MV_SPAWN_COUNT; i++) {
    EcsEntity victim = field->mobs[i];
    if (!victim)
      continue;
    const MvMobPath *vp = ecs_component_get(w, victim, MvMobPath);
    v3 pos = mv_path_pos(terrain, vp, tick);
    if (ff_in_reach(v3_distancesq(anchor, pos), (f32)rank->radius_wu, MV_FF_RADIUS, MV_FF_RADIUS))
      mv_ff_impact(w, terrain, players, field, e, players->conn[pi], stats, seq, skill, i, pos, tick);
  }
  return 0;
}

hz_internal void mv_ff_travel(EcsWorld *w, const MvTerrain *t, EcsEntity e, f32 x, f32 z) {
  mv_body_place(ecs_component_get_mut(w, e, MvBody), ecs_component_get_mut(w, e, CharacterNet),
                (v3){x, mv_terrain_y(t, x, z) + 0.05f, z}, 0);
}

hz_internal void mv_ff_practice(EcsWorld *w, const MvTerrain *t, MvFfField *field, u32 conn, EcsEntity e, u32 tick) {
  MvUnit *u = ecs_component_get_mut(w, e, MvUnit);
  MvPurse *p = ecs_component_get_mut(w, e, MvPurse);
  MvCaster *cs = ecs_component_get_mut(w, e, MvCaster);
  MvFfPractice *saved = &field->practice[conn];
  if (u->cast_ability || (u->flags & MV_UNIT_COMBAT) || ((u->flags & MV_UNIT_DEAD) && saved->actor != e)) {
    mv_error(cs, MV_ERR_COMBAT);
    return;
  }
  if (saved->actor == e) {
    *u = saved->unit;
    *p = saved->purse;
    saved->actor = 0;
    mv_ff_travel(w, t, e, -4, -66);
  } else {
    *saved = (MvFfPractice){.actor = e, .unit = *u, .purse = *p};
    *u = (MvUnit){.level = 28, .job = 3, .weapon_id = 337};
    *p = (MvPurse){.stats = {42, 42, 15, 15}};
    mv_ff_pools(u, p, true);
    mv_ff_travel(w, t, e, 74, -54);
  }
  u->flags &= ~(MV_UNIT_AUTOATTACK | MV_UNIT_COMBAT);
  u->target = 0;
  *cs = (MvCaster){.swing_next = tick};
  for (u32 i = 0; i < MV_SPAWN_COUNT; i++)
    field->credit[i][conn].actor = 0;
}

ecs_system(mv_ff_actions, EcsIn(MvInput), EcsResInOut(MvFight), EcsResIn(MvSide), EcsResIn(MvPlayers), EcsResIn(NetSimTime),
           ecs_deps(EcsExternInOut(MvBody), EcsExternInOut(CharacterNet), EcsExternInOut(MvUnit),
                    EcsExternInOut(MvPurse), EcsExternInOut(MvCaster), EcsExternInOut(MvFeed), EcsExternInOut(MvMobUnit),
                    EcsExternInOut(MvMobPath), EcsExternInOut(MvMobBrain))) {
  const MvSide *side = ecs_sys_get_resource(MvSide);
  if (!side->flyff || side->client)
    return;
  EcsWorld *w = it->world;
  MvFfField *field = ecs_sys_get_resource_mut(MvFight)->field;
  const MvPlayers *players = ecs_sys_get_resource(MvPlayers);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    EcsEntity e = it->entities[i];
    i32 pi = mv_player_index(players, e);
    if (pi < 0)
      continue;
    const MvInput *in = ecs_sys_get_component(MvInput, i);
    MvUnit *u = ecs_component_get_mut(w, e, MvUnit);
    MvPurse *p = ecs_component_get_mut(w, e, MvPurse);
    MvCaster *cs = ecs_component_get_mut(w, e, MvCaster);
    if (net_tick_since(tick, cs->combat_end) >= 0)
      u->flags &= ~MV_UNIT_COMBAT;
    if (in->practice.count) {
      mv_ff_practice(w, side->terrain, field, players->conn[pi], e, tick);
      continue;
    }
    if (u->flags & MV_UNIT_DEAD) {
      if (in->interact.count) {
        u->flags &= ~MV_UNIT_DEAD;
        u->hp = m_imax(1, u->hp_max / 2);
        mv_ff_travel(w, side->terrain, e, u->job == 3u ? 74 : -4, u->job == 3u ? -54 : -66);
      }
      continue;
    }
    if (in->allocate.count && in->stat_index < 4u && p->stat_points) {
      u32 n = MIN(in->allocate.count, p->stat_points);
      p->stats[in->stat_index] += n;
      p->stat_points -= n;
      mv_ff_pools(u, p, false);
    }
    if (in->job_change.count && u->job == 0u && u->level == 15u && !(u->flags & MV_UNIT_COMBAT)) {
      u->job = 1u;
      u->weapon_id = 29u;
      mv_ff_pools(u, p, true);
    }
    if (!(u->flags & MV_UNIT_COMBAT) && tick % MV_TICKS(3.0f) == 0u) {
      u->hp = m_imin(u->hp_max, u->hp + m_imax(1, u->hp_max / 20));
      u->mp = m_imin(u->mp_max, u->mp + m_imax(1, u->mp_max / 15));
      u->fp = m_imin(u->fp_max, u->fp + m_imax(1, u->fp_max / 10));
    }
    const MvMobUnit *mob = in->target && ecs_entity_is_alive(w, in->target) ? ecs_component_get(w, in->target, MvMobUnit) : NULL;
    EcsEntity target = mob && mob->monster_id ? in->target : 0;
    if (u->cast_ability && (u->target != target || !mob || mob->state >= MV_MOB_EVADE || in->move.x || in->move.y)) {
      u->cast_ability = 0;
      cs->chain_slot = 0;
      mv_error(cs, MV_ERR_INTERRUPTED);
    }
    if (u->target != target || !mob || mob->state >= MV_MOB_EVADE) {
      u->flags &= ~MV_UNIT_AUTOATTACK;
      cs->chain_slot = 0;
    }
    u->target = target;
    if (!target)
      continue;
    if (mob->state == MV_MOB_DEAD && in->interact.count) {
      const MvMobPath *path = ecs_component_get(w, target, MvMobPath);
      i32 age = net_tick_since(tick, mob->die_tick);
      const MvMobBrain *brain = ecs_component_get(w, target, MvMobBrain);
      if (brain->practice_pull == (u->job == 3u) && age >= 0 && ff_can_pickup(mob->tapped_by == e, (u32)age * 1000u / MV_TICK_HZ) &&
          v3_distancesq(players->pos[pi], mv_path_pos(side->terrain, path, tick)) < MV_LOOT_RANGE * MV_LOOT_RANGE) {
        if (!mv_loot_take(ecs_component_get_mut(w, target, MvMobUnit), p, ecs_component_get_mut(w, e, MvFeed), tick))
          mv_error(cs, MV_ERR_BAG_FULL);
      }
      continue;
    }
    if (mob->state >= MV_MOB_EVADE)
      continue;
    if (u->cast_ability) {
      if (net_tick_since(tick, u->cast_end) >= 0) {
        u32 slot = u->cast_ability;
        u->cast_ability = 0;
        u32 err = mv_ff_cast(w, side->terrain, players, field, pi, target, slot, tick, true);
        if (err) {
          mv_error(cs, err);
          cs->chain_slot = 0;
        }
      }
      continue;
    }
    if (in->attack.count & 1u)
      u->flags ^= MV_UNIT_AUTOATTACK;
    if (in->action_slot.count && !cs->chain_slot) {
      cs->chain_slot = 1;
      cs->chain_target = target;
    }
    u32 slot = in->ability.count ? in->ability_slot : 0;
    b32 chain = !slot && cs->chain_slot && cs->chain_target == target && net_tick_since(tick, cs->gcd_end) >= 0;
    if (chain) {
      while (cs->chain_slot <= 3u) {
        u32 next = cs->chain_slot++;
        const FFSkill *skill = ff_skill(mv_ff_skill_id(u->job, next));
        if (skill && skill->requires_level <= (i32)u->level) {
          slot = next;
          break;
        }
      }
      if (cs->chain_slot > 3u)
        cs->chain_slot = 0;
    }
    if (slot) {
      u32 err = mv_ff_cast(w, side->terrain, players, field, pi, target, slot, tick, false);
      if (err) {
        mv_error(cs, err);
        cs->chain_slot = 0;
      }
    } else if (((u->flags & MV_UNIT_AUTOATTACK) || (in->buttons & MV_BTN_ATTACK_HELD)) && net_tick_since(tick, cs->swing_next) >= 0) {
      u32 err = mv_ff_cast(w, side->terrain, players, field, pi, target, 0, tick, false);
      if (err)
        cs->swing_next = tick + 6u;
    }
  }
}

ecs_system(mv_ff_bites, EcsIn(MvMobUnit), EcsInOut(MvMobBrain), EcsResIn(MvSide), EcsResIn(NetSimTime),
           ecs_deps(EcsExternIn(MvPurse), EcsExternInOut(MvUnit), EcsExternInOut(MvFeed), EcsExternInOut(MvCaster))) {
  if (!ecs_sys_get_resource(MvSide)->flyff)
    return;
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    MvMobBrain *b = ecs_sys_get_component_mut(MvMobBrain, i);
    if (!b->swing_set)
      continue;
    b->swing_set = 0;
    const MvMobUnit *mob = ecs_sys_get_component(MvMobUnit, i);
    const FFMonster *m = ff_monster(mob->monster_id);
    if (!m || mob->state != MV_MOB_COMBAT || mob->target != b->swing_dst || !ecs_entity_is_alive(it->world, mob->target))
      continue;
    MvUnit *u = ecs_component_get_mut(it->world, mob->target, MvUnit);
    if (!u || (u->flags & MV_UNIT_DEAD))
      continue;
    MvCaster *cs = ecs_component_get_mut(it->world, mob->target, MvCaster);
    const MvPurse *p = ecs_component_get(it->world, mob->target, MvPurse);
    MvFeed *feed = ecs_component_get_mut(it->world, mob->target, MvFeed);
    FFRolls rng = {.state = mv_hash(((u64)b->seed << 32) ^ b->swing_req_seq)};
    FFHit hit = ff_monster_attack(m, 0, mv_ff_stats(u, p), &rng);
    i32 dmg = m_imin(hit.damage, u->hp);
    u->hp -= dmg;
    mv_combat_touch(u, cs, tick);
    mv_feed_push(feed, it->entities[i], 0, dmg, hit.hit ? (hit.critical ? MV_RES_CRIT : MV_RES_HIT) : MV_RES_MISS, tick);
    if (!u->hp) {
      u->flags = (u->flags & ~(MV_UNIT_COMBAT | MV_UNIT_AUTOATTACK)) | MV_UNIT_DEAD;
      u->target = 0;
      u->cast_ability = 0;
      cs->chain_slot = 0;
      mv_feed_push(feed, it->entities[i], 0, dmg, MV_RES_DEATH, tick);
    }
  }
}
