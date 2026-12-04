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
  REGISTER_TEST(test_ff_ground_pick);
  REGISTER_TEST(test_ff_ground_pick_pose);
  REGISTER_GFX_TEST(test_ff_ground_cooked_dispatch);
  REGISTER_TEST(test_ff_ground_nowalk_oracle);
  REGISTER_TEST(test_ff_route_long_grid);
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
  REGISTER_TEST_MULTICORE(test_ff_party_create);
  REGISTER_TEST_MULTICORE(test_ff_party_decline);
  REGISTER_TEST_MULTICORE(test_ff_party_invite_refusals);
  REGISTER_TEST_MULTICORE(test_ff_party_leader_lost);
  REGISTER_TEST_MULTICORE(test_ff_party_full);
  REGISTER_TEST_MULTICORE(test_ff_party_attack_mode);
  REGISTER_TEST_MULTICORE(test_ff_party_leave);
  REGISTER_TEST_MULTICORE(test_ff_party_kick);
  REGISTER_TEST_MULTICORE(test_ff_party_leader);
  REGISTER_TEST_MULTICORE(test_ff_party_modes);
  REGISTER_TEST_MULTICORE(test_ff_party_exp);
  REGISTER_TEST_MULTICORE(test_ff_party_exp_range);
  REGISTER_TEST_MULTICORE(test_ff_party_exp_anchor);
  REGISTER_TEST_MULTICORE(test_ff_party_level);
  REGISTER_TEST_MULTICORE(test_ff_party_offline);
  REGISTER_TEST_MULTICORE(test_ff_party_leader_offline);
  REGISTER_TEST_MULTICORE(test_ff_party_timeout);
  REGISTER_TEST_MULTICORE(test_ff_party_all_offline);
  REGISTER_TEST_MULTICORE(test_ff_party_loot_window);
  REGISTER_TEST_MULTICORE(test_ff_party_gold);
  REGISTER_TEST_MULTICORE(test_ff_party_items);
  REGISTER_TEST_MULTICORE(test_ff_party_third_join);
  REGISTER_TEST_MULTICORE(test_ff_party_two_inviters);
  REGISTER_TEST_MULTICORE(test_ff_party_kill_invite);
  REGISTER_TEST_MULTICORE(test_ff_party_same_tick);
  REGISTER_TEST_MULTICORE(test_ff_party_quest_conditions);
  REGISTER_TEST_MULTICORE(test_ff_party_dead_sharer);
  REGISTER_TEST_MULTICORE(test_ff_party_confirm_reinvite);
  REGISTER_TEST_MULTICORE(test_ff_party_invite_swing);
  REGISTER_TEST_MULTICORE(test_ff_party_confirm_recovers);
  REGISTER_TEST_MULTICORE(test_ff_party_chain_battle);
  REGISTER_TEST_MULTICORE(test_ff_stride_nowalk_correction);
  REGISTER_TEST_MULTICORE(test_ff_stride_nomove_correction);
  REGISTER_TEST_MULTICORE(test_ff_stride_deck_correction);
  REGISTER_TEST_MULTICORE(test_ff_stride_lip_correction);
}
