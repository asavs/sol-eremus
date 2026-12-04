enum { FT_STRIDE_NOWALK, FT_STRIDE_NOMOVE, FT_STRIDE_DECK, FT_STRIDE_LIP };
enum { FT_STRIDE_RECOVERY = 55 };

typedef struct {
  FfBody body;
  FfStride stride;
} FtStrideTick;

// One walk over two worlds. No setup writes to the predicted ghost; even its initial pose comes from a snapshot.
static void ft_stride_correction(u32 path, v3 at) {
  local_shared FtSim *s;
  local_shared FtWitness *w;
  local_shared NetTick resumed;
  local_shared NetPredictStats before;
  local_shared FtStrideTick *history;
  local_shared u32 repaired;
  local_shared v3 start;
  local_shared v3 stopped;
  b32 bridge = path == FT_STRIDE_DECK || path == FT_STRIDE_LIP;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 9502u, 9502u);
    w = ALLOC(&s->a, FtWitness);
    mem_zero(w, sizeof *w);
    history = ALLOC_ARRAY(&s->a, FtStrideTick, FT_STRIDE_RECOVERY);
    repaired = 0;
    start = at;
    if (!bridge) test_check_true(flyff_world_height(at.x, at.z, &start.y));
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    ft_place(s, 0, start);
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfStride)->angle = bridge ? 90 : 0;
    // The witness hashes the whole owner; its unrelated, server-only standing recovery must not change a pool.
    FfFighter fighter = ft_server_fighter(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *p = ecs_component_get_mut(s->sw, e, FfProgress);
    ff_combat_max_pools(&fighter, &c->max_hp, &p->mp, &p->fp);
    c->hp = c->max_hp;
    ecs_component_get_mut(s->sw, e, FfSkillBar)->action_point = 100;
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(v3_length(v3_sub(FT_CLIENT(s, 0, FfBody)->pos, start)) < .05f);
    s->drop_snapshots = true;
    s->c[0].keys = FF_KEY_AHEAD;
  }
  lane_sync();
  ft_run(s, 6);
  if (is_main_thread()) s->c[0].keys = 0;
  lane_sync();
  ft_run(s, 8);
  if (is_main_thread()) {
    stopped = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true((bridge ? stopped.x - start.x : stopped.z - start.z) > FT_STEP);
    test_check_true(FT_SERVER(s, 0, FfStride)->move == FF_MOVE_STAND);
    s->drop_inputs = true;
    s->c[0].keys = FF_KEY_AHEAD;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    v3 predicted = FT_CLIENT(s, 0, FfBody)->pos;
    test_check_true(FT_SERVER(s, 0, FfInput)->keys == 0 && FT_SERVER(s, 0, FfStride)->move == FF_MOVE_STAND);
    test_check_true(fm_xz(FT_SERVER(s, 0, FfBody)->pos, stopped) < .001f);
    test_check_true(FT_CLIENT(s, 0, FfStride)->move == FF_MOVE_FORWARD);
    test_check_true((bridge ? predicted.x - stopped.x : predicted.z - stopped.z) > 1);
    if (!bridge) {
      test_check_true(flyff_world_attribute(predicted.x, predicted.z) == FF_ATTR_NONE);
      test_check_true(flyff_world_attribute(predicted.x, predicted.z + .2f) == (path == FT_STRIDE_NOWALK ? FF_ATTR_NOWALK : FF_ATTR_NOMOVE));
    }
    if (path == FT_STRIDE_DECK) test_check_true(predicted.y > 100 && FT_CLIENT(s, 0, FfStride)->ground == 1);
    // At the exposed lip WORLDSERVER's projected -0.2 step drops the feet; Neuz's -0.01 leaves them on the face.
    if (path == FT_STRIDE_LIP) test_check_true(predicted.y < start.y - .5f);
    before = netcode_client_predict_stats(s->c[0].cl);
    resumed = ft_tick(s);
    s->drop_inputs = s->drop_snapshots = false;
  }
  lane_sync();
  for (u32 i = 0; i < FT_STRIDE_RECOVERY; ++i) {
    fm_step(s);
    if (is_main_thread()) {
      ft_witness(s, 0, w);
      history[i] = (FtStrideTick){*FT_SERVER(s, 0, FfBody), *FT_SERVER(s, 0, FfStride)};
      NetcodeClient *cl = s->c[0].cl;
      NetPredictStats after = netcode_client_predict_stats(cl);
      if (after.rollbacks > before.rollbacks) {
        test_check_true(after.mispredicted > before.mispredicted && after.resim_ticks > before.resim_ticks);
        NetTick tick = 0, body_tick = 0;
        u32 ghost = FT_CLIENT(s, 0, NetGhost)->id;
        FfBody body = {0};
        FfStride stride = {0};
        test_check_true(netcode_client_snapshot_component(cl, ghost, &FfBody_net_desc, &body, &body_tick));
        test_check_true(netcode_client_snapshot_component(cl, ghost, &FfStride_net_desc, &stride, &tick));
        test_check_true(body_tick == tick && tick > resumed && tick <= ft_tick(s));
        if (tick > resumed && tick <= ft_tick(s)) {
          const FtStrideTick *authority = &history[tick - resumed - 1];
          test_check_true(v3_length(v3_sub(body.pos, authority->body.pos)) == 0 && body.yaw == authority->body.yaw);
          test_check_true(stride.move == authority->stride.move && stride.ground == authority->stride.ground &&
                          stride.jump == authority->stride.jump && stride.vy == authority->stride.vy);
          // Strictly AFTER the snapshot: this tick was first predicted wrong, then replayed to the server's exact words.
          for (NetTick t = tick + 1; t <= ft_tick(s); ++t) {
            u32 k = t % FT_WITNESS;
            if (w->client_tick[k] == t && w->server_tick[k] == t && w->client[k] && w->server[k] &&
                w->client[k] != w->server[k] && net_debug_client_predicted_hash(cl, t) == w->server[k]) ++repaired;
          }
        }
      }
      before = after;
    }
    lane_sync();
  }
  if (is_main_thread()) {
    u32 held, agree;
    ft_witnessed(w, resumed + 24, ft_tick(s), &held, &agree);
    test_check_true(repaired > 0 && held >= 16 && agree == held);
    test_check_true(FT_SERVER(s, 0, FfInput)->keys & FF_KEY_AHEAD);
    v3 pos = FT_SERVER(s, 0, FfBody)->pos;
    if (path == FT_STRIDE_LIP) test_check_true(pos.y < start.y - 1);
    else if (path == FT_STRIDE_DECK) {
      f32 terrain = 0;
      test_check_true(flyff_world_height(pos.x, pos.z, &terrain));
      test_check_true(pos.x > start.x + 3 && pos.y > terrain + 5 && FT_SERVER(s, 0, FfStride)->ground == 1);
    } else {
      test_check_true(pos.z > start.z + 1 && flyff_world_attribute(pos.x, pos.z) == FF_ATTR_NONE);
      test_check_true(flyff_world_attribute(pos.x, pos.z + .2f) == (path == FT_STRIDE_NOWALK ? FF_ATTR_NOWALK : FF_ATTR_NOMOVE));
    }
    s->c[0].keys = 0;
  }
  lane_sync();
  ft_run(s, 65);
  if (is_main_thread()) {
    v3 server = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(v3_length(v3_sub(ft_said_pos(s), server)) < .001f);
    test_check_true(v3_length(v3_sub(FT_CLIENT(s, 0, FfBody)->pos, server)) < .01f);
    test_check_true(FT_CLIENT(s, 0, FfStride)->move == FF_MOVE_STAND && FT_CLIENT(s, 0, FfStride)->ground == 1);
    ft_destroy(s);
  }
  lane_sync();
}

void test_ff_stride_nowalk_correction(void) {
  ft_stride_correction(FT_STRIDE_NOWALK, (v3){7254, 0, -3038}); // final approach to the §22 stop at native Z 3036
}

void test_ff_stride_nomove_correction(void) {
  ft_stride_correction(FT_STRIDE_NOMOVE, (v3){7630, 0, -2562}); // open tile 14/5 against NOMOVE outside the prepared window
}

void test_ff_stride_deck_correction(void) {
  ft_stride_correction(FT_STRIDE_DECK, (v3){7066, 101.0558f, -3243.77f}); // Flaris river bridge, over the 95 m river bed
}

void test_ff_stride_lip_correction(void) {
  ft_stride_correction(FT_STRIDE_LIP, (v3){7065.87f, 100.95983f, -3246.880615f}); // same bridge, south lip
}
