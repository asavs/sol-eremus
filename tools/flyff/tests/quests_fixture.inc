enum { FF_QUEST_PROP_COUNT = 3, FF_QUEST_SOURCE_COUNT = 2, FF_QUEST_DROP_COUNT = 2 };
static const FfQuestItem ff_quest_items[] = {
  {-1, 0, -1, 700u, 3},
  {-1, 0, -1, 800u, 1},
};
static const FfQuestProp ff_quest_props[] = {
  {.id = 10, .symbol = "QUEST_A", .title = "Alpha", .end_character = "MaFl_End", .sex = -1, .level_min = 1, .level_max = 5,
   .pet_level = -1, .tutorial_state = -1, .end_pet_level = -1, .gold_min = 100, .gold_max = 100, .exp_min = 4,
   .exp_max = 4, .states = 1u, .dialog = {"begin one", [FF_QSAY_BEGIN_YES] = "yes", [FF_QSAY_END_COMPLETE1] = "done"}},
  {.id = 11, .symbol = "QUEST_B", .title = "Beta", .end_character = "MaFl_End", .prev = {10}, .prev_type = 1, .sex = -1,
   .level_min = 1, .level_max = 5, .pet_level = -1, .tutorial_state = -1, .end_pet_level = -1, .kill_npc = {55},
   .kill_num = {2}, .end_items_first = 0, .end_items_count = 1, .rewards_first = 1, .rewards_count = 1,
   .skill_point = 1, .remove_item = {700}, .remove_num = {3}, .states = 1u},
  {.id = 12, .symbol = "QUEST_C", .title = "Gamma", .end_character = "MaFl_End", .sex = -1, .level_min = 6,
   .level_max = 20, .pet_level = -1, .tutorial_state = -1, .end_pet_level = -1, .states = 1u},
};
static const FfQuestSource ff_quest_sources[] = {{"MaFl_End", 0u, 3u}, {"MaFl_Other", 3u, 0u}};
static const u16 ff_quest_source_ids[] = {10u, 11u, 12u};
static const FfQuestDrop ff_quest_drops[] = {
  {11u, 0, 55u, 700u, 3000000000u, 1},
  {11u, 0, 57u, 701u, 3000000000u, 4},
};
static const FfQuestText ff_quest_text = {"New Quest", "Quests in Progress", "No New Quests", "No Quests in Progress", "No space"};
