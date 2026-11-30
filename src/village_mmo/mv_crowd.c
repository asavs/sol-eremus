// The village crowd, server side: walkers play like players, on the server's navmesh between the vendors, the trainers, the plaza, the roads out and the mob edge
#include "ecs/ecs_navigation/ecs_navigation.h"

#include "mv_buildings.h"

#define MV_PLAZA_X 7.0f // the plaza before the inn door
#define MV_PLAZA_Z 0.0f
#define MV_POND_X -84.7f // the pond west of the smithy (mv_waters row 2)
#define MV_POND_Z -22.7f
#define MV_CROWD_SPAWN_TICK 256u // walkers created a tick
#define MV_POI_MAX 512u
#define MV_STAND_M2 7.0f // ground each standing walker gets: a place holds its area over this, so no spot packs into a solid mob
#define MV_PICK_TRIES 8u
#define MV_NAV_RADIUS 0.35f
#define MV_NAV_HEIGHT 1.8f

typedef enum MvPoiKind { MV_POI_NPC = 0, MV_POI_PLAZA, MV_POI_STROLL, MV_POI_FIGHT, MV_POI_FIELD, MV_POI_POND, MV_POI_YARD, MV_POI_KINDS } MvPoiKind;
typedef enum MvWalkPhase { MV_WALK_STAY = 0, MV_WALK_ASK, MV_WALK_GO } MvWalkPhase;
// percent of picks by kind: the vendors and trainers, the plaza, the roads, the mob edge, the farm field, the pond, the trainers' yard
hz_global const u8 mv_poi_weight[MV_POI_KINDS] = {28, 10, 20, 16, 12, 8, 6};

// somewhere a player goes: where it stands, what it faces, how long it stays (ticks) and how many it holds at once
typedef struct MvPoi {
  v3 pos;
  v2 look;
  f32 spread; // metres the walkers fan out around pos
  u32 kind, stay_min, stay_span, cap;
} MvPoi;

// the places walkers go, built once on the host
typedef struct MvCrowdPlan {
  MvPoi *poi;
  u32 count, capacity;
  u32 first[MV_POI_KINDS + 1u]; // the POIs are sorted by kind
} MvCrowdPlan;
ECS_COMPONENT_TYPEDEF(MvCrowdPlan);

// walkers holding each place (MvCrowdPlan order): reserved and given back with atomics from any lane
typedef struct MvCrowdHeld {
  u32 *n;
} MvCrowdHeld;
ECS_COMPONENT_TYPEDEF(MvCrowdHeld);

// a walker's plan: the server's own state, never sent
typedef struct MvWalker {
  u32 slot, seed, phase, poi;
  u32 held; // 1 + the place it holds a spot at, 0 while it only passes through
  u32 wait_until;
  NavRequestId req;
  i32 wp;
  v2 look;
} MvWalker;
ECS_COMPONENT_TYPEDEF(MvWalker);

// how many walkers the host wants and how many exist
typedef struct MvCrowd {
  u32 target, spawned;
} MvCrowd;
ECS_COMPONENT_TYPEDEF(MvCrowd);

hz_internal NavAgentKey mv_crowd_agent(void) { return (NavAgentKey){.radius = MV_NAV_RADIUS, .height = MV_NAV_HEIGHT}; }

// a walk between two places, as walkers and bots ask the navmesh for it
force_inline NavPathRequest mv_nav_path(v3 from, v3 to) { return (NavPathRequest){.start = from, .finish = to, .search_half_extents = {1.5f, 3.0f, 1.5f}, .waypoint_spacing = 1.0f, .max_los_distance = 400.0f}; }

// any lane: an asked path once the navmesh has it: 1 with its waypoints, 0 while it is still being found, -1 when there is none (the request is let go)
hz_internal i32 mv_nav_take(EcsWorld *w, NavRequestId req, const NavWaypoint **wps, i32 *count) {
  NavPathResult st = NAV_PATH_IN_PROGRESS;
  if (!ecs_navigation_result(w, req, &st, wps, count))
    return 0;
  if (st != NAV_PATH_SUCCESS || *count < 2) {
    ecs_navigation_release(w, req);
    return -1;
  }
  return 1;
}

// a place inside or this close to a building's footprint is no place to stand
hz_internal b32 mv_crowd_blocked(f32 x, f32 z, f32 margin) {
  for (u32 k = 0; k < MV_BUILDING_COUNT; k++) {
    v4 b = mv_building_box(k);
    if (x > b.x - margin && x < b.y + margin && z > b.z - margin && z < b.w + margin)
      return true;
  }
  return false;
}

// `area_m2` is the ground the place's walkers stand on: its capacity follows from it
hz_internal void mv_poi_add(MvCrowdPlan *p, u32 kind, v3 pos, v2 look, f32 spread, f32 area_m2, f32 stay_s, f32 span_s) {
  if (p->count >= MV_POI_MAX)
    return;
  u32 cap = (u32)m_maxf(1.0f, m_floorf(area_m2 / MV_STAND_M2 + 0.5f));
  p->poi[p->count++] = (MvPoi){.pos = pos, .look = look, .spread = spread, .kind = kind, .stay_min = (u32)(stay_s * (f32)MV_TICK_HZ), .stay_span = 1u + (u32)(span_s * (f32)MV_TICK_HZ), .cap = cap};
  p->capacity += cap;
}

hz_internal void mv_poi_ground(MvCrowdPlan *p, const MvTerrain *t, u32 kind, v2 at, v2 look, f32 spread, f32 stay_s, f32 span_s) {
  mv_poi_add(p, kind, (v3){at.x, mv_terrain_y(t, at.x, at.y), at.y}, look, spread, M_PI * spread * spread, stay_s, span_s);
}

// host, main lane, once: the navmesh over the village and its edge, and the places walkers go
hz_internal void mv_crowd_nav_init(EcsWorld *w, const MvTerrain *t, Allocator *al, NavAgentKey agent) {
  aabb bounds = {{-115.0f, -12.0f, -115.0f}, {115.0f, 40.0f, 125.0f}};
  NavConfig c = nav_config_default(bounds);
  c.cell_size = 0.3f;
  c.cell_height = 0.1f;
  c.agent_climb = 0.45f;
  c.tile_size_cells = 64;
  ecs_navigation_init(w, &(EcsNavigationInitDesc){.bounds = bounds, .class_template = c, .max_requests = 2048, .tiles_per_frame = 64});
  ecs_navigation_register_agent(w, agent);
  MvCrowdPlan p = {.poi = ALLOC_ARRAY(al, MvPoi, MV_POI_MAX)};
  for (u32 i = 0; i < MV_NPC_COUNT; i++) {
    const MvNpcRow *n = &mv_npcs[i];
    // the vendors, trainers, guards and keepers in the village: not the far road guards, the horses, the pets or the cellar
    if (!n->name[0] || n->kind == 6u || n->kind == 7u || n->y < -3.0f || m_absf(n->x) > 100.0f || m_absf(n->z) > 100.0f)
      continue;
    v2 f = {m_sinf(n->yaw), m_cosf(n->yaw)};
    mv_poi_add(&p, MV_POI_NPC, (v3){n->x + f.x * 2.0f, n->y, n->z + f.y * 2.0f}, (v2){n->x, n->z}, 1.2f, 0.5f * 2.44f * (4.5f * 4.5f - 1.8f * 1.8f), 6.0f, 14.0f); // mv_poi_spot's crescent
  }
  for (u32 k = 0; k < 12u; k++) { // two rings round the plaza's centre, the outer one offset half a step
    f32 r = k < 6u ? 4.0f : 8.5f, a = ((f32)(k % 6u) + (k < 6u ? 0.0f : 0.5f)) * (2.0f * M_PI / 6.0f);
    mv_poi_ground(&p, t, MV_POI_PLAZA, (v2){MV_PLAZA_X + m_cosf(a) * r, MV_PLAZA_Z + m_sinf(a) * r}, (v2){MV_PLAZA_X, MV_PLAZA_Z}, 2.2f, 8.0f, 22.0f);
  }
  for (u32 r = 0; r < MV_ROAD_COUNT; r++) { // every road through and out of the village, a place each 9 m along it
    f32 carry = 4.0f;
    for (u32 k = 0; k + 1u < mv_roads[r].count; k++) {
      const f32 *q = mv_road_points + (mv_roads[r].first + k) * 2u;
      f32 dx = q[2] - q[0], dz = q[3] - q[1], len = m_sqrtf(dx * dx + dz * dz);
      for (; carry < len; carry += 9.0f) {
        v2 at = {q[0] + dx * carry / len, q[1] + dz * carry / len};
        if (m_absf(at.x) < 105.0f && at.y > -105.0f && at.y < 115.0f && !mv_crowd_blocked(at.x, at.y, 2.5f))
          mv_poi_ground(&p, t, MV_POI_STROLL, at, (v2){0.0f, 0.0f}, 2.5f, 2.0f, 5.0f);
      }
      carry -= len;
    }
  }
  for (u32 k = 0; k < MV_SPAWN_COUNT; k++) {
    const MvSpawnRow *s = &mv_spawns[k];
    f32 d = m_sqrtf(s->x * s->x + s->z * s->z);
    // the wolves and the tuskers nearest the village: the players fight them at the edge
    if (d > 105.0f || (s->family != MV_FAM_PUP && s->family != MV_FAM_MANGY && s->family != MV_FAM_TUSKER))
      continue;
    mv_poi_ground(&p, t, MV_POI_FIGHT, (v2){s->x - s->x / d * 5.0f, s->z - s->z / d * 5.0f}, (v2){s->x, s->z}, 3.0f, 18.0f, 25.0f);
  }
  for (f32 x = -54.0f; x <= 46.0f; x += 12.5f) // the farm field north-west of the street
    for (f32 z = 64.0f; z <= 100.0f; z += 12.0f)
      if (!mv_crowd_blocked(x, z, 5.0f))
        mv_poi_ground(&p, t, MV_POI_FIELD, (v2){x, z}, (v2){x + 3.0f, z + 9.0f}, 3.5f, 10.0f, 20.0f);
  const f32 *shore = mv_water_points + mv_waters[2].first * 2u;
  for (u32 i = 0; i < mv_waters[2].count; i += 2u) { // the pond's bank, 2.5 m out of the water, looking in
    v2 e = {shore[2u * i] - MV_POND_X, shore[2u * i + 1u] - MV_POND_Z};
    f32 l = m_sqrtf(e.x * e.x + e.y * e.y);
    if (l > 1.0f)
      mv_poi_ground(&p, t, MV_POI_POND, (v2){shore[2u * i] + e.x / l * 2.5f, shore[2u * i + 1u] + e.y / l * 2.5f}, (v2){MV_POND_X, MV_POND_Z}, 1.4f, 12.0f, 20.0f);
  }
  for (u32 k = 0; k < 3u; k++) { // the trainers' yard: one at each dummy, swinging at it (mv_world.c)
    f32 dz = k == 0u ? -5.0f : k == 1u ? 0.0f : 4.0f;
    mv_poi_add(&p, MV_POI_YARD, (v3){-40.6f, mv_terrain_y(t, -40.6f, dz), dz}, (v2){-42.0f, dz}, 0.3f, MV_STAND_M2, 12.0f, 20.0f);
  }
  for (u32 k = 0, at = 0; k < MV_POI_KINDS; k++) {
    p.first[k] = at;
    for (u32 i = at; i < p.count; i++)
      if (p.poi[i].kind == k) {
        MvPoi tmp = p.poi[at];
        p.poi[at++] = p.poi[i];
        p.poi[i] = tmp;
      }
    p.first[k + 1u] = at;
  }
  ecs_resource_set(w, MvCrowdPlan, p);
  ecs_resource_set(w, MvCrowdHeld, {.n = ALLOC_ARRAY(al, u32, MV_POI_MAX)});
}

// any lane: one spot at place `i` if it has room
hz_internal b32 mv_poi_reserve(const MvCrowdPlan *p, MvCrowdHeld *held, u32 i) {
  for (;;) {
    u32 n = held->n[i];
    if (n >= p->poi[i].cap)
      return false;
    if (atomic_u32_cas(&held->n[i], n, n + 1u) == n)
      return true;
  }
}

// any lane: gives back the spot a walker held (1 + its place, 0 for none)
hz_internal void mv_poi_release(MvCrowdHeld *held, u32 held_ref) {
  if (held_ref)
    atomic_u32_add_eval(&held->n[held_ref - 1u], (u32)-1);
}

// any lane: where a walker goes next and whether it holds a spot there; when every place it tries is full it passes along a road instead
hz_internal u32 mv_crowd_pick(const MvCrowdPlan *p, MvCrowdHeld *held, u32 h, u32 *held_out) {
  for (u32 t = 0; t < MV_PICK_TRIES; t++) {
    u32 r = mv_hash((u64)h * 0x9e3779b97f4a7c15ull + t), roll = r % 100u, kind = 0;
    while (kind + 1u < MV_POI_KINDS && roll >= mv_poi_weight[kind])
      roll -= mv_poi_weight[kind++];
    u32 n = p->first[kind + 1u] - p->first[kind];
    if (!n)
      continue;
    u32 i = p->first[kind] + (r >> 8) % n;
    if (mv_poi_reserve(p, held, i)) {
      *held_out = i + 1u;
      return i;
    }
  }
  *held_out = 0;
  u32 n = p->first[MV_POI_STROLL + 1u] - p->first[MV_POI_STROLL];
  return n ? p->first[MV_POI_STROLL] + (h >> 8) % n : (h >> 8) % p->count;
}

hz_internal v3 mv_poi_spot(const MvPoi *poi, u32 h) {
  if (poi->kind == MV_POI_NPC) { // a crescent before the NPC, 1.8 to 4.5 m out and 70 degrees either side of its facing: callers stand round it, not on one spot
    f32 face = m_atan2f(poi->pos.z - poi->look.y, poi->pos.x - poi->look.x), a = face + ((f32)(h & 1023u) / 1023.0f - 0.5f) * 2.44f;
    f32 r = 1.8f + 2.7f * m_sqrtf((f32)((h >> 10) & 255u) / 255.0f);
    return (v3){poi->look.x + m_cosf(a) * r, poi->pos.y, poi->look.y + m_sinf(a) * r};
  }
  f32 a = (f32)(h & 1023u) * (2.0f * M_PI / 1024.0f), r = poi->spread * m_sqrtf((f32)((h >> 10) & 255u) / 255.0f);
  return (v3){poi->pos.x + m_cosf(a) * r, poi->pos.y, poi->pos.z + m_sinf(a) * r};
}

// what a walker does once there: fighters and the yard swing, a few wave or cheer, the rest stand and look
hz_internal u32 mv_poi_state(u32 kind, u32 h) {
  if (kind == MV_POI_FIGHT || kind == MV_POI_YARD)
    return MV_STATE_FIGHT;
  u32 r = h % 100u;
  return r < 4u ? MV_STATE_WAVE : r < 6u ? MV_STATE_CHEER : MV_STATE_NONE;
}

// server, once a tick: the crowd grows toward its target; a tick's walkers go out as one spawn block, each standing at a place it then leaves
ecs_system(mv_crowd_spawn, EcsResInOut(MvCrowd), EcsResIn(MvCrowdPlan), EcsResInOut(MvCrowdHeld), EcsResIn(MvSide), EcsResIn(NetSimTime)) {
  MvCrowd *c = ecs_sys_get_resource_mut(MvCrowd);
  const MvCrowdPlan *plan = ecs_sys_get_resource(MvCrowdPlan);
  MvCrowdHeld *held = ecs_sys_get_resource_mut(MvCrowdHeld);
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  u32 n = MIN(c->target - MIN(c->spawned, c->target), MV_CROWD_SPAWN_TICK);
  if (!n || !plan->count)
    return;
  Allocator *al = ecs_cmd_allocator(it->world);
  MvBody *bodies = ALLOC_ARRAY_NO_ZERO(al, MvBody, n);
  CharacterNet *motions = ALLOC_ARRAY_NO_ZERO(al, CharacterNet, n);
  MvLook *looks = ALLOC_ARRAY_NO_ZERO(al, MvLook, n);
  MvWalker *walkers = ALLOC_ARRAY_NO_ZERO(al, MvWalker, n);
  NetGhost *ghost = ALLOC(al, NetGhost);
  *ghost = (NetGhost){.type = NET_GHOST_ID(MvWalkerGhost)};
  for (u32 made = 0; made < n; made++) {
    u32 slot = c->spawned++, h = mv_hash(slot * 2654435761u + 77u), hold = 0, poi = mv_crowd_pick(plan, held, h, &hold);
    const MvPoi *p = &plan->poi[poi];
    v3 at = mv_poi_spot(p, h >> 3);
    if (p->kind != MV_POI_NPC)
      at.y = mv_terrain_y(t, at.x, at.z);
    v2 d = {p->look.x - at.x, p->look.y - at.z};
    f32 yaw = p->kind == MV_POI_STROLL ? (f32)(h & 1023u) * (2.0f * M_PI / 1024.0f) - M_PI : m_atan2f(d.x, d.y);
    motions[made] = character_net_at((v3){at.x, at.y + 0.05f, at.z}, yaw);
    bodies[made] = (MvBody){.pos = motions[made].position, .yaw = motions[made].yaw,
                            .flags = MV_BODY_GROUNDED | (mv_poi_state(p->kind, h >> 5) << MV_BODY_STATE_SHIFT)};
    looks[made] = mv_look_make(h >> 8, slot % MV_CLASS_COUNT, (h >> 3) & 1u);
    u32 wait = hold ? 30u + h % (20u * MV_TICK_HZ) : 30u + h % (3u * MV_TICK_HZ); // one passing through moves on soon
    walkers[made] = (MvWalker){.slot = slot, .seed = h, .phase = MV_WALK_STAY, .poi = poi, .held = hold, .wait_until = tick + wait, .look = p->look};
  }
  EcsSpawnColumn *cols = ALLOC_ARRAY(al, EcsSpawnColumn, 5);
  cols[0] = (EcsSpawnColumn){.component = ecs_component_ensure(it->world, sizeof(MvBody), _Alignof(MvBody), "MvBody"), .data = bodies};
  cols[1] = (EcsSpawnColumn){.component = ecs_component_ensure(it->world, sizeof(MvLook), _Alignof(MvLook), "MvLook"), .data = looks};
  cols[2] = (EcsSpawnColumn){.component = ecs_component_ensure(it->world, sizeof(MvWalker), _Alignof(MvWalker), "MvWalker"), .data = walkers};
  cols[3] = (EcsSpawnColumn){.component = ecs_component_ensure(it->world, sizeof(NetGhost), _Alignof(NetGhost), "NetGhost"), .data = ghost, .constant = true};
  cols[4] = (EcsSpawnColumn){.component = ecs_component_ensure(it->world, sizeof(CharacterNet), _Alignof(CharacterNet), "CharacterNet"), .data = motions};
  ecs_spawn_block(it->world, &(EcsSpawnBlockDesc){.count = n, .columns = cols, .column_count = 5});
}

// server, parallel: a walker stays, asks the navmesh for a path to its next place, then walks the path's waypoints; standing still costs the wire nothing
ecs_system(mv_walker_move, EcsInOut(MvBody), EcsInOut(CharacterNet), EcsInOut(MvWalker), EcsResIn(MvCrowdPlan), EcsResInOut(MvCrowdHeld), EcsResIn(MvSide), EcsResIn(NetSimTime)) {
  const MvCrowdPlan *plan = ecs_sys_get_resource(MvCrowdPlan);
  MvCrowdHeld *held = ecs_sys_get_resource_mut(MvCrowdHeld);
  const MvTerrain *t = ecs_sys_get_resource(MvSide)->terrain;
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  NavAgentKey agent = mv_crowd_agent();
  for (i32 i = 0; i < it->count; i++) {
    const MvBody *b = ecs_sys_get_component(MvBody, i);
    MvWalker w = *ecs_sys_get_component(MvWalker, i);
    MvBody nb = *b;
    u32 h = mv_hash(w.seed ^ (tick * 40503u));
    if (w.phase == MV_WALK_STAY) {
      if (net_tick_since(tick, w.wait_until) < 0)
        continue;
      mv_poi_release(held, w.held); // the spot it stood at frees as it leaves
      w.poi = mv_crowd_pick(plan, held, h, &w.held);
      const MvPoi *p = &plan->poi[w.poi];
      NavPathRequest r = mv_nav_path(b->pos, mv_poi_spot(p, h >> 3));
      w.req = ecs_navigation_request(it->world, agent, &r);
      w.phase = MV_WALK_ASK;
      w.look = p->look;
    }
    const NavWaypoint *wps = NULL;
    i32 count = 0;
    i32 got = mv_nav_take(it->world, w.req, &wps, &count);
    if (got <= 0) {
      if (got < 0) {
        mv_poi_release(held, w.held);
        w = (MvWalker){.slot = w.slot, .seed = w.seed, .phase = MV_WALK_STAY, .poi = w.poi, .wait_until = tick + 30u + h % 90u, .look = w.look};
      }
      *ecs_sys_get_component_mut(MvWalker, i) = w;
      continue;
    }
    if (w.phase == MV_WALK_ASK) {
      w.phase = MV_WALK_GO;
      w.wp = 1;
    }
    const MvPoi *p = &plan->poi[w.poi];
    v3 pos = b->pos, dest = wps[w.wp].pos, last = wps[count - 1].pos;
    f32 left = m_sqrtf((last.x - pos.x) * (last.x - pos.x) + (last.z - pos.z) * (last.z - pos.z));
    b32 run = left > 10.0f;
    f32 step = (run ? MV_RUN_SPEED : MV_WALK_SPEED) / (f32)MV_TICK_HZ;
    while (step > 0.0f) {
      v3 d = v3_sub(dest, pos);
      f32 len = m_sqrtf(d.x * d.x + d.z * d.z);
      if (len > step) {
        pos = v3_add(pos, v3_scale(d, step / len));
        nb.yaw = mv_grid(m_atan2f(d.x, d.z), MV_ANGLE_GRID);
        break;
      }
      pos = dest;
      step -= len;
      if (++w.wp >= count)
        break;
      dest = wps[w.wp].pos;
    }
    if (w.wp >= count) {
      ecs_navigation_release(it->world, w.req);
      v2 d = {w.look.x - pos.x, w.look.y - pos.z};
      if (p->kind != MV_POI_STROLL && d.x * d.x + d.y * d.y > 0.01f)
        nb.yaw = mv_grid(m_atan2f(d.x, d.y), MV_ANGLE_GRID);
      nb.flags = MV_BODY_GROUNDED | (mv_poi_state(p->kind, h) << MV_BODY_STATE_SHIFT);
      u32 stay = w.held ? p->stay_min + h % p->stay_span : 15u + h % 45u; // one passing through barely stops
      w = (MvWalker){.slot = w.slot, .seed = w.seed, .phase = MV_WALK_STAY, .poi = w.poi, .held = w.held, .wait_until = tick + stay, .look = w.look};
    } else {
      nb.flags = MV_BODY_GROUNDED | MV_BODY_MOVING | (run ? 0u : MV_BODY_WALK);
    }
    // the navmesh's detail height is the floor indoors; outdoors the terrain is finer
    f32 ground = mv_terrain_y(t, pos.x, pos.z);
    f32 y = m_absf(pos.y - ground) < 0.3f ? ground : pos.y;
    nb.pos = (v3){mv_grid(pos.x, MV_GRID), mv_grid(y + 0.05f, MV_GRID), mv_grid(pos.z, MV_GRID)};
    if (nb.pos.x != b->pos.x || nb.pos.y != b->pos.y || nb.pos.z != b->pos.z || nb.yaw != b->yaw || nb.flags != b->flags) {
      *ecs_sys_get_component_mut(MvBody, i) = nb;
      CharacterNet *m = ecs_sys_get_component_mut(CharacterNet, i);
      m->position = nb.pos;
      m->yaw = nb.yaw;
    }
    *ecs_sys_get_component_mut(MvWalker, i) = w;
  }
}
