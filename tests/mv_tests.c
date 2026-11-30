// Hearthvale on the real server and client worlds: mob splines, transactions, chat, combat at four latencies, aggro, swimming, joins and the crowd
#include "mv_sim_harness.h"

// ---- mv_mob_spline: 200+ mobs for 20 s, every client position the server's ----

typedef struct MtSpline {
  f32 worst;
  u32 compared, moving, segments;
  u32 *prev;
} MtSpline;

hz_internal void mt_spline_each(MtSim *s, void *user) {
  MtSpline *sp = user;
  if (!sp->prev)
    sp->prev = ALLOC_ARRAY(&s->a, u32, MV_SPAWN_COUNT);
  for (u32 m = 0; m < MV_SPAWN_COUNT; m++) {
    u32 st = ecs_component_get(s->sw, s->mob_s[m], MvMobPath)->start_tick;
    sp->segments += st != sp->prev[m];
    sp->prev[m] = st;
  }
  f32 frac;
  NetTick ti = netcode_client_interpolation_tick(s->cl[0], &frac);
  if (s->tick < 600u || !ti || net_tick_since(s->tick, ti) >= (i32)MT_HISTORY - 2)
    return;
  ecs_query_foreach(ecs_query(s->cw[0], EcsIn(EcsStableId), EcsIn(MvMobPath)), it) {
    const EcsStableId *ids = ecs_iter_get_component(&it, EcsStableId, 0);
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 1);
    for (i32 i = 0; i < it.count; i++) {
      u32 m = (u32)(ids[i].id - MV_MOB_STABLE_BASE);
      if (m >= MV_SPAWN_COUNT)
        continue;
      const MvMobPath *srv = &s->history[(u64)(ti % MT_HISTORY) * MV_SPAWN_COUNT + m];
      f32 d = v3_length(v3_sub(mv_path_pos(s->terrain, srv, ti), mv_path_pos(s->terrain, &paths[i], ti)));
      sp->worst = d > sp->worst ? d : sp->worst;
      sp->compared++;
      sp->moving += srv->speed_cms != 0u;
    }
  }
}

void test_mv_mob_spline(void) {
  local_shared MtSim *s;
  local_shared MtSpline sp;
  const u32 latency_us[2] = {1000, 30000};
  for (u32 lat = 0; lat < 2; lat++) {
    if (is_main_thread()) {
      s = mt_create(1, 0, 0x62);
      s->snap_cap = 20000;
      s->latency_us = latency_us[lat];
      s->jitter_us = lat == 0 ? 0u : 2000u;
      s->record = true;
      mt_connect(s, 0);
      sp = (MtSpline){0};
    }
    lane_sync();
    mt_run_ex(s, 20 * 60, mt_spline_each, &sp);
    if (is_main_thread()) {
      log_info("mv_mob_spline: % ms each way: % mobs, % positions compared, % while walking, worst error % m, % strolls started", fmt_u32(latency_us[lat] / 1000u),
               fmt_u32(MV_SPAWN_COUNT), fmt_u32(sp.compared), fmt_u32(sp.moving), fmt_f32_p(sp.worst, 5), fmt_u32(sp.segments));
      test_check_true(MV_SPAWN_COUNT >= 200u);
      test_check_true(sp.compared > 100000u);
      test_check_true(sp.moving > 1000u);
      test_check_true(sp.worst < 0.01f);
      mt_destroy(s);
    }
    lane_sync();
  }
}

// ---- mv_transactions: 300 presses per line profile, every one applied once and in order ----

typedef struct MtTrade {
  MvPurse mirror;
  u32 vendor, presses, total, applied;
} MtTrade;

hz_internal u32 mt_npc_index(const char *name) {
  for (u32 k = 0; k < MV_NPC_COUNT; k++)
    if (str_contains(cstr_to_str(mv_npcs[k].name), cstr_to_str(name)))
      return k;
  return 0;
}

hz_internal void mt_trade_each(MtSim *s, void *user) {
  MtTrade *t = user;
  if (s->tick % 3u != 0u || t->presses >= t->total)
    return;
  u32 op = 1u + pcg32_next(&s->rng) % 3u;
  u32 arg = op == MV_TRADE_BUY ? pcg32_next(&s->rng) % (mv_vendors[t->vendor].count + 1u)
                               : op == MV_TRADE_SELL ? pcg32_next(&s->rng) % MV_BAG_SLOTS : pcg32_next(&s->rng) % MV_BUYBACK_SLOTS;
  if (mv_trade_apply(&t->mirror, t->vendor, op, arg) == MV_ERR_NONE)
    t->applied++;
  s->in[0].trade_set = true;
  s->in[0].trade_op = op;
  s->in[0].trade_arg = arg;
  t->presses++;
}

hz_internal b32 mt_purse_same(const MvPurse *a, const MvPurse *b) {
  b32 same = a->copper == b->copper;
  for (u32 k = 0; k < MV_BAG_SLOTS; k++)
    same &= a->item[k] == b->item[k] && a->count[k] == b->count[k];
  for (u32 k = 0; k < MV_BUYBACK_SLOTS; k++)
    same &= a->bb_item[k] == b->bb_item[k] && a->bb_count[k] == b->bb_count[k];
  return same;
}

void test_mv_transactions(void) {
  local_shared MtSim *s;
  local_shared MtTrade t;
  local_shared u32 npc;
  if (is_main_thread()) {
    s = mt_create(1, 0, 0x64);
    mt_connect(s, 0);
    npc = mt_npc_index("Brogan");
  }
  lane_sync();
  mt_run(s, 90);
  if (is_main_thread())
    mt_gm(s, 0, MV_GM_TP, 0, mv_npcs[npc].x + 1.5f, mv_npcs[npc].z);
  mt_run(s, 30);
  if (is_main_thread()) {
    mt_gm(s, 0, MV_GM_MONEY, 400000, 0.0f, 0.0f);
    s->in[0].target = s->npc_c[0][npc];
  }
  mt_run(s, 60);
  const char *names[3] = {"loss5", "duplicate", "reorder"};
  for (u32 p = 0; p < 3; p++) {
    if (is_main_thread()) {
      s->loss_ppm = p == 0 ? 50000u : 0u;
      s->dup_ppm = p == 1 ? 250000u : 0u;
      s->latency_us = p == 2 ? 60000u : 30000u;
      s->jitter_us = p == 2 ? 90000u : 2000u;
      t = (MtTrade){.vendor = mv_npcs[npc].vendor, .total = 300u, .mirror = *ecs_component_get(s->sw, mt_server_avatar(s, 0), MvPurse)};
    }
    lane_sync();
    mt_run_ex(s, 3u * 300u + 60u, mt_trade_each, &t);
    if (is_main_thread())
      s->loss_ppm = s->dup_ppm = 0, s->jitter_us = 2000;
    lane_sync();
    mt_run(s, 120);
    if (is_main_thread()) {
      const MvPurse *sp = ecs_component_get(s->sw, mt_server_avatar(s, 0), MvPurse);
      const MvPurse *cp = ecs_component_get(s->cw[0], mt_own(s, 0), MvPurse);
      log_info("mv_transactions %: % presses, % took effect; copper server % client % expected %", fmt_cstr(names[p]), fmt_u32(t.presses),
               fmt_u32(t.applied), fmt_u32(sp->copper), fmt_u32(cp->copper), fmt_u32(t.mirror.copper));
      test_check_true(t.presses == 300u);
      test_check_true(t.applied > 100u);
      test_check_true(mt_purse_same(sp, &t.mirror));
      test_check_true(mt_purse_same(cp, sp));
    }
    lane_sync();
  }
  if (is_main_thread())
    mt_destroy(s);
}

// ---- mv_loot_bag_full: a full bag takes the copper and what still stacks; the rest stays on the corpse ----

void test_mv_loot_bag_full(void) {
  MvPurse purse = {0};
  for (u32 k = 0; k < MV_BAG_SLOTS; k++)
    purse.item[k] = (u16)(10u + k), purse.count[k] = 1;
  MvMobUnit corpse = {.loot_copper = 37, .loot_item = {40, 10, 41}, .loot_count = {1, 1, 2}};
  MvFeed feed = {0};
  test_check_true(!mv_loot_take(&corpse, &purse, &feed, 24));
  test_check_true(purse.copper == 37u && corpse.loot_copper == 0u);
  test_check_true(purse.count[0] == 2u); // item 10 stacked
  test_check_true(corpse.loot_item[0] == 40u && corpse.loot_count[0] == 1u);
  test_check_true(corpse.loot_item[1] == 41u && corpse.loot_count[1] == 2u);
  test_check_true(corpse.loot_item[2] == 0u && corpse.loot_count[2] == 0u);
  purse.item[5] = 0, purse.count[5] = 0;
  test_check_true(!mv_loot_take(&corpse, &purse, &feed, 48));
  test_check_true(purse.item[5] == 40u && corpse.loot_item[0] == 41u && corpse.loot_item[1] == 0u);
  purse.item[6] = 0, purse.count[6] = 0;
  test_check_true(mv_loot_take(&corpse, &purse, &feed, 72));
  test_check_true(purse.item[6] == 41u && purse.count[6] == 2u && corpse.loot_item[0] == 0u);
}

// ---- mv_chat_ranges: who hears a line, whispers once each, the rate limit, no old lines ----

hz_internal void mt_teleport(MtSim *s, u32 k, f32 x, f32 z) { mt_gm(s, k, MV_GM_TP, 0, x, z); }

hz_internal void mt_say(MtSim *s, u32 k, u32 kind, const char *text) { mt_chat(s, k, kind, cstr_to_str(text)); }

hz_internal void mt_whisper(MtSim *s, u32 from, u32 to, const char *text) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  mt_chat(s, from, MV_CHAT_WHISPER, str_format(&ta.allocator, "% %", fmt_str(multiplayer_name(s->cw[to], mt_own(s, to))), fmt_cstr(text)));
  tctx_temp_allocator_end(ta);
}

typedef struct MtBurst {
  u32 speakers[4];
  u32 tick0;
} MtBurst;

// 4 speakers, a yell each a tick for 25 ticks
hz_internal void mt_burst_each(MtSim *s, void *user) {
  MtBurst *b = user;
  if (s->tick - b->tick0 >= 25u)
    return;
  for (u32 i = 0; i < 4u; i++)
    mt_say(s, b->speakers[i], MV_CHAT_YELL, "yo");
}

// chat RPC entities on a world: none once the frame that received them is over
hz_internal u32 mt_lines_alive(MtSim *s, u32 k) {
  EcsWorld *w = k == UINT32_MAX ? s->sw : s->cw[k];
  u32 n = 0;
  ecs_query_foreach(ecs_query(w, EcsWith(MvChatSend)), it) n += (u32)it.count;
  ecs_query_foreach(ecs_query(w, EcsWith(MvChatHeard)), it) n += (u32)it.count;
  return n;
}

hz_internal u64 mt_over_rate(MtSim *s, const MtBurst *b) {
  u64 n = 0;
  for (u32 i = 0; i < 4u; i++)
    n += netcode_server_validation(s->srv, s->conn[b->speakers[i]]).rpcs_over_rate;
  return n;
}

#define MT_MAIN if (is_main_thread())

// every lane
void test_mv_chat_ranges(void) {
  local_shared MtSim *s;
  local_shared MtBurst b;
  local_shared u32 yelled0, shown0, copper0;
  local_shared u64 over0;
  const f32 x0 = -150.0f;
  const u32 from[5] = {0, 2, 3, 4, 5};
  MT_MAIN {
    s = mt_create(8, 0, 0x65);
    for (u32 k = 0; k < 6; k++)
      mt_connect(s, k);
  }
  lane_sync();
  mt_run(s, 120);
  // say reaches 40 yd, not 41
  MT_MAIN {
    s->loss_ppm = 50000;
    mt_teleport(s, 0, x0, 0.0f);
    mt_teleport(s, 1, x0 + 39.0f * MV_YD, 0.0f);
    mt_teleport(s, 2, x0 + 41.0f * MV_YD, 0.0f);
  }
  mt_run(s, 90);
  MT_MAIN mt_say(s, 0, MV_CHAT_SAY, "hello");
  mt_run(s, 150);
  MT_MAIN {
    log_info("mv_chat_ranges: say at 39 yd heard %, at 41 yd heard %", fmt_u32(s->log[1].shown[MV_CHAT_SAY]), fmt_u32(s->log[2].shown[MV_CHAT_SAY]));
    test_check_true(s->log[0].shown[MV_CHAT_SAY] == 1u);
    test_check_true(s->log[1].shown[MV_CHAT_SAY] == 1u);
    test_check_true(s->log[2].shown[MV_CHAT_SAY] == 0u);
    mt_teleport(s, 1, x0 + 299.0f * MV_YD, 0.0f);
    mt_teleport(s, 2, x0 + 301.0f * MV_YD, 0.0f);
  }
  // yell reaches 300 yd, not 301
  mt_run(s, 90);
  MT_MAIN mt_say(s, 0, MV_CHAT_YELL, "yo");
  mt_run(s, 150);
  MT_MAIN {
    log_info("mv_chat_ranges: yell at 299 yd heard %, at 301 yd heard %", fmt_u32(s->log[1].shown[MV_CHAT_YELL]), fmt_u32(s->log[2].shown[MV_CHAT_YELL]));
    test_check_true(s->log[1].shown[MV_CHAT_YELL] == 1u);
    test_check_true(s->log[2].shown[MV_CHAT_YELL] == 0u);
    mt_say(s, 0, MV_CHAT_GENERAL, "all");
  }
  // General reaches everyone; a second line inside its gap is refused
  mt_run(s, 30);
  MT_MAIN mt_say(s, 0, MV_CHAT_GENERAL, "again");
  mt_run(s, 120);
  MT_MAIN {
    for (u32 k = 0; k < 6; k++)
      test_check_true(s->log[k].shown[MV_CHAT_GENERAL] == 1u);
    test_check_true(ecs_resource_get(s->sw, MvChat)->refused == 1u);
    mt_whisper(s, 0, 1, "psst");
  }
  // a whisper reaches only the one named
  mt_run(s, 150);
  MT_MAIN {
    test_check_true(s->log[1].whispers == 1u);
    for (u32 k = 0; k < 6; k++)
      if (k != 1u)
        test_check_true(s->log[k].whispers == 0u);
    log_info("mv_chat_ranges: General heard by 6 of 6 and its repeat refused, a whisper by its one name");
    for (u32 i = 0; i < 5u; i++)
      mt_whisper(s, from[i], 1, "lossy");
  }
  // five whispers in one tick under loss: each arrives once
  mt_run(s, 300);
  MT_MAIN {
    test_check_true(s->log[1].whispers == 6u);
    for (u32 i = 0; i < 5u; i++) {
      String name = multiplayer_name(s->cw[from[i]], mt_own(s, from[i]));
      u32 seen = 0;
      for (u32 j = 1; j < 6u; j++)
        seen += str_equal(mv_name_str(&s->log[1].whisper_from[j]), name);
      test_check_true(seen == 1u);
    }
    log_info("mv_chat_ranges: 5 whispers in one tick under loss shown % times, once each", fmt_u32(s->log[1].whispers - 1u));
    s->loss_ppm = 0;
  }
  // 100 yells in 25 ticks: the RPC's rate admits a second's burst and its rate after, the rest are dropped, and the listener hears exactly the admitted
  mt_run(s, 60 * 2);
  MT_MAIN {
    b = (MtBurst){.speakers = {0, 2, 3, 4}, .tick0 = s->tick + 1u};
    yelled0 = ecs_resource_get(s->sw, MvChat)->yelled;
    shown0 = s->log[1].shown[MV_CHAT_YELL];
    over0 = mt_over_rate(s, &b);
  }
  lane_sync();
  mt_run_ex(s, 60, mt_burst_each, &b);
  mt_run(s, 60);
  MT_MAIN {
    u32 admitted = ecs_resource_get(s->sw, MvChat)->yelled - yelled0;
    u64 dropped = mt_over_rate(s, &b) - over0;
    u32 heard = s->log[1].shown[MV_CHAT_YELL] - shown0;
    log_info("mv_chat_ranges: 100 yells in 25 ticks: % admitted, % over the rate, % heard by a listener", fmt_u32(admitted), fmt_u64(dropped), fmt_u32(heard));
    test_check_true(admitted + dropped == 100u);
    test_check_true(admitted >= 4u * 3u && admitted <= 4u * 5u);
    test_check_true(heard == admitted);
  }
  // a client joining after the lines logs none of them, only the ones posted after
  MT_MAIN mt_connect(s, 6);
  mt_run(s, 60 * 2);
  MT_MAIN {
    test_check_true(s->log[6].shown[MV_CHAT_YELL] == 0u);
    mt_say(s, 5, MV_CHAT_GENERAL, "welcome");
  }
  mt_run(s, 60);
  MT_MAIN test_check_true(s->log[6].shown[MV_CHAT_GENERAL] == 1u);
  // a GM command from a player who is not a GM is dropped: nothing changes and no answer comes
  MT_MAIN {
    copper0 = ecs_component_get(s->sw, mt_server_avatar(s, 2), MvPurse)->copper;
    netcode_client_rpc(s->cl[2], &MvGmCommand_net_desc, &(MvGmCommand){.verb = MV_GM_MONEY, .value = 999});
  }
  mt_run(s, 60);
  MT_MAIN {
    test_check_true(ecs_resource_get(s->sw, MvChat)->gm_denied == 1u);
    test_check_true(ecs_component_get(s->sw, mt_server_avatar(s, 2), MvPurse)->copper == copper0);
    test_check_true(s->log[2].shown[MV_CHAT_SYSTEM] == 0u);
  }
  // idle: nothing left on any world once the lines are shown
  mt_run(s, 60);
  MT_MAIN {
    test_check_true(mt_lines_alive(s, UINT32_MAX) == 0u);
    for (u32 k = 0; k < 7; k++)
      if (s->up[k])
        test_check_true(mt_lines_alive(s, k) == 0u);
    mt_destroy(s);
  }
}

// ---- mv_combat_latency: one scripted fight at four latencies, the same outcome every time ----

typedef struct MtFight {
  u64 done[2];     // script steps taken, a bit each
  u32 mob, far_mob;
  u32 errors_seen; // bit per MvError the server raised on an avatar
  u32 err_seq[2];
  u32 cast_server, cast_client;
  u32 bad_batch;   // feed entries whose tick is not a multiple of 24
  u32 feed_entries;
} MtFight;

hz_internal b32 mt_once(MtFight *f, u32 k, u32 step, u32 now, u32 at) {
  u64 bit = 1ull << step;
  if (now < at || (f->done[k] & bit))
    return false;
  f->done[k] |= bit;
  return true;
}

hz_internal void mt_fight_drive(MtSim *s, u32 k, void *user) {
  MtFight *f = user;
  if (k > 1u)
    return;
  u32 now = netcode_client_input_tick(s->cl[k]);
  MtInput *in = &s->in[k];
  const MvSpawnRow *row = &mv_spawns[f->mob];
  if (mt_once(f, k, 3, now, 300)) {
    in->target = s->mob_c[k][f->mob];
  } else if (k == 0u && mt_once(f, k, 4, now, 320)) {
    in->yaw = -0.5f * M_PI; // facing away: the swings are refused
  } else if (k == 0u && mt_once(f, k, 5, now, 321)) {
    in->attack_set = true;
  } else if (k == 0u && mt_once(f, k, 6, now, 380)) {
    in->yaw = 0.5f * M_PI;
  } else if (k == 0u && mt_once(f, k, 7, now, 700)) {
    in->target = s->mob_c[k][f->far_mob];
  } else if (k == 0u && mt_once(f, k, 8, now, 710)) {
    in->ability_set = true;
    in->ability_slot = 1;
  } else if (k == 1u && mt_once(f, k, 4, now, 330)) {
    in->ability_set = true;
    in->ability_slot = 1;
  } else if (k == 1u && mt_once(f, k, 5, now, 360)) {
    in->move_set = true; // walking while the cast runs interrupts it
    in->move = (v2){0.0f, 1.0f};
  } else if (k == 1u && mt_once(f, k, 6, now, 372)) {
    in->move_set = false;
  } else if (k == 1u && mt_once(f, k, 7, now, 420)) {
    in->ability_set = true;
    in->ability_slot = 1;
  }
}

hz_internal void mt_fight_each(MtSim *s, void *user) {
  MtFight *f = user;
  const MvSpawnRow *row = &mv_spawns[f->mob];
  for (u32 k = 0; k < 2u; k++) {
    if (s->tick == 200u) // the GM setup at fixed server ticks, so every latency fights from the same state
      mt_gm(s, k, MV_GM_LEVEL, 4, 0.0f, 0.0f);
    else if (s->tick == 210u)
      mt_gm(s, k, MV_GM_POWER, 100, 0.0f, 0.0f);
    else if (s->tick == 240u)
      mt_gm(s, k, MV_GM_TP, 0, row->x - (k == 0u ? 3.0f : 14.0f), row->z);
  }
  for (u32 k = 0; k < 2u; k++) {
    EcsEntity e = mt_server_avatar(s, k);
    if (!e)
      continue;
    const MvCaster *cs = ecs_component_get(s->sw, e, MvCaster);
    if (cs->error_seq != f->err_seq[k]) {
      f->err_seq[k] = cs->error_seq;
      f->errors_seen |= 1u << cs->error_code;
    }
    if (k == 1u && !f->cast_server && cs->cast_start)
      f->cast_server = cs->cast_start;
    EcsEntity c = mt_own(s, k);
    const MvCaster *cc = c ? ecs_component_get(s->cw[k], c, MvCaster) : NULL;
    if (k == 1u && !f->cast_client && cc && cc->cast_start)
      f->cast_client = cc->cast_start;
  }
}

hz_internal u32 mt_fight_count_feed(const MvFeed *feed, MtFight *f) {
  u32 n = 0;
  for (u32 i = 0; i < MV_FEED_RING; i++)
    if (feed->tick[i]) {
      n++;
      f->bad_batch += feed->tick[i] % 24u != 0u;
    }
  f->feed_entries += n;
  return n;
}

void test_mv_combat_latency(void) {
  local_shared u32 sig[4];
  local_shared MtFight fight[4];
  local_shared MtSim *s;
  const u32 lag_ms[4] = {50, 150, 300, 600};
  for (u32 run = 0; run < 4; run++) {
    if (is_main_thread()) {
      s = mt_create(2, 0, 0x63);
      s->latency_us = lag_ms[run] * 500u;
      s->jitter_us = 0;
      fight[run] = (MtFight){0};
      u32 pick = UINT32_MAX;
      for (u32 m = 0; m < MV_SPAWN_COUNT && pick == UINT32_MAX; m++)
        if (mv_spawns[m].family == MV_FAM_PUP && mv_flat_dist((v3){mv_spawns[m].x, 0, mv_spawns[m].z}, (v3){0, 0, 0}) < 200.0f)
          pick = m;
      fight[run].mob = pick;
      fight[run].far_mob = (pick + 120u) % MV_SPAWN_COUNT;
      s->drive = mt_fight_drive;
      s->drive_user = &fight[run];
      mt_connect(s, 0);
      mt_connect(s, 1);
    }
    lane_sync();
    mt_run_ex(s, 60 * 22, mt_fight_each, &fight[run]);
    if (is_main_thread()) {
      MtFight *f = &fight[run];
      const MvMobUnit *mob = ecs_component_get(s->sw, s->mob_s[f->mob], MvMobUnit);
      u32 h = 0x811c9dc5u;
      for (u32 k = 0; k < 2u; k++) {
        EcsEntity e = mt_server_avatar(s, k);
        const MvUnit *u = ecs_component_get(s->sw, e, MvUnit);
        const MvPurse *p = ecs_component_get(s->sw, e, MvPurse);
        const MvFeed *fd = ecs_component_get(s->sw, e, MvFeed);
        h = (h ^ (u32)u->hp) * 16777619u;
        h = (h ^ (u32)u->power) * 16777619u;
        h = (h ^ u->level) * 16777619u;
        h = (h ^ p->xp) * 16777619u;
        h = (h ^ fd->seq) * 16777619u;
        mt_fight_count_feed(fd, f);
      }
      const MvFeed *mf = ecs_component_get(s->sw, s->mob_s[f->mob], MvFeed);
      h = (h ^ (u32)mob->hp) * 16777619u;
      h = (h ^ mob->state) * 16777619u;
      h = (h ^ mf->seq) * 16777619u;
      mt_fight_count_feed(mf, f);
      sig[run] = h;
      log_info("mv_combat_latency: % ms: wolf hp % of % state %, signature %, errors raised %, cast start server % client %, % feed entries, % off a batch tick",
               fmt_u32(lag_ms[run]), fmt_i32(mob->hp), fmt_i32(mob->hp_max), fmt_u32(mob->state), fmt_hex(h), fmt_hex(f->errors_seen), fmt_u32(f->cast_server),
               fmt_u32(f->cast_client), fmt_u32(f->feed_entries), fmt_u32(f->bad_batch));
      test_check_true(f->bad_batch == 0u);
      test_check_true(f->feed_entries > 0u);
      test_check_true(f->errors_seen & (1u << MV_ERR_RANGE));
      test_check_true(f->errors_seen & (1u << MV_ERR_FACING));
      test_check_true(f->errors_seen & (1u << MV_ERR_INTERRUPTED));
      test_check_true(f->cast_server && f->cast_server == f->cast_client);
      test_check_true(sig[run] == sig[0]);
      mt_destroy(s);
    }
    lane_sync();
  }
}

// ---- mv_social_aggro: a neighbour of the same family joins 1.5 s after the call, another family does not ----

hz_internal void mt_mob_place(MtSim *s, EcsEntity e, f32 x, f32 z) {
  MvMobBrain *b = ecs_component_get_mut(s->sw, e, MvMobBrain);
  b->home = (v3){x, mv_terrain_y(s->terrain, x, z), z};
  b->truth = (MvMobPath){.from = b->home, .to = {x, z}, .home_ref = b->truth.home_ref};
  b->wander_m = 0;
  b->next_wander = UINT32_MAX / 2u;
}

void test_mv_social_aggro(void) {
  local_shared MtSim *s;
  local_shared EcsEntity caller, same, other;
  const f32 x0 = -150.0f;
  MT_MAIN {
    s = mt_create(2, 0, 0x66);
    mt_connect(s, 0);
  }
  lane_sync();
  mt_run(s, 120);
  MT_MAIN {
    u32 fam_a = UINT32_MAX;
    caller = same = other = 0;
    ecs_query_foreach(ecs_query(s->sw, EcsIn(MvMobUnit), EcsIn(MvMobBrain)), it) {
      const MvMobUnit *u = ecs_iter_get_component(&it, MvMobUnit, 0);
      for (i32 i = 0; i < it.count; i++) {
        if (mv_family_critter(u[i].family))
          continue;
        if (!caller) {
          caller = it.entities[i];
          fam_a = u[i].family;
        } else if (!same && u[i].family == fam_a)
          same = it.entities[i];
        else if (!other && u[i].family != fam_a)
          other = it.entities[i];
      }
    }
    test_check_true(caller && same && other);
    mt_teleport(s, 0, x0 + 100.0f, 0.0f);
  }
  lane_sync();
  mt_run(s, 30);
  MT_MAIN {
    mt_mob_place(s, caller, x0, 0.0f);
    mt_mob_place(s, same, x0 + 6.0f * MV_YD, 0.0f);
    mt_mob_place(s, other, x0 + 8.0f * MV_YD, 0.0f);
    MvMobUnit *u = ecs_component_get_mut(s->sw, caller, MvMobUnit);
    u->state = MV_MOB_COMBAT;
    u->target = mt_server_avatar(s, 0);
  }
  lane_sync();
  mt_run(s, 60);
  MT_MAIN {
    test_check_true(ecs_component_get(s->sw, same, MvMobUnit)->state != MV_MOB_COMBAT);
  }
  lane_sync();
  mt_run(s, 50);
  MT_MAIN {
    const MvMobUnit *su = ecs_component_get(s->sw, same, MvMobUnit);
    const MvMobUnit *ou = ecs_component_get(s->sw, other, MvMobUnit);
    log_info("mv_social_aggro: after 1.8 s the same family is in state % (target set %), the other family in state %", fmt_u32(su->state), fmt_b32(su->target != 0), fmt_u32(ou->state));
    test_check_true(su->state == MV_MOB_COMBAT && su->target == ecs_component_get(s->sw, caller, MvMobUnit)->target);
    test_check_true(ou->state != MV_MOB_COMBAT);
    mt_destroy(s);
  }
}

// ---- mv_swim: waded in the shallows, swum in the lake proper ----

hz_internal v3 mt_avatar_pos(MtSim *s, b32 *swim) {
  const MvBody *b = ecs_component_get(s->sw, mt_server_avatar(s, 0), MvBody);
  *swim = (b->flags & MV_BODY_SWIM) != 0u;
  return b->pos;
}

void test_mv_swim(void) {
  local_shared MtSim *s;
  local_shared f32 shallow_speed, swim_speed, centre_depth;
  local_shared b32 shallow_swim, centre_swim;
  MT_MAIN {
    s = mt_create(2, 0, 0x67);
    mt_connect(s, 0);
  }
  lane_sync();
  mt_run(s, 120);
  // eastward from the north shore: the shallows are walked at the run speed
  MT_MAIN {
    mt_teleport(s, 0, 248.0f, -25.0f);
    s->in[0].move_set = true;
    s->in[0].move = (v2){0.0f, 1.0f};
    s->in[0].yaw = 0.5f * M_PI;
  }
  mt_run(s, 12);
  MT_MAIN {
    b32 sw;
    v3 p0 = mt_avatar_pos(s, &sw);
    shallow_speed = p0.x;
  }
  mt_run(s, 18);
  MT_MAIN {
    v3 p1 = mt_avatar_pos(s, &shallow_swim);
    f32 surf = 0.0f;
    f32 depth = mv_water_depth(s->terrain, p1.x, p1.z, &surf);
    shallow_speed = (p1.x - shallow_speed) / (18.0f / (f32)MV_TICK_HZ);
    log_info("mv_swim: in the shallows (depth % m) % m/s, swimming %", fmt_f32_p(depth, 2), fmt_f32_p(shallow_speed, 2), fmt_b32(shallow_swim));
    // the lake proper: into its middle and on
    mt_teleport(s, 0, 320.0f, -25.0f);
  }
  mt_run(s, 30);
  MT_MAIN {
    b32 sw;
    swim_speed = mt_avatar_pos(s, &sw).x;
  }
  mt_run(s, 60);
  MT_MAIN {
    v3 p = mt_avatar_pos(s, &centre_swim);
    f32 surf = 0.0f;
    centre_depth = mv_water_depth(s->terrain, p.x, p.z, &surf);
    swim_speed = (p.x - swim_speed) / (60.0f / (f32)MV_TICK_HZ);
    log_info("mv_swim: mid-lake depth % m, swimming %, % m/s (feet % under a surface at %)", fmt_f32_p(centre_depth, 2), fmt_b32(centre_swim), fmt_f32_p(swim_speed, 3), fmt_f32_p(surf - p.y, 2), fmt_f32_p(surf, 2));
    test_check_true(!shallow_swim);
    test_check_true(shallow_speed > MV_RUN_SPEED * 0.9f && shallow_speed < MV_RUN_SPEED * 1.03f);
    test_check_true(centre_depth >= 2.5f);
    test_check_true(centre_swim);
    test_check_true(swim_speed > MV_SWIM_SPEED * 0.97f && swim_speed < MV_SWIM_SPEED * 1.03f);
    mt_destroy(s);
  }
}

// ---- mv_join_burst: a client joins in the middle of 2,000 walkers: time to field WHOLE and the bytes it took ----

void test_mv_join_burst(void) {
  local_shared MtSim *s;
  local_shared u32 whole_ticks, held_total, held_near, held_mid, held_far;
  local_shared u64 burst_bytes;
  local_shared b32 whole;
  const u32 walkers = 2000u;
  MT_MAIN {
    s = mt_create(2, 3, 0x68);
    mt_connect(s, 0);
    ecs_resource_get_mut(s->sw, MvCrowd)->target = walkers;
  }
  lane_sync();
  mt_run(s, 600);
  MT_MAIN {
    mt_teleport(s, 0, MV_PLAZA_X, MV_PLAZA_Z);
    test_check_true(ecs_resource_get(s->sw, MvCrowd)->spawned == walkers);
    mt_connect(s, 1);
    burst_bytes = s->rx_bytes[1];
    whole = false;
    whole_ticks = 0;
  }
  lane_sync();
  for (u32 step = 0; step < 100u; step++) {
    mt_run(s, 6);
    MT_MAIN {
      if (!whole && netcode_client_field_state(s->cl[1], NULL) == NETCODE_FIELD_WHOLE) {
        whole = true;
        whole_ticks = (step + 1u) * 6u;
        burst_bytes = s->rx_bytes[1] - burst_bytes;
      }
    }
    lane_sync();
    if (whole)
      break;
  }
  mt_run(s, 60);
  MT_MAIN {
    ecs_query_foreach(ecs_query(s->cw[1], EcsIn(NetGhost)), it) {
      const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
      for (i32 k = 0; k < it.count; k++) {
        u32 tier = netcode_client_ghost_tier(s->cl[1], g[k].id, NULL);
        held_total++;
        held_near += tier == NETCODE_TIER_NEAR;
        held_mid += tier == NETCODE_TIER_MID;
        held_far += tier == NETCODE_TIER_FAR;
      }
    }
    log_info("mv_join_burst: joined among % walkers: field WHOLE after % ticks (% ms), % bytes to the joiner by then; it holds % ghosts (near % mid % far %)", fmt_u32(walkers),
             fmt_u32(whole_ticks), fmt_u32(whole_ticks * 1000u / MV_TICK_HZ), fmt_u64(burst_bytes), fmt_u32(held_total), fmt_u32(held_near), fmt_u32(held_mid), fmt_u32(held_far));
    test_check_true(whole);
    test_check_true(held_total >= walkers);
    test_check_true(held_near > 0u && held_near <= 320u && held_mid > 0u && held_far > 0u);
    mt_destroy(s);
  }
}

// ---- the scene baseline: ghost fields written on the server before and after the first gather reach a client that joins 600 ticks later ----

void test_mv_scene_late_join(void) {
  local_shared MtSim *s;
  local_shared MvMobPath want;
  local_shared MvMobPath got;
  const u32 k = 1u; // a standing NPC: no route of its own, so only this test writes it
  MT_MAIN {
    s = mt_create(2, 0, 0x6c);
    mt_connect(s, 0);
    MvMobPath *e = ecs_component_get_mut(s->sw, s->npc_s[2], MvMobPath); // after netcode_server_scene_add, before the first gather: it replicates
    e->speed_cms = 229u;
    e->start_tick = 40u;
    ecs_component_get_mut(s->sw, s->npc_s[2], MvNpcBrain)->truth = *e; // the NPC AI writes its truth every tick
  }
  lane_sync();
  mt_run(s, 5);
  MT_MAIN {
    MvMobPath *p = ecs_component_get_mut(s->sw, s->npc_s[k], MvMobPath);
    MvNpcBrain *b = ecs_component_get_mut(s->sw, s->npc_s[k], MvNpcBrain);
    *p = (MvMobPath){.from = p->from, .to = {p->from.x + 9.0f, p->from.z - 4.0f}, .start_tick = 40u, .speed_cms = 229u, .yaw = 1.0f};
    b->truth = *p;
    want = *p;
  }
  lane_sync();
  mt_run(s, 600);
  MT_MAIN {
    mt_connect(s, 1);
  }
  lane_sync();
  mt_run(s, 180);
  MT_MAIN {
    got = *ecs_component_get(s->cw[1], s->npc_c[1][k], MvMobPath);
    log_info("mv_scene_late_join: server path to % % start % speed %, late client sees to % % start % speed %", fmt_f32_p(want.to.x, 2), fmt_f32_p(want.to.y, 2), fmt_u32(want.start_tick), fmt_u32(want.speed_cms),
             fmt_f32_p(got.to.x, 2), fmt_f32_p(got.to.y, 2), fmt_u32(got.start_tick), fmt_u32(got.speed_cms));
    const MvMobPath *early = ecs_component_get(s->cw[1], s->npc_c[1][2], MvMobPath);
    const MvMobPath *early_s = ecs_component_get(s->sw, s->npc_s[2], MvMobPath);
    log_info("mv_scene_late_join: a write before the first gather: server speed %, late client sees speed %", fmt_u32(early_s->speed_cms), fmt_u32(early->speed_cms));
    test_check_true(early_s->speed_cms == 229u && early->speed_cms == 229u && early->start_tick == 40u);
    test_check_true(got.start_tick == want.start_tick && got.speed_cms == want.speed_cms);
    test_check_true(m_absf(got.to.x - want.to.x) < 0.01f && m_absf(got.to.y - want.to.y) < 0.01f);
    mt_destroy(s);
  }
}

// ---- the client crowd systems: the parallel track puts the same instances in the same slots (as a set) at any lane count ----

#define MT_CROWD_KINDS (MC_KINDS + 3u) // the instance kinds, then the near list, the wolves and the NPCs

typedef struct MtCrowdDigest {
  u32 count[MT_CROWD_KINDS];
  u64 sum[MT_CROWD_KINDS]; // order-free: the sum of each entry's hash
  u32 drawn[4];
} MtCrowdDigest;

hz_internal u64 mt_entry_hash(const void *p, u32 len) { return fnv1a_hash_64_n((const char *)p, len); }

hz_internal void mt_crowd_digest(const MvCrowdDraw *c, const MvCrowdView *v, MtCrowdDigest *d) {
  *d = (MtCrowdDigest){0};
  for (u32 k = 0; k < MC_KINDS; k++) {
    d->count[k] = c->count[k];
    for (u32 i = 0; i < c->count[k] && i < MV_CROWD_CAP; i++)
      d->sum[k] += mt_entry_hash(&c->buf[k][i], sizeof(Transform));
  }
  d->count[MC_KINDS] = c->near_n;
  for (u32 i = 0; i < c->near_n && i < MV_NEAR_MAX; i++)
    d->sum[MC_KINDS] += mt_entry_hash(&c->listed[i], (u32)offsetof(MvNearEntry, slot) + sizeof(u32)) + 31u * mt_entry_hash(&c->listed[i].entity, sizeof(EcsEntity)); // its fields, not the padding before the entity
  d->count[MC_KINDS + 1u] = c->wolf_n;
  for (u32 i = 0; i < c->wolf_n && i < MV_SPAWN_COUNT; i++)
    d->sum[MC_KINDS + 1u] += mt_entry_hash(&c->wolves[i], sizeof(MvMobEntry));
  d->count[MC_KINDS + 2u] = c->npc_n;
  for (u32 i = 0; i < c->npc_n && i < MV_NPC_COUNT; i++)
    d->sum[MC_KINDS + 2u] += mt_entry_hash(&c->npcs[i], sizeof(MvMobEntry));
  mem_cpy(d->drawn, v->drawn, sizeof(d->drawn));
}

hz_internal MvCrowdDraw *mt_crowd_alloc(MtSim *s) {
  MvCrowdDraw *c = ALLOC(&s->a, MvCrowdDraw);
  for (u32 k = 0; k < MC_KINDS; k++)
    c->buf[k] = ALLOC_ARRAY(&s->a, Transform, MV_CROWD_CAP);
  c->listed = ALLOC_ARRAY(&s->a, MvNearEntry, MV_NEAR_MAX);
  c->wolves = ALLOC_ARRAY(&s->a, MvMobEntry, MV_SPAWN_COUNT);
  c->npcs = ALLOC_ARRAY(&s->a, MvMobEntry, MV_NPC_COUNT);
  c->dress = ALLOC_ARRAY(&s->a, MvDressReq, MV_BODY_MAX);
  return c;
}

// the view every ghost is inside: no frustum cull, the eye at the player
hz_internal MvCrowdView mt_crowd_view(MtSim *s, MvCrowdDraw *c, MvBodies *bodies, v3 eye) {
  MvCrowdView v = {.draw = c, .bodies = bodies, .nc = s->cl[0], .eye = eye, .now = 10.0f, .dt = 1.0f / 60.0f, .frame = 1u, .terrain = s->terrain};
  for (u32 k = 0; k < 6u; k++)
    v.planes[k] = (v4){0.0f, 0.0f, 0.0f, 1.0e9f};
  NetTick ti = netcode_client_interpolation_tick(s->cl[0], &v.draw_frac);
  v.draw_tick = ti;
  return v;
}

// every lane
void test_mv_crowd_systems(void) {
  local_shared MtSim *s;
  local_shared MvCrowdDraw *par, *ref;
  local_shared MvBodies *bodies;
  local_shared MtCrowdDigest want, got;
  local_shared v3 eye;
  const u32 walkers = 2000u;
  MT_MAIN {
    s = mt_create(1, 3, 0x6c);
    mt_connect(s, 0);
    ecs_resource_get_mut(s->sw, MvCrowd)->target = walkers;
  }
  lane_sync();
  mt_run(s, 600);
  MT_MAIN {
    mt_teleport(s, 0, MV_PLAZA_X, MV_PLAZA_Z);
  }
  lane_sync();
  mt_run(s, 300);
  MT_MAIN {
    par = mt_crowd_alloc(s);
    ref = mt_crowd_alloc(s);
    bodies = ALLOC(&s->a, MvBodies); // not enabled: the ghosts stay on the instanced figures, no structural commands
    eye = ecs_component_get(s->cw[0], mt_own(s, 0), MvBody)->pos;
    ecs_resource_set(s->cw[0], MvCrowdView, {0});
    ecs_schedule(s->cw[0], mv_track_attach);
  }
  lane_sync();
  ecs_flush_ex(s->cw[0], &(EcsFlushDesc){.delta_time = 1.0f / 60.0f, .steps = 1, .apply_commands_per_step = true});
  lane_sync();
  MT_MAIN {
    // the serial reference: every ghost through the same per-ghost function on one lane, from a copy of its tracking state
    MvCrowdView rv = mt_crowd_view(s, ref, bodies, eye);
    ecs_query_foreach(ecs_query(s->cw[0], EcsIn(MvTrack), EcsIn(MvBody), EcsIn(MvLook), EcsIn(NetGhost), EcsOptional(MvUnit)), it) {
      const MvTrack *tr = ecs_iter_get_component(&it, MvTrack, 0);
      const MvBody *bd = ecs_iter_get_component(&it, MvBody, 1);
      const MvLook *lk = ecs_iter_get_component(&it, MvLook, 2);
      const NetGhost *gh = ecs_iter_get_component(&it, NetGhost, 3);
      const MvUnit *un = ecs_iter_get_component(&it, MvUnit, 4);
      for (i32 i = 0; i < it.count; i++) {
        MvTrack copy = tr[i];
        mv_track_one(s->cw[0], &rv, it.entities[i], &copy, &bd[i], &lk[i], &gh[i], un ? &un[i] : NULL);
      }
    }
    mt_crowd_digest(ref, &rv, &want);
    ecs_resource_set(s->cw[0], MvCrowdView, {0});
    *ecs_resource_get_mut(s->cw[0], MvCrowdView) = mt_crowd_view(s, par, bodies, eye);
    ecs_schedule_unsafe_resource_access(s->cw[0], mv_crowd_track);
  }
  lane_sync();
  ecs_flush_ex(s->cw[0], &(EcsFlushDesc){.delta_time = 1.0f / 60.0f, .steps = 1, .apply_commands_per_step = true});
  lane_sync();
  MT_MAIN {
    mt_crowd_digest(par, ecs_resource_get(s->cw[0], MvCrowdView), &got);
    u32 total = 0;
    for (u32 k = 0; k < MT_CROWD_KINDS; k++) {
      total += want.count[k];
      test_check_true(got.count[k] == want.count[k]);
      test_check_true(got.sum[k] == want.sum[k]);
    }
    for (u32 k = 0; k < 4u; k++)
      test_check_true(got.drawn[k] == want.drawn[k]);
    test_check_true(got.drawn[NETCODE_TIER_NEAR] > 0u && got.drawn[NETCODE_TIER_MID] > 0u && got.drawn[NETCODE_TIER_FAR] > 0u);
    test_check_true(got.count[MC_KINDS] == got.drawn[NETCODE_TIER_NEAR] && got.count[MC_KINDS] < MV_NEAR_MAX);
    log_info("mv_crowd_systems: % lanes drew near % mid % far %, % instances and a near list of %, the same set as the serial reference", fmt_u32(tctx_current()->thread_count),
             fmt_u32(got.drawn[NETCODE_TIER_NEAR]), fmt_u32(got.drawn[NETCODE_TIER_MID]), fmt_u32(got.drawn[NETCODE_TIER_FAR]), fmt_u32(total - got.count[MC_KINDS] - got.count[MC_KINDS + 1u] - got.count[MC_KINDS + 2u]),
             fmt_u32(got.count[MC_KINDS]));
    mt_destroy(s);
  }
}

// ---- mv_spawns_clear: no mob's stroll (its wander radius round its spawn) reaches into a building ----

void test_mv_spawns_clear(void) {
  u32 inside = 0;
  for (u32 k = 0; k < MV_SPAWN_COUNT; k++) {
    const MvSpawnRow *s = &mv_spawns[k];
    f32 r = (f32)s->wander_yd * MV_YD;
    for (u32 b = 0; b < MV_BUILDING_COUNT; b++) {
      v4 box = mv_building_box(b);
      f32 dx = MAX(MAX(box.x - s->x, s->x - box.y), 0.0f), dz = MAX(MAX(box.z - s->z, s->z - box.w), 0.0f);
      if (dx * dx + dz * dz < r * r) {
        log_error("mv_spawns_clear: spawn % (family %) at % % strolls % m into building %", fmt_u32(k), fmt_u32(s->family), fmt_f32(s->x), fmt_f32(s->z), fmt_f32(r), fmt_u32(b));
        inside++;
      }
    }
  }
  test_assert_eq(inside, 0u);
}

// ---- mv_spawns_spaced: same-family hostiles stand past their aggro reach and critters past the call for help, so a pull brings one mob ----

void test_mv_spawns_spaced(void) {
  u32 close = 0;
  for (u32 i = 0; i < MV_SPAWN_COUNT; i++)
    for (u32 j = i + 1; j < MV_SPAWN_COUNT; j++) {
      const MvSpawnRow *a = &mv_spawns[i], *b = &mv_spawns[j];
      if (a->family != b->family)
        continue;
      f32 detect = mv_families[a->family].detect_yd;
      f32 r = detect > 0.0f ? (detect + (f32)MAX(a->wander_yd, b->wander_yd)) * MV_YD : MV_SOCIAL_YD * MV_YD;
      f32 dx = a->x - b->x, dz = a->z - b->z;
      if (dx * dx + dz * dz < r * r) {
        log_error("mv_spawns_spaced: family % spawns % and % stand % m apart, under %", fmt_u32(a->family), fmt_u32(i), fmt_u32(j), fmt_f32(m_sqrtf(dx * dx + dz * dz)), fmt_f32(r));
        close++;
      }
    }
  test_assert_eq(close, 0u);
}

// ---- mv_crowd_spread: 512 walkers spread over the village like players: no 8 m cell holds a mob, no place past its cap, the spots held match the walkers holding them ----

typedef struct MtSpread {
  u32 worst_cell, cells, near_plaza, held_sum, holders, over_cap;
  v2 worst_at;
} MtSpread;

hz_internal void mt_spread_measure(MtSim *s, MtSpread *m) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  const u32 n = 64u; // 8 m cells over 512 m
  u32 *grid = ALLOC_ARRAY(&ta.allocator, u32, n * n * 2u);
  *m = (MtSpread){0};
  ecs_query_foreach(ecs_query(s->sw, EcsIn(MvBody), EcsIn(MvWalker)), it) {
    const MvBody *b = ecs_iter_get_component(&it, MvBody, 0);
    const MvWalker *wk = ecs_iter_get_component(&it, MvWalker, 1);
    for (i32 k = 0; k < it.count; k++) {
      for (u32 o = 0; o < 2u; o++) { // two grids half a cell apart, so a mob on a cell border still shows
        f32 off = o ? 4.0f : 0.0f;
        i32 cx = (i32)m_floorf((b[k].pos.x + 256.0f + off) / 8.0f), cz = (i32)m_floorf((b[k].pos.z + 256.0f + off) / 8.0f);
        if (cx < 0 || cz < 0 || cx >= (i32)n || cz >= (i32)n)
          continue;
        u32 *c = &grid[o * n * n + (u32)cz * n + (u32)cx];
        if (++*c > m->worst_cell)
          m->worst_cell = *c, m->worst_at = (v2){(f32)cx * 8.0f - 256.0f - off + 4.0f, (f32)cz * 8.0f - 256.0f - off + 4.0f};
        m->cells += o == 0u && *c == 1u;
      }
      f32 dx = b[k].pos.x - MV_PLAZA_X, dz = b[k].pos.z - MV_PLAZA_Z;
      m->near_plaza += dx * dx + dz * dz < 15.0f * 15.0f;
      m->holders += wk[k].held != 0u;
    }
  }
  const MvCrowdPlan *plan = ecs_resource_get(s->sw, MvCrowdPlan);
  const MvCrowdHeld *held = ecs_resource_get(s->sw, MvCrowdHeld);
  for (u32 i = 0; i < plan->count; i++) {
    m->held_sum += held->n[i];
    m->over_cap += held->n[i] > plan->poi[i].cap;
  }
  tctx_temp_allocator_end(ta);
}

void test_mv_crowd_spread(void) {
  local_shared MtSim *s;
  local_shared MtSpread m, worst;
  const u32 walkers = 512u;
  MT_MAIN {
    s = mt_create(1, 3, 0x69);
    mt_connect(s, 0);
    ecs_resource_get_mut(s->sw, MvCrowd)->target = walkers;
    worst = (MtSpread){0};
  }
  lane_sync();
  for (u32 sample = 0; sample < 6u; sample++) {
    mt_run(s, 600);
    MT_MAIN {
      mt_spread_measure(s, &m);
      log_info("mv_crowd_spread: at % s the fullest 8 m cell holds % (at % %), % cells used, % within 15 m of the plaza, % holding spots, % spots held, % places over their cap",
               fmt_u32((sample + 1u) * 10u), fmt_u32(m.worst_cell), fmt_f32(m.worst_at.x), fmt_f32(m.worst_at.y), fmt_u32(m.cells), fmt_u32(m.near_plaza), fmt_u32(m.holders), fmt_u32(m.held_sum),
               fmt_u32(m.over_cap));
      test_check_true(m.over_cap == 0u);
      test_check_true(m.held_sum == m.holders);
      worst.worst_cell = MAX(worst.worst_cell, m.worst_cell);
      worst.near_plaza = MAX(worst.near_plaza, m.near_plaza);
    }
    lane_sync();
  }
  MT_MAIN {
    test_check_true(ecs_resource_get(s->sw, MvCrowd)->spawned == walkers);
    test_check_true(worst.worst_cell <= 16u); // 64 m2: two or three places' worth at 7 m2 a walker, never a mob
    test_check_true(worst.near_plaza <= 64u);
    mt_destroy(s);
  }
}
