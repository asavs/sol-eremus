static const AppInputEvent ft_x_down = {.type=INPUT_EVENT_KEYDOWN,.key={KEY_X}},
                           ft_x_up = {.type=INPUT_EVENT_KEYUP,.key={KEY_X}},
                           ft_left_down = {.type=INPUT_EVENT_KEYDOWN,.key={MOUSE_LEFT}},
                           ft_left_up = {.type=INPUT_EVENT_KEYUP,.key={MOUSE_LEFT}};

static void ft_walk_events(FtClient *c, const AppInputEvent *events, u32 count, f32 dt) {
  c->frame->dt = dt;
  memcpy(c->frame->input_events.events,events,count * sizeof *events);
  c->frame->input_events.len = count;
}

static void ft_walk_mode(const FfStride *stride, u32 count) {
  test_check_true(stride && stride->walk_count == count);
  test_check_true(stride && !!(stride->flags & FF_STRIDE_WALK) == (count & 1u));
}

static FtSim *ft_walk_join(void) {
  local_shared FtSim *sim;
  if (is_main_thread()) {
    sim = fm_create(NULL,1);
    ft_client_open(sim,0,9720,9720);
  }
  lane_sync();
  ft_run(sim,72);
  if (is_main_thread())
    ecs_component_get_mut(sim->sw,ft_avatar(sim,0),FfStride)->walk_count = 18;
  lane_sync();
  ft_run(sim,36);
  if (is_main_thread()) {
    FtClient *c = &sim->c[0];
    c->player = ft_frame_runtime(&sim->a);
    c->player->client = c->cl;
    c->player->ecs = c->w;
    c->player->play.remote = true;
    c->frame = ALLOC(&sim->a,AppMemory);
    *c->frame = (AppMemory){.canvas_width=1024,.canvas_height=768,
                            .input_events={.mouse_x=512,.mouse_y=384}};
  }
  lane_sync();
  ft_run(sim,12);
  if (is_main_thread()) {
    test_check_true(sim->c[0].player->seen.joined);
    ft_walk_mode(FT_CLIENT(sim,0,FfStride),18);
    ft_walk_mode(FT_SERVER(sim,0,FfStride),18);
  }
  lane_sync();
  return sim;
}

static void ft_walk_observe(FtSim *sim, u32 count, NetTick after) {
  FtClient *c = &sim->c[0];
  FfStride snapshot = {0};
  NetTick tick = 0;
  test_check_true(netcode_client_snapshot_component(c->cl,FT_CLIENT(sim,0,NetGhost)->id,&FfStride_net_desc,
                                                    &snapshot,&tick) && tick > after);
  ft_walk_mode(&snapshot,count);
  ft_walk_mode(FT_CLIENT(sim,0,FfStride),count);
  ft_walk_mode(FT_SERVER(sim,0,FfStride),count);
}

static void ft_walk_script(FtSim *sim) {
  FtClient *c = &sim->c[0];
  local_shared NetTick lost;
  if (is_main_thread())
    ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_x_up},2,FF_STEP_SECONDS);
  lane_sync();
  ft_run(sim,20);
  if (is_main_thread()) {
    ft_walk_observe(sim,18,0);
    sim->drop_inputs = sim->drop_snapshots = true;
    lost = fm_tick(sim);
    ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_left_down,ft_x_up,ft_left_up},4,0);
  }
  lane_sync();
  ft_run(sim,30);
  if (is_main_thread()) {
    ft_walk_mode(FT_CLIENT(sim,0,FfStride),19);
    ft_walk_mode(FT_SERVER(sim,0,FfStride),18);
    sim->drop_inputs = sim->drop_snapshots = false;
    c->frame->dt = FF_STEP_SECONDS;
  }
  lane_sync();
  ft_run(sim,48);
  if (is_main_thread()) {
    ft_walk_observe(sim,19,lost);
    ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_left_down,ft_left_up,ft_left_down,ft_left_up},5,2*FF_STEP_SECONDS);
  }
  lane_sync();
  ft_run(sim,24);
  if (is_main_thread()) {
    ft_walk_observe(sim,20,lost);
    ft_walk_events(c,(AppInputEvent[]){ft_x_up,ft_left_down,ft_left_up,
                  ft_x_down,ft_left_down,ft_left_up,ft_x_up,ft_left_down,ft_left_up,
                  ft_x_down,ft_left_down,ft_left_up,ft_x_up},13,FF_STEP_SECONDS);
  }
  lane_sync();
  ft_run(sim,32);
  if (is_main_thread()) ft_walk_observe(sim,22,lost);
  lane_sync();
}

void test_ff_click_wire_walk(void) {
  FtSim *sim = ft_walk_join();
  ft_walk_script(sim);
  if (is_main_thread()) ft_destroy(sim);
  lane_sync();
}
