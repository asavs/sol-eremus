#include "tests/test_framework.h"
#include "village_mmo/ff_math.h"

typedef struct {
  u32 hit, crit, power, block, gate, drop, gold, qty;
  u32 draws, crit_draws, block_draws, knockback_draws;
} FFScript;

hz_internal u32 ff_scripted_draw(void *context, FFRollKind kind, u32 bound) {
  FFScript *s = context;
  s->draws++;
  switch (kind) {
  case FF_ROLL_HIT:
    return s->hit;
  case FF_ROLL_CRIT:
    s->crit_draws++;
    return s->crit;
  case FF_ROLL_KNOCKBACK:
    s->knockback_draws++;
    return 0;
  case FF_ROLL_POWER:
    return s->power;
  case FF_ROLL_BLOCK:
    s->block_draws++;
    return s->block;
  case FF_ROLL_LOOT_GATE:
    return s->gate;
  case FF_ROLL_DROP:
    return s->drop;
  case FF_ROLL_GOLD:
    return s->gold;
  case FF_ROLL_COUNT:
    return s->qty;
  default:
    return 0;
  }
}

void test_ff_math_catalog(void) {
  const FFData *c = ff_catalog();
  test_check_eq(c->monster_count, 17);
  test_check_eq(c->monster_attack_count, 42);
  test_check_eq(c->skill_rank_count, 220);
  test_check_eq(c->level_count, 60);
  test_check_eq(c->job_count, 13);
  test_check_eq(c->drop_count, 19);
  for (u32 i = 0; i < c->monster_count; i++) {
    const FFMonster *m = &c->monsters[i];
    test_check_true(ff_virtual_attack(m->attack1_id) != NULL);
    test_check_true(ff_virtual_attack(m->attack2_id) != NULL);
    test_check_true(ff_virtual_attack(m->attack3_id) != NULL);
  }
  for (u32 i = 0; i < c->drop_count; i++) {
    test_check_true(ff_monster(c->drops[i].monster_id) != NULL);
    test_check_true(ff_item_name(c->drops[i].item_id) != NULL);
  }
  for (u32 i = 0; i < c->skill_count; i++) {
    for (i32 r = 1; r <= c->skills[i].max_rank; r++)
      test_check_true(ff_rank(c->skills[i].id, r) != NULL);
    test_check_true(ff_rank(c->skills[i].id, c->skills[i].max_rank + 1) == NULL);
  }
  test_check_eq(ff_monster(29)->base_hp, 1112);
  test_check_eq(ff_monster(37)->base_xp, 23);
  test_check_cstr_eq(ff_item_name(6500), "Kehin Sword");
  test_check_true(ff_job(5) == NULL);
  test_check_true(ff_job(6)->defense > ff_job(0)->defense);
  test_check_eq(ff_rank(1, 1)->loaded_cooldown_ms, FF_UNSET);
  test_check_eq(ff_rank(196, 1)->loaded_cooldown_ms, 0);
  test_check_eq(ff_rank(105, 1)->fp, 20);
  test_check_eq(ff_rank(105, 1)->radius_wu, 4);
  test_check_eq(ff_rank(200, 1)->radius_wu, 5);
  test_check_eq(ff_rank(200, 1)->loaded_cooldown_ms, 10000);
}

void test_ff_math_combat(void) {
  FFScript s = {.hit = 95, .crit = 1, .block = 5};
  FFRolls rng = {.draw = ff_scripted_draw, .context = &s};
  FFPlayerStats p = {1, 15, 15, 15, 15, 0, 21};
  const FFMonster *m = ff_monster(20);
  FFPools pools = ff_pools(p);
  test_check_eq(pools.hp, 230);
  test_check_eq(pools.mp, 63);
  test_check_eq(pools.fp, 32);
  FFHit h = ff_player_attack(p, m, 0, 0, &rng);
  test_check_eq(h.chance, 96);
  test_check_true(h.hit && !h.critical);
  test_check_eq(h.low, 20);
  test_check_eq(h.high, 22);
  test_check_eq(h.power, 20);
  test_check_eq(h.defense, 6);
  test_check_eq(h.damage, 14);
  s = (FFScript){.hit = 96};
  h = ff_player_attack(p, m, 0, 0, &rng);
  test_check_false(h.hit);
  test_check_eq(h.damage, 0);
  test_check_eq(s.draws, 1);
  s = (FFScript){.crit = 1, .block = 95};
  test_check_eq(ff_player_attack(p, m, 0, 0, &rng).damage, 1);
  s = (FFScript){.crit = 0, .power = 7, .block = 5};
  h = ff_player_attack(p, m, 0, 0, &rng);
  test_check_true(h.critical);
  test_check_eq(h.low, 22);
  test_check_eq(h.high, 30);
  test_check_eq(h.damage, 23);
  test_check_eq(s.knockback_draws, 1);
  s = (FFScript){.power = 8};
  p.level = 3;
  h = ff_player_attack(p, m, 1, 1, &rng);
  test_check_eq(h.low, 52);
  test_check_eq(h.high, 60);
  test_check_eq(h.power, 60);
  test_check_eq(h.defense, 1);
  test_check_eq(h.damage, 59);
  test_check_eq(s.draws, 1);
  test_check_eq(s.crit_draws + s.block_draws, 0);
  test_check_eq(ff_magic_damage(200, 25, 10, 20, 1.1f), 123);
  test_check_eq(ff_final_damage(200, 0, 1), 200);
  test_check_eq(ff_final_damage(200, 8, 1), 141);
  test_check_eq(ff_final_damage(200, 15, 1), 19);
  test_check_eq(ff_final_damage(200, 30, 1), 19);
  test_check_eq(ff_element_factor(1, 1, 4, 0), 10700);
  s = (FFScript){.crit = 99, .block = 5};
  p.level = 1;
  h = ff_monster_attack(m, 0, p, &rng);
  test_check_eq(h.low, 16);
  test_check_eq(h.high, 17);
  h = ff_monster_attack(m, 2, p, &rng);
  test_check_eq(h.low, 20);
  test_check_eq(h.high, 23);
  FFMonster heavy = *m;
  heavy.element_id = 0;
  heavy.min_attack = heavy.max_attack = 99;
  p.stamina = 200;
  h = ff_monster_attack(&heavy, 0, p, &rng);
  test_check_true(h.defense > h.power);
  test_check_eq(h.power, 100);
  test_check_eq(h.damage, 10);
  heavy.armor = 600;
  test_check_eq(ff_player_attack(p, &heavy, 0, 0, &rng).damage, 1);
  heavy.evade = 150;
  s = (FFScript){.hit = 20};
  FFPlayerStats tired = p;
  tired.dexterity = 0;
  h = ff_player_attack(tired, &heavy, 0, 0, &rng);
  test_check_eq(h.chance, 20);
  test_check_false(h.hit);
  test_check_eq(s.draws, 1);
  FFRolls replay_a = {.state = 2345}, replay_b = replay_a;
  for (i32 i = 0; i < 10; i++) {
    FFHit a = ff_player_attack(p, m, 0, 0, &replay_a);
    FFHit b = ff_player_attack(p, m, 0, 0, &replay_b);
    test_check_eq(a.damage, b.damage);
  }
  test_check_eq(replay_a.state, replay_b.state);
}

void test_ff_math_progression(void) {
  FFProgress p = ff_gain_xp((FFProgress){.level = 1, .xp = 13}, 1, 0);
  test_check_eq(p.level, 2);
  test_check_eq(p.xp, 0);
  test_check_eq(p.stat_points, 2);
  test_check_eq(p.skill_points, 2);
  p = ff_gain_xp((FFProgress){.level = 1}, 35, 0);
  test_check_eq(p.level, 3);
  test_check_eq(p.xp, 1);
  test_check_eq(ff_level(21)->cost_to_enter, 7840);
  test_check_eq(ff_level(22)->cost_to_enter, 6875);
  test_check_eq(ff_level(60)->cost_to_enter, 9421875);
  test_check_eq(ff_level(60)->lifetime_xp, 55605380);
  test_check_eq(ff_kill_xp(10, 8, 100, 50, 100, 20 * 20), 35);
  test_check_eq(ff_kill_xp(10, 8, 100, 50, 100, 64 * 64), 0);
  test_check_eq(ff_kill_xp(1, 8, 100, 100, 100, 0), 16);
  test_check_eq(ff_kill_xp(10, 10, 100, 0, 0, 0), 0);
  p = ff_gain_xp((FFProgress){.level = 1}, 55605380, 0);
  test_check_eq(p.level, 15);
  test_check_eq(p.xp, 0);
  p = ff_gain_xp((FFProgress){.level = 1}, 55605381, 1);
  test_check_eq(p.level, 60);
  test_check_eq(p.xp, 0);
  test_check_eq(p.stat_points, 118);
}

typedef struct {
  u32 n;
  FFAward first, second, third, fourth;
} FFChest;

hz_internal void ff_capture_award(void *context, FFAward a) {
  FFChest *c = context;
  switch (c->n++) {
  case 0:
    c->first = a;
    break;
  case 1:
    c->second = a;
    break;
  case 2:
    c->third = a;
    break;
  case 3:
    c->fourth = a;
    break;
  default:
    break;
  }
}

void test_ff_math_field_rewards(void) {
  test_check_true(ff_can_aggro(true, 8, 7.99f * 7.99f));
  test_check_false(ff_can_aggro(true, 8, 8 * 8));
  test_check_false(ff_can_aggro(false, 8, 1));
  test_check_false(ff_should_return(120 * 120, 120 * 120, false));
  test_check_true(ff_should_return(120.01f * 120.01f, 120.01f * 120.01f, false));
  test_check_false(ff_should_return(150 * 150, 30 * 30, false));
  test_check_true(ff_should_return(150.01f * 150.01f, 30.01f * 30.01f, false));
  test_check_true(ff_in_reach(5.99f * 5.99f, 4, 1.25f, 1.25f));
  test_check_false(ff_in_reach(6 * 6, 4, 1.25f, 1.25f));
  test_check_false(ff_can_pickup(false, 6999));
  test_check_true(ff_can_pickup(false, 7000));
  test_check_true(ff_can_pickup(true, 0));
  FFChest c = {0};
  FFScript s = {.gate = 99, .gold = 2, .drop = 100000000};
  FFRolls rng = {.context = &s, .draw = ff_scripted_draw};
  const FFMonster *m = ff_monster(20);
  ff_roll_loot(m, 1, &rng, ff_capture_award, &c);
  test_check_eq(c.n, 2);
  test_check_eq(c.first.item_id, 0);
  test_check_eq(c.first.quantity, 8);
  test_check_eq(c.second.item_id, 2950);
  c = (FFChest){0};
  s.drop = 400000000;
  ff_roll_loot(m, 1, &rng, ff_capture_award, &c);
  test_check_eq(c.n, 1);
  c = (FFChest){0};
  s.gate = 10;
  ff_roll_loot(m, 9, &rng, ff_capture_award, &c);
  test_check_eq(c.n, 0);
  s.gate = 9;
  ff_roll_loot(m, 9, &rng, ff_capture_award, &c);
  test_check_eq(c.n, 1);
  test_check_eq(c.first.quantity, 4);
  s = (FFScript){0};
  c = (FFChest){0};
  ff_roll_loot(ff_monster(39), 1, &rng, ff_capture_award, &c);
  test_check_eq(c.n, 4);
  test_check_eq(c.second.item_id, 6500);
  test_check_eq(c.third.item_id, 2956);
  test_check_eq(c.fourth.item_id, 2956);
  FFMonster synth = *m;
  synth.max_items = 1;
  static const FFDrop drops[] = {{.monster_id = 20, .item_id = 2950, .numerator = 100, .count_arg = -1},
                                 {.monster_id = 20, .item_id = 2951, .numerator = 100, .count_arg = 3, .upgrade = 2}};
  c = (FFChest){0};
  s.qty = 2;
  ff_roll_loot_table(&synth, 1, drops, 2, 2, &rng, ff_capture_award, &c);
  test_check_eq(c.n, 2);
  test_check_eq(c.first.quantity, 1);
  test_check_eq(c.second.quantity, 3);
  test_check_eq(c.second.upgrade, 2);
  test_check_eq(c.second.item_id, 2951);
}
