// ---------- ASA-40: the rider's window input on the wire (call path 08) ----------

// main lane: one draw of messages with the draw's summed mouse motion
static void ft_flight_draw(FtClient *c, const AppInputEvent *events, u32 count, f32 dx) {
  ft_walk_events(c, events, count, FF_STEP_SECONDS);
  c->frame->input_events.mouse_dx = dx;
}

// the window's draw to the server, as ControlFlying reads it (WndWorldControlPlayer.cpp:666-732, 899-918;
// WndWorld.cpp:7454-7476, 7504-7507): on the ground Space is the jump and counts nothing; mounted, each Space press is
// one count of FfInput.flight_count that toggles propulsion once on both sides, no jump; a right-button drag's
// pixels steer the rider (yaw -dx/2) and leave the camera; only a middle-button drag moves the camera
void test_ff_flight_input(void) {
  FtSim *s = ft_walk_join();
  FtClient *c = &s->c[0];
  local_shared u32 hover;
  local_shared f32 angle, rotx;
  static const AppInputEvent space[2] = {{.type = INPUT_EVENT_KEYDOWN, .key = {KEY_SPACE}},
                                         {.type = INPUT_EVENT_KEYUP, .key = {KEY_SPACE}}};
  static const AppInputEvent rmb_down = {.type = INPUT_EVENT_KEYDOWN, .key = {MOUSE_RIGHT}},
                             rmb_up = {.type = INPUT_EVENT_KEYUP, .key = {MOUSE_RIGHT}},
                             mmb_down = {.type = INPUT_EVENT_KEYDOWN, .key = {MOUSE_MIDDLE}},
                             mmb_up = {.type = INPUT_EVENT_KEYUP, .key = {MOUSE_MIDDLE}};
  if (is_main_thread()) {
    hover = ff_item_id("II_RID_RID_BOR_HOVER");
    test_check_true(hover && ff_item_prop(hover)->parts == FF_PARTS_RIDE);
    ft_flight_draw(c, space, 2, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(c->player->seen.flight_count == 0 && FT_SERVER(s, 0, FfFlight)->flight_count == 0);
    test_check_true(FT_SERVER(s, 0, FfFlight)->flight_on == 0);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfGear)->item[FF_PARTS_RIDE] = hover;
  }
  lane_sync();
  ft_run(s, 40);
  if (is_main_thread()) {
    test_check_true(c->player->seen.said.gear.item[FF_PARTS_RIDE] == hover && FT_CLIENT(s, 0, FfFlight)->flight_item == hover);
    ft_flight_draw(c, space, 2, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfFlight *f = FT_SERVER(s, 0, FfFlight);
    test_check_true(c->player->seen.flight_count == 1 && f->flight_count == 1 && f->flight_on == 1);
    test_check_true(FT_CLIENT(s, 0, FfFlight)->flight_on == 1 && FT_SERVER(s, 0, FfStride)->jump == FF_JUMP_NONE);
    test_check_true(!(c->player->seen.keys & FF_KEY_JUMP));
    angle = FT_SERVER(s, 0, FfStride)->angle;
    ft_flight_draw(c, &rmb_down, 1, 40);
  }
  lane_sync();
  ft_run(s, 1);
  if (is_main_thread()) ft_flight_draw(c, &rmb_up, 1, 0);
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(c->player->seen.flight_mouse_x == 40 && FT_SERVER(s, 0, FfFlight)->flight_mouse_x == 40);
    test_check_true(FT_SERVER(s, 0, FfStride)->angle == ff_motion_angle(angle - 20.0f));
    test_check_true(FT_CLIENT(s, 0, FfStride)->angle == FT_SERVER(s, 0, FfStride)->angle);
    rotx = c->player->cam.rotx;
    ft_flight_draw(c, &mmb_down, 1, 30);
  }
  lane_sync();
  ft_run(s, 1);
  if (is_main_thread()) {
    test_check_true(c->player->cam.rotx == ff_camera_wrap(rotx + 30 * 0.2f));
    ft_flight_draw(c, &mmb_up, 1, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(c->player->seen.flight_mouse_x == 40 && FT_SERVER(s, 0, FfFlight)->flight_mouse_x == 40);
    ft_flight_draw(c, space, 2, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfFlight)->flight_count == 2 && FT_SERVER(s, 0, FfFlight)->flight_on == 0);
    ft_destroy(s);
  }
  lane_sync();
}
