#include "mv_sim_harness.h"

hz_internal MtSim *ffn_open(u32 clients) {
  local_shared MtSim *s;
  if (is_main_thread()) {
    s = mt_create(clients, MT_FLYFF, 0x4646u);
    s->snap_cap = 20000u;
    for (u32 k = 0; k < clients; k++)
      mt_connect(s, k);
  }
  lane_sync();
  mt_run(s, 90);
  if (is_main_thread()) {
    b32 ready = true;
    for (u32 k = 0; k < clients; k++)
      ready &= mt_own(s, k) != 0 && mt_server_avatar(s, k) != 0;
    test_check_true(ready);
    if (!ready) {
      mt_destroy(s);
      s = NULL;
    }
  }
  lane_sync();
  return s;
}

hz_internal void ffn_check_start(EcsWorld *w, EcsEntity e) {
  const MvUnit *u = ecs_component_get(w, e, MvUnit);
  const MvPurse *p = ecs_component_get(w, e, MvPurse);
  test_check_true(u && p);
  if (!u || !p)
    return;
  test_check_true(u->job == 0 && u->weapon_id == 21 && u->level == 1);
  test_check_true(u->hp == 230 && u->hp_max == 230);
  test_check_true(u->mp == 63 && u->mp_max == 63 && u->fp == 32 && u->fp_max == 32);
  test_check_true(p->xp == 0 && p->stat_points == 0 && p->skill_points == 0 && p->copper == 0);
  for (u32 i = 0; i < 4; i++)
    test_check_true(p->stats[i] == 15);
}

typedef struct FfnFight {
  EcsEntity mob, actor[2];
  u32 seq, damage[2], kills, owner, coins;
} FfnFight;

hz_internal void ffn_watch_damage(MtSim *s, void *ctx) {
  FfnFight *f = ctx;
  const MvFeed *feed = ecs_component_get(s->sw, f->mob, MvFeed);
  while (f->seq < feed->seq) {
    u32 i = f->seq++ % MV_FEED_RING;
    if (feed->result[i] == MV_RES_KILL)
      f->kills++;
    if (feed->result[i] == MV_RES_HIT || feed->result[i] == MV_RES_CRIT)
      for (u32 k = 0; k < 2; k++)
        if ((&feed->source0)[i] == f->actor[k])
          f->damage[k] += (u32)feed->amount[i];
  }
}

void test_ff_network_kill_pickup(void) {
  MtSim *s = ffn_open(2);
  if (!s)
    return;
  local_shared FfnFight f;
  const u32 row = 3;
  if (is_main_thread()) {
    f = (FfnFight){.mob = s->mob_s[row]};
    const MvMobUnit *mob = ecs_component_get(s->sw, f.mob, MvMobUnit);
    test_check_true(mob->monster_id == 97 && !mob->aggressive && mob->hp == 348);
    MvMobBrain *brain = ecs_component_get_mut(s->sw, f.mob, MvMobBrain);
    brain->respawn_ticks = 180;
    for (u32 k = 0; k < 2; k++) {
      f.actor[k] = mt_server_avatar(s, k);
      ffn_check_start(s->sw, f.actor[k]);
      ffn_check_start(s->cw[k], mt_own(s, k));
      mt_gm(s, k, MV_GM_TP, 0, brain->home.x + (k ? 1.0f : -1.0f), brain->home.z);
      s->in[k].target = s->mob_c[k][row];
    }
  }
  lane_sync();
  mt_run(s, 18);
  if (is_main_thread()) {
    const MvMobUnit *mob = ecs_component_get(s->sw, f.mob, MvMobUnit);
    test_check_true(mob->state == MV_MOB_IDLE && !mob->target);
    s->in[0].attack_set = s->in[1].attack_set = true;
  }
  lane_sync();
  for (u32 n = 0; n < 300 && !f.kills; n++)
    mt_run_ex(s, 12, ffn_watch_damage, &f);
  if (is_main_thread()) {
    const MvMobUnit *mob = ecs_component_get(s->sw, f.mob, MvMobUnit);
    test_check_true(f.kills == 1 && mob->state == MV_MOB_DEAD && mob->hp == 0);
    test_check_true(f.damage[0] > 0 && f.damage[1] > 0 && f.damage[0] + f.damage[1] == 348);
    f.owner = mob->tapped_by == f.actor[0] ? 0u : 1u;
    test_check_true(mob->tapped_by == f.actor[f.owner] && f.damage[f.owner] >= f.damage[1-f.owner]);
    f.coins = mob->loot_copper;
    test_check_true(f.coins >= 9 && f.coins < 13);
    s->in[1-f.owner].interact_set = true;
  }
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    const MvMobUnit *mob = ecs_component_get(s->sw, f.mob, MvMobUnit);
    test_check_true(mob->loot_copper == f.coins && !ecs_component_get(s->sw, f.actor[1-f.owner], MvPurse)->copper);
    for (u32 k = 0; k < 2; k++) {
      u32 xp = 5u * f.damage[k] / 348u;
      test_check_true(xp > 0 && ecs_component_get(s->sw, f.actor[k], MvPurse)->xp == xp);
      test_check_true(ecs_component_get(s->cw[k], mt_own(s,k), MvPurse)->xp == xp);
    }
    s->in[f.owner].interact_set = true;
  }
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    test_check_true(ecs_component_get(s->sw, f.mob, MvMobUnit)->loot_copper == 0);
    test_check_true(ecs_component_get(s->sw, f.actor[f.owner], MvPurse)->copper == f.coins);
    s->in[f.owner].interact_set = true;
  }
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    for (u32 k = 0; k < 2; k++) {
      s->in[k].target = 0;
      mt_gm(s, k, MV_GM_TP, 0, -4, -66);
    }
    test_check_true(ecs_component_get(s->sw, f.actor[f.owner], MvPurse)->copper == f.coins);
    test_check_true(ecs_component_get(s->cw[f.owner], mt_own(s,f.owner), MvPurse)->copper == f.coins);
  }
  lane_sync();
  mt_run(s, 125);
  if (is_main_thread()) {
    const MvMobUnit *mob = ecs_component_get(s->sw, f.mob, MvMobUnit);
    test_check_true(mob->hp == 348 && mob->state == MV_MOB_IDLE && !mob->tapped_by && !mob->die_tick);
    test_check_true(ecs_component_get(s->sw, f.mob, MvMobBrain)->deaths == 1);
    mt_destroy(s);
  }
  lane_sync();
}

hz_internal void ffn_place_mob(MtSim *s, EcsEntity e, f32 x, f32 z) {
  MvMobBrain *b = ecs_component_get_mut(s->sw, e, MvMobBrain);
  v3 at = {x, mv_terrain_y(s->terrain, x, z), z};
  mv_path_go(s->terrain, &b->truth, at, at, 0, s->tick);
  *ecs_component_get_mut(s->sw, e, MvMobPath) = b->truth;
}

void test_ff_network_practice_burst(void) {
  MtSim *s = ffn_open(1);
  if (!s)
    return;
  const u32 first = 14, count = 35;
  if (is_main_thread()) {
    MvPurse *p = ecs_component_get_mut(s->sw, mt_server_avatar(s, 0), MvPurse);
    p->xp = 9;
    p->copper = 33;
    s->in[0].practice_set = true;
  }
  lane_sync();
  mt_run(s, 22);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->sw, mt_server_avatar(s, 0), MvUnit);
    const MvPurse *p = ecs_component_get(s->sw, mt_server_avatar(s, 0), MvPurse);
    test_check_true(u->job == 3 && u->level == 28 && u->weapon_id == 337);
    test_check_true(!p->xp && !p->copper && p->stats[0] == 42);
    s->in[0].practice_set = true;
  }
  lane_sync();
  mt_run(s, 22);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->cw[0], mt_own(s, 0), MvUnit);
    const MvPurse *p = ecs_component_get(s->cw[0], mt_own(s, 0), MvPurse);
    test_check_true(u->job == 0 && u->level == 1 && u->weapon_id == 21);
    test_check_true(p->xp == 9 && p->copper == 33 && p->stats[0] == 15);
    s->in[0].practice_set = true;
  }
  lane_sync();
  mt_run(s, 22);
  if (is_main_thread()) {
    mt_gm(s, 0, MV_GM_TP, 0, -4, -66);
    for (u32 i = 0; i <= count; i++) {
      EcsEntity e = s->mob_s[first+i];
      if (i < count)
        test_check_true(ecs_component_get(s->sw, e, MvMobUnit)->monster_id == 401);
      f32 x = i == 0 ? -1.0f : i == count ? -8.0f : 2.0f + 0.1f * (f32)(i % 7u);
      ffn_place_mob(s, e, x, -66.0f + 0.1f * (f32)(i % 5u));
      ecs_component_get_mut(s->sw, e, MvMobBrain)->next_think = s->tick + 60;
    }
    s->in[0].target = s->mob_c[0][first];
    s->in[0].ability_slot = 3;
    s->in[0].ability_set = true;
  }
  lane_sync();
  mt_run(s, 12);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->sw, mt_server_avatar(s, 0), MvUnit);
    test_check_true(u->cast_ability == 3 && u->cast_end > s->tick && u->fp == u->fp_max);
    test_check_true(ecs_component_get(s->sw, s->mob_s[first], MvFeed)->seq == 0);
  }
  lane_sync();
  mt_run(s, 20);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->sw, mt_server_avatar(s, 0), MvUnit);
    test_check_true(u->fp == u->fp_max - 20);
    for (u32 i = 0; i < count; i++) {
      EcsEntity e = s->mob_s[first+i];
      const MvMobUnit *m = ecs_component_get(s->sw, e, MvMobUnit);
      const MvFeed *feed = ecs_component_get(s->sw, e, MvFeed);
      test_check_true(m->hp < m->hp_max && feed->seq == 1);
      test_check_true(feed->ability[0] == MV_FF_FEED_SKILL + 105 && feed->amount[0] == m->hp_max - m->hp);
    }
    const MvMobUnit *outside = ecs_component_get(s->sw, s->mob_s[first+count], MvMobUnit);
    test_check_true(outside->hp == outside->hp_max);
    mt_destroy(s);
  }
  lane_sync();
}

void test_ff_network_leash(void) {
  MtSim *s = ffn_open(1);
  if (!s)
    return;
  const u32 row = 3;
  EcsEntity e = s->mob_s[row];
  local_shared b32 tagged;
  if (is_main_thread()) {
    tagged = false;
    const MvMobBrain *b = ecs_component_get(s->sw, e, MvMobBrain);
    mt_gm(s, 0, MV_GM_TP, 0, b->home.x, b->home.z - 1);
    s->in[0].target = s->mob_c[0][row];
  }
  lane_sync();
  mt_run(s, 18);
  if (is_main_thread()) {
    const MvMobUnit *m = ecs_component_get(s->sw, e, MvMobUnit);
    test_check_true(!m->aggressive && !m->target && m->state == MV_MOB_IDLE);
    s->in[0].attack_set = true;
  }
  lane_sync();
  for (u32 n = 0; n < 40 && !tagged; n++) {
    mt_run(s, 12);
    if (is_main_thread()) {
      const MvMobUnit *m = ecs_component_get(s->sw, e, MvMobUnit);
      tagged = m->state == MV_MOB_COMBAT && m->hp < m->hp_max && m->target == mt_server_avatar(s,0);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(tagged);
    s->in[0].target = 0;
    const MvMobBrain *b = ecs_component_get(s->sw, e, MvMobBrain);
    mt_gm(s, 0, MV_GM_TP, 0, b->home.x + 170, b->home.z);
  }
  lane_sync();
  mt_run(s, 18);
  if (is_main_thread()) {
    test_check_true(ecs_component_get(s->sw, e, MvMobUnit)->state == MV_MOB_COMBAT);
    const MvMobBrain *b = ecs_component_get(s->sw, e, MvMobBrain);
    ffn_place_mob(s, e, b->last_hit.x + 125, b->last_hit.z);
  }
  lane_sync();
  mt_run(s, 12);
  if (is_main_thread()) {
    const MvMobUnit *m = ecs_component_get(s->sw, e, MvMobUnit);
    const MvMobBrain *b = ecs_component_get(s->sw, e, MvMobBrain);
    test_check_true(m->state == MV_MOB_EVADE && !m->target && m->hp < m->hp_max);
    test_check_true(b->truth.to.x == b->home.x && b->truth.to.y == b->home.z);
    ffn_place_mob(s, e, b->home.x + 3, b->home.z);
  }
  lane_sync();
  mt_run(s, 16);
  if (is_main_thread()) {
    const MvMobUnit *m = ecs_component_get(s->sw, e, MvMobUnit);
    test_check_true(m->state == MV_MOB_IDLE && m->hp == m->hp_max && !m->target && !m->tapped_by);
    mt_destroy(s);
  }
  lane_sync();
}

void test_ff_network_advancement_chain(void) {
  MtSim *s = ffn_open(1);
  if (!s)
    return;
  const u32 first = 15, second = 16;
  local_shared EcsEntity actor, own;
  if (is_main_thread()) {
    actor = mt_server_avatar(s, 0);
    own = mt_own(s, 0);
    s->dup_ppm = 1000000;
    ffn_place_mob(s, s->mob_s[first], -4, -65);
    ecs_component_get_mut(s->sw, s->mob_s[first], MvMobBrain)->next_think = s->tick + 180;
    s->in[0].target = s->mob_c[0][first];
    s->in[0].stat_index = 1;
    s->in[0].allocate_set = s->in[0].job_change_set = s->in[0].ability_set = true;
    s->in[0].ability_slot = 1;
  }
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    ffn_check_start(s->sw, actor);
    test_check_true(ecs_component_get(s->sw, actor, MvCaster)->error_code == MV_ERR_NOT_READY);
    test_check_true(!ecs_component_get(s->sw, s->mob_s[first], MvFeed)->seq);
    MvUnit *u = ecs_component_get_mut(s->sw, actor, MvUnit);
    MvPurse *p = ecs_component_get_mut(s->sw, actor, MvPurse);
    u->level = 14;
    p->xp = 1927;
    mv_ff_pools(u, p, true);
    ecs_component_get_mut(s->sw, s->mob_s[first], MvMobUnit)->hp = 1;
    s->in[0].ability_set = true;
  }
  lane_sync();
  mt_run(s, 30);
  if (is_main_thread()) {
    const MvPurse *p = ecs_component_get(s->cw[0], own, MvPurse);
    test_check_true(ecs_component_get(s->sw, s->mob_s[first], MvMobUnit)->state == MV_MOB_DEAD);
    test_check_true(ecs_component_get(s->cw[0], own, MvUnit)->level == 15);
    test_check_true(p->stats[1] == 15 && p->stat_points == 2 && p->skill_points == 2);
    s->in[0].allocate_set = s->in[0].job_change_set = true;
    s->in[0].target = 0;
  }
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    const MvPurse *p = ecs_component_get(s->sw, actor, MvPurse);
    const MvPurse *replica = ecs_component_get(s->cw[0], own, MvPurse);
    test_check_true(p->stats[1] == 16 && p->stat_points == 1 && p->skill_points == 2);
    test_check_true(replica->stats[1] == 16 && replica->stat_points == 1 && replica->skill_points == 2);
    test_check_true(ecs_component_get(s->sw, actor, MvUnit)->job == 0);
  }
  lane_sync();
  mt_run(s, MV_COMBAT_TICKS);
  if (is_main_thread())
    s->in[0].job_change_set = true;
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->cw[0], own, MvUnit);
    test_check_true(u->level == 15 && u->job == 1 && u->weapon_id == 29 && u->fp == u->fp_max);
    ffn_place_mob(s, s->mob_s[second], -4, -65);
    ecs_component_get_mut(s->sw, s->mob_s[second], MvMobBrain)->next_think = s->tick + 160;
    s->in[0].target = s->mob_c[0][second];
    s->in[0].action_slot_set = true;
  }
  lane_sync();
  mt_run(s, 24);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->sw, actor, MvUnit);
    const MvFeed *f = ecs_component_get(s->sw, s->mob_s[second], MvFeed);
    test_check_true(f->seq == 1 && f->ability[0] == MV_FF_FEED_SKILL + 1 && f->amount[0] > 0);
    test_check_true(u->fp == u->fp_max - 5);
  }
  lane_sync();
  mt_run(s, 110);
  if (is_main_thread()) {
    const MvUnit *u = ecs_component_get(s->sw, actor, MvUnit);
    const MvUnit *replica = ecs_component_get(s->cw[0], own, MvUnit);
    const MvFeed *f = ecs_component_get(s->sw, s->mob_s[second], MvFeed);
    test_check_true(f->seq == 2 && f->ability[1] == MV_FF_FEED_SKILL + 4 && f->amount[1] > 0);
    test_check_true(f->tick[1] >= f->tick[0] + 36 && !ecs_component_get(s->sw, actor, MvCaster)->chain_slot);
    test_check_true(u->fp == u->fp_max - 25 && replica->fp == u->fp);
    mt_destroy(s);
  }
  lane_sync();
}
