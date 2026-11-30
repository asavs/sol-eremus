// The project's single test composition root: `hz\hzbuild test run --filter mv_ --no-gpu`
#include "tests/test_framework.h"
#include "hz_engine.h"

void test_app_register(void) {
  extern void app_register_types(void);
  app_register_types();
  REGISTER_TEST(test_ff_math_catalog);
  REGISTER_TEST(test_ff_math_combat);
  REGISTER_TEST(test_ff_math_progression);
  REGISTER_TEST(test_ff_math_field_rewards);
  REGISTER_TEST_MULTICORE(test_ff_network_kill_pickup);
  REGISTER_TEST_MULTICORE(test_ff_network_practice_burst);
  REGISTER_TEST_MULTICORE(test_ff_network_leash);
  REGISTER_TEST_MULTICORE(test_ff_network_advancement_chain);

  REGISTER_TEST_MULTICORE(test_mv_mob_spline);
  REGISTER_TEST_MULTICORE(test_mv_transactions);
  REGISTER_TEST(test_mv_loot_bag_full);
  REGISTER_TEST_MULTICORE(test_mv_chat_ranges);
  REGISTER_TEST_MULTICORE(test_mv_combat_latency);
  REGISTER_TEST_MULTICORE(test_mv_social_aggro);
  REGISTER_TEST_MULTICORE(test_mv_swim);
  REGISTER_TEST_MULTICORE(test_mv_join_burst);
  REGISTER_TEST_MULTICORE(test_mv_scene_late_join);
  REGISTER_TEST_MULTICORE(test_mv_crowd_systems);
  REGISTER_TEST(test_mv_spawns_clear);
  REGISTER_TEST(test_mv_spawns_spaced);
  REGISTER_TEST_MULTICORE(test_mv_crowd_spread);
}
