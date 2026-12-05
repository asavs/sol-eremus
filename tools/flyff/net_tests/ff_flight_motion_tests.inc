// ASA-40 flight: the shared CActionMover flight step against v15's formulas, then the owner's prediction against the
// server's authority through the network, from takeoff to a death that takes the ride off

// propItem.txt:2529 II_RID_RID_STI_MAGIC and :2545 II_RID_RID_BOR_HOVER: fFlightSpeed, fFlightLRAngle, fFlightTBAngle
#define FL_SPEED 0.0023f
#define FL_HOVER_LR 0.7f
#define FL_HOVER_TB 1.2f
#define FL_BROOM_LR 0.6f
#define FL_BROOM_TB 1.0f

hz_internal const FfItemProp *fl_ride(const char *symbol) {
  for (u32 i = 0; i < ARRAY_SIZE(ff_item_props); ++i)
    if (cstr_equal(ff_item_props[i].symbol, symbol)) return &ff_item_props[i];
  return NULL;
}

// CObj::SetAngle's 65536 steps, written out (Obj.cpp:664)
hz_internal f32 fl_set_angle(f32 degrees) { return (f32)((360.0 / 65536) * ((i32)(degrees * (65536 / 360.0)) & 65535)); }

// a mover in flight at a point, its ride just mounted
hz_internal void fl_mount(FfBody *b, FfStride *s, FfFlight *f, v3 at, const FfItemProp *ride) {
  *b = (FfBody){.pos = at};
  *s = (FfStride){0};
  *f = (FfFlight){0};
  ff_flight_mount(b, s, f, ride->id);
}

// every lane: the network run on, witnessed after each step, until the server has simulated tick t
hz_internal void fl_witness_to(FtSim *s, u32 t, FtWitness *w) {
  local_shared b32 more;
  for (;;) {
    if (is_main_thread()) more = ft_tick(s) < t;
    lane_sync();
    if (!more) break;
    ft_run_witnessed(s, 1, w);
  }
}

// whole server ticks of flight steps (ff_town_steps), counting the actions
hz_internal u32 fl_fly(FfBody *b, FfStride *s, FfFlight *f, const FfItemProp *ride, u32 *tick, u32 ticks) {
  u32 actions = 0;
  for (u32 n = 0; n < ticks; ++n)
    for (u32 k = ff_town_steps((*tick)++); k; --k, ++actions) ff_flight_step(b, s, f, ride, FF_COLL_SERVER);
  return actions;
}

void test_ff_flight_motion(void) {
  const FfItemProp *hover = fl_ride("II_RID_RID_BOR_HOVER"), *broom = fl_ride("II_RID_RID_STI_MAGIC");
  test_check_true(hover && broom && hover->parts == FF_PARTS_RIDE && broom->parts == FF_PARTS_RIDE);
  if (!hover || !broom) return;
  test_check_true(hover->flight_speed == FL_SPEED && hover->flight_lr_angle == FL_HOVER_LR &&
                  hover->flight_tb_angle == FL_HOVER_TB);
  test_check_true(broom->flight_speed == FL_SPEED && broom->flight_lr_angle == FL_BROOM_LR &&
                  broom->flight_tb_angle == FL_BROOM_TB);
  FfBody b;
  FfStride s;
  FfFlight f;

  // propulsion: ProcessFlyMove's recurrence written out for a level heading, 0.75 * fFlightSpeed added under 0.3 a step
  // and FRIC_AIR 0.011 each step, the position moving every action as the client's frame moves it (ActionMoverState2.cpp:17,
  // 405-427; ActionMoverState2.cpp:483; ActionMoverCollision.cpp:21-125; Mover.cpp:3819, 3884, 3902). Per 60-tick second
  // against §26's hover windows (2.355, 6.010, 7.893, 8.788, 9.255, 9.284, 9.603, 9.455 world units/s), which are still
  // short of terminal speed: it nears 0.155 a step at 62.5 steps a second with a 1.455 s time constant
  v3 start = {6915.0f, 150.0f, -2791.0f};
  fl_mount(&b, &s, &f, start, hover);
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_on == 1 && f.flight_move == FF_FLIGHT_MOVE_FORWARD && f.flight_thrust == 1 &&
                  b.flight_pitch == 0 && s.angle == 0);
  f32 v = 0, z = start.z, windows[8];
  u32 tick = 1;
  for (u32 second = 0; second < 8; ++second) {
    f32 from = b.pos.z;
    for (u32 n = 0; n < 60; ++n) {
      for (u32 k = ff_town_steps(tick); k; --k) {
        if (v * v < 0.3f * 0.3f) v += FL_SPEED * 0.75f;
        v *= 1.0f - 0.011f;
        z += v;
      }
      f32 was = b.pos.z;
      fl_fly(&b, &s, &f, hover, &tick, 1);
      test_check_true(b.pos.z > was);
      test_check_true(m_absf(b.pos.z - z) < 1e-3f && b.pos.x == start.x && b.pos.y == start.y);
    }
    windows[second] = b.pos.z - from;
    log_info("Flaris flight: second % at % world units/s", fmt_u32(second + 1), fmt_f32(windows[second]));
  }
  test_check_true(windows[0] > 2.0f && windows[0] < 3.0f && windows[1] > 5.6f && windows[1] < 6.6f);
  for (u32 i = 1; i < 8; ++i) test_check_true(windows[i] > windows[i - 1] - 0.7f);
  // a second spans 62 or 63 actions, so the steady speed is the mean of the last four
  f32 steady = (windows[4] + windows[5] + windows[6] + windows[7]) / 4.0f;
  test_check_true(steady > 9.3f && steady < 9.8f);
  for (u32 i = 4; i < 8; ++i) test_check_true(windows[i] > 8.9f && windows[i] < 10.3f);
  // the terminal speed 0.989 * a / 0.011 a step stays under the 0.3 cap
  test_check_true(m_absf(v3_length(f.flight_delta) - 0.989f * FL_SPEED * 0.75f / 0.011f) < 0.002f);

  // decay: ACC_STOP leaves FMOVE's thrust for the pass, STAND then takes it, and FRIC_AIR alone brings the ride to
  // rest under 0.0002 (ActionMoverState2.cpp:427-436; WndWorldControlPlayer.cpp:672-704)
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_on == 0 && f.flight_move == FF_FLIGHT_MOVE_FORWARD && f.flight_thrust == 1);
  ff_flight_command(&b, &s, &f, 0, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_move == FF_FLIGHT_MOVE_STAND && f.flight_thrust == 0);
  f32 decayed = v3_length(f.flight_delta);
  for (u32 k = ff_town_steps(tick); k; --k) decayed *= 1.0f - 0.011f;
  fl_fly(&b, &s, &f, hover, &tick, 1);
  test_check_true(m_absf(v3_length(f.flight_delta) - decayed) < 1e-4f);
  fl_fly(&b, &s, &f, hover, &tick, 900);
  test_check_true(v3_dot(f.flight_delta, f.flight_delta) == 0);
  v3 rest = b.pos;
  fl_fly(&b, &s, &f, hover, &tick, 30);
  test_check_true(v3_length(v3_sub(b.pos, rest)) == 0);
  // two presses lost together toggle nothing; three toggle once
  ff_flight_command(&b, &s, &f, 0, 2, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_on == 0 && f.flight_move == FF_FLIGHT_MOVE_FORWARD);
  ff_flight_command(&b, &s, &f, 0, 3, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_on == 1);

  // Space off while turning: the next pass's STAND drops FMOVE but returns before OBJSTA_STAND while the turn the last
  // pass left holds, so m_fAccPower keeps the ride's thrust and the turn runs 2.5 times; STAND lands on the first pass
  // after a pass without the turn. A swing under way does the same (ActionMoverMsg2.cpp:37-52; ActionMoverState2.cpp:
  // 468-478, 493-512; ActionMover.cpp:241-244)
  fl_mount(&b, &s, &f, start, hover);
  ff_flight_command(&b, &s, &f, FF_KEY_LEFT, 1, 0, 0, FF_COLL_SERVER);
  fl_fly(&b, &s, &f, hover, &tick, 600);
  f32 terminal = 0.989f * FL_SPEED * 0.75f / 0.011f;
  test_check_true(v3_length(f.flight_delta) > 0.09f && v3_length(f.flight_delta) < terminal);
  ff_flight_command(&b, &s, &f, FF_KEY_LEFT, 1, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_on == 0 && f.flight_move == FF_FLIGHT_MOVE_FORWARD && f.flight_thrust == 1);
  fl_fly(&b, &s, &f, hover, &tick, 1);
  ff_flight_command(&b, &s, &f, FF_KEY_LEFT, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_move == FF_FLIGHT_MOVE_NONE && f.flight_thrust == 1);
  f32 heading = s.angle;
  v3 was = f.flight_delta;
  ff_flight_step(&b, &s, &f, hover, FF_COLL_SERVER);
  test_check_true(s.angle == ff_motion_angle(heading + (f32)(i32)(FL_HOVER_LR * 100.0f) / 100.0f * 2.5f));
  test_check_true(v3_length(v3_sub(f.flight_delta, ff_flight_velocity(was, b.yaw, b.flight_pitch, FL_SPEED * 0.75f))) < 1e-6f);
  // still thrusting through five seconds of the 2.5-times turn, where a coasting ride would be all but stopped
  fl_fly(&b, &s, &f, hover, &tick, 300);
  test_check_true(f.flight_thrust == 1 && v3_length(f.flight_delta) > 0.04f);
  ff_flight_command(&b, &s, &f, 0, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_move == FF_FLIGHT_MOVE_NONE && f.flight_thrust == 1 && s.turn == 0);
  ff_flight_command(&b, &s, &f, 0, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_move == FF_FLIGHT_MOVE_STAND && f.flight_thrust == 0);
  was = f.flight_delta;
  ff_flight_step(&b, &s, &f, hover, FF_COLL_SERVER);
  test_check_true(v3_length(v3_sub(f.flight_delta, ff_flight_velocity(was, b.yaw, b.flight_pitch, 0.0f))) < 1e-6f);
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  fl_fly(&b, &s, &f, hover, &tick, 600);
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  s.flags |= FF_STRIDE_SWING;
  ff_flight_command(&b, &s, &f, 0, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_on == 0 && f.flight_move == FF_FLIGHT_MOVE_NONE && f.flight_thrust == 1);
  fl_fly(&b, &s, &f, hover, &tick, 60);
  test_check_true(m_absf(v3_length(f.flight_delta) - terminal) < 0.002f);
  s.flags &= ~FF_STRIDE_SWING;
  ff_flight_command(&b, &s, &f, 0, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_move == FF_FLIGHT_MOVE_STAND && f.flight_thrust == 0);

  // turn: the hundredths OBJMSG_LTURN carries, 2.5 times without propulsion, each action (ActionMoverMsg2.cpp:85-103;
  // ActionMoverState2.cpp:493-512)
  const FfItemProp *rides[2] = {hover, broom};
  for (u32 r = 0; r < 2; ++r) {
    for (u32 on = 0; on < 2; ++on) {
      fl_mount(&b, &s, &f, start, rides[r]);
      f.flight_on = on;
      ff_flight_command(&b, &s, &f, FF_KEY_LEFT | FF_KEY_RIGHT, 0, 0, 0, FF_COLL_SERVER);
      f.flight_on = on;
      ff_flight_step(&b, &s, &f, rides[r], FF_COLL_SERVER);
      f32 turn = (f32)(i32)(rides[r]->flight_lr_angle * 100.0f) / 100.0f * (on ? 1.0f : 2.5f);
      test_check_true(s.angle == fl_set_angle(turn) && b.yaw == (f32)(s.angle * (M_PI / 180.0f)));
      ff_flight_command(&b, &s, &f, FF_KEY_RIGHT, 0, 0, 0, FF_COLL_SERVER);
      ff_flight_step(&b, &s, &f, rides[r], FF_COLL_SERVER);
      test_check_true(s.angle == fl_set_angle(fl_set_angle(turn) - turn));
    }
  }

  // pitch: S raises the nose by fFlightTBAngle while above -45, W lowers it while under 45 but only commands it above
  // GetFullHeight, else the look it held continues (ActionMoverState2.cpp:514-521; WndWorldControlPlayer.cpp:838-852)
  for (u32 r = 0; r < 2; ++r) {
    fl_mount(&b, &s, &f, start, rides[r]);
    f32 expect = 0;
    ff_flight_command(&b, &s, &f, FF_KEY_BACK, 0, 0, 0, FF_COLL_SERVER);
    for (u32 n = 0; n < 60; ++n) {
      if (expect > -45.0f) expect -= rides[r]->flight_tb_angle;
      ff_flight_step(&b, &s, &f, rides[r], FF_COLL_SERVER);
    }
    test_check_true(f.flight_look == FF_FLIGHT_LOOK_UP && b.flight_pitch == expect && expect <= -45.0f &&
                    expect > -45.0f - rides[r]->flight_tb_angle);
    ff_flight_command(&b, &s, &f, FF_KEY_AHEAD | FF_KEY_BACK, 0, 0, 0, FF_COLL_SERVER);
    for (u32 n = 0; n < 120; ++n) {
      if (expect < 45.0f) expect += rides[r]->flight_tb_angle;
      ff_flight_step(&b, &s, &f, rides[r], FF_COLL_SERVER);
    }
    test_check_true(f.flight_look == FF_FLIGHT_LOOK_DOWN && m_absf(b.flight_pitch - expect) < 1e-4f && expect >= 45.0f);
    ff_flight_command(&b, &s, &f, 0, 0, 0, 0, FF_COLL_SERVER);
    test_check_true(f.flight_look == FF_FLIGHT_LOOK_NONE);
  }
  // §26 legal landing; its "terrain cell 97.59" is the height vertex at the cell's corner (6912, -2964)
  v3 land = {6915.0f, 0, -2965.0f}, corner = {6912.0f, 0, -2964.0f};
  test_check_true(flyff_world_land_height(corner.x, corner.z, &corner.y) && m_absf(corner.y - 97.5907f) < 1e-3f);
  test_check_true(flyff_world_land_height(land.x, land.z, &land.y));
  test_check_true(m_absf(ff_flight_height((v3){land.x, land.y + 20, land.z}, FF_COLL_SERVER) - land.y) < 1e-3f);
  fl_mount(&b, &s, &f, land, hover);
  ff_flight_command(&b, &s, &f, FF_KEY_AHEAD, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_look == FF_FLIGHT_LOOK_NONE);
  f.flight_look = FF_FLIGHT_LOOK_DOWN;
  ff_flight_command(&b, &s, &f, FF_KEY_AHEAD, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_look == FF_FLIGHT_LOOK_DOWN);
  b.pos.y += 1;
  f.flight_look = FF_FLIGHT_LOOK_NONE;
  ff_flight_command(&b, &s, &f, FF_KEY_AHEAD, 0, 0, 0, FF_COLL_SERVER);
  test_check_true(f.flight_look == FF_FLIGHT_LOOK_DOWN);

  // mouse: yaw -= dx / 2, pitch += dy / 4 held at 45 in the direction it moves (WndWorldControlPlayer.cpp:899-916)
  fl_mount(&b, &s, &f, start, hover);
  ff_flight_command(&b, &s, &f, 0, 0, 40, -40, FF_COLL_SERVER);
  test_check_true(s.angle == fl_set_angle(-20.0f) && b.flight_pitch == -10.0f);
  ff_flight_command(&b, &s, &f, 0, 0, 0, 400, FF_COLL_SERVER);
  test_check_true(b.flight_pitch == 45.0f);
  b.flight_pitch = 50.0f;
  ff_flight_command(&b, &s, &f, 0, 0, 0, -4, FF_COLL_SERVER);
  test_check_true(b.flight_pitch == 49.0f);
  ff_flight_command(&b, &s, &f, 0, 0, (i32)0x7fffffff, 0, FF_COLL_SERVER);
  test_check_true(s.angle == fl_set_angle(fl_set_angle(-20.0f) - 180.0f));

  // bounds: Madrigal's ceiling 200, the cloud floor 85 where no solid height lies under it, else GetFullHeight
  // (World.cpp:90-91; ActionMoverCollision.cpp:106-125)
  test_check_true(ff_flight_bound(250, 0, true) == 200 && ff_flight_bound(200.5f, 300, false) == 200);
  test_check_true(ff_flight_bound(60, 0, true) == 85 && ff_flight_bound(86, 0, true) == 86);
  test_check_true(ff_flight_bound(60, 0, false) == 60 && ff_flight_bound(60, 90, true) == 90 && ff_flight_bound(95, 90, false) == 95);
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); ++n) {
    const FlyffTile *t = &ff_world_tiles[n];
    for (u32 p = 0; t->water_texture && p < 256; ++p) {
      f32 x = (f32)((t->x * 128 + (i32)(p % 16) * 8 + 4) * ff_world_mpu), zn = (f32)((t->z * 128 + (i32)(p / 16) * 8 + 4) * ff_world_mpu);
      test_check_true(flyff_world_cloud(x, -zn) == (t->water_texture[p] == FF_FLIGHT_CLOUD));
    }
  }
  test_check_true(!flyff_world_cloud(-100.0f, 100.0f));
  // climbing hard into the ceiling stops there
  fl_mount(&b, &s, &f, (v3){start.x, 196.0f, start.z}, hover);
  b.flight_pitch = -45.0f;
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  f32 top = 0;
  for (u32 n = 0; n < 600; ++n) {
    fl_fly(&b, &s, &f, hover, &tick, 1);
    top = m_maxf(top, b.pos.y);
  }
  test_check_true(top == FF_FLIGHT_MAX_Y && b.pos.y == FF_FLIGHT_MAX_Y && b.pos.z > start.z + 30);
  // diving into open land stops at GetFullHeight, sampled one metre up
  fl_mount(&b, &s, &f, (v3){land.x, land.y + 8, land.z}, hover);
  b.flight_pitch = 45.0f;
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  for (u32 n = 0; n < 360; ++n) {
    fl_fly(&b, &s, &f, hover, &tick, 1);
    test_check_true(b.pos.y >= ff_flight_height((v3){b.pos.x, b.pos.y + 1, b.pos.z}, FF_COLL_SERVER) - 1e-4f);
  }
  f32 floor = 0;
  test_check_true(flyff_world_land_height(b.pos.x, b.pos.z, &floor));
  f32 full = ff_flight_height((v3){b.pos.x, b.pos.y + 1, b.pos.z}, FF_COLL_SERVER);
  log_info("Flaris flight: dive rests at % over full height % and land %", fmt_f32(b.pos.y), fmt_f32(full), fmt_f32(floor));
  test_check_true(m_absf(b.pos.y - full) < 0.05f && full >= floor - 1e-3f);
  // the river bridge: GetFullHeight takes the deck's face over the 95 m bed (spec 03's deck, ff_stride_tests.inc)
  f32 bed = 0;
  test_check_true(flyff_world_land_height(7066.0f, -3243.77f, &bed));
  test_check_true(ff_flight_height((v3){7066.0f, 121.0f, -3243.77f}, FF_COLL_SERVER) > bed + 3);

  // terrain: NOMOVE takes the Z step back each collision, so the ride holds at the edge (ActionMoverCollision.cpp:85-97)
  v3 edge = {7630.0f, 0, -2562.0f};
  test_check_true(flyff_world_land_height(edge.x, edge.z, &edge.y));
  edge.y += 10;
  fl_mount(&b, &s, &f, edge, hover);
  ff_flight_command(&b, &s, &f, 0, 1, 0, 0, FF_COLL_SERVER);
  b32 held = false;
  for (u32 n = 0; n < 600; ++n) {
    fl_fly(&b, &s, &f, hover, &tick, 1);
    held = held || f.flight_attr == FF_ATTR_NOMOVE;
    test_check_true(flyff_world_attribute(b.pos.x, b.pos.z) != FF_ATTR_NOMOVE && b.pos.x == edge.x);
  }
  test_check_true(held && b.pos.z > edge.z && flyff_world_attribute(b.pos.x, b.pos.z + 1.0f) == FF_ATTR_NOMOVE);

  // static objects: ProcessCollisionReflection keeps the vector's length and turns it off the face it meets, and
  // finds nothing in the open sky (WorldIntersect.cpp:629-674)
  v3 sky = {start.x, 190.0f, start.z}, up = {0, 0, 0.65f};
  test_check_true(!ff_flight_reflect(sky, &up, FF_COLL_SERVER) && up.z == 0.65f);
  u32 reflected = 0;
  for (u32 i = 0; i < FF_COLL_INSTANCES && reflected < 8; ++i) {
    v3 c = v3_scale(v3_add(ff_coll_box_lo[i], ff_coll_box_hi[i]), 0.5f);
    for (u32 d = 0; d < 4; ++d) {
      v3 dir = d == 0 ? (v3){1, 0, 0} : d == 1 ? (v3){-1, 0, 0} : d == 2 ? (v3){0, 0, 1} : (v3){0, 0, -1};
      v3 from = v3_sub(c, v3_scale(dir, 3.0f)), probe = v3_scale(dir, 6.0f), was = probe;
      f32 t;
      if (!ff_coll_box_meets(i, from, v3_add(from, probe), FF_COLL_SERVER) ||
          !ff_coll_mesh_line(i, from, v3_add(from, probe), &t, NULL) || !ff_flight_reflect(from, &probe, FF_COLL_SERVER))
        continue;
      test_check_true(m_absf(v3_length(probe) - v3_length(was)) < 1e-3f && v3_length(v3_sub(probe, was)) > 1e-3f);
      ++reflected;
    }
  }
  test_check_true(reflected > 0);
}

// the owner predicts its flight tick for tick through the network from the ride the server holds: Space, mouse and keys
// as counts and levels, a lost Space press applied once when the input returns, the ground mover idle in the air,
// and a death that puts the ride in the bag and drops the mover (Mover.cpp:5201-5202)
void test_ff_flight_prediction(void) {
  local_shared FtSim *s;
  local_shared FtWitness *w;
  local_shared const FfItemProp *hover;
  local_shared NetTick from;
  local_shared v3 at, base;
  local_shared f32 pitch;
  if (is_main_thread()) {
    hover = fl_ride("II_RID_RID_BOR_HOVER");
    test_check_true(hover != NULL);
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 9640u, 9640u);
    w = ALLOC(&s->a, FtWitness);
    mem_zero(w, sizeof *w);
    at = (v3){6915.0f, 0, -2965.0f}; // §26 hover takeoff from legal land
    test_check_true(flyff_world_land_height(at.x, at.z, &at.y));
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    ft_place(s, 0, at);
    EcsEntity e = ft_avatar(s, 0);
    FfFighter fighter = ft_server_fighter(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *p = ecs_component_get_mut(s->sw, e, FfProgress);
    ff_combat_max_pools(&fighter, &c->max_hp, &p->mp, &p->fp);
    c->hp = c->max_hp;
    ecs_component_get_mut(s->sw, e, FfSkillBar)->action_point = 100;
    FfGear *gear = ecs_component_get_mut(s->sw, e, FfGear);
    gear->item[FF_PARTS_RIDE] = hover->id, gear->count[FF_PARTS_RIDE] = 1;
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfFlight)->flight_item == hover->id && FT_CLIENT(s, 0, FfFlight)->flight_item == hover->id);
    test_check_true(FT_CLIENT(s, 0, FfGear)->item[FF_PARTS_RIDE] == hover->id && FT_SERVER(s, 0, FfFlight)->flight_on == 0);
    base = FT_SERVER(s, 0, FfBody)->pos;
    // the client's counts ride every input from its view (ff_town_client_input)
    FfTownSeen *view = &s->c[0].view;
    view->flight_count = FT_CLIENT(s, 0, FfFlight)->flight_count + 1;
    view->flight_mouse_x = FT_CLIENT(s, 0, FfFlight)->flight_mouse_x + 40;
    view->flight_mouse_y = FT_CLIENT(s, 0, FfFlight)->flight_mouse_y;
    s->c[0].keys = FF_KEY_BACK;
    from = ft_tick(s);
  }
  lane_sync();
  fl_witness_to(s, from + 30, w);
  if (is_main_thread()) s->c[0].keys = 0;
  lane_sync();
  fl_witness_to(s, from + 360, w);
  if (is_main_thread()) at = FT_SERVER(s, 0, FfBody)->pos;
  lane_sync();
  fl_witness_to(s, from + 600, w);
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 0, FfStride);
    const FfFlight *fl = FT_SERVER(s, 0, FfFlight);
    const FfBody *b = FT_SERVER(s, 0, FfBody);
    f32 speed = v3_length(v3_sub(b->pos, at)) / 4.0f;
    log_info("Flaris flight: owner climbs at % world units/s, pitch %", fmt_f32(speed), fmt_f32(b->flight_pitch));
    test_check_true(fl->flight_on == 1 && t->move == FF_MOVE_STAND && t->angle == fl_set_angle(-20.0f));
    test_check_true(b->flight_pitch < -20.0f && b->flight_pitch >= -45.6f - 1e-4f && fm_whole(b->flight_pitch / FL_HOVER_TB));
    test_check_true(speed > 9.3f && speed < 9.8f && b->pos.y > base.y + 20 && b->pos.y < FF_FLIGHT_MAX_Y);
    test_check_true(FT_CLIENT(s, 0, FfBody)->flight_pitch == b->flight_pitch);
    u32 held, agree;
    ft_witnessed(w, from + 10, ft_tick(s), &held, &agree);
    log_info("Flaris flight: % of % predicted ticks right", fmt_u32(agree), fmt_u32(held));
    test_check_true(held >= 400 && agree == held);
    // the stop press is lost with every input for a while, then lands once
    s->drop_inputs = true;
    s->c[0].view.flight_count += 1;
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfFlight)->flight_on == 1);
    s->drop_inputs = false;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfFlight *fl = FT_SERVER(s, 0, FfFlight);
    test_check_true(fl->flight_on == 0 && fl->flight_move == FF_FLIGHT_MOVE_STAND && fl->flight_thrust == 0 &&
                    fl->flight_count == ecs_component_get(s->c[0].w, ft_own(s, 0), FfInput)->flight_count);
    pitch = FT_SERVER(s, 0, FfBody)->flight_pitch;
    // the ground mover's forward, jump and destination do nothing in the air; W above the land looks down
    s->c[0].keys = FF_KEY_AHEAD | FF_KEY_JUMP;
  }
  lane_sync();
  ft_run(s, 20);
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 0, FfStride);
    const FfFlight *fl = FT_SERVER(s, 0, FfFlight);
    test_check_true(t->move == FF_MOVE_STAND && t->jump == FF_JUMP_NONE && !(t->flags & FF_STRIDE_DEST));
    test_check_true(fl->flight_look == FF_FLIGHT_LOOK_DOWN && FT_SERVER(s, 0, FfBody)->flight_pitch > pitch);
    s->c[0].keys = 0;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 0;
  }
  lane_sync();
  ft_run(s, 4);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    b32 bagged = false;
    for (u32 i = 0; i < FF_TOWN_BAG; ++i) bagged = bagged || u->item[i] == hover->id;
    test_check_true(FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RIDE] == 0 && bagged);
    at = FT_SERVER(s, 0, FfBody)->pos;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfFlight *fl = FT_SERVER(s, 0, FfFlight);
    test_check_true(fl->flight_item == 0 && fl->flight_on == 0 && FT_SERVER(s, 0, FfBody)->flight_pitch == 0);
    test_check_true(FT_SERVER(s, 0, FfBody)->pos.y < at.y - 1 && FT_CLIENT(s, 0, FfFlight)->flight_item == 0);
    ft_destroy(s);
  }
  lane_sync();
}
