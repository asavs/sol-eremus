#include "lib/hzmath.h"
#include <assert.h>

b32 cstr_equal(const char *a, const char *b) {
  while (*a && *a == *b) ++a, ++b;
  return *a == *b;
}

#include "quests.h"

typedef struct { i32 level, penya, bag[1024], skill_points; i64 exp; u32 seq; } Probe;

static Probe *P(void *c) { return c; }
static i32 h_level(void *c) { return P(c)->level; }
static i32 h_job(void *c) { (void)c; return 0; }
static i32 h_sex(void *c) { (void)c; return 0; }
static i64 h_gold(void *c) { return P(c)->penya; }
static i32 h_pct(void *c) { (void)c; return 0; }
static i32 h_count(void *c, u32 item) { return P(c)->bag[item]; }
static i32 h_skill(void *c, u32 s) { (void)c, (void)s; return 0; }
static i32 h_empty(void *c) { (void)c; return 40; }
static b32 h_create(void *c, u32 item, i32 n) { P(c)->bag[item] += n; return true; }
static void h_remove(void *c, u32 item, i32 n) { P(c)->bag[item] -= n < P(c)->bag[item] ? n : P(c)->bag[item]; }
static b32 h_gold_add(void *c, i32 n) { P(c)->penya += n; return true; }
static void h_exp(void *c, i64 n) { P(c)->exp += n; }
static void h_sp(void *c, i32 n) { P(c)->skill_points += n; }
static u32 h_rand(void *c, u32 b) { (void)c; return b == 4 ? 3 : 0; }
static u32 pack_max(u32 item) { (void)item; return 1; }

int main(void) {
  Probe pr = {.level = 1, .penya = 15};
  FfQuests q;
  ff_quests_init(&q, (FfQuestHost){&pr, h_level, h_job, h_sex, h_gold, h_pct, h_count, h_skill, h_empty, h_create,
                                   h_remove, h_gold_add, h_exp, h_sp, h_rand, NULL});
  FfQuestLists l;
  ff_quest_lists(&q, "mafl_end", true, &l);
  assert(l.count[FF_QUEST_LIST_NEW] == 1 && l.ids[FF_QUEST_LIST_NEW][0] == 10);
  assert(l.count[FF_QUEST_LIST_NEXT] == 1 && l.ids[FF_QUEST_LIST_NEXT][0] == 12);
  assert(!ff_quest_begin_condition(&q, 11));

  ff_quest_run(&q, 10);
  assert(ff_quest_get(&q, 10) && ff_quest_get(&q, 10)->state == FF_QS_BEGIN);
  assert(ff_quest_end_condition(&q, 10));
  assert(ff_quest_end(&q, 10, true, pack_max));
  assert(pr.penya == 115 && pr.exp == 4 && ff_quest_complete(&q, 10) && !ff_quest_get(&q, 10));
  assert(!ff_quest_begin_condition(&q, 10));

  assert(ff_quest_begin_condition(&q, 11));
  ff_quest_run(&q, 11);
  assert(!ff_quest_end_condition(&q, 11));
  ff_quests_on_kill_items(&q, 57);
  assert(pr.bag[701] == 4 && ff_quest_get(&q, 11)->kills[0] == 0);
  ff_quests_on_kill_items(&q, 55);
  ff_quests_on_kill(&q, 55);
  ff_quests_on_kill_items(&q, 56);
  ff_quests_on_kill(&q, 56);
  assert(ff_quest_get(&q, 11)->kills[0] == 1 && pr.bag[700] == 1 && !ff_quest_end_condition(&q, 11));
  ff_quests_on_kill_items(&q, 55);
  ff_quests_on_kill(&q, 55);
  ff_quests_on_kill_items(&q, 55);
  ff_quests_on_kill(&q, 55);
  assert(ff_quest_get(&q, 11)->kills[0] == 2);
  assert(pr.bag[700] == 3);
  assert(ff_quest_end_condition(&q, 11));
  ff_quest_lists(&q, "MaFl_End", true, &l);
  assert(l.count[FF_QUEST_LIST_END] == 1 && l.ids[FF_QUEST_LIST_END][0] == 11);
  assert(ff_quest_end(&q, 11, true, pack_max));
  assert(pr.bag[700] == 0 && pr.bag[800] == 1 && pr.skill_points == 1 && ff_quest_complete(&q, 11));

  pr.level = 0;
  assert(!ff_quest_next_level(&q, 12));
  pr.level = 1;
  u16 ids[3] = {10, 12, 11};
  ff_quest_sort(ids, 3);
  assert(ids[0] == 12 && ids[1] == 11 && ids[2] == 10);
  return 0;
}
