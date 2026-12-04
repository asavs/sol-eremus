// The Flaris test composition root: hz/hzbuild test run --filter ff_ --no-gpu (in the prepared project)
#include "tests/test_framework.h"
#include "hz_engine.h"
#include "host/host.h"

// the test engine library has no host channel; the app's browser-ready message links against these
b32 hz_host_send(u32 tag, const void *payload, u32 payload_size, HzHostBytes tail, u32 request_id, u32 flags) {
  UNUSED(tag), UNUSED(payload), UNUSED(payload_size), UNUSED(tail), UNUSED(request_id), UNUSED(flags);
  return false;
}
HzHostRequest hz_host_request(u32 tag, const void *payload, u32 payload_size, HzHostBytes tail, f64 timeout_s) {
  UNUSED(tag), UNUSED(payload), UNUSED(payload_size), UNUSED(tail), UNUSED(timeout_s);
  return (HzHostRequest){0};
}

void test_app_register(void) {
  extern void app_register_types(void);
  app_register_types();
  REGISTER_TEST_MULTICORE(test_ff_town_refusals);
  REGISTER_TEST_MULTICORE(test_ff_town_shop_preflight);
  REGISTER_TEST_MULTICORE(test_ff_town_vagrant);
  REGISTER_TEST_MULTICORE(test_ff_town_privacy);
  REGISTER_TEST_MULTICORE(test_ff_town_restart);
  REGISTER_TEST_MULTICORE(test_ff_town_roster_damage);
  REGISTER_TEST_MULTICORE(test_ff_town_capacity);
  REGISTER_TEST_MULTICORE(test_ff_town_critical);
  REGISTER_TEST_MULTICORE(test_ff_town_shared_kill);
  REGISTER_TEST_MULTICORE(test_ff_town_character);
  REGISTER_TEST_MULTICORE(test_ff_town_bank);
  REGISTER_TEST_MULTICORE(test_ff_town_bank_reach);
  REGISTER_TEST_MULTICORE(test_ff_town_bank_full);
  REGISTER_TEST_MULTICORE(test_ff_town_bank_throttle);
  REGISTER_TEST_MULTICORE(test_ff_town_row_schedule);
  REGISTER_TEST_MULTICORE(test_ff_town_drops);
  REGISTER_TEST_MULTICORE(test_ff_town_exp_share);
  REGISTER_TEST_MULTICORE(test_ff_town_share_range);
  REGISTER_TEST_MULTICORE(test_ff_town_kill_rewards);
  REGISTER_TEST_MULTICORE(test_ff_town_loot);
  REGISTER_TEST_MULTICORE(test_ff_town_motion);
  REGISTER_TEST_MULTICORE(test_ff_town_skill);
  REGISTER_TEST_MULTICORE(test_ff_town_client_combat);
  REGISTER_TEST_MULTICORE(test_ff_town_client_hit_stop);
  REGISTER_TEST_MULTICORE(test_ff_town_counted_actions);
  REGISTER_TEST_MULTICORE(test_ff_town_swing_hand);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_obstruction);
  REGISTER_TEST_MULTICORE(test_ff_town_chain_substep);
  REGISTER_TEST_MULTICORE(test_ff_town_overkill);
  REGISTER_TEST_MULTICORE(test_ff_town_marker_refusal);
  REGISTER_TEST_MULTICORE(test_ff_town_drop_rows);
  REGISTER_TEST_MULTICORE(test_ff_town_drop_kind);
  REGISTER_TEST_MULTICORE(test_ff_town_melee_oracle);
  REGISTER_TEST_MULTICORE(test_ff_town_hits);
  REGISTER_TEST_MULTICORE(test_ff_town_lossless);
  REGISTER_TEST_MULTICORE(test_ff_town_buff_formulas);
  REGISTER_TEST_MULTICORE(test_ff_town_buff_pang);
  REGISTER_TEST_MULTICORE(test_ff_town_buff_refusals);
  REGISTER_TEST_MULTICORE(test_ff_town_buff_roster);
  REGISTER_TEST_MULTICORE(test_ff_town_buff_roster_file);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_gates);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_damage);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_chain);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_approach);
  REGISTER_TEST_MULTICORE(test_ff_town_hit_points);
  REGISTER_TEST_MULTICORE(test_ff_town_action_slot);
  REGISTER_TEST_MULTICORE(test_ff_town_action_points);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_roster);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_rejoin);
  REGISTER_TEST_MULTICORE(test_ff_town_skill_ranks);
  REGISTER_TEST_MULTICORE(test_ff_town_buff_clocks);
  REGISTER_TEST_MULTICORE(test_ff_mob_idle);
  REGISTER_TEST_MULTICORE(test_ff_mob_wander);
  REGISTER_TEST_MULTICORE(test_ff_mob_rage);
  REGISTER_TEST_MULTICORE(test_ff_mob_hit_odds);
  REGISTER_TEST_MULTICORE(test_ff_mob_recovery);
  REGISTER_TEST_MULTICORE(test_ff_mob_leash);
  REGISTER_TEST_MULTICORE(test_ff_mob_safety_stuck);
  REGISTER_TEST_MULTICORE(test_ff_mob_revival);
  REGISTER_TEST_MULTICORE(test_ff_mob_logout);
  REGISTER_TEST_MULTICORE(test_ff_mob_respawn);
  REGISTER_TEST_MULTICORE(test_ff_mob_death_credit);
  REGISTER_TEST_MULTICORE(test_ff_mob_volley);
  REGISTER_TEST_MULTICORE(test_ff_mob_impact);
  REGISTER_TEST_MULTICORE(test_ff_mob_reach);
  REGISTER_TEST_MULTICORE(test_ff_mob_guard_edge);
  REGISTER_TEST_MULTICORE(test_ff_mob_edges);
  REGISTER_TEST_MULTICORE(test_ff_mob_singleton);
  REGISTER_TEST_MULTICORE(test_ff_mob_death_buffs);
  REGISTER_TEST_MULTICORE(test_ff_mob_redirect);
  REGISTER_TEST_MULTICORE(test_ff_mob_death_cleanup);
  REGISTER_TEST_MULTICORE(test_ff_mob_departed_share);
  REGISTER_TEST_MULTICORE(test_ff_town_blinkwing);
  REGISTER_TEST_MULTICORE(test_ff_town_blinkwing_cancel);
  REGISTER_TEST_MULTICORE(test_ff_town_blinkwing_stack);
  REGISTER_TEST_MULTICORE(test_ff_town_blinkwing_rejoin);
  REGISTER_TEST_MULTICORE(test_ff_town_mp_fp_consumables);
  REGISTER_TEST_MULTICORE(test_ff_town_tutorial_04_06);
  REGISTER_TEST_MULTICORE(test_ff_town_tutorial_06_short);
}
