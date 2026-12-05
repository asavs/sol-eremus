// ASA-40: what a rider may still do. The server takes FfGear's PARTS_RIDE as IsFly (RedoEquip, MoverEquip.cpp:
// 1984-1990, 2028-2034); each request below travels from client 0's asks over the scripted line, and the rider is set on
// the server alone so the client learns it from the gear snapshot. Height plays no part: a hovering board at takeoff
// height is as airborne as one at the ceiling

// main lane: the server's avatar rides item, or stands down with 0
hz_internal void ft_flight_ride(FtSim *s, u32 item) {
  ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfGear)->item[FF_PARTS_RIDE] = item;
}

// main lane: the Aibatt raging at the avatar, close enough to strike, its stuck clock held off
hz_internal void ft_flight_rage(FtSim *s, u32 mob) {
  ft_skill_calm(s, mob);
  EcsEntity e = ecs_resource_get(s->sw, FfTownMobs)->entity[mob];
  FfMob *m = ecs_component_get_mut(s->sw, e, FfMob);
  FfMobBrain *b = ecs_component_get_mut(s->sw, e, FfMobBrain);
  b->target = ft_avatar(s, 0), b->hit_at = m->pos, b->tm_attack = INT64_MAX / 2;
  m->act = FF_TOWN_ACT_RAGE, m->speed = FF_TOWN_CHASE, m->target = FT_SERVER(s, 0, FfAvatar)->slot + 1;
}

// main lane: the Aibatt idle and aggressive, the avatar inside its m_nAttackFirstRange
hz_internal void ft_flight_lurk(FtSim *s, u32 mob) {
  ft_skill_calm(s, mob);
  EcsEntity e = ecs_resource_get(s->sw, FfTownMobs)->entity[mob];
  ecs_component_get_mut(s->sw, e, FfMobBrain)->active_attack = true;
  const FfMob *m = ft_mob_get(s->sw, mob);
  const FfMobSpec *spec = &ff_mob_specs[m->spec];
  test_check_true(spec->scan >= 1 && spec->scan <= 10 && v3_distancesq(m->pos, FT_SERVER(s, 0, FfBody)->pos) < (f32)(spec->scan * spec->scan));
}

// every lane: client 0 holds the chain key through one basic attack on the durable Aibatt; the rider mounts as the
// server starts its swing when mount. Returns the swings the server started
hz_internal u32 ft_flight_swing(FtSim *s, u32 mob, u32 serial, u32 board, b32 mount, i32 *mob_hp, u32 *strikes) {
  local_shared u32 swings;
  local_shared b32 mounted;
  if (is_main_thread()) {
    ft_skill_durable(s, mob);
    s->c[0].keys = FF_KEY_CHAIN;
    swings = FT_SERVER(s, 0, FfStride)->swings, mounted = false;
    *mob_hp = ft_mob_get(s->sw, mob)->hp, *strikes = ft_mob_get(s->sw, mob)->strike_seq;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 0, 0);
  }
  lane_sync();
  for (u32 i = 0; i < 600; ++i) {
    ft_run(s, 1);
    local_shared b32 idle;
    if (is_main_thread()) {
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      if (ft_mob_get(s->sw, mob)->state == FF_TOWN_MOB_ALIVE) ft_skill_calm(s, mob);
      if (mount && !mounted && t->swings != swings) ft_flight_ride(s, board), mounted = true;
      idle = i >= 30 && !s->c[0].asks.count && !(t->flags & FF_STRIDE_SWING) && t->swings != swings;
      if (idle) s->c[0].keys = 0;
    }
    lane_sync();
    if (idle) break;
  }
  ft_run(s, 30);
  local_shared u32 started;
  if (is_main_thread()) started = FT_SERVER(s, 0, FfStride)->swings - swings;
  lane_sync();
  return started;
}

void test_ff_flight_actions(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, board, bread, wing, named, said;
  local_shared i32 mp, wing_slot, named_slot, bread_slot;
  local_shared v3 at;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9701u);
  if (is_main_thread()) {
    board = ff_item_id("II_RID_RID_BOR_HOVER"), bread = ff_item_id("II_GEN_FOO_INS_BREAD");
    wing = ff_item_id("II_SYS_BLI_TWO_TOWNBLINKWING"), named = ff_item_id("II_SYS_BLI_BLI_SAINTMORNING");
    const FfItemProp *b = ff_item_prop(board), *f = ff_item_prop(bread), *w = ff_item_prop(wing), *n = ff_item_prop(named);
    test_check_true(b && b->parts == FF_PARTS_RIDE && b->ready_ms);
    test_check_true(f && f->parts < 0 && !f->ready_ms && f->dst[0] == FF_DST_HP && f->adj[0] > 0);
    test_check_true(w && ff_town_town_wing(w) && n && n->kind2 == FF_IK2_BLINKWING && n->ready_ms && !ff_town_town_wing(n));
    test_check_true(!ff_mob_specs[ft_mob_get(s->sw, mob)->spec].flying);
    test_check_true(!ff_combat_air_target(true, &ff_mob_specs[ft_mob_get(s->sw, mob)->spec]) &&
                    ff_combat_air_target(false, &ff_mob_specs[ft_mob_get(s->sw, mob)->spec]));
    // L11 with Clean Hit 3 and Brandish 1, FP 38, a full Action Point bar and Clean Hit in the Action Slot's first slot
    ft_skill_vagrant(s, mob, 11, 3, 1, 0, 38, 100);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->slot[0] = 1;
    mp = FT_SERVER(s, 0, FfProgress)->mp;
  }
  lane_sync();
  // on the ground Clean Hit starts and spends its FP (MoverSkill.cpp:840-854)
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.skill[0] == 1 && run.fp[0] < 38);
    ft_skill_vagrant(s, mob, 11, 3, 1, 0, 38, 100);
    ft_flight_ride(s, board);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(s->c[0].view.said.gear.item[FF_PARTS_RIDE] == board && FT_CLIENT(s, 0, FfGear)->item[FF_PARTS_RIDE] == board);
    said = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  // aloft, DoUseSkill returns FALSE first, so nothing answers and no FP, MP or Action Point moves (MoverSkill.cpp:
  // 293-294); a queue start is the same refusal, and OnUseSkill starts no queue for it (DPSrvrLux.cpp:78-88)
  for (u32 queue = 0; queue < 2; ++queue) {
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, queue, 600, 0);
    if (is_main_thread()) {
      const FfProgress *g = FT_SERVER(s, 0, FfProgress);
      const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar);
      test_check_true(!run.starts && !run.strikes && g->fp == 38 && g->mp == mp && bar->action_point == 100 && bar->queue < 0);
      test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said && FT_SERVER(s, 0, FfFeed)->ack == s->c[0].view.said.feed.ack);
      test_check_true(!s->c[0].asks.count && s->c[0].view.said.progress.fp == 38 && FT_CLIENT(s, 0, FfStride)->swings == FT_SERVER(s, 0, FfStride)->swings);
      test_check_true(ft_mob_get(s->sw, mob)->hp == 120);
    }
    lane_sync();
  }
  // a basic swing at a ground mob: IsAttackAbleNPC keeps a rider off it and GetHitType fails the hit (Mover.cpp:
  // 6612-6615; MoverAttack.cpp:1906-1907), so the request starts nothing and says nothing
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 0, 0, 600, 0);
  if (is_main_thread()) {
    test_check_true(!run.starts && !run.strikes && FT_SERVER(s, 0, FfFeed)->seq == said && ft_mob_get(s->sw, mob)->hp == 120);
    test_check_true(FT_SERVER(s, 0, FfProgress)->fp == 38 && FT_SERVER(s, 0, FfProgress)->mp == mp);
    // bread has no ready time, so it is eaten aloft (DoUseItemFood); the oracle's Bread 5 -> 4 at takeoff height
    FfCharacter *c = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter);
    // the fixture's level set the stats, so the maximum the food caps at is recomputed first
    ff_town_max_hp(c, FT_SERVER(s, 0, FfProgress), FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    c->hp = 1;
    // standing recovery held off, attack mode's clock included, so only the bread moves HP
    FfAvatar *a = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar);
    a->recovery_at = 1e9, a->atk_cnt = 0;
    bread_slot = ft_stack(s, bread, 5), wing_slot = ft_stack(s, wing, 5), named_slot = ft_stack(s, named, 2);
    test_check_true(bread_slot >= 0 && wing_slot >= 0 && named_slot >= 0);
  }
  lane_sync();
  ft_use(s, bread_slot);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(FT_SERVER(s, 0, FfPurse)->count[bread_slot] == 4 && s->c[0].view.said.purse.count[bread_slot] == 4);
    test_check_true(c->hp == MIN(c->max_hp, 1 + ff_item_prop(bread)->adj[0]) && !FT_SERVER(s, 0, FfFeed)->refused);
    said = FT_SERVER(s, 0, FfFeed)->seq;
    at = FT_SERVER(s, 0, FfBody)->pos;
  }
  lane_sync();
  // a Town Blinkwing and a named one, both timed: TID_PK_FLIGHT_NOUSE, no cast, nothing spent, nobody moved
  // (IsUseItemReadyTime, Mover.cpp:2800-2823)
  for (u32 k = 0; k < 2; ++k) {
    ft_use(s, k ? named_slot : wing_slot);
    if (is_main_thread()) {
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      test_check_true(ft_last_refusal(f) == FF_TID_FLIGHT_NOUSE && f->seq == said + 1 && ft_no_cast(s));
      test_check_true(ft_last_refusal(&s->c[0].view.said.feed) == FF_TID_FLIGHT_NOUSE);
      test_check_true(FT_SERVER(s, 0, FfPurse)->count[wing_slot] == 5 && FT_SERVER(s, 0, FfPurse)->count[named_slot] == 2);
      test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1e-4f);
      said = f->seq;
    }
    lane_sync();
  }
  // Penya and an item at the rider's feet: OnMsgArrival returns for a flying user before IsLoot and DoLoot, so both stay
  // on the ground, nothing is told and the purse and bag keep what they held; on foot the same asks take both
  // (WORLDSERVER/User.cpp:7044-7047)
  local_shared u32 coin, loaf;
  local_shared i32 penya, loaves;
  if (is_main_thread()) {
    v3 feet = FT_SERVER(s, 0, FfBody)->pos;
    coin = ft_drop(s, (FfGround){.amount = 9, .pos = feet});
    loaf = ft_drop(s, (FfGround){.item = bread, .amount = 1, .pos = feet});
    penya = FT_SERVER(s, 0, FfPurse)->penya, loaves = ft_bag_count(FT_SERVER(s, 0, FfPurse), bread);
    test_check_true(coin && loaf);
  }
  lane_sync();
  ft_run(s, 10);
  ft_ask(s, 0, FF_REQ_PICKUP, coin, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_PICKUP, loaf, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    test_check_true(f->seq == said && f->ack == s->c[0].view.said.feed.ack && !s->c[0].asks.count);
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == penya && ft_bag_count(FT_SERVER(s, 0, FfPurse), bread) == loaves);
    test_check_true(s->c[0].view.said.purse.penya == penya && ft_bag_count(&s->c[0].view.said.purse, bread) == loaves);
    test_check_true(ft_ground(s->sw, coin) && ft_ground(s->sw, loaf) && ft_ground(s->c[0].w, coin) && ft_ground(s->c[0].w, loaf));
    ft_flight_ride(s, 0);
  }
  lane_sync();
  ft_run(s, 30);
  ft_ask(s, 0, FF_REQ_PICKUP, coin, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_PICKUP, loaf, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == penya + 9 && ft_bag_count(FT_SERVER(s, 0, FfPurse), bread) == loaves + 1);
    test_check_true(s->c[0].view.said.purse.penya == penya + 9 && !ft_ground(s->sw, coin) && !ft_ground(s->sw, loaf));
    test_check_true(!ft_ground(s->c[0].w, coin) && !ft_ground(s->c[0].w, loaf));
    ft_flight_ride(s, board);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) said = FT_SERVER(s, 0, FfFeed)->seq;
  lane_sync();
  // a ground mob raging at the avatar that rides breaks off and goes home at its next process, here already at its anchor
  // (AIMonster.cpp:1619-1629), and one idle never scans a rider (AIInterface.cpp:233-243)
  local_shared i32 rider_hp;
  if (is_main_thread()) ft_flight_rage(s, mob), rider_hp = FT_SERVER(s, 0, FfCharacter)->hp;
  lane_sync();
  ft_run(s, 8);
  if (is_main_thread()) {
    const FfMob *m = ft_mob_get(s->sw, mob);
    test_check_true(m->act != FF_TOWN_ACT_RAGE && !m->target && FT_SERVER(s, 0, FfCharacter)->hp == rider_hp);
    ft_flight_lurk(s, mob);
  }
  lane_sync();
  ft_run(s, 16);
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, mob)->act == FF_TOWN_ACT_IDLE);
    ft_flight_ride(s, 0);
    ft_flight_lurk(s, mob);
  }
  lane_sync();
  ft_run(s, 16);
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, mob)->act == FF_TOWN_ACT_RAGE);
    ft_skill_calm(s, mob);
  }
  lane_sync();
  // standing down, the same Town Blinkwing starts its cast; a cancel ends it
  ft_use(s, wing_slot);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfCast)->slot == (u32)wing_slot + 1 && FT_SERVER(s, 0, FfFeed)->seq == said);
  lane_sync();
  ft_ask(s, 0, FF_REQ_CAST_CANCEL, 0, 0, 0, 0);
  if (is_main_thread()) test_check_true(ft_no_cast(s) && FT_SERVER(s, 0, FfPurse)->count[wing_slot] == 5);
  lane_sync();
  // the chain key held through a basic swing: on the ground ATK1 goes on to ATK2; a rider's ATK1 chains nothing and its
  // hit marker lands nothing on the ground mob (ActionMoverState2.cpp:557-566; MoverAttack.cpp:1906-1907)
  local_shared i32 hp;
  local_shared u32 strikes, ground, aloft;
  ground = ft_flight_swing(s, mob, serial, board, false, &hp, &strikes);
  if (is_main_thread()) {
    test_check_true(ground >= 2 && ft_mob_get(s->sw, mob)->strike_seq != strikes);
    ft_flight_ride(s, 0);
    mp = FT_SERVER(s, 0, FfProgress)->mp;
  }
  lane_sync();
  aloft = ft_flight_swing(s, mob, serial, board, true, &hp, &strikes);
  if (is_main_thread()) {
    const FfMob *m = ft_mob_get(s->sw, mob);
    test_check_true(aloft == 1 && FT_SERVER(s, 0, FfStride)->combo == 0 && m->strike_seq == strikes && m->hp == hp);
    test_check_true(FT_SERVER(s, 0, FfProgress)->mp == mp && FT_CLIENT(s, 0, FfStride)->swings == FT_SERVER(s, 0, FfStride)->swings);
    ft_destroy(s);
  }
  lane_sync();
}
