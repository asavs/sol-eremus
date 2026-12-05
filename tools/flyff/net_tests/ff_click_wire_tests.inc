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
  local_shared NetPredictStats before;
  if (is_main_thread())
    ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_x_up},2,FF_STEP_SECONDS);
  lane_sync();
  ft_run(sim,20);
  if (is_main_thread()) {
    ft_walk_observe(sim,18,0);
    sim->drop_inputs = sim->drop_snapshots = true;
    before = netcode_client_predict_stats(c->cl);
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
    NetPredictStats after = netcode_client_predict_stats(c->cl);
    test_check_true(after.rollbacks > before.rollbacks && after.resim_ticks > before.resim_ticks);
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
  if (is_main_thread()) {
    ft_walk_observe(sim,22,lost);
    ft_walk_events(c,&ft_x_down,1,FF_STEP_SECONDS);
  }
  lane_sync();
  ft_run(sim,28);
  if (is_main_thread()) ft_walk_observe(sim,23,lost);
  lane_sync();
}

void test_ff_click_wire_walk(void) {
  FtSim *sim = ft_walk_join();
  ft_walk_script(sim);
  if (is_main_thread()) ft_destroy(sim);
  lane_sync();
}

typedef struct {
  NetTick tick;
  v3 pos;
  u32 count;
} FtWalkPose;

static FtWalkPose ft_walk_prediction[64];

ecs_system(ft_walk_record, EcsIn(FfBody), EcsIn(FfStride), EcsIn(NetPredicted), EcsResIn(NetSimTime)) {
  NetTick tick = net_sim_tick(ecs_sys_get_resource(NetSimTime),it->step);
  for (i32 i=0; i<it->count; ++i)
    if (net_predicted_simulate(ecs_sys_get_component(NetPredicted,i),tick))
      ft_walk_prediction[tick % ARRAY_SIZE(ft_walk_prediction)] =
          (FtWalkPose){tick,ecs_sys_get_component(FfBody,i)->pos,ecs_sys_get_component(FfStride,i)->walk_count};
}

static void ft_walk_record_schedule(EcsWorld *w) { ecs_schedule(w,ft_walk_record); }

static void ft_walk_distance(FtWalkPose previous, FtWalkPose current, NetTick tick, u32 count, f32 expected) {
  test_check_true(previous.tick == tick - 1 && current.tick == tick && current.count == count);
  test_check_true(m_absf(fm_xz(current.pos,previous.pos) - expected) < .001f);
}

static void ft_walk_phase(b32 click, b32 double_step) {
  FtSim *s = ft_walk_join();
  FtClient *c = &s->c[0];
  if (is_main_thread()) {
    mem_zero(ft_walk_prediction,sizeof ft_walk_prediction);
    s->observe_prediction = ft_walk_record_schedule;
    ft_walk_events(c,(AppInputEvent[]){{.type=INPUT_EVENT_KEYDOWN,.key={KEY_W}}},1,FF_STEP_SECONDS);
  }
  lane_sync();
  ft_run(s,16);
  if (double_step) {
    local_shared b32 due;
    for (u32 k=0; k<48; ++k) {
      if (is_main_thread()) due = c->player->seen.input_tick % 24 == 23;
      lane_sync();
      if (due) break;
      fm_step(s);
    }
  }
  if (is_main_thread()) {
    test_check_true(FT_CLIENT(s,0,FfStride)->move == FF_MOVE_FORWARD && FT_SERVER(s,0,FfStride)->move == FF_MOVE_FORWARD);
    s->drop_snapshots = true;
    if (click) ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_left_down,ft_x_up,ft_left_up},4,FF_STEP_SECONDS);
    else ft_walk_events(c,&ft_x_down,1,FF_STEP_SECONDS);
  }
  lane_sync();
  FtWalkPose server[18];
  u32 edge = 0;
  for (u32 t = 0; t < ARRAY_SIZE(server); ++t) {
    if (is_main_thread()) {
      server[t] = (FtWalkPose){fm_tick(s),FT_SERVER(s,0,FfBody)->pos,FT_SERVER(s,0,FfStride)->walk_count};
      if (t && server[t-1].count == 18 && server[t].count == 19) edge = t;
    }
    lane_sync();
    fm_step(s);
  }
  if (is_main_thread()) {
    test_check_true(edge >= 2 && edge + 1 < ARRAY_SIZE(server));
    if (edge >= 2 && edge + 1 < ARRAY_SIZE(server)) {
      test_check_true((server[edge].tick % 24 == 0) == double_step);
      for (u32 i = edge-1; i <= edge+1; ++i) {
        NetTick tick = server[i].tick;
        u32 steps = tick % 24 == 0 ? 2 : 1;
        f32 run = ff_player_spec.speed, walk = run/4;
        f32 distance = i < edge ? run * steps : walk * steps + (i == edge && !click ? run-walk : 0);
        u32 count = i < edge ? 18 : 19;
        ft_walk_distance(server[i-1],server[i],tick,count,distance);
        ft_walk_distance(ft_walk_prediction[(tick-1) % ARRAY_SIZE(ft_walk_prediction)],
                         ft_walk_prediction[tick % ARRAY_SIZE(ft_walk_prediction)],tick,count,distance);
      }
    }
    ft_destroy(s);
  }
  lane_sync();
}

void test_ff_walk_movement_phase(void) {
  ft_walk_phase(false,false);
  ft_walk_phase(false,true);
  ft_walk_phase(true,true);
}

#ifndef HZ_TEST_LOGIC_ONLY
static b32 ft_walk_draw(FlyffRuntime *s, v3 at, FfModelInstance *model) {
  static const aabb box = {.min={-2,.5f,-2},.max={2,1.5f,2}};
  local_shared b32 ready, stop;
  if (is_main_thread()) {
    Transform tr = {.position=at,.scale=V3_ONE,.rotation=quat_identity()};
    ready = false;
    stop = !ff_model_spawn_asset(s->ecs,s->assets,"flyff-test/click-face.gltf",tr,model);
    model->pick_box = &box;
  }
  lane_sync();
  u64 begin = os_time_now();
  while (!stop) {
    if (is_main_thread()) {
      ecs_transform_schedule(s->ecs);
      ecs_renderer_schedule(s->ecs);
    }
    lane_sync();
    test_ecs_flush(s->ecs,FF_STEP_SECONDS);
    if (is_main_thread()) {
      FfPickInstance draw;
      ready = ff_draw_pick_instance(s->ecs,s->renderer,model->draws->entity,&draw);
      stop = ready || asset_get_state(s->assets,HANDLE_CAST(AssetHandle,model->draws->model)) == ASSET_STATE_FAILED ||
             os_ticks_to_ms(os_time_diff(os_time_now(),begin)) > 10000;
    }
    lane_sync();
  }
  if (is_main_thread()) test_check_true(ready);
  lane_sync();
  return ready;
}

void test_ff_cooked_click_wire_walk(void) {
  FtSim *sim = ft_walk_join();
  FtClient *c = &sim->c[0];
  FlyffRuntime *s = c->player;
  local_shared u32 serial;
  if (is_main_thread()) {
    ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_x_up},2,FF_STEP_SECONDS);
    fm_face(sim,0);
  }
  lane_sync();
  ft_run(sim,30);
  if (is_main_thread()) {
    ft_walk_observe(sim,18,0);
    c->frame->dt = 0;
    s->play.count = 1;
    s->play.mobs = ALLOC(&sim->a,FfPlayMob);
    s->play.mobs[0] = (FfPlayMob){.spec=&ff_mob_specs[0],.name=(CString)ff_mob_specs[0].name};
    serial = ft_drop(sim,(FfGround){.amount=3,.pos=v3_add(s->focus,(v3){0,0,5})});
    ecs_resource_set_ref(c->w,AppMemory,c->frame);
    ecs_assets_init(c->w,NULL);
    ecs_transform_init(c->w,NULL);
    ecs_renderer_init(c->w,&(RendererInitDesc){.sample_count=1,.pool_growth_mode=1,.output_target=test_ctx()->gfx.rt,
                      .output_width=test_ctx()->gfx.width,.output_height=test_ctx()->gfx.height});
    s->assets = ecs_resource_get_mut(c->w,AssetSystem);
    s->renderer = ecs_resource_get_mut(c->w,RendererState);
  }
  lane_sync();
  ft_run(sim,24);
  FfPlayCoin *coin = s->play.coins;
  while (coin && coin->serial != serial) coin = coin->next;
  FfPlayMob *mob = &s->play.mobs[0];
  if (is_main_thread()) test_check_true(coin && serial && mob->hp > 0 && mob->serial);
  lane_sync();
  for (u32 i = 0; i < 2 && coin; ++i) {
    v3 at = i ? mob->pos : coin->pos;
    FfModelInstance *model = i ? &mob->model : &coin->model;
    if (!ft_walk_draw(s,at,model)) break;
    if (is_main_thread()) {
      v3 center = v3_add(at,V3_UP), target = ff_camera_target(s->focus);
      s->camera.pos = v3_add(center,v3_scale(v3_normalize(v3_sub(center,target)),8));
      sim->drop_inputs = sim->drop_snapshots = true;
      ft_walk_events(c,(AppInputEvent[]){ft_x_down,ft_left_down,ft_x_up,ft_left_up},4,0);
    }
    lane_sync();
    ft_run(sim,20);
    NetTick before = fm_tick(sim);
    if (is_main_thread()) {
      if (!i) test_check_true(s->interact.mode == FF_INTERACT_LOOT && s->interact.coin == serial);
      else test_check_true(s->interact.mode == FF_INTERACT_PRESSED && s->play.target == 0 && s->interact.mob_serial == mob->serial);
      ft_walk_mode(FT_CLIENT(sim,0,FfStride),19+i);
      ft_walk_mode(FT_SERVER(sim,0,FfStride),18+i);
      sim->drop_inputs = sim->drop_snapshots = false;
      ff_model_release(c->w,s->assets,model);
      ft_walk_events(c,(AppInputEvent[]){ft_left_down,ft_left_up},2,0);
    }
    lane_sync();
    ft_run(sim,32);
    if (is_main_thread()) ft_walk_observe(sim,19+i,before);
    lane_sync();
  }
  lane_sync();
  if (is_main_thread()) {
    RendererState *renderer = s->renderer;
    AssetSystem *assets = s->assets;
    ft_destroy(sim);
    renderer_destroy(renderer);
    asset_system_destroy(assets);
  }
  lane_sync();
}
#endif
