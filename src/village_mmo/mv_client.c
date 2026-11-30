// The client's side of play: what it targets and what the results it is shown mean

#define MV_FLOAT_LIFE 1.4f

// main lane: the world position of a unit this client holds, wolves on the interpolation tick
hz_internal b32 mv_unit_pos(const MvApp *a, EcsEntity e, v3 *pos) {
  const MvMobPath *p = ecs_component_get(a->world, e, MvMobPath);
  if (p) {
    *pos = mv_path_pos_f(a->terrain, p, a->draw_tick, a->draw_frac);
    return true;
  }
  const MvBody *b = ecs_component_get(a->world, e, MvBody);
  if (b) {
    *pos = b->pos;
    return true;
  }
  return false;
}

typedef struct MvNear {
  EcsEntity e;
  f32 key;
} MvNear;

// Tab: the nearest living wolf in front of the camera within 40 yd, then outward; behind the camera last
hz_internal void mv_target_cycle(MvApp *a, v3 me, f32 cam_yaw) {
  Allocator ta = tctx_temp_allocator(NULL);
  MvNear *list = ALLOC_ARRAY_NO_ZERO(&ta, MvNear, MV_SEEN_CAP);
  u32 n = 0;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvMobUnit)), it) {
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    const MvMobUnit *units = ecs_iter_get_component(&it, MvMobUnit, 1);
    for (i32 k = 0; k < it.count && n < MV_SEEN_CAP; k++) {
      if (units[k].state >= MV_MOB_DEAD)
        continue;
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      f32 d = mv_flat_dist(p, me);
      if (d > MV_TARGET_MAX)
        continue;
      f32 front = ((p.x - me.x) * m_sinf(cam_yaw) + (p.z - me.z) * m_cosf(cam_yaw)) / m_maxf(d, 0.01f);
      list[n++] = (MvNear){it.entities[k], d + (front > 0.0f ? 0.0f : 1000.0f)};
    }
  }
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvNpcUnit)), it) { // the village's people within 10 yd follow the hostile ones
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    for (i32 k = 0; k < it.count && n < MV_SEEN_CAP; k++) {
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      f32 d = mv_flat_dist(p, me);
      if (d > 10.0f * MV_YD)
        continue;
      f32 front = ((p.x - me.x) * m_sinf(cam_yaw) + (p.z - me.z) * m_cosf(cam_yaw)) / m_maxf(d, 0.01f);
      list[n++] = (MvNear){it.entities[k], 2000.0f + d + (front > 0.0f ? 0.0f : 1000.0f)};
    }
  }
  for (u32 i = 1; i < n; i++) {
    MvNear x = list[i];
    u32 j = i;
    while (j > 0 && list[j - 1].key > x.key) {
      list[j] = list[j - 1];
      j--;
    }
    list[j] = x;
  }
  if (n == 0u) {
    a->target = 0;
    return;
  }
  u32 pick = 0;
  for (u32 i = 0; i < n; i++)
    if (list[i].e == a->target)
      pick = (i + 1u) % n;
  a->target = list[pick].e;
}

// the camera's and the plates' casts see what is drawn (the ground and the view layer, mv_view.c): never a person, never the walkers' fitted colliders
hz_internal EcsPhysicsQuery mv_camera_query(EcsWorld *w) {
  UNUSED(w);
  return (EcsPhysicsQuery){.filter = {.category = MV_LAYER_VIEW, .mask = MV_LAYER_VIEW}};
}

// a name plate, bubble or pick point is shown only when a ray from the camera reaches it without crossing the static world (a wall hides it)
hz_internal b32 mv_world_seen(MvApp *a, const Camera *cam, v3 p) {
  const EcsPhysicsWorld *pw = ecs_resource_get(a->world, EcsPhysicsWorld);
  EcsPhysicsHit hit;
  EcsPhysicsQuery q = mv_camera_query(a->world);
  return !pw || !ecs_physics_raycast(pw, cam->pos, p, &q, &hit);
}

// the world point on screen, false when it is behind the camera
hz_internal b32 mv_project(const Camera *cam, v3 p, f32 w, f32 h, v2 *out) {
  v4 clip = m4_mulv4(cam->view_proj, (v4){p.x, p.y, p.z, 1.0f});
  if (clip.w <= 0.0f)
    return false;
  camera_project_to_screen(cam->view_proj, p, w, h, &out->x);
  return true;
}

hz_internal EcsEntity mv_player_pick(MvApp *a, const Camera *cam, v2 mouse, f32 w, f32 h, f32 *best_d);

// a click: the wolf, NPC or player whose screen position is nearest the mouse within 40 px
hz_internal EcsEntity mv_target_pick(MvApp *a, const Camera *cam, v2 mouse, f32 w, f32 h) {
  EcsEntity best = 0;
  f32 best_d = 40.0f;
  for (u32 i = 0; i < a->plate_n && !best; i++) { // a click on a name plate targets its owner
    const v4 *r = &a->plate_rect[i];
    if (a->plate_ent[i] && ecs_entity_is_alive(a->world, a->plate_ent[i]) && mouse.x >= r->x && mouse.x <= r->z && mouse.y >= r->y && mouse.y <= r->w)
      best = a->plate_ent[i];
  }
  if (best)
    return best;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvMobUnit)), it) {
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    const MvMobUnit *units = ecs_iter_get_component(&it, MvMobUnit, 1);
    for (i32 k = 0; k < it.count; k++) {
      if (units[k].state == MV_MOB_GONE)
        continue;
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      p.y += ff_mob_center_y(&units[k]);
      v2 s;
      if (!mv_project(cam, p, w, h, &s) || !mv_world_seen(a, cam, p))
        continue;
      f32 d = m_sqrtf((s.x - mouse.x) * (s.x - mouse.x) + (s.y - mouse.y) * (s.y - mouse.y));
      if (d < best_d) {
        best_d = d;
        best = it.entities[k];
      }
    }
  }
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvNpcUnit)), it) {
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    for (i32 k = 0; k < it.count; k++) {
      v3 feet = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      for (u32 part = 0; part < 3u; part++) { // chest, head and knee: a counter in front hides one, not all
        v3 p = v3_add(feet, (v3){0.0f, part == 0u ? 1.0f : part == 1u ? 1.6f : 0.5f, 0.0f});
        v2 s;
        if (!mv_project(cam, p, w, h, &s) || !mv_world_seen(a, cam, p))
          continue;
        f32 d = m_sqrtf((s.x - mouse.x) * (s.x - mouse.x) + (s.y - mouse.y) * (s.y - mouse.y));
        if (d < best_d) {
          best_d = d;
          best = it.entities[k];
        }
      }
    }
  }
  EcsEntity player = mv_player_pick(a, cam, mouse, w, h, &best_d);
  return player ? player : best;
}

hz_internal b32 mv_ground_pick(MvApp *a, Camera *cam, v2 mouse, f32 w, f32 h, v3 *goal) {
  const EcsPhysicsWorld *pw = ecs_resource_get(a->world, EcsPhysicsWorld);
  if (!pw || w < 1.0f || h < 1.0f)
    return false;
  v3 from, dir;
  camera_mouse_to_ray(cam, mouse.x, mouse.y, (u32)w, (u32)h, &from, &dir);
  EcsPhysicsQuery q = mv_camera_query(a->world);
  EcsPhysicsHit hit;
  if (!ecs_physics_raycast(pw, from, v3_add(from, v3_scale(dir, MV_VIEW_RADIUS)), &q, &hit))
    return false;
  v3 p = hit.hit.point;
  if (hit.hit.normal.y < 0.65f || m_absf(p.x) > MV_PLAY_EDGE || m_absf(p.z) > MV_PLAY_EDGE)
    return false;
  *goal = p;
  return true;
}

// a corpse with anything left to take
hz_internal b32 mv_mob_lootable(const MvMobUnit *u) {
  if (u->state != MV_MOB_DEAD)
    return false;
  b32 any = u->loot_copper != 0u;
  for (u32 s = 0; s < MV_LOOT_SLOTS; s++)
    any = any || u->loot_count[s] != 0u;
  return any;
}

hz_internal b32 mv_target_ok(const MvApp *a) {
  if (!a->target || !ecs_entity_is_alive(a->world, a->target))
    return false;
  if (ecs_component_get(a->world, a->target, MvNpcUnit))
    return true;
  if (a->target != a->own_entity && ecs_component_get(a->world, a->target, MvUnit) && ecs_component_get(a->world, a->target, MvBody))
    return true; // another player: a friendly target, shown in the target frame
  const MvMobUnit *u = ecs_component_get(a->world, a->target, MvMobUnit);
  return u && u->state != MV_MOB_GONE;
}

// ---- results as text ----

// a player's name (multiplayer: the verified Kaigen Online one, else "Player n"); a walker keeps its look's
hz_internal String mv_who(EcsWorld *w, EcsEntity e, const MvLook *l) {
  String n = e ? multiplayer_name(w, e) : (String){0};
  return n.len ? n : mv_look_name_str(l);
}

hz_internal String mv_unit_name(const MvApp *a, EcsEntity e, Allocator *ta) {
  const MvMobUnit *m = ecs_component_get(a->world, e, MvMobUnit);
  if (m) {
    const FFMonster *row = ff_monster(m->monster_id);
    return cstr_to_str(row ? row->name : "Monster");
  }
  const MvNpcUnit *n = ecs_component_get(a->world, e, MvNpcUnit);
  if (n)
    return str_format(ta, "%", fmt_cstr(mv_npcs[n->id % MV_NPC_COUNT].name));
  const MvLook *l = ecs_component_get(a->world, e, MvLook);
  if (l)
    return str_format(ta, "%", fmt_str(mv_who(a->world, e, l)));
  return STR_FROM_CSTR("Unknown");
}

hz_internal void mv_chat_add(MvApp *a, f32 now, u32 kind, String text);



// a unit's own feed cursor: the newest entry this client has taken from it
typedef struct MvFeedCursor {
  u32 seq;
} MvFeedCursor;
ECS_COMPONENT_TYPEDEF(MvFeedCursor);

// the frame's fresh feed entries: filled by the gather system's lanes, taken by the main lane
typedef struct MvFeedGather {
  MvPlayEntry *entries;
  u32 count;
  const MvTerrain *terrain;
  u32 tick;
  f32 frac;
} MvFeedGather;
ECS_COMPONENT_TYPEDEF(MvFeedGather);

// main lane, before the frame's systems: the gather list emptied and the interpolation clock handed over
hz_internal void mv_feed_begin(MvApp *a) {
  MvFeedGather *g = ecs_resource_get_mut(a->world, MvFeedGather);
  *g = (MvFeedGather){.entries = a->feed_new, .terrain = a->terrain, .tick = a->draw_tick, .frac = a->draw_frac};
}

// parallel, client: every unit with a feed gets its cursor, set to the feed's newest entry (history before this client saw the unit is not replayed)
ecs_system(mv_feed_attach, EcsIn(MvFeed), EcsNot(MvFeedCursor)) {
  Allocator *al = ecs_cmd_allocator(it->world);
  u32 n = (u32)it->count;
  MvFeedCursor *init = ALLOC_ARRAY_NO_ZERO(al, MvFeedCursor, n);
  EcsEntity *ents = ALLOC_ARRAY_NO_ZERO(al, EcsEntity, n);
  for (u32 k = 0; k < n; k++) {
    init[k].seq = ecs_sys_get_component(MvFeed, (i32)k)->seq;
    ents[k] = it->entities[k];
  }
  EcsSetBlockColumn col = {.component = ecs_component_ensure(it->world, sizeof(MvFeedCursor), _Alignof(MvFeedCursor), "MvFeedCursor"), .data = init};
  ecs_set_block(it->world, &(EcsSetBlockDesc){.entities = ents, .count = n, .columns = &col, .column_count = 1});
}

// parallel, client: each new feed entry of a unit is reserved a slot in the frame's list, in the server's resolution order key
ecs_system(mv_feed_gather, EcsInOut(MvFeedCursor), EcsIn(MvFeed), EcsIn(NetGhost), EcsOptional(MvBody), EcsOptional(MvMobPath), EcsOptional(MvMobUnit), EcsResInOut(MvFeedGather)) {
  MvFeedGather *fg = ecs_sys_get_resource_mut(MvFeedGather);
  for (i32 i = 0; i < it->count; i++) {
    const MvFeed *f = ecs_sys_get_component(MvFeed, i);
    MvFeedCursor *cur = ecs_sys_get_component_mut(MvFeedCursor, i);
    u32 fresh = f->seq - cur->seq;
    if (!fresh)
      continue;
    if (fresh > MV_FEED_RING) {
      cur->seq = f->seq - MV_FEED_RING;
      fresh = MV_FEED_RING;
    }
    const MvMobPath *path = ecs_sys_get_component_optional(MvMobPath, i);
    const MvBody *body = ecs_sys_get_component_optional(MvBody, i);
    v3 pos = path ? mv_path_pos_f(fg->terrain, path, fg->tick, fg->frac) : body ? body->pos : V3_ZERO;
    b32 has_pos = path || body, mob = ecs_sys_get_component_optional(MvMobUnit, i) != NULL;
    u32 first = atomic_u32_add_eval(&fg->count, fresh) - fresh;
    for (u32 j = 0; j < fresh && first + j < MV_PLAY_CAP; j++) {
      u32 r = (cur->seq + j) % MV_FEED_RING;
      fg->entries[first + j] = (MvPlayEntry){.key = ((u64)f->tick[r] << 40) | ((u64)(mob ? 0u : 1u) << 39) | ((u64)(ecs_sys_get_component(NetGhost, i)->id & 0xfffffu) << 16) | ((u64)(cur->seq + j) & 0xffffu),
                                             .dst = it->entities[i], .src = (&f->source0)[r], .pos = pos, .has_pos = has_pos, .res = f->result[r], .ab = f->ability[r], .amt = f->amount[r]};
    }
    cur->seq = f->seq;
  }
}

// main lane: every new feed entry becomes a floating number and a log line, in the order the server resolved them,
// held until the interpolation clock reaches its tick because an owned avatar's state arrives ahead of the wolves'
hz_internal void mv_mob_flinch(MvApp *a, EcsEntity e, f32 now);

// main lane: what a result looks like in the world: a bolt and its burst for a spell, sparks for a blow, a ring for a level, motes on a corpse that holds loot
hz_internal void mv_fx_result(MvApp *a, EcsEntity src, EcsEntity own, u32 ab, u32 res, v3 at) {
  EcsWorld *w = a->world;
  v3 hit = v3_add(at, (v3){0.0f, 1.0f, 0.0f});
  if (res == MV_RES_LEVEL) {
    mv_fx_play(a->fire, w, MV_FX_LEVEL, a->own_last, 1.0f);
    return;
  }
  if (res != MV_RES_HIT && res != MV_RES_CRIT)
    return;
  f32 big = res == MV_RES_CRIT ? 1.4f : 1.0f;
  if (ab == MV_AB_FIREBALL || ab == MV_AB_FLAME_BURST || ab == MV_AB_ICE_SHARD) {
    v3 from = a->own_last;
    if (src != own && !mv_unit_pos(a, src, &from))
      from = at;
    from.y += 1.4f;
    b32 ice = ab == MV_AB_ICE_SHARD;
    mv_fx_bolt_play(a->fire, w, ice ? MV_FX_BOLT_ICE : MV_FX_BOLT_FIRE, from, hit);
    mv_fx_play(a->fire, w, ice ? MV_FX_ICE : MV_FX_FIRE, hit, big);
  } else {
    mv_fx_play(a->fire, w, MV_FX_HIT, hit, big);
  }
}

// main lane: what a result sounds like where it lands: a blade or a bite in flesh, a crit's ring, a parry's clang, a spell's burst, a hurt cry, coins in the bag
hz_internal void mv_audio_result(MvApp *a, EcsEntity src, EcsEntity dst, EcsEntity own, u32 ab, u32 res, v3 at) {
  MvAudio *s = a->snd;
  v3 hit = v3_add(at, (v3){0.0f, 1.0f, 0.0f});
  const MvMobUnit *mob = dst ? ecs_component_get(a->world, dst, MvMobUnit) : NULL;
  const MvMobUnit *biter = src ? ecs_component_get(a->world, src, MvMobUnit) : NULL;
  b32 spell = ab == MV_AB_FIREBALL || ab == MV_AB_FLAME_BURST || ab == MV_AB_ICE_SHARD;
  switch (res) {
  case MV_RES_HIT:
  case MV_RES_CRIT:
    mv_snd_play(s, spell ? (ab == MV_AB_ICE_SHARD ? MVS_FROST_HIT : MVS_FIRE_HIT) : biter ? MVS_BITE : MVS_HIT_FLESH, hit, res == MV_RES_CRIT ? 1.3f : 1.0f, true);
    if (res == MV_RES_CRIT && !spell)
      mv_snd_play(s, MVS_HIT_CRIT, hit, 1.0f, true);
    if (mob && mob->state != MV_MOB_DEAD && mv_rand01(s) < 0.35f)
      mv_snd_play(s, mv_family_voice[mob->family % MV_FAMILIES][0], hit, 0.8f, true);
    else if (!mob && dst == own && mv_rand01(s) < 0.3f)
      mv_snd_play(s, MVS_HUMAN_HURT, hit, 1.0f, true);
    break;
  case MV_RES_PARRY: mv_snd_play(s, MVS_PARRY, hit, 1.0f, true); break;
  case MV_RES_DEATH: mv_snd_play(s, MVS_HUMAN_HURT, hit, 1.2f, true); break;
  case MV_RES_LOOT: mv_snd_play(s, ab ? MVS_BAG : MVS_COINS, V3_ZERO, 1.0f, false); break;
  case MV_RES_LEVEL:
    if (dst == own)
      mv_snd_play(s, MVS_UI_CONFIRM, V3_ZERO, 1.2f, false);
    break;
  default: break;
  }
}

// main lane, about twice a second: gold motes on the corpses near the camera that still hold loot
hz_internal void mv_fx_corpses(MvApp *a, f32 now, v3 me) {
  if (!a->fire->ready || now < a->fire->corpse_next)
    return;
  a->fire->corpse_next = now + 0.9f;
  u32 shown = 0;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvMobUnit)), it) {
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    const MvMobUnit *units = ecs_iter_get_component(&it, MvMobUnit, 1);
    for (i32 k = 0; k < it.count && shown < 10u; k++) {
      if (units[k].state != MV_MOB_DEAD || (!units[k].loot_copper && !units[k].loot_count[0]))
        continue;
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      if (mv_flat_dist(p, me) > 30.0f)
        continue;
      mv_fx_play(a->fire, a->world, MV_FX_LOOT, p, 0.5f + 0.5f * mv_families[units[k].family].size);
      shown++;
    }
  }
}

hz_internal void mv_feed_play(MvApp *a, f32 now, EcsEntity own) {
  Allocator ta = tctx_temp_allocator(NULL);
  MvPlayEntry *list = a->queue;
  u32 n = a->queue_n;
  const MvFeedGather *fg = ecs_resource_get(a->world, MvFeedGather);
  for (u32 k = 0; k < fg->count && k < MV_PLAY_CAP && n < MV_PLAY_CAP; k++)
    list[n++] = fg->entries[k];
  for (u32 i = 1; i < n; i++) {
    MvPlayEntry t = list[i];
    u32 j = i;
    for (; j > 0 && list[j - 1].key > t.key; j--)
      list[j] = list[j - 1];
    list[j] = t;
  }
  u32 played = 0;
  while (played < n && net_tick_since(a->draw_tick, (u32)(list[played].key >> 40)) >= 0)
    played++;
  for (u32 i = 0; i < played; i++) {
    const MvPlayEntry p0 = list[i];
    const MvPlayEntry *p = &p0;
    EcsEntity e = p->dst, src = p->src;
    u32 res = p->res, ab = p->ab;
    i32 amt = p->amt;
    b32 mine_dealt = src == own && src != 0, mine_taken = e == own;
    String dst_name = mv_unit_name(a, e, &ta), src_name = mv_unit_name(a, src, &ta);
    const FFSkill *skill = res != MV_RES_LOOT && ab >= MV_FF_FEED_SKILL ? ff_skill(ab - MV_FF_FEED_SKILL) : NULL;
    const char *abn = skill ? skill->name : "Attack";
    String line = {0};
    switch (res) {
    case MV_RES_HIT: line = str_format(&ta, "%'s % hits % for %", fmt_str(src_name), fmt_cstr(abn), fmt_str(dst_name), fmt_i32(amt)); break;
    case MV_RES_CRIT: line = str_format(&ta, "%'s % crits % for %", fmt_str(src_name), fmt_cstr(abn), fmt_str(dst_name), fmt_i32(amt)); break;
    case MV_RES_MISS: line = str_format(&ta, "%'s % misses %", fmt_str(src_name), fmt_cstr(abn), fmt_str(dst_name)); break;
    case MV_RES_DODGE: line = str_format(&ta, "% dodges %'s %", fmt_str(dst_name), fmt_str(src_name), fmt_cstr(abn)); break;
    case MV_RES_PARRY: line = str_format(&ta, "% parries %'s %", fmt_str(dst_name), fmt_str(src_name), fmt_cstr(abn)); break;
    case MV_RES_RESIST: line = str_format(&ta, "% resists %'s %", fmt_str(dst_name), fmt_str(src_name), fmt_cstr(abn)); break;
    case MV_RES_KILL: line = str_format(&ta, "% dies", fmt_str(dst_name)); break;
    case MV_RES_DEATH: line = STR_FROM_CSTR("You die"); break;
    case MV_RES_XP: line = str_format(&ta, "You gain % experience", fmt_i32(amt)); break;
    case MV_RES_LEVEL: line = str_format(&ta, "You reach level %", fmt_i32(amt)); break;
    case MV_RES_LOOT:
      if (!ab)
        line = str_format(&ta, "You receive % Penya", fmt_i32(amt));
      else {
        const char *item = ff_item_name(ab);
        line = str_format(&ta, "You receive % x%", fmt_cstr(item ? item : "item"), fmt_i32(amt));
      }
      break;
    default: break;
    }
    if ((res == MV_RES_HIT || res == MV_RES_CRIT) && amt == 0)
      continue;
    if (res == MV_RES_HIT || res == MV_RES_CRIT)
      mv_mob_flinch(a, e, now);
    v3 heard = a->own_last;
    if (p->has_pos)
      heard = p->pos;
    else if (e && e != own)
      mv_unit_pos(a, e, &heard);
    mv_audio_result(a, src, e, own, ab, res, heard);
    if (line.len)
      mv_chat_add(a, now, MV_CHAT_COMBAT_BASE + res, line);
    if (p->has_pos && res != MV_RES_DEATH)
      mv_fx_result(a, src, own, ab, res, p->pos);
    else if (res == MV_RES_LEVEL && mine_taken)
      mv_fx_result(a, src, own, ab, res, a->own_last);
    if (p->has_pos && res != MV_RES_KILL && res != MV_RES_DEATH && !(res == MV_RES_LOOT && ab)) { // items show in the chat, copper floats
      a->floaters[a->floater_head++ % MV_FLOATERS] =
          (MvFloater){.pos = p->pos, .born = now, .amount = amt, .result = res,
                      .flags = (mine_dealt ? 1u : 0u) | (mine_taken ? 2u : 0u) | (res >= MV_RES_XP ? 4u : 0u)};
    }
  }
  for (u32 i = played; i < n; i++)
    list[i - played] = list[i];
  a->queue_n = n - played;
}

// main lane: the world's hour is a function of the server tick, so every player sees the same sky (a 30-minute day from MV_DAY_START_HOUR)
hz_internal void mv_clock_frame(MvApp *a) {
  if (!a->net)
    return;
  DayNightCycle *c = ecs_component_get_mut(a->world, a->sun, DayNightCycle);
  if (!c)
    return;
  f32 hours = MV_DAY_START_HOUR + (f32)(netcode_stats(a->net).tick % (30u * 60u * MV_TICK_HZ)) * (24.0f / (30.0f * 60.0f * (f32)MV_TICK_HZ));
  c->time_of_day = hours >= 24.0f ? hours - 24.0f : hours;
}
