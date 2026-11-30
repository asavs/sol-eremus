// Bots: the engine's NETCODE_BOTS process (wiki netcode-loadgen), N players walking the village on the walkers' own navmesh (mv_crowd_nav_init, built here from the same static colliders, no GPU)
// between the walkers' places: the vendors, trainers and keepers, and the plaza; each stays a while, greets the NPC it came to and waves at the players it meets

#define MV_BOT_CAP 1024u    // players one bot process keeps a plan for
#define MV_BOT_SIGHT 12u    // ghosts each bot decodes, nearest first
#define MV_BOT_REACH_M 0.6f // a waypoint this close is passed
#define MV_BOT_GREET_M 4.0f // a player this close is waved at
#define MV_BOT_NEAR_M 25.0f // a place this far away is picked a quarter as often as one at the bot's feet
#define MV_BOT_RETRY_S 1u   // a path the navmesh did not give is asked again after this

// one bot's plan, touched only on its own lane
typedef struct MvBot {
  NetTick spawn;    // the ghost it plans for: a new one starts over
  NetTick until;    // MV_WALK_STAY: the tick it leaves
  NetTick greet_at; // the next tick it may wave at a passer-by
  u32 rng, phase, poi, wp; // phase: MvWalkPhase, as a walker's
  NavRequestId req;
} MvBot;

// the bots process: its navigation world, the walkers' places and every bot's plan
struct MvBots {
  EcsWorld *world;         // the village's static colliders and their navmesh; never drawn
  const MvTerrain *terrain;
  const MvCrowdPlan *plan; // the places, the walkers' own
  u32 *places;             // the plan's vendor, trainer, keeper and plaza places; once ready, only those the navmesh reaches from the plaza
  u32 place_n, place_all;
  NavRequestId *probe; // [place_all] a round of paths from the plaza to every place
  u32 probe_ok;        // places the last round reached: two rounds alike and the navmesh is built
  MvBot *bot;          // [MV_BOT_CAP]
  b32 ready;           // the places are known: the bots walk
  f64 t0;              // when the process began building, for the startup line
};

force_inline u32 mv_bot_rand(u32 *s) {
  u32 x = *s;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return *s = x;
}

force_inline f32 mv_bot_flat(v3 a, v3 b) { return m_sqrtf((a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z)); }

force_inline f64 mv_bot_now_s(void) { return os_ticks_to_ms(os_time_now()) / 1000.0; }

// the avatar's own capsule: a path for the walkers' narrower agent squeezes through gaps the bot's controller cannot
force_inline NavAgentKey mv_bot_agent(void) {
  CharacterTuning t = mv_tuning();
  return (NavAgentKey){.radius = t.radius, .height = t.height};
}

// main lane, app_init of a --bots process: the server's static colliders and navmesh in a world of their own, and the walkers' places
hz_internal MvBots *mv_bots_create(MvApp *a, Allocator *al) {
  MvBots *b = ALLOC(al, MvBots);
  b->bot = ALLOC_ARRAY(al, MvBot, MV_BOT_CAP);
  b->t0 = mv_bot_now_s();
  a->terrain = mv_terrain_create(al);
  b->terrain = a->terrain;
  EcsWorld *w = ecs_world_create();
  b->world = w;
  ecs_physics_init(w);
  mv_terrain_collider(w, a->terrain);
  mv_build_colliders(w, a->arena, a->terrain);
  mv_crowd_nav_init(w, a->terrain, al, mv_bot_agent());
  b->plan = ecs_resource_get(w, MvCrowdPlan);
  b->places = ALLOC_ARRAY(al, u32, b->plan->count);
  for (u32 i = 0; i < b->plan->count; i++)
    if (b->plan->poi[i].kind == MV_POI_NPC || b->plan->poi[i].kind == MV_POI_PLAZA)
      b->places[b->place_n++] = i;
  b->place_all = b->place_n;
  b->probe = ALLOC_ARRAY(al, NavRequestId, b->place_all);
  log_info("mv bots: % places to walk to; building the village's colliders and navmesh", fmt_u32(b->place_n));
  return b;
}

// every lane, every frame of a --bots process: the navigation world's physics and paths; until two rounds reach the same places, the main lane asks the plaza's path to each
hz_internal void mv_bots_frame(MvBots *b, f32 dt) {
  ecs_scope(b->world) {
    ecs_physics_schedule(b->world);
    ecs_navigation_schedule(b->world);
    ecs_flush(b->world, dt);
  }
  if (!is_main_thread() || b->ready || !b->place_all)
    return;
  v3 plaza = {MV_PLAZA_X, mv_terrain_y(b->terrain, MV_PLAZA_X, MV_PLAZA_Z), MV_PLAZA_Z};
  if (!b->probe[0]) {
    for (u32 k = 0; k < b->place_all; k++) {
      NavPathRequest r = mv_nav_path(plaza, b->plan->poi[b->places[k]].pos);
      b->probe[k] = ecs_navigation_request(b->world, mv_bot_agent(), &r);
    }
    return;
  }
  NavPathResult st = NAV_PATH_IN_PROGRESS;
  const NavWaypoint *wps = NULL;
  i32 count = 0;
  for (u32 k = 0; k < b->place_all; k++)
    if (!ecs_navigation_result(b->world, b->probe[k], &st, &wps, &count))
      return;
  u32 ok = 0;
  for (u32 k = 0; k < b->place_all; k++) {
    ecs_navigation_result(b->world, b->probe[k], &st, &wps, &count);
    ecs_navigation_release(b->world, b->probe[k]);
    b->probe[k] = st == NAV_PATH_SUCCESS && count >= 2 ? UINT32_MAX : 0u;
    ok += b->probe[k] ? 1u : 0u;
  }
  b32 settled = ok && ok == b->probe_ok;
  b->probe_ok = ok;
  if (!settled) {
    mem_set(b->probe, 0, sizeof(NavRequestId) * b->place_all);
    return;
  }
  b->place_n = 0;
  for (u32 k = 0; k < b->place_all; k++)
    if (b->probe[k])
      b->places[b->place_n++] = b->places[k];
  b->ready = true;
  log_info("mv bots: the navmesh reaches % of % places from the plaza, % s after start", fmt_u32(b->place_n), fmt_u32(b->place_all), fmt_f64_p(mv_bot_now_s() - b->t0, 2));
}

// the next place: every vendor, trainer, keeper and plaza spot, weighted toward the near ones; never the one it stands at
hz_internal u32 mv_bot_pick(const MvBots *b, MvBot *s, v3 at) {
  f32 total = 0.0f;
  for (u32 k = 0; k < b->place_n; k++)
    if (b->places[k] != s->poi) {
      f32 d = mv_bot_flat(at, b->plan->poi[b->places[k]].pos) / MV_BOT_NEAR_M;
      total += 1.0f / (1.0f + 3.0f * d * d);
    }
  f32 roll = total * (f32)(mv_bot_rand(&s->rng) >> 8) / 16777216.0f;
  for (u32 k = 0; k < b->place_n; k++)
    if (b->places[k] != s->poi) {
      f32 d = mv_bot_flat(at, b->plan->poi[b->places[k]].pos) / MV_BOT_NEAR_M;
      roll -= 1.0f / (1.0f + 3.0f * d * d);
      if (roll <= 0.0f)
        return b->places[k];
    }
  return b->places[mv_bot_rand(&s->rng) % b->place_n];
}

// the path to a spot at its next place, from where it stands
hz_internal void mv_bot_ask(MvBots *b, MvBot *s, v3 at, NetTick tick) {
  s->poi = mv_bot_pick(b, s, at);
  v3 spot = mv_poi_spot(&b->plan->poi[s->poi], mv_bot_rand(&s->rng));
  NavPathRequest r = mv_nav_path(at, spot);
  s->req = ecs_navigation_request(b->world, mv_bot_agent(), &r);
  s->phase = MV_WALK_ASK;
  s->until = tick;
}

// any lane, the bot's own: one tick of a bot's input from its own ghost and the ghosts it sees
hz_internal void mv_bot_input(void *user, const NetcodeBotView *v, void *out) {
  MvBots *b = ((MvApp *)user)->bots;
  MvInput *in = out;
  if (!b->ready || !v->self || !v->self->positioned || v->player >= MV_BOT_CAP)
    return;
  MvBot *s = &b->bot[v->player];
  v3 at = v->self->position;
  if (s->spawn != v->spawn_tick) {
    if (s->req)
      ecs_navigation_release(b->world, s->req);
    *s = (MvBot){.spawn = v->spawn_tick, .rng = (u32)(v->client_id * 0x9e3779b97f4a7c15ull >> 32) | 1u, .poi = UINT32_MAX};
    s->until = v->tick + (mv_bot_rand(&s->rng) % 3u) * MV_TICK_HZ; // they set off a little apart
  }
  const MvPoi *p = s->poi < b->plan->count ? &b->plan->poi[s->poi] : NULL;
  v2 face = {0.0f, 0.0f};
  b32 go = false;
  if (s->phase == MV_WALK_STAY && net_tick_since(v->tick, s->until) >= 0)
    mv_bot_ask(b, s, at, v->tick);
  const NavWaypoint *wps = NULL;
  i32 count = 0;
  i32 got = s->phase == MV_WALK_STAY ? 0 : mv_nav_take(b->world, s->req, &wps, &count);
  if (got < 0) {
    s->req = 0;
    s->phase = MV_WALK_STAY;
    s->until = v->tick + MV_BOT_RETRY_S * MV_TICK_HZ;
  } else if (got > 0) {
    if (s->phase == MV_WALK_ASK) {
      s->phase = MV_WALK_GO;
      s->wp = 1;
    }
    while ((i32)s->wp < count - 1 && mv_bot_flat(at, wps[s->wp].pos) < MV_BOT_REACH_M)
      s->wp++;
    f32 left = mv_bot_flat(at, wps[count - 1].pos);
    if (left < MV_BOT_REACH_M) { // there: it stays, facing what the place looks at
      ecs_navigation_release(b->world, s->req);
      s->req = 0;
      s->phase = MV_WALK_STAY;
      s->until = v->tick + p->stay_min + mv_bot_rand(&s->rng) % p->stay_span;
      if (p->kind == MV_POI_NPC) {
        net_input_event_set(&in->emote);
        u32 greet = mv_bot_rand(&s->rng) % 4u;
        in->emote_id = greet == 0u ? MV_EMOTE_WAVE : greet == 1u ? MV_EMOTE_BOW : greet == 2u ? MV_EMOTE_SALUTE : MV_EMOTE_TALK;
      }
    } else {
      v3 to = wps[s->wp].pos;
      face = (v2){to.x - at.x, to.z - at.z};
      go = true;
      in->buttons |= left < 6.0f ? MV_BTN_WALK : 0u; // it walks the last few metres in, as the walkers do
    }
  }
  if (s->phase == MV_WALK_STAY && p)
    face = (v2){p->look.x - at.x, p->look.y - at.z};
  if (face.x * face.x + face.y * face.y > 1.0e-4f)
    in->yaw = mv_grid(m_atan2f(face.x, face.y), MV_ANGLE_GRID);
  if (go)
    in->move = (v2){0.0f, 1.0f};
  for (u32 k = 0; k < v->ghost_count && !in->emote.count; k++) { // nearest first: the first one past the greeting reach ends the scan
    const NetcodeBotGhost *g = &v->ghosts[k];
    if (!g->positioned)
      continue;
    if (mv_bot_flat(g->position, at) > MV_BOT_GREET_M)
      break;
    if (g->type == NET_GHOST_ID(MvAvatarGhost) && net_tick_since(v->tick, s->greet_at) >= 0) {
      s->greet_at = v->tick + 20u * MV_TICK_HZ; // a wave at a player it meets, at most every 20 s
      net_input_event_set(&in->emote);
      in->emote_id = MV_EMOTE_WAVE;
    }
  }
}
