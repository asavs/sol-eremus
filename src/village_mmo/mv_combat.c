// Combat: the caster's side runs in the shared schedule on both worlds; results resolve on the server in 400 ms batches

#define MV_RUSH_SPEED (25.0f * MV_YD)
#define MV_SWING_RETRY 30u

// every action takes the next number of its caster, on both worlds, and the server queues it: rolls are seeded from it, never from when the action arrived
// a swing, a struck ability or a spell let go: the unit's 8-bit counter in its flags moves, so every viewer starts the attack clip
hz_internal void mv_swing_bump(MvUnit *u) {
  u32 n = ((u->flags >> MV_UNIT_SWING_SHIFT) + 1u) & 0xffu;
  u->flags = (u->flags & ~(0xffu << MV_UNIT_SWING_SHIFT)) | (n << MV_UNIT_SWING_SHIFT);
}

hz_internal void mv_pend(MvPending *p, MvCaster *cs, b32 server, u32 ability, EcsEntity dst, u32 tick, u32 strike) {
  u32 seq = cs->action_seq++;
  if (!server || p->count >= MV_PENDING_SLOTS)
    return;
  p->seq[p->count] = seq;
  p->ability[p->count] = ability;
  p->dst[p->count] = dst;
  p->tick[p->count] = tick;
  p->strike[p->count] = strike;
  p->count++;
}

hz_internal void mv_feed_push(MvFeed *f, EcsEntity src, u32 ability, i32 amount, u32 result, u32 tick) {
  u32 k = f->seq % MV_FEED_RING;
  (&f->source0)[k] = src;
  f->ability[k] = ability;
  f->amount[k] = amount;
  f->result[k] = result;
  f->tick[k] = tick;
  f->seq++;
}

// a hostile action puts the unit in combat for 5 s
hz_internal void mv_combat_touch(MvUnit *u, MvCaster *cs, u32 tick) {
  u->flags |= MV_UNIT_COMBAT;
  cs->combat_end = tick + MV_COMBAT_TICKS;
}

// the target as this world holds it: a live mob, or none
typedef struct MvTargetView {
  const MvMobUnit *unit;
  const MvMobPath *path;
  v3 pos;
  b32 dead;
} MvTargetView;

hz_internal MvTargetView mv_target_view(EcsWorld *w, const MvTerrain *t, EcsEntity e, u32 tick) {
  MvTargetView v = {0};
  if (!e || !ecs_entity_is_alive(w, e))
    return v;
  v.unit = ecs_component_get(w, e, MvMobUnit);
  v.path = ecs_component_get(w, e, MvMobPath);
  if (!v.unit || !v.path) {
    v.unit = NULL;
    return v;
  }
  v.pos = mv_path_pos(t, v.path, tick);
  v.dead = v.unit->state == MV_MOB_DEAD || v.unit->state == MV_MOB_GONE;
  return v;
}

force_inline f32 mv_facing_dot(const MvBody *b, v3 to) {
  f32 dx = to.x - b->pos.x, dz = to.z - b->pos.z, l = m_sqrtf(dx * dx + dz * dz);
  return l < 1.0e-4f ? 1.0f : (dx * m_sinf(b->yaw) + dz * m_cosf(b->yaw)) / l;
}

// whether a ranged spell from `from` reaches `to`: no village or terrain collider between the caster's eyes and the target's body
hz_internal b32 mv_in_sight(const EcsPhysicsWorld *pw, v3 from, v3 to) {
  EcsPhysicsQuery q = {.filter = PHYSICS_QUERY_FILTER_ALL};
  EcsPhysicsHit hit;
  return !pw || !ecs_physics_raycast(pw, (v3){from.x, from.y + 1.5f, from.z}, (v3){to.x, to.y + 0.6f, to.z}, &q, &hit);
}

// 0 when the ability may start on this target, else the MvError
hz_internal u32 mv_can_use(const MvAbilityDef *def, const MvUnit *u, const MvCaster *cs, const MvBody *b, const MvTargetView *tv, u32 slot,
                           u32 tick) {
  if (u->cast_ability)
    return MV_ERR_CASTING;
  if (net_tick_since(cs->cd_end[slot], tick) > 0 || (def->gcd && net_tick_since(cs->gcd_end, tick) > 0))
    return MV_ERR_NOT_READY;
  if (!tv->unit)
    return MV_ERR_NO_TARGET;
  if (tv->dead)
    return MV_ERR_INVALID;
  if (u->power < def->cost)
    return MV_ERR_POWER;
  f32 d = mv_flat_dist(b->pos, tv->pos);
  if (def->min_range_yd > 0.0f && d < def->min_range_yd * MV_YD)
    return MV_ERR_TOO_CLOSE;
  if (def->range_yd > 0.0f) {
    if (d > def->range_yd * MV_YD)
      return MV_ERR_RANGE;
  } else if (d > MV_MELEE_RANGE + ((b->flags & MV_BODY_MOVING) ? MV_MELEE_LEEWAY : 0.0f)) {
    return MV_ERR_RANGE;
  }
  if (def->melee && mv_facing_dot(b, tv->pos) < MV_FACING_COS)
    return MV_ERR_FACING;
  if (def->cast_ticks && (b->flags & MV_BODY_MOVING))
    return MV_ERR_INTERRUPTED;
  if (def->min_range_yd > 0.0f && (u->flags & MV_UNIT_COMBAT))
    return MV_ERR_COMBAT;
  return MV_ERR_NONE;
}

// one avatar's tick of combat: both worlds run it from the same input, so a client's state equals the server's
hz_internal void mv_avatar_combat(EcsWorld *w, const MvSide *side, const EcsPhysicsWorld *pw, u32 tick, const MvInput *in, MvUnit *u, MvCaster *cs, MvBody *b,
                                  CharacterNet *m, MvPending *pend, EcsEntity self) {
  if (side->flyff)
    return;
  b32 server = !side->client;
  if (u->flags & MV_UNIT_DEAD) {
    u->cast_ability = 0;
    u->flags &= ~(MV_UNIT_AUTOATTACK | MV_UNIT_COMBAT);
    cs->rush_end = 0;
    if (in->interact.count) // the release from death is an interact on the avatar itself
      mv_pend(pend, cs, server, MV_PEND_INTERACT, self, tick, 0);
    return;
  }

  EcsEntity want = in->target;
  MvTargetView tv = mv_target_view(w, side->terrain, want, tick);
  u->target = tv.unit ? want : 0;

  if (tick % 120u == 0u && !(u->flags & MV_UNIT_COMBAT)) {
    if (u->hp < u->hp_max)
      u->hp = m_imin(u->hp_max, u->hp + m_imax(1, u->hp_max * 3 / 100));
    if (u->class_id == MV_MAGE && u->power < u->power_max && net_tick_since(tick, cs->cast_start + 300u) > 0)
      u->power = m_imin(u->power_max, u->power + 12 + (i32)u->level);
  }
  if (u->class_id == MV_WARRIOR && tick % 60u == 0u && !(u->flags & MV_UNIT_COMBAT) && u->power > 0)
    u->power--;
  if ((u->flags & MV_UNIT_COMBAT) && net_tick_since(tick, cs->combat_end) >= 0)
    u->flags &= ~MV_UNIT_COMBAT;

  if (net_tick_since(tick, cs->rush_end) < 0) {
    i32 left = net_tick_since(cs->rush_end, tick);
    f32 k = 1.0f / (f32)left;
    f32 x = b->pos.x + (cs->rush_to.x - b->pos.x) * k, z = b->pos.z + (cs->rush_to.z - b->pos.z) * k;
    mv_body_place(b, m, (v3){x, mv_terrain_y(side->terrain, x, z) + 0.05f, z}, b->yaw);
    b->flags |= MV_BODY_MOVING;
  }

  if (u->cast_ability) {
    const MvAbilityDef *def = &mv_abilities[u->cast_ability];
    b32 moved = (b->flags & MV_BODY_MOVING) || !(b->flags & MV_BODY_GROUNDED);
    if (moved) {
      mv_error(cs, MV_ERR_INTERRUPTED);
      u->cast_ability = 0;
    } else if (!tv.unit || tv.dead) {
      mv_error(cs, MV_ERR_INVALID);
      u->cast_ability = 0;
    } else if (net_tick_since(tick, u->cast_end) >= 0) {
      if (mv_flat_dist(b->pos, tv.pos) > def->range_yd * MV_YD)
        mv_error(cs, MV_ERR_RANGE);
      else {
        mv_pend(pend, cs, server, u->cast_ability, want, tick, 0);
        mv_swing_bump(u);
      }
      mv_combat_touch(u, cs, tick);
      u->cast_ability = 0;
    }
  }

  if (in->attack.count && (in->attack.count & 1u)) {
    if (u->flags & MV_UNIT_AUTOATTACK)
      u->flags &= ~MV_UNIT_AUTOATTACK;
    else if (tv.unit && !tv.dead)
      u->flags |= MV_UNIT_AUTOATTACK;
    else
      mv_error(cs, MV_ERR_NO_TARGET);
  }

  if (in->ability.count) {
    u32 ab = mv_ability_for_slot(u->class_id, in->ability_slot);
    const MvAbilityDef *def = &mv_abilities[ab];
    if (ab != MV_AB_NONE && def->level <= u->level) {
      u32 slot = mv_ability_slot(ab);
      u32 err = mv_can_use(def, u, cs, b, &tv, slot, tick);
      if (!err && def->range_yd > 0.0f && !mv_in_sight(pw, b->pos, tv.pos))
        err = MV_ERR_LOS;
      if (err) {
        mv_error(cs, err);
      } else {
        u->power -= def->cost;
        if (def->gcd)
          cs->gcd_end = tick + MV_GCD_TICKS;
        if (def->cd_ticks)
          cs->cd_end[slot] = tick + def->cd_ticks;
        if (ab == MV_AB_STRIKE) {
          cs->strike_queued = 1;
          u->flags |= MV_UNIT_AUTOATTACK;
        } else if (ab == MV_AB_RUSH) {
          f32 d = mv_flat_dist(b->pos, tv.pos), inv = 1.0f / m_maxf(d, 0.001f);
          cs->rush_to = mv_grid3((v3){tv.pos.x + (b->pos.x - tv.pos.x) * inv * MV_MOB_STAND_M, 0.0f,
                                      tv.pos.z + (b->pos.z - tv.pos.z) * inv * MV_MOB_STAND_M}, MV_GRID);
          cs->rush_end = tick + (u32)m_maxf(6.0f, d / MV_RUSH_SPEED * (f32)MV_TICK_HZ);
          mv_body_place(b, m, b->pos, m_atan2f(tv.pos.x - b->pos.x, tv.pos.z - b->pos.z));
          u->power = m_imin(u->power_max, u->power + 9);
          u->flags |= MV_UNIT_AUTOATTACK;
          mv_pend(pend, cs, server, ab, want, tick, 0);
          mv_swing_bump(u);
          mv_combat_touch(u, cs, tick);
        } else if (def->cast_ticks) {
          u->cast_ability = ab;
          cs->cast_start = tick;
          u->cast_end = tick + def->cast_ticks;
        } else {
          mv_pend(pend, cs, server, ab, want, tick, 0);
          mv_swing_bump(u);
          mv_combat_touch(u, cs, tick);
        }
      }
    }
  }

  if ((u->flags & MV_UNIT_AUTOATTACK) && !u->cast_ability && net_tick_since(tick, cs->rush_end) >= 0) {
    if (!tv.unit || tv.dead) {
      u->flags &= ~MV_UNIT_AUTOATTACK;
    } else if (net_tick_since(tick, cs->swing_next) >= 0) {
      f32 reach = MV_MELEE_RANGE + ((b->flags & MV_BODY_MOVING) ? MV_MELEE_LEEWAY : 0.0f);
      if (mv_flat_dist(b->pos, tv.pos) > reach) {
        mv_error(cs, MV_ERR_RANGE);
        cs->swing_next = tick + MV_SWING_RETRY;
      } else if (mv_facing_dot(b, tv.pos) < MV_FACING_COS) {
        mv_error(cs, MV_ERR_FACING);
        cs->swing_next = tick + MV_SWING_RETRY;
      } else {
        u32 strike = cs->strike_queued;
        cs->strike_queued = 0;
        mv_pend(pend, cs, server, strike ? MV_AB_STRIKE : MV_AB_AUTO, want, tick, strike);
        mv_swing_bump(u);
        cs->swing_next = tick + MV_TICKS(mv_weapon_speed(u->class_id));
        mv_combat_touch(u, cs, tick);
      }
    }
  }

  if (in->interact.count)
    mv_pend(pend, cs, server, MV_PEND_INTERACT, want, tick, 0);
}

// both worlds; a client only for the avatar it predicts, from the tick its prediction starts
ecs_system(mv_combat, EcsIn(MvInput), EcsInOut(MvUnit), EcsInOut(MvCaster), EcsInOut(MvBody), EcsInOut(CharacterNet), EcsInOut(MvPending), EcsResIn(NetSimTime), EcsResIn(MvSide),
           EcsResIn(EcsPhysicsWorld), EcsExternIn(MvMobPath), EcsExternIn(MvMobUnit)) {
  const MvSide *side = ecs_sys_get_resource(MvSide);
  const EcsPhysicsWorld *pw = ecs_sys_get_resource(EcsPhysicsWorld);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    if (!mv_runs_avatar(side, it->world, it->entities[i], tick))
      continue;
    mv_avatar_combat(it->world, side, pw, tick, ecs_sys_get_component(MvInput, i), ecs_sys_get_component_mut(MvUnit, i),
                     ecs_sys_get_component_mut(MvCaster, i), ecs_sys_get_component_mut(MvBody, i), ecs_sys_get_component_mut(CharacterNet, i), ecs_sys_get_component_mut(MvPending, i),
                     it->entities[i]);
  }
}

// ---- the server's batch ----

// batch ticks only: what the avatars started since the last batch joins the window
ecs_system(mv_collect, EcsInOut(MvPending), EcsIn(NetGhost), EcsIn(MvUnit), EcsIn(MvBody), EcsResIn(NetSimTime), EcsResInOut(MvFight)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  MvFight *f = ecs_sys_get_resource_mut(MvFight);
  if (tick % MV_BATCH_TICKS != 0u)
    return;
  f->tick = tick;
  for (i32 i = 0; i < it->count; i++) {
    MvPending *p = ecs_sys_get_component_mut(MvPending, i);
    const MvUnit *u = ecs_sys_get_component(MvUnit, i);
    for (u32 k = 0; k < p->count && f->count < f->cap; k++) {
      f->hits[f->count++] = (MvHit){.src = it->entities[i],
                                    .dst = (EcsEntity)p->dst[k],
                                    .key = ecs_sys_get_component(NetGhost, i)->id,
                                    .seq = p->seq[k],
                                    .ord = f->seq++,
                                    .kind = p->ability[k] == MV_PEND_INTERACT ? MV_HIT_INTERACT : MV_HIT_ABILITY,
                                    .ability = p->ability[k],
                                    .tick = p->tick[k],
                                    .strike = p->strike[k],
                                    .src_level = u->level,
                                    .src_class = u->class_id,
                                    .src_pos = ecs_sys_get_component(MvBody, i)->pos};
    }
    p->count = 0;
  }
  f->sorted = false;
}

// the window in (key, ord) order: a stable sort, so every lane count resolves it alike
hz_internal void mv_fight_sort(MvFight *f) {
  if (f->sorted)
    return;
  u32 n = f->count;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  u64 *keys = ALLOC_ARRAY_NO_ZERO(&ta.allocator, u64, n), *keys_tmp = ALLOC_ARRAY_NO_ZERO(&ta.allocator, u64, n);
  u32 *idx = ALLOC_ARRAY_NO_ZERO(&ta.allocator, u32, n), *idx_tmp = ALLOC_ARRAY_NO_ZERO(&ta.allocator, u32, n);
  for (u32 i = 0; i < n; i++) {
    keys[i] = (u64)f->hits[i].key << 32 | f->hits[i].ord;
    idx[i] = i;
  }
  const u32 *order = radix_sort_u64_auto(keys, idx, keys_tmp, idx_tmp, n, (RadixSortDesc){0}).vals;
  MvHit *sorted = ALLOC_ARRAY_NO_ZERO(&ta.allocator, MvHit, n);
  for (u32 i = 0; i < n; i++)
    sorted[i] = f->hits[order[i]];
  mem_cpy(f->hits, sorted, (u64)n * sizeof(MvHit));
  tctx_temp_allocator_end(ta);
  f->sorted = true;
}

hz_internal void mv_fight_add(MvFight *f, MvHit h) {
  if (f->count < f->cap) {
    h.ord = f->seq++;
    f->hits[f->count++] = h;
  }
}

enum { MV_ROLL_HIT, MV_ROLL_MISS, MV_ROLL_DODGE, MV_ROLL_PARRY, MV_ROLL_GLANCE, MV_ROLL_CRIT, MV_ROLL_RESIST };

// the melee table: 3% miss, 5% dodge, 5% parry, 10% glancing (white only), 5% crit
hz_internal u32 mv_melee_roll(u32 roll, b32 white) {
  if (roll < 300u)
    return MV_ROLL_MISS;
  if (roll < 800u)
    return MV_ROLL_DODGE;
  if (roll < 1300u)
    return MV_ROLL_PARRY;
  if (white && roll < 2300u)
    return MV_ROLL_GLANCE;
  if (roll >= 2300u && roll < 2800u)
    return MV_ROLL_CRIT;
  return MV_ROLL_HIT;
}

// loot a wolf leaves: copper by level, sometimes one grey item of its kind
hz_internal void mv_loot_store(MvMobUnit *u, MvLoot l) {
  mem_cpy(u->loot_item, l.item, sizeof(l.item));
  mem_cpy(u->loot_count, l.count, sizeof(l.count));
  u->loot_copper = l.copper;
}

hz_internal MvLoot mv_loot_roll(u32 seed, u32 family, u32 level) {
  UNUSED(level);
  MvLoot l = {0};
  if (family == MV_FAM_DIGGER)
    l.copper = 4u + mv_hash(seed) % 7u;
  else if (family == MV_FAM_MINER || family == MV_FAM_MARSH)
    l.copper = 5u + mv_hash(seed) % 8u;
  else if (mv_family_critter(family))
    l.copper = 1u + mv_hash(seed) % (family == MV_FAM_RABBIT || family == MV_FAM_CHICKEN || family == MV_FAM_CAT ? 3u : 6u); // a critter's pocket change
  u32 n = 0;
  if (family == MV_FAM_RABBIT && mv_hash(seed ^ 0x51ed270bu) % 100u < 25u) {
    l.item[n] = 5u; // Rabbit's Foot
    l.count[n++] = 1u;
  }
  for (u32 k = 0; k < mv_loot_span[family][1] && n < MV_LOOT_SLOTS; k++) {
    const MvLootRow *row = &mv_loot_rows[mv_loot_span[family][0] + k];
    u32 r = mv_hash(seed ^ ((k + 1u) * 0x9e3779b9u));
    if (r % 100u >= row->chance)
      continue;
    l.item[n] = row->item;
    l.count[n] = (u8)(row->min + (row->max > row->min ? (r >> 8) % (u32)(row->max - row->min + 1) : 0u));
    n++;
  }
  return l;
}

// a mob that died in this window bites no more: its queued swings are voided
hz_internal void mv_void_swings(MvFight *f, EcsEntity mob) {
  for (u32 k = 0; k < f->count; k++)
    if (f->hits[k].kind == MV_HIT_MOB_SWING && f->hits[k].src == mob)
      f->hits[k].kind = MV_HIT_VOID;
}

// a mob's death from `src`'s blow: the corpse stays where it fell, rolls its loot and gives its tapper the experience
hz_internal void mv_mob_die(const MvTerrain *t, MvFight *f, MvMobUnit *u, MvMobBrain *br, MvFeed *feed, EcsEntity self, v3 mpos, u32 tick, EcsEntity src, u32 ability, i32 dmg) {
  u->hp = 0;
  u->state = MV_MOB_DEAD;
  u->die_tick = tick;
  mv_path_go(t, &br->truth, mpos, mpos, 0.0f, tick);
  br->respawn_tick = tick + br->respawn_ticks;
  br->dot_left = 0;
  mv_loot_store(u, mv_loot_roll(br->seed ^ (br->deaths++ * 2654435761u), u->family, u->level));
  mv_feed_push(feed, src, ability, dmg, MV_RES_KILL, tick);
  if (!mv_family_critter(u->family))
    mv_fight_add(f, (MvHit){.kind = MV_HIT_XP, .dst = u->tapped_by, .src_level = u->level, .src_class = u->family});
  mv_void_swings(f, self);
}

// the avatars' effects on the wolves, in ghost order; kills raise the experience, rage and loot for the sources
ecs_system(mv_resolve_mobs, EcsInOut(MvMobUnit), EcsInOut(MvMobBrain), EcsInOut(MvFeed), EcsIn(MvMobPath), EcsIn(NetGhost),
           EcsResInOut(MvFight), EcsResIn(MvSide)) {
  MvFight *f = ecs_sys_get_resource_mut(MvFight);
  if (f->tick == 0u || f->tick % MV_BATCH_TICKS != 0u)
    return;
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  mv_fight_sort(f);
  u32 tick = f->tick;
  u32 n = f->count;
  for (i32 i = 0; i < it->count; i++) {
    MvMobUnit *u = ecs_sys_get_component_mut(MvMobUnit, i);
    MvMobBrain *br = ecs_sys_get_component_mut(MvMobBrain, i);
    MvFeed *feed = ecs_sys_get_component_mut(MvFeed, i);
    const MvFamilyDef *fam = &mv_families[u->family];
    u32 gid = ecs_sys_get_component(NetGhost, i)->id;
    EcsEntity self = it->entities[i];
    v3 mpos = mv_path_pos(t, ecs_sys_get_component(MvMobPath, i), tick);
    for (u32 k = 0; k < n; k++) {
      const MvHit *h = &f->hits[k];
      if (h->dst != self || (h->kind != MV_HIT_ABILITY && h->kind != MV_HIT_INTERACT))
        continue;
      if (h->kind == MV_HIT_INTERACT) {
        b32 mine = u->state == MV_MOB_DEAD && u->tapped_by == h->src && mv_flat_dist(h->src_pos, mpos) <= MV_LOOT_RANGE + 1.0f;
        b32 any = u->loot_copper || u->loot_count[0];
        if (mine && any)
          mv_fight_add(f, (MvHit){.kind = MV_HIT_LOOT, .dst = h->src, .src = self}); // the looter's resolve takes what its bag holds
        continue;
      }
      if (u->state == MV_MOB_DEAD || u->state == MV_MOB_GONE || u->state == MV_MOB_EVADE)
        continue;
      const MvAbilityDef *def = &mv_abilities[h->ability];
      f32 reach = (def->range_yd > 0.0f ? def->range_yd * MV_YD : MV_MELEE_RANGE) + 2.0f * MV_MELEE_LEEWAY;
      if (mv_flat_dist(h->src_pos, mpos) > reach)
        continue;
      u32 roll = mv_roll(h->seq, h->key, gid, 0u);
      b32 spell = !def->melee && h->ability != MV_AB_RUSH;
      i32 dmg = 0;
      u32 result = MV_RES_HIT;
      if (h->ability == MV_AB_RUSH) {
        br->stun_until = tick + MV_TICKS(1.0f);
        result = MV_RES_HIT;
      } else if (spell) {
        u32 r2 = mv_roll(h->seq, h->key, gid, 7919u);
        dmg = mv_roll_range(r2, def->dmg_min, def->dmg_max);
        if (roll < 400u) {
          result = MV_RES_RESIST;
          dmg = 0;
        } else if (roll < 900u) {
          result = MV_RES_CRIT;
          dmg = dmg * 3 / 2;
        }
      } else {
        u32 outcome = mv_melee_roll(roll, h->ability == MV_AB_AUTO || h->ability == MV_AB_STRIKE);
        b32 white = h->ability == MV_AB_AUTO || h->ability == MV_AB_STRIKE;
        f32 speed = mv_weapon_speed(h->src_class);
        i32 lo = mv_weapon_lo(h->src_class), hi = mv_weapon_hi(h->src_class);
        if (white)
          dmg = mv_roll_range(mv_roll(h->seq, h->key, gid, 104729u), lo, hi) +
                (i32)(mv_attack_power(h->src_class, h->src_level) / 14.0f * speed) + (h->strike ? 11 : 0);
        else
          dmg = def->dmg_max;
        dmg = (i32)((f32)dmg * mv_armor_factor(fam->armor, h->src_level));
        if (outcome == MV_ROLL_MISS || outcome == MV_ROLL_DODGE || outcome == MV_ROLL_PARRY) {
          result = outcome == MV_ROLL_MISS ? MV_RES_MISS : outcome == MV_ROLL_DODGE ? MV_RES_DODGE : MV_RES_PARRY;
          dmg = 0;
        } else if (outcome == MV_ROLL_CRIT) {
          result = MV_RES_CRIT;
          dmg *= 2;
        } else if (outcome == MV_ROLL_GLANCE) {
          dmg = dmg * 95 / 100;
        }
        if (dmg < 1 && result != MV_RES_MISS && result != MV_RES_DODGE && result != MV_RES_PARRY)
          dmg = 1;
        if (h->ability == MV_AB_GASH && result != MV_RES_MISS && result != MV_RES_DODGE && result != MV_RES_PARRY) {
          br->dot_ability = MV_AB_GASH;
          br->dot_each = 5;
          br->dot_left = 3;
          br->dot_next = tick + MV_TICKS(3.0f);
          br->dot_src = h->src;
          dmg = 0;
        }
      }
      if (h->ability == MV_AB_FIREBALL && result != MV_RES_RESIST) {
        br->dot_ability = MV_AB_FIREBALL;
        br->dot_each = 1;
        br->dot_left = 2;
        br->dot_next = tick + MV_TICKS(2.0f);
        br->dot_src = h->src;
      }
      if (h->ability == MV_AB_ICE_SHARD && result != MV_RES_RESIST)
        br->slow_until = tick + MV_TICKS(5.0f);
      mv_feed_push(feed, h->src, h->ability, dmg, result, tick);
      if (!u->tapped_by)
        u->tapped_by = h->src;
      if (u->state != MV_MOB_COMBAT) {
        u->state = MV_MOB_COMBAT;
        u->target = h->src;
        br->swing_next = tick + 30u;
      }
      if (dmg > 0 && h->src_class == MV_WARRIOR)
        mv_fight_add(f, (MvHit){.kind = MV_HIT_RAGE, .dst = h->src, .amount = (i32)((f32)dmg / mv_rage_c(h->src_level) * 7.5f + 0.5f)});
      u->hp -= dmg;
      if (u->hp <= 0) {
        mv_mob_die(t, f, u, br, feed, it->entities[i], mpos, tick, h->src, h->ability, dmg);
        break;
      }
    }
    if (u->state == MV_MOB_COMBAT && br->dot_left && net_tick_since(tick, br->dot_next) >= 0) {
      br->dot_left--;
      br->dot_next += MV_TICKS(br->dot_ability == MV_AB_GASH ? 3.0f : 2.0f);
      u->hp -= br->dot_each;
      mv_feed_push(feed, br->dot_src, br->dot_ability, br->dot_each, MV_RES_HIT, tick);
      if (u->hp <= 0)
        mv_mob_die(t, f, u, br, feed, it->entities[i], mpos, tick, br->dot_src, br->dot_ability, br->dot_each);
    }
  }
}

// a corpse's loot into a bag: the copper and every item that fits; the rest stays on the corpse, packed from slot 0. False when something stayed
hz_internal b32 mv_loot_take(MvMobUnit *corpse, MvPurse *purse, MvFeed *feed, u32 tick) {
  if (corpse->loot_copper) {
    u32 coins = MIN(corpse->loot_copper, UINT32_MAX - purse->copper);
    purse->copper += coins;
    if (coins)
      mv_feed_push(feed, 0, 0, (i32)coins, MV_RES_LOOT, tick);
    corpse->loot_copper -= coins;
  }
  u32 kept = 0;
  for (u32 s = 0; s < MV_LOOT_SLOTS; s++) {
    u32 item = corpse->loot_item[s], n = corpse->loot_count[s];
    corpse->loot_item[s] = 0;
    corpse->loot_count[s] = 0;
    if (!item)
      continue;
    if (mv_bag_add_ok(purse, item, n)) {
      mv_feed_push(feed, 0, item, (i32)n, MV_RES_LOOT, tick);
      continue;
    }
    corpse->loot_item[kept] = (u16)item;
    corpse->loot_count[kept++] = (u8)n;
  }
  return kept == 0u && !corpse->loot_copper;
}

// the effects on avatars: wolf bites, experience, rage, loot and the release from death
ecs_system(mv_resolve_avatars, EcsInOut(MvUnit), EcsInOut(MvCaster), EcsInOut(MvPurse), EcsInOut(MvFeed), EcsInOut(MvBody), EcsInOut(CharacterNet), EcsResInOut(MvFight), EcsResIn(MvSide),
           EcsExternInOut(MvMobUnit)) {
  MvFight *f = ecs_sys_get_resource_mut(MvFight);
  if (f->tick == 0u || f->tick % MV_BATCH_TICKS != 0u)
    return;
  u32 tick = f->tick;
  for (i32 i = 0; i < it->count; i++) {
    MvUnit *u = ecs_sys_get_component_mut(MvUnit, i);
    MvCaster *cs = ecs_sys_get_component_mut(MvCaster, i);
    MvPurse *purse = ecs_sys_get_component_mut(MvPurse, i);
    MvFeed *feed = ecs_sys_get_component_mut(MvFeed, i);
    MvBody *body = ecs_sys_get_component_mut(MvBody, i);
    CharacterNet *motion = ecs_sys_get_component_mut(CharacterNet, i);
    EcsEntity self = it->entities[i];
    for (u32 k = 0; k < f->count; k++) {
      const MvHit *h = &f->hits[k];
      if (h->dst != self)
        continue;
      if (h->kind == MV_HIT_INTERACT && h->src == self && (u->flags & MV_UNIT_DEAD)) {
        const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
        u->flags &= ~MV_UNIT_DEAD;
        u->hp = u->hp_max / 2;
        u->power = u->class_id == MV_MAGE ? u->power_max / 2 : 0;
        mv_body_place(body, motion, (v3){MV_GRAVEYARD_X, mv_terrain_y(t, MV_GRAVEYARD_X, MV_GRAVEYARD_Z) + 0.05f, MV_GRAVEYARD_Z}, motion->yaw);
      } else if (h->kind == MV_HIT_MOB_SWING && !(u->flags & MV_UNIT_DEAD)) {
        const MvFamilyDef *fam = &mv_families[h->src_class];
        u32 roll = mv_roll(h->seq, h->key, h->dst_gid, 0u);
        i32 dmg = mv_roll_range(mv_roll(h->seq, h->key, h->dst_gid, 31u), fam->dmg_min, fam->dmg_max);
        u32 result = MV_RES_HIT;
        if (roll < 500u) {
          result = MV_RES_MISS;
          dmg = 0;
        } else if (roll < 1000u) {
          result = MV_RES_CRIT;
          dmg *= 2;
        }
        mv_feed_push(feed, h->src, MV_AB_AUTO, dmg, result, tick);
        mv_combat_touch(u, cs, tick);
        u->hp -= dmg;
        if (dmg > 0 && u->class_id == MV_WARRIOR)
          u->power = m_imin(u->power_max, u->power + (i32)((f32)dmg / mv_rage_c(u->level) * 2.5f + 0.5f));
        if (u->hp <= 0) {
          u->hp = 0;
          u->flags |= MV_UNIT_DEAD;
          u->flags &= ~(MV_UNIT_AUTOATTACK | MV_UNIT_COMBAT);
          u->cast_ability = 0;
          u->target = 0;
          mv_feed_push(feed, h->src, MV_AB_AUTO, dmg, MV_RES_DEATH, tick);
        }
      } else if (h->kind == MV_HIT_RAGE && u->class_id == MV_WARRIOR) {
        u->power = m_imin(u->power_max, u->power + h->amount);
      } else if (h->kind == MV_HIT_XP) {
        u32 gain = mv_kill_xp(u->level, h->src_level);
        u32 bonus = m_imin((i32)purse->rested, (i32)gain);
        purse->rested -= bonus;
        gain += bonus;
        if (gain > 0u)
          mv_feed_push(feed, 0, 0, (i32)gain, MV_RES_XP, tick);
        for (u32 n = mv_xp_add(u, purse, gain), lv = u->level - n + 1u; n; n--, lv++)
          mv_feed_push(feed, 0, 0, (i32)lv, MV_RES_LEVEL, tick);
        mv_quest_credit(purse, h->src_class);
      } else if (h->kind == MV_HIT_LOOT) {
        MvMobUnit *corpse = ecs_component_get_mut(it->world, h->src, MvMobUnit);
        if (corpse && !mv_loot_take(corpse, purse, feed, tick))
          mv_error(cs, MV_ERR_BAG_FULL);
      }
    }
  }
}

// last: the window is done
ecs_system(mv_fight_end, EcsResInOut(MvFight)) {
  MvFight *f = ecs_sys_get_resource_mut(MvFight);
  if (f->tick != 0u && f->tick % MV_BATCH_TICKS == 0u) {
    f->count = 0;
    f->sorted = false;
    f->tick = 0;
  }
}
