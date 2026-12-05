// ---------- ASA-40: the mounted rider and its ride (call path 08) ----------

// the staged rides: each is a PARTS_RIDE item with a drawable OT_ITEM mesh, and the four clips its dwUseMotion picks at
// MTA_FSTAND1, MTA_FRUNNING1, MTA_FLTURN1 and MTA_FRTURN1 are the rider's own (ActionMoverState2.cpp:468-512)
void test_ff_ride_rows(void) {
  if (!is_main_thread()) return;
  static const u32 mta[4] = {0, 7, 3, 5};
  u32 sticks = 0, first[2] = {0};
  test_check_true(ARRAY_SIZE(ff_ride_defs) == 2);
  for (u32 i = 0; i < ARRAY_SIZE(ff_ride_defs); ++i) {
    const FfRideDef *r = &ff_ride_defs[i];
    const FfItemProp *prop = ff_item_prop(r->item);
    test_check_true(prop && prop->parts == FF_PARTS_RIDE && ff_ride_def(r->item) == r);
    const FfBindingDef *mesh = ff_model_lookup(ff_ride_type, r->item);
    test_check_true(mesh && mesh->draw_count > 0);
    CString poses[4] = {r->stand, r->run, r->left, r->right};
    const FfMotionDef *stand = ff_model_motion_def(ff_player_type, ff_player_spec.id, r->stand);
    test_check_true(stand && stand->has_id);
    for (u32 k = 0; stand && k < 4; ++k) {
      const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, poses[k]);
      test_check_true(clip && clip->has_id && clip->id == stand->id + mta[k]);
    }
    sticks += r->stick != 0;
    first[i] = stand ? stand->id : 0;
  }
  // one broom (IK3_STICK) and one board, each with its own clip family
  test_check_true(sticks == 1 && first[0] != first[1]);
  test_check_true(!ff_ride_def(0));
}

// a rider as another client sees it: FfGear's PARTS_RIDE and FfBody's pitch are every viewer's, so the observer seats
// the ride, plays its standing clip and pitches the rider exactly as the server's avatar holds them
void test_ff_ride_observed(void) {
  local_shared FtSim *s;
  local_shared u32 board;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5401u, 0x9e3779b97f4a7c15ull * 5401u);
    ft_client_open(s, 1, 5402u, 0x9e3779b97f4a7c15ull * 5402u);
    board = 0;
    for (u32 i = 0; i < ARRAY_SIZE(ff_ride_defs); ++i)
      if (!ff_ride_defs[i].stick) board = ff_ride_defs[i].item;
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfGear)->item[FF_PARTS_RIDE] = board;
    ecs_component_get_mut(s->sw, e, FfBody)->flight_pitch = -20;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    u32 ghost = ecs_component_get(s->sw, ft_avatar(s, 0), NetGhost)->id;
    EcsEntity other = 0;
    ecs_query_foreach(ecs_query(s->c[1].w, EcsIn(NetGhost), EcsWith(FfBody)), it) {
      const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
      for (i32 i = 0; i < it.count; i++)
        if (g[i].id == ghost) other = it.entities[i];
    }
    test_check_true(other != 0);
    const FfGear *gear = other ? ecs_component_get(s->c[1].w, other, FfGear) : NULL;
    const FfBody *seen = other ? ecs_component_get(s->c[1].w, other, FfBody) : NULL;
    const FfBody *held = FT_SERVER(s, 0, FfBody);
    test_check_true(gear && gear->item[FF_PARTS_RIDE] == board && FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RIDE] == board);
    const FfRideDef *ride = gear ? ff_ride_def(gear->item[FF_PARTS_RIDE]) : NULL;
    test_check_true(ride && !ride->stick && cstr_equal(ff_ride_pose(ride, false, 0), ride->stand));
    test_check_true(seen && seen->flight_pitch == held->flight_pitch);
    if (seen) {
      v3 nose = quat_rotate(ff_ride_rotation(seen->yaw, seen->flight_pitch), (v3){0, 0, 1});
      test_check_true(seen->flight_pitch < 0 ? nose.y > 0 : nose.y <= 0);
    }
    ft_destroy(s);
  }
  lane_sync();
}
