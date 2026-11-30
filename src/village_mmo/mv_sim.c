// The tick's systems both sides run (a client only on what it predicts), and the server's joins and views

// which side a world's tick systems run for
typedef struct MvSide {
  b32 client;
  b32 flyff;
  NetcodeServer *srv;
  const MvTerrain *terrain;
  f32 view_m;    // how far a client sees; 0 is MV_VIEW_RADIUS
  b32 awake_all; // every mob thinks, near a player or not (tests that follow every mob)
} MvSide;
ECS_COMPONENT_TYPEDEF(MvSide);

// whether this world runs an avatar's tick: the server always, a client for the one it predicts from the tick its prediction starts
hz_internal b32 mv_runs_avatar(const MvSide *side, EcsWorld *w, EcsEntity e, u32 tick) {
  if (!side->client)
    return true;
  const NetPredicted *p = ecs_component_get(w, e, NetPredicted); // read-only, own entity
  return p && net_tick_newer(tick, p->start);
}

force_inline f32 mv_view_radius(const MvSide *side) { return side->view_m > 0.0f ? side->view_m : MV_VIEW_RADIUS; }

force_inline v3 mv_grid3(v3 v, f32 scale) {
  return (v3){net_dq_f32(net_q_f32(v.x, scale), scale), net_dq_f32(net_q_f32(v.y, scale), scale), net_dq_f32(net_q_f32(v.z, scale), scale)};
}

force_inline f32 mv_grid(f32 x, f32 scale) { return net_dq_f32(net_q_f32(x, scale), scale); }

// the height whose take-off speed sqrt(2 g h) is v0 = sqrt(2 g MV_JUMP_HEIGHT) plus the half step the stored velocity leads by
force_inline f32 mv_leapfrog_jump_height(void) {
  f32 v0 = m_sqrtf(2.0f * MV_GRAVITY * MV_JUMP_HEIGHT);
  f32 vs = v0 + 0.5f * MV_GRAVITY / (f32)MV_TICK_HZ;
  return vs * vs / (2.0f * MV_GRAVITY);
}

// every avatar's kinematic controller: velocity set directly, no air control, afloat chest deep in a lake
force_inline CharacterTuning mv_tuning(void) {
  return character_tuning_resolve((CharacterTuning){.mover = CHARACTER_MOVER_KINEMATIC,
                                                    .move_model = CHARACTER_MOVE_TIME_TO_SPEED,
                                                    .facing = CHARACTER_FACING_INPUT,
                                                    .radius = 0.4f,
                                                    .height = 1.8f,
                                                    .walk_speed = MV_RUN_SPEED,
                                                    .accel_time = 0.0001f,
                                                    .decel_time = 0.0001f,
                                                    .air_accel_time = 1.0e6f,
                                                    .air_decel_time = 1.0e6f,
                                                    .gravity = MV_GRAVITY,
                                                    // the controller keeps the half-step (leapfrog) velocity, which integrates constant gravity exactly: it holds v0 + g dt / 2 at take-off
                                                    .jump_height = mv_leapfrog_jump_height(),
                                                    .coyote_time = 0.0001f,
                                                    .jump_buffer = 0.1f,
                                                    .slope_limit_deg = 50.0f,
                                                    .step_height = 0.35f, // a kerb or a threshold; a bench seat (0.45 m) or anything above is furniture the walker stops at (the capsule riding an edge adds ~0.14 m)
                                                    .snap_distance = 0.5f,
                                                    .turn_rate = 1.0e6f, // faces the input's yaw within the tick
                                                    .swim_enabled = true,
                                                    .swim_depth = MV_SWIM_FLOAT,
                                                    .swim_speed_scale = MV_SWIM_SPEED / MV_RUN_SPEED,
                                                    .buoyancy = (f32)MV_TICK_HZ}); // reaches the float height within a tick
}

// the water over the bed at (x, z) inside a lake or pond (streams are waded), with its surface; 0 on dry ground
hz_internal f32 mv_water_depth(const MvTerrain *t, f32 x, f32 z, f32 *surface) {
  for (u32 w = 0; w < MV_WATER_COUNT; w++) {
    const f32 *bx = t->water_box[w];
    if (x < bx[0] || x > bx[1] || z < bx[2] || z > bx[3])
      continue;
    const MvWaterRow *row = &mv_waters[w];
    if (mv_poly_sd(mv_water_points + row->first * 2, row->count, x, z) >= 0.0f)
      continue;
    f32 depth = t->water_y[w] - mv_terrain_y(t, x, z);
    if (depth > 0.0f) {
      *surface = t->water_y[w];
      return depth;
    }
  }
  return 0.0f;
}

// the character block's water query: a lake swims where it is deeper than MV_SWIM_DEPTH, at its own surface
hz_internal b32 mv_water_at(void *ctx, v3 feet, f32 *surface_y) {
  return mv_water_depth((const MvTerrain *)ctx, feet.x, feet.z, surface_y) >= MV_SWIM_DEPTH;
}

// the intent in the character's frame: x right, y forward, in units of the run speed
hz_internal v2 mv_intent(const MvInput *in) {
  f32 forward = in->move.y > 0.0f ? MV_RUN_SPEED : in->move.y < 0.0f ? -MV_BACK_SPEED : 0.0f;
  v2 v = {in->move.x * MV_RUN_SPEED, forward};
  if (in->buttons & MV_BTN_WALK)
    v = v2_scale(v, MV_WALK_SPEED / MV_RUN_SPEED);
  f32 l = v2_length(v);
  if (l > MV_RUN_SPEED)
    v = v2_scale(v, MV_RUN_SPEED / l);
  return v2_scale(v, 1.0f / MV_RUN_SPEED);
}

// sets a body down at feet, at rest: a teleport, a respawn or a rush's step
hz_internal void mv_body_place(MvBody *b, CharacterNet *m, v3 feet, f32 yaw) {
  *m = character_net_at(feet, yaw);
  b->pos = m->position;
  b->yaw = m->yaw;
}

// one tick of an avatar on the character block, then the play area's edge; a dead body only falls
hz_internal void mv_move(EcsWorld *w, const CharacterTuning *t, MvBody *b, CharacterNet *m, const MvInput *in, b32 dead, f32 dt) {
  v2 intent = dead ? (v2){0} : mv_intent(in);
  f32 yaw = dead ? m->yaw : mv_grid(in->yaw, MV_ANGLE_GRID); // the server steps with the wire's yaw: a client's prediction must too
  CharacterInput ci = {.move = intent, .heading = yaw + M_PI, .face_yaw = yaw, .jump = !dead && in->jump.count > 0 && !m->swimming};
  character_net_step(w, t, m, &ci, dt);
  if (m_absf(m->position.x) > MV_PLAY_EDGE) { // the world ends behind the rim: a jump up its face stops here
    m->position.x = m_clampf(m->position.x, -MV_PLAY_EDGE, MV_PLAY_EDGE);
    m->velocity.x = 0.0f;
  }
  if (m_absf(m->position.z) > MV_PLAY_EDGE) {
    m->position.z = m_clampf(m->position.z, -MV_PLAY_EDGE, MV_PLAY_EDGE);
    m->velocity.z = 0.0f;
  }
  b->pos = m->position;
  b->yaw = m->yaw;
  b->flags = (b->flags & MV_BODY_SOCIAL_MASK) | (m->ground == CHARACTER_GROUND_ON_GROUND ? MV_BODY_GROUNDED : 0u) | (m->swimming ? MV_BODY_SWIM : 0u) |
             (intent.x != 0.0f || intent.y != 0.0f ? MV_BODY_MOVING : 0u) | (intent.y < 0.0f ? MV_BODY_BACK : 0u) |
             (in->buttons & MV_BTN_WALK ? MV_BODY_WALK : 0u);
}

// both worlds; a client only for the avatar it predicts, from the tick its prediction starts
ecs_system(mv_walk, EcsIn(MvInput), EcsIn(MvUnit), EcsInOut(MvBody), EcsInOut(CharacterNet), EcsResIn(NetSimTime), EcsResIn(MvSide),
           EcsResIn(CharacterNetTuning), EcsResIn(EcsPhysicsWorld), EcsExternIn(CharacterOneWay), EcsExternIn(CharacterSurface)) {
  const MvSide *side = ecs_sys_get_resource(MvSide);
  const CharacterTuning *t = &ecs_sys_get_resource(CharacterNetTuning)->resolved;
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    if (!mv_runs_avatar(side, it->world, it->entities[i], tick))
      continue;
    mv_move(it->world, t, ecs_sys_get_component_mut(MvBody, i), ecs_sys_get_component_mut(CharacterNet, i), ecs_sys_get_component(MvInput, i),
            (ecs_sys_get_component(MvUnit, i)->flags & MV_UNIT_DEAD) != 0u, it->delta_time);
  }
}

// a client, each frame after the snapshots apply: every body's pose from its ghost's CharacterNet
ecs_system(mv_body_pose, EcsIn(CharacterNet), EcsInOut(MvBody)) {
  for (i32 i = 0; i < it->count; i++) {
    const CharacterNet *m = ecs_sys_get_component(CharacterNet, i);
    MvBody *b = ecs_sys_get_component_mut(MvBody, i);
    b->pos = m->position;
    b->yaw = m->yaw;
  }
}

// server: each connection's view follows its avatar (one connection an avatar, so lanes never share one)
ecs_system(mv_views, EcsIn(MvBody), EcsIn(NetGhost), EcsWith(MvInput), EcsResIn(MvSide)) {
  NetcodeServer *srv = ecs_sys_get_resource(MvSide)->srv;
  for (i32 i = 0; i < it->count; i++) {
    u32 owner = ecs_sys_get_component(NetGhost, i)->owner;
    if (owner)
      netcode_server_set_view(srv, owner - 1, ecs_sys_get_component(MvBody, i)->pos, mv_view_radius(ecs_sys_get_resource(MvSide)));
  }
}

// server: an avatar per joining connection, at the crossroads, class and look from its client id
ecs_system(mv_join, EcsIn(NetConnection), EcsWith(NetConnectionJoined), EcsResIn(MvSide)) {
  const MvSide *side = ecs_sys_get_resource(MvSide);
  for (i32 i = 0; i < it->count; i++) {
    const NetConnection *c = ecs_sys_get_component(NetConnection, i);
    u32 h = mv_hash(c->client_id ^ 0x9e3779b97f4a7c15ull);
    u32 class_id = c->id % MV_CLASS_COUNT;
    f32 x = 12.4f + 1.6f * (f32)(c->id % 4u), z = 4.0f + 1.6f * (f32)((c->id / 4u) % 4u); // sixteen spots by the crossroads, east of the plaza boulder, shared past the sixteenth player: a row per four ran out of the village at 256 bots
    if (side->flyff) {
      x = -4.0f + 1.4f * (f32)(c->id % 4u);
      z = -66.0f - 1.4f * (f32)((c->id / 4u) % 4u);
    }
    CharacterNet motion = character_net_at((v3){x, mv_terrain_y(side->terrain, x, z) + 0.05f, z}, side->flyff ? 0.0f : -M_PI * 0.5f);
    v3 pos = motion.position;
    EcsEntity e = ecs_entity_create(it->world);
    ecs_component_set(it->world, e, CharacterNet, motion);
    ecs_component_set(it->world, e, MvBody, {.pos = pos, .yaw = motion.yaw});
    MvLook look = mv_look_make(h & 0xffffffu, class_id, (h >> 8) & 1u);
    ecs_component_set(it->world, e, MvLook, look);
    ecs_component_set(it->world, e, MvInput, {.yaw = motion.yaw});
    ecs_component_set(it->world, e, MultiplayerName, {0});
    if (side->flyff)
      mv_ff_avatar_init(it->world, e);
    else
      mv_avatar_stats_init(it->world, e, class_id, 1u);
    ecs_component_set(it->world, e, MvPending, {0});
    ecs_component_set(it->world, e, NetGhost, {.type = NET_GHOST_ID(MvAvatarGhost), .owner = NET_OWNER(c->id)});
    netcode_server_set_view(side->srv, c->id, pos, mv_view_radius(side));
    log_info("mv join: connection % plays a %", fmt_u32(c->id), fmt_cstr(class_id == MV_MAGE ? "mage" : "warrior"));
  }
}
