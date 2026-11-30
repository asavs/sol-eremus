// The village's people: scene ghosts like the wolves, still or walking a route the server drives as splines

#define MV_SCENE_NPCS 0x4d5657304e5043ull
#define MV_NPC_STABLE_BASE 5000ull
#define MV_NPC_WALK_M (2.5f * MV_YD)

enum { MV_NPC_CIVIL = 0, MV_NPC_GUARD, MV_NPC_VENDOR, MV_NPC_INN, MV_NPC_TRAINER, MV_NPC_QUEST, MV_NPC_HORSE, MV_NPC_CHILD, MV_NPC_MARSHAL };

// the server's plan for one NPC: the route point it is walking to, and how long it waits there
typedef struct MvNpcBrain {
  MvMobPath truth;
  v3 home;
  u32 cur;
  i32 dir;
  u32 wait_until;
  u32 waiting;
  u32 seed;
  u32 next_wander;
  u32 floored; // the floor ray has landed it
} MvNpcBrain;
ECS_COMPONENT_TYPEDEF(MvNpcBrain);

// both worlds: the same NPCs in table order, so the client copy is the baseline the server ghosts diff against
hz_internal void mv_npcs_spawn(EcsWorld *w, const MvTerrain *t, b32 server, EcsEntity *out) {
  for (u32 k = 0; k < MV_NPC_COUNT; k++) {
    const MvNpcRow *row = &mv_npcs[k];
    f32 y = mv_terrain_y(t, row->x, row->z); // the server's floor ray (mv_npc_floor) lifts it onto its floor on the first tick
    v3 pos = mv_grid3((v3){row->x, y, row->z}, MV_GRID);
    f32 yaw = mv_grid(row->yaw, MV_ANGLE_GRID);
    EcsEntity e = ecs_entity_create(w);
    ecs_component_set(w, e, MvMobPath, {.from = pos, .to = {pos.x, pos.z}, .start_tick = 0, .speed_cms = 0, .yaw = yaw});
    ecs_component_set(w, e, MvNpcUnit, {.id = k});
    ecs_component_set(w, e, EcsStableId, {MV_NPC_STABLE_BASE + k});
    ecs_component_set(w, e, NetGhost, {.type = NET_GHOST_ID(MvNpcGhost)});
    if (server)
      ecs_component_set(w, e, MvNpcBrain,
                        {.truth = (MvMobPath){.from = pos, .to = {pos.x, pos.z}, .yaw = yaw}, .home = pos, .dir = 1, .seed = mv_hash(k + 4001u),
                         .next_wander = 300u + mv_hash(k) % 900u, .waiting = row->route == 255u});
    out[k] = e;
  }
}

// the furniture box under (x, z) that `y` lies in or on, if any: its lowest point there
hz_internal b32 mv_furn_hit(const MvFurniture *f, f32 x, f32 y, f32 z, f32 *bottom) {
  for (u32 i = 0; i < f->n; i++) {
    const MvObb *o = &f->items[i];
    v3 l = quat_rotate(quat_conjugate(o->rot), v3_sub((v3){x, y, z}, o->c));
    if (m_absf(l.x) <= o->half.x + 0.02f && l.y <= o->half.y + 0.02f && l.y > 0.03f - o->half.y && m_absf(l.z) <= o->half.z + 0.02f) { // its bottom face is the floor it stands on
      v3 ax = quat_rotate(o->rot, (v3){0.0f, 1.0f, 0.0f});
      *bottom = o->c.y - o->half.y * m_absf(ax.y) - 0.02f;
      return true;
    }
  }
  return false;
}

// a body standing at (x, floor, z) overlaps a piece of furniture
hz_internal b32 mv_furn_in_body(const MvFurniture *f, f32 x, f32 z, f32 floor) {
  for (u32 i = 0; i < f->n; i++) {
    const MvObb *o = &f->items[i];
    if (m_absf(o->c.x - x) > o->half.x + o->half.z + 1.0f || m_absf(o->c.z - z) > o->half.x + o->half.z + 1.0f)
      continue;
    for (u32 k = 0; k < 3u; k++) {
      v3 l = quat_rotate(quat_conjugate(o->rot), v3_sub((v3){x, floor + 0.15f + 0.7f * (f32)k, z}, o->c));
      if (m_absf(l.x) <= o->half.x + 0.25f && m_absf(l.y) <= o->half.y && m_absf(l.z) <= o->half.z + 0.25f)
        return true;
    }
  }
  return false;
}

// the bodies a floor ray has found to be furniture and now looks past
typedef struct MvRaySkip {
  EcsEntity e[8];
  u32 n;
} MvRaySkip;

hz_internal b32 mv_ray_keep(EcsEntity e, void *ctx) {
  const MvRaySkip *k = ctx;
  for (u32 i = 0; i < k->n; i++)
    if (k->e[i] == e)
      return false;
  return true;
}

// the floor under (x, z) between hint +- a storey: the first surface a ray down meets that is not furniture and not inside a solid, if a body fits on it (nothing within 1.7 m above)
hz_internal b32 mv_floor_at(const EcsPhysicsWorld *pw, const MvFurniture *f, f32 x, f32 z, f32 hint, f32 *y) {
  MvRaySkip skip = {0};
  EcsPhysicsQuery q = {.filter = PHYSICS_QUERY_FILTER_ALL, .fn = mv_ray_keep, .ctx = &skip};
  EcsPhysicsHit hit;
  f32 bottom;
  for (;;) {
    if (!ecs_physics_raycast(pw, (v3){x, hint + 1.6f, z}, (v3){x, hint - 3.0f, z}, &q, &hit))
      return false;
    if (!mv_furn_hit(f, x, hit.hit.point.y, z, &bottom))
      break;
    if (skip.n == 8u)
      return false;
    skip.e[skip.n++] = hit.entity;
  }
  if (hit.hit.fraction <= 1.0e-4f)
    return false; // the ray starts in a wall or a building's solid
  *y = hit.hit.point.y;
  return !ecs_physics_raycast(pw, (v3){x, *y + 0.1f, z}, (v3){x, *y + 1.7f, z}, &q, &hit);
}

// a body's width of the same floor round (x, z) (no step over 12 cm), and no furniture in the body
hz_internal b32 mv_floor_clear_at(const EcsPhysicsWorld *pw, const MvFurniture *f, f32 x, f32 z, f32 floor) {
  f32 ny;
  if (mv_furn_in_body(f, x, z, floor))
    return false;
  for (u32 n = 0; n < 4u; n++)
    if (!mv_floor_at(pw, f, x + (n == 0 ? 0.22f : n == 1 ? -0.22f : 0.0f), z + (n == 2 ? 0.22f : n == 3 ? -0.22f : 0.0f), floor, &ny) || m_absf(ny - floor) >= 0.12f) // a step or a ledge, not a slope
      return false;
  return true;
}

#define MV_FLOOR_RINGS 14u
#define MV_FLOOR_SPOKES 16u
// the nearest spot to (x, z) with clear floor round it on `floor`, the station's own floor
hz_internal b32 mv_floor_clear(const EcsPhysicsWorld *pw, const MvFurniture *f, f32 x, f32 z, f32 floor, v3 *out) {
  for (u32 k = 0; k < MV_FLOOR_RINGS * MV_FLOOR_SPOKES; k++) {
    f32 r = 0.3f + 0.2f * (f32)(k / MV_FLOOR_SPOKES), a = (f32)(k % MV_FLOOR_SPOKES) * (2.0f * M_PI / (f32)MV_FLOOR_SPOKES), px = x + m_cosf(a) * r, pz = z + m_sinf(a) * r, y;
    if (mv_floor_at(pw, f, px, pz, floor, &y) && m_absf(y - floor) < 0.03f && mv_floor_clear_at(pw, f, px, pz, y)) {
      *out = (v3){px, y, pz};
      return true;
    }
  }
  return false;
}

// server, the first tick the static world answers rays: every NPC stands on the floor under it (the inn's decks, the smithy's boards, the ground), looking through
// furniture; a station on furniture or in a solid moves to the nearest clear spot of the same floor (the data flags the ones placed on props)
ecs_system(mv_npc_floor, EcsInOut(MvMobPath), EcsInOut(MvNpcBrain), EcsIn(MvNpcUnit), EcsResIn(EcsPhysicsWorld), EcsResIn(MvFurniture), EcsResIn(MvSide)) {
  const EcsPhysicsWorld *pw = ecs_sys_get_resource(EcsPhysicsWorld);
  const MvFurniture *f = ecs_sys_get_resource(MvFurniture);
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  for (i32 i = 0; i < it->count; i++) {
    if (ecs_sys_get_component(MvNpcBrain, i)->floored)
      continue;
    const MvNpcRow *row = &mv_npcs[ecs_sys_get_component(MvNpcUnit, i)->id];
    f32 ground = mv_terrain_y(t, row->x, row->z), hint = (row->route != 255u || row->wander_m) ? ground : m_maxf(row->y, ground), y = hint; // the walkers' routes are out of doors
    EcsPhysicsQuery q = {.filter = PHYSICS_QUERY_FILTER_ALL};
    EcsPhysicsHit hit;
    if (!ecs_physics_raycast(pw, (v3){row->x, ground + 50.0f, row->z}, (v3){row->x, ground - 50.0f, row->z}, &q, &hit))
      continue; // the static world has no bodies yet
    b32 floor_ok = mv_floor_at(pw, f, row->x, row->z, hint, &y);
    b32 clear = floor_ok && !row->on_prop && mv_floor_clear_at(pw, f, row->x, row->z, y);
    v3 at = {row->x, y, row->z};
    if (!clear && !mv_floor_clear(pw, f, row->x, row->z, y, &at))
      log_warn("npc floor: % has no clear floor within 3 m", fmt_cstr(row->name));
    at = mv_grid3(at, MV_GRID);
    MvNpcBrain *b = ecs_sys_get_component_mut(MvNpcBrain, i);
    MvMobPath *p = ecs_sys_get_component_mut(MvMobPath, i);
    b->floored = 1;
    b->home = at;
    b->truth.from = at;
    b->truth.to = (v2){at.x, at.z};
    p->from = at;
    p->to = (v2){at.x, at.z};
    f32 moved = m_sqrtf((at.x - row->x) * (at.x - row->x) + (at.z - row->z) * (at.z - row->z));
    if (!clear && !row->on_prop)
      log_warn("npc floor: % stood on furniture or in a solid the data does not flag; moved % m", fmt_cstr(row->name[0] ? row->name : "villager"), fmt_f32_p(moved, 2));
  }
}

// server: routes walk point to point at the walking pace; the loose children wander a few metres from where they stand
#define MV_NPC_TALK_HOLD (2u * MV_TICK_HZ) // a walker stands this long after the last tick a window was open on it
#define MV_NPC_TALK_M 9.0f                // a window this far away holds no one (it closes on the client well before)

// the player, if any, holding a window open on NPC `e` near `at`
hz_internal i32 mv_npc_talker(const MvPlayers *pl, EcsEntity e, v3 at) {
  for (u32 k = 0; k < pl->count; k++)
    if (pl->talk[k] == e && pl->alive[k] && mv_flat_dist(pl->pos[k], at) <= MV_NPC_TALK_M)
      return (i32)k;
  return -1;
}

ecs_system(mv_npc_ai, EcsInOut(MvMobPath), EcsInOut(MvNpcBrain), EcsIn(MvNpcUnit), EcsResIn(NetSimTime), EcsResIn(MvSide), EcsResIn(MvPlayers)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  const MvPlayers *pl = ecs_sys_get_resource(MvPlayers);
  for (i32 i = 0; i < it->count; i++) {
    MvNpcBrain *b = ecs_sys_get_component_mut(MvNpcBrain, i);
    const MvNpcRow *row = &mv_npcs[ecs_sys_get_component(MvNpcUnit, i)->id];
    MvMobPath *p = &b->truth;
    v3 here = mv_path_pos(t, p, tick);
    i32 talker = (row->route != 255u || row->wander_m) ? mv_npc_talker(pl, it->entities[i], here) : -1;
    if (talker >= 0) { // the walker stops and turns to whoever talks to it, then carries on to the same point
      if (p->speed_cms != 0u || p->yaw != mv_grid(m_atan2f(pl->pos[talker].x - here.x, pl->pos[talker].z - here.z), MV_ANGLE_GRID))
        mv_path_go(t, p, here, pl->pos[talker], 0.0f, tick);
      if (row->route != 255u) {
        b->waiting = 1;
        b->wait_until = tick + MV_NPC_TALK_HOLD;
      } else {
        b->next_wander = tick + MV_NPC_TALK_HOLD;
      }
      *ecs_sys_get_component_mut(MvMobPath, i) = *p;
      continue;
    }
    if (row->route != 255u) {
      const MvRouteRow *r = &mv_routes[row->route];
      if (!b->waiting && net_tick_since(tick, mv_path_end(p)) >= 0) {
        b->waiting = 1;
        b->wait_until = tick + mv_route_points[r->first + b->cur].wait_s * MV_TICK_HZ;
        i32 nx = (i32)b->cur + b->dir;
        if (nx < 0 || nx >= (i32)r->count) {
          if (r->pingpong) {
            b->dir = -b->dir;
            nx = (i32)b->cur + b->dir;
          } else {
            nx = nx < 0 ? (i32)r->count - 1 : 0;
          }
        }
        b->cur = (u32)nx;
      }
      if (b->waiting && net_tick_since(tick, b->wait_until) >= 0) {
        const MvRoutePoint *pt = &mv_route_points[r->first + b->cur];
        v3 here = mv_path_pos(t, p, tick);
        mv_path_go(t, p, here, (v3){pt->x, 0.0f, pt->z}, MV_NPC_WALK_M, tick + MV_PATH_LEAD);
        b->waiting = 0;
      }
    } else if (row->wander_m) {
      if (p->speed_cms != 0u && net_tick_since(tick, mv_path_end(p)) >= 0) {
        v3 here = mv_path_pos(t, p, tick);
        mv_path_go(t, p, here, here, 0.0f, tick);
        b->next_wander = tick + 240u + mv_hash(b->seed ^ tick) % 900u;
      } else if (p->speed_cms == 0u && net_tick_since(tick, b->next_wander) >= 0) {
        u32 r = mv_hash(((u64)b->seed << 32) ^ tick);
        f32 ang = (f32)(r & 0xffffu) / 65535.0f * 2.0f * M_PI, rad = (f32)row->wander_m * (0.3f + 0.7f * (f32)((r >> 16) & 0xffffu) / 65535.0f);
        mv_path_go(t, p, mv_path_pos(t, p, tick), (v3){b->home.x + m_sinf(ang) * rad, 0.0f, b->home.z + m_cosf(ang) * rad}, MV_NPC_WALK_M, tick + MV_PATH_LEAD);
      }
    }
    *ecs_sys_get_component_mut(MvMobPath, i) = *p;
  }
}

// main lane: the NPC the table says, with its name and title
hz_internal String mv_npc_label(const MvNpcUnit *u, Allocator *ta) {
  const MvNpcRow *row = &mv_npcs[u->id % MV_NPC_COUNT];
  if (row->title[0])
    return str_format(ta, "% <%>", fmt_cstr(row->name), fmt_cstr(row->title));
  return str_format(ta, "%", fmt_cstr(row->name));
}
