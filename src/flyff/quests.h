#ifndef FLYFF_QUESTS_H
#define FLYFF_QUESTS_H

// Quest state and the server-side quest rules of US v15 (NukeZero/Flyff-v15 937ca24f): the QUEST arrays
// of CMover (_Common/MoverParam.cpp L3376-3583), __IsBeginQuestCondition, __IsEndQuestCondition and
// __IsNextLevelQuest (_Common/Mover.cpp L9274-10080), __EndQuest/__RunQuest (_Common/ScriptHelper.cpp L211-466)
// and the kill counter of CMover::DoDie (_Common/Mover.cpp L5287-5323). The dialog half lives in npcs.h.

enum { FF_QS_BEGIN = 0, FF_QS_END = 14, FF_MAX_QUEST = 100, FF_MAX_COMPLETE_QUEST = 300, FF_MAX_QUESTCONDITEM = 64 };
enum {
  FF_QSAY_BEGIN1 = 0, FF_QSAY_BEGIN2, FF_QSAY_BEGIN3, FF_QSAY_BEGIN4, FF_QSAY_BEGIN5, FF_QSAY_BEGIN_YES, FF_QSAY_BEGIN_NO,
  FF_QSAY_END_COMPLETE1, FF_QSAY_END_COMPLETE2, FF_QSAY_END_COMPLETE3, FF_QSAY_END_FAILURE1, FF_QSAY_END_FAILURE2,
  FF_QSAY_END_FAILURE3, FF_QSAY_MAX = 32
};

typedef struct { i32 sex, type, job_or_item; u32 item; i32 count; } FfQuestItem;
typedef struct {
  u32 id;
  CString symbol, title, end_character;
  i32 prev_type;
  u16 prev[6], exclusive[6];
  u32 job_count;
  u64 jobs;
  i32 level_min, level_max, party, party_comp, party_num, party_leader, sex, skill, skill_level, pk_value, disguise, pet_exp, pet_level, tutorial_state;
  u32 begin_items_first, begin_items_count, begin_not_first, begin_not_count;
  u32 add_item[4];
  i32 add_item_num[4], add_gold, set_disguise;
  i32 limit_time;
  u32 patrol_world;
  i32 patrol[4];
  u32 kill_npc[2];
  i32 kill_num[2];
  i32 end_skill, end_skill_level, end_gold, end_level_min, end_level_max, end_exp_min, end_exp_max, end_pet_exp,
      end_pet_level, end_disguise, end_state, complete_oper;
  u16 complete[6];
  i32 end_party, end_party_comp, end_party_num, end_party_leader;
  u32 end_one_first, end_one_count, end_items_first, end_items_count, rewards_first, rewards_count;
  i32 gold_min, gold_max, exp_min, exp_max, skill_point, pk_min, pk_max, teleport_world;
  u32 remove_item[8];
  i32 remove_num[8], remove_gold;
  u16 remove_quest[12];
  i32 repeat, hide, head;
  u32 states;
  CString dialog[FF_QSAY_MAX];
  CString desc[15];
} FfQuestProp;
typedef struct { CString character; u32 first, count; } FfQuestSource;
typedef struct { CString new_quest, current_quest, empty_new, empty_current, no_space; } FfQuestText;
// QUESTITEM (Project.cpp L2272-2286, L2402-2415): a mover's quest drop while the quest is in one state
typedef struct { u16 quest; i8 state; u32 mover, item, probability; i32 number; } FfQuestDrop;

#include "private/quests.inc"

// QUEST (_Common/ProjectCmn.h): one quest in progress
typedef struct { u16 id; i8 state; b32 patrol; u16 time; i16 kills[2]; } FfQuest;

// what the quest rules read from and do to the character; the runtime fills it
typedef struct {
  void *ctx;
  i32 (*level)(void *ctx);
  i32 (*job)(void *ctx);
  i32 (*sex)(void *ctx);
  i64 (*gold)(void *ctx);
  i32 (*exp_percent)(void *ctx);
  i32 (*item_count)(void *ctx, u32 item);
  i32 (*skill_level)(void *ctx, u32 skill);
  i32 (*empty_slots)(void *ctx);
  b32 (*create_item)(void *ctx, u32 item, i32 count);
  void (*remove_item)(void *ctx, u32 item, i32 count);
  b32 (*add_gold)(void *ctx, i32 amount);
  void (*add_exp)(void *ctx, i64 amount);
  void (*add_skill_points)(void *ctx, i32 amount);
  u32 (*random)(void *ctx, u32 bound);
  void (*event)(void *ctx, CString kind, u32 quest, i32 a, i32 b);
  i32 (*tutorial_state)(void *ctx); // CMover::GetTutorialState; a host without one is at state 0
  i32 (*party)(void *ctx, b32 *leader); // the party's size with its away members, 0 for none; a host without one is solo
} FfQuestHost;

typedef struct {
  FfQuest quests[FF_MAX_QUEST];
  u16 completed[FF_MAX_COMPLETE_QUEST];
  u32 quest_count, completed_count;
  FfQuestHost host;
} FfQuests;

static const FfQuestProp *ff_quest_prop(u32 id) {
  i32 lo = 0, hi = FF_QUEST_PROP_COUNT - 1;
  while (lo <= hi) {
    i32 mid = (lo + hi) / 2;
    if (ff_quest_props[mid].id == id) return &ff_quest_props[mid];
    if (ff_quest_props[mid].id < id) lo = mid + 1;
    else hi = mid - 1;
  }
  return NULL;
}

static u32 ff_quest_id(CString symbol) {
  for (u32 i = 0; symbol && i < FF_QUEST_PROP_COUNT; ++i)
    if (cstr_equal(ff_quest_props[i].symbol, symbol)) return ff_quest_props[i].id;
  return 0;
}

static b32 ff_quest_str_ieq(CString a, CString b) {
  if (!a || !b) return false;
  for (; *a && *b; ++a, ++b) {
    char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a, y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
    if (x != y) return false;
  }
  return *a == *b;
}

// prj.GetCharacter(key)->m_awSrcQuest
static const FfQuestSource *ff_quest_sources_of(CString character) {
  for (u32 i = 0; i < FF_QUEST_SOURCE_COUNT; ++i)
    if (ff_quest_str_ieq(ff_quest_sources[i].character, character)) return &ff_quest_sources[i];
  return NULL;
}

static void ff_quests_init(FfQuests *q, FfQuestHost host) { *q = (FfQuests){.host = host}; }

// CMover::FindQuest / GetQuest
static FfQuest *ff_quest_get(FfQuests *q, u32 id) {
  for (u32 i = 0; i < q->quest_count; ++i)
    if (q->quests[i].id == id) return &q->quests[i];
  return NULL;
}

// CMover::IsCompleteQuest
static b32 ff_quest_complete(const FfQuests *q, u32 id) {
  for (u32 i = 0; i < q->completed_count; ++i)
    if (q->completed[i] == id) return true;
  return false;
}

// CMover::RemoveQuest (MoverParam.cpp L3428): drops the quest from both arrays
static void ff_quest_remove(FfQuests *q, u32 id) {
  for (u32 i = 0; i < q->quest_count; ++i)
    if (q->quests[i].id == id) {
      for (; i + 1 < q->quest_count; ++i) q->quests[i] = q->quests[i + 1];
      --q->quest_count;
      break;
    }
  for (u32 i = 0; i < q->completed_count; ++i)
    if (q->completed[i] == id) {
      for (; i + 1 < q->completed_count; ++i) q->completed[i] = q->completed[i + 1];
      --q->completed_count;
      break;
    }
}

// whether ff_quest_set can take this state: the running list and the completed list have room
static b32 ff_quest_can_set(const FfQuests *q, u32 id, i32 state) {
  if (ff_quest_complete(q, id) && !ff_quest_get((FfQuests *)q, id)) return false;
  const FfQuestProp *p = ff_quest_prop(id);
  if (!ff_quest_get((FfQuests *)q, id)) return q->quest_count < FF_MAX_QUEST && q->completed_count < FF_MAX_COMPLETE_QUEST;
  return state != FF_QS_END || !p || p->repeat || q->completed_count < FF_MAX_COMPLETE_QUEST;
}

// CMover::SetQuest + __SetQuest (MoverParam.cpp L3475-3578)
static b32 ff_quest_set(FfQuests *q, u32 id, i32 state) {
  FfQuest *quest = ff_quest_get(q, id);
  if (!quest && ff_quest_complete(q, id)) return false;
  const FfQuestProp *p = ff_quest_prop(id);
  if (!quest) {
    if (q->quest_count >= FF_MAX_QUEST || q->completed_count >= FF_MAX_COMPLETE_QUEST) return false;
    quest = &q->quests[q->quest_count++];
    *quest = (FfQuest){.id = (u16)id, .state = (i8)state, .time = (u16)(p ? p->limit_time : 0)};
    return true;
  }
  if (state == FF_QS_END) {
    if (q->completed_count >= FF_MAX_COMPLETE_QUEST) return false;
    for (u32 i = 0; i < q->quest_count; ++i)
      if (q->quests[i].id == id) {
        for (; i + 1 < q->quest_count; ++i) q->quests[i] = q->quests[i + 1];
        --q->quest_count;
        break;
      }
    if (p && !p->repeat) q->completed[q->completed_count++] = (u16)id;
    return true;
  }
  *quest = (FfQuest){.id = (u16)id, .state = (i8)state};
  return true;
}

// the sex/type/job-or-item gate shared by every QuestPropItem check
static b32 ff_quest_item_applies(const FfQuestHost *h, const FfQuestItem *it, b32 *skip) {
  *skip = false;
  if (it->sex != -1 && it->sex != h->sex(h->ctx)) return false;
  if (it->type == 0 && it->job_or_item != -1 && it->job_or_item != h->job(h->ctx)) *skip = true;
  if (it->type == 1 && it->job_or_item != -1 && !h->item_count(h->ctx, (u32)it->job_or_item)) *skip = true;
  return it->type == 0 || it->type == 1;
}

// the collected-item loops of both conditions: true when every listed item holds (cmp: >= or <)
static b32 ff_quest_items_hold(const FfQuestHost *h, u32 first, u32 count, b32 less) {
  for (u32 i = 0; i < count && i < FF_MAX_QUESTCONDITEM; ++i) {
    const FfQuestItem *it = &ff_quest_items[first + i];
    b32 skip;
    if (!ff_quest_item_applies(h, it, &skip)) return false;
    if (skip || !it->item) continue;
    i32 n = h->item_count(h->ctx, it->item);
    if (less ? n >= it->count : n < it->count) return false;
  }
  return true;
}

// the party conditions of __IsBeginQuestCondition (Mover.cpp L9741-9784) and __IsEndQuestCondition (L9433-9478): 1 needs
// no party, 2 a party whose size compares to num by comp (0 equal, 1 at least, -1 at most; num 0 any size). The world's
// begin check never sets bLeader, so a begin leader of -1 or 0 passes and any other fails; an end leader is 0 for
// anyone, else bLeader + 1
static b32 ff_quest_party_ok(const FfQuestHost *h, i32 cond, i32 comp, i32 num, i32 leader, b32 end) {
  if (cond == 0) return true;
  b32 is_leader = false;
  i32 size = h->party ? h->party(h->ctx, &is_leader) : 0;
  if (cond == 1) return size == 0;
  if (cond != 2 || !size) return false;
  if (end ? leader != 0 && leader - 1 != (i32)is_leader : leader != -1 && leader != 0) return false;
  if (!num) return true;
  return comp == 0 ? size == num : comp == 1 ? size >= num : comp == -1 && size <= num;
}

// the rest of a begin check reads a character with no guild, no pet, no disguise, PK value 0 and no campus points

// __IsBeginQuestCondition (Mover.cpp L9658-10036) and, with next_level, __IsNextLevelQuest (L10039-10402): the same
// checks without the inventory-space one, and a level below the minimum by at most five
static b32 ff_quest_begin_check(FfQuests *q, u32 id, b32 next_level) {
  const FfQuestProp *p = ff_quest_prop(id);
  const FfQuestHost *h = &q->host;
  if (!p || ff_quest_get(q, id) || ff_quest_complete(q, id)) return false;
  if (!next_level) {
    i32 slots = 0;
    for (u32 j = 0; j < 4; ++j) slots += p->add_item[j] != 0;
    if (h->empty_slots(h->ctx) < slots) return false;
  }
  for (u32 i = 0; i < 6; ++i) {
    if (!p->prev[i]) continue;
    b32 running = ff_quest_get(q, p->prev[i]) != NULL, done = ff_quest_complete(q, p->prev[i]);
    if (p->prev_type == 0 && !(running || done)) return false;
    if (p->prev_type == 1 && !(!running && done)) return false;
    if (p->prev_type == 2 && !(running && !done)) return false;
    if (p->prev_type > 2) return false;
  }
  // the exclusive check reads IsCompleteQuest(m_anBeginCondPreviousQuest[i]), as the source does (L9725)
  for (u32 i = 0; i < 6; ++i)
    if (p->exclusive[i] && (ff_quest_get(q, p->exclusive[i]) || ff_quest_complete(q, p->prev[i]))) return false;
  i32 job = h->job(h->ctx), level = h->level(h->ctx);
  if (p->job_count && !(job >= 0 && job < 64 && (p->jobs >> job) & 1)) return false;
  if (next_level ? !(level < p->level_min && level + 5 >= p->level_min)
                 : p->level_min && !(level >= p->level_min && level <= p->level_max)) return false;
  if (!ff_quest_party_ok(h, p->party, p->party_comp, p->party_num, p->party_leader, false)) return false;
  if (p->sex != -1 && p->sex != h->sex(h->ctx)) return false;
  if (p->skill && !(h->skill_level(h->ctx, (u32)p->skill) >= p->skill_level)) return false;
  if (p->pk_value > 0) return false;
  if (!ff_quest_items_hold(h, p->begin_not_first, p->begin_not_count, true)) return false;
  if (p->disguise != 0 && p->disguise != -1) return false;
  if (p->pet_exp != 0 || p->pet_level != -1) return false;
  // Mover.cpp L9970-9974
  if (p->tutorial_state != -1 && (h->tutorial_state ? h->tutorial_state(h->ctx) : 0) < p->tutorial_state) return false;
  return ff_quest_items_hold(h, p->begin_items_first, p->begin_items_count, false);
}

static b32 ff_quest_begin_condition(FfQuests *q, u32 id) { return ff_quest_begin_check(q, id, false); }
static b32 ff_quest_next_level(FfQuests *q, u32 id) { return ff_quest_begin_check(q, id, true); }

// __IsEndQuestCondition (Mover.cpp L9274-9649)
static b32 ff_quest_end_condition(FfQuests *q, u32 id) {
  const FfQuestProp *p = ff_quest_prop(id);
  const FfQuestHost *h = &q->host;
  FfQuest *quest = ff_quest_get(q, id);
  if (!p || !quest || quest->state == FF_QS_END) return false;
  if (p->limit_time && !quest->time) return false;
  if (p->patrol_world && !quest->patrol) return false;
  for (u32 i = 0; i < 2; ++i)
    if (p->kill_npc[i] && quest->kills[i] < p->kill_num[i]) return false;
  if (p->end_skill && !(h->skill_level(h->ctx, (u32)p->end_skill) >= p->end_skill_level)) return false;
  if (p->end_gold && h->gold(h->ctx) < p->end_gold) return false;
  i32 level = h->level(h->ctx), pct = h->exp_percent(h->ctx);
  if (p->end_level_min && !(level >= p->end_level_min && level <= p->end_level_max)) return false;
  if (p->end_exp_min && !(pct >= p->end_exp_min && pct <= p->end_exp_max)) return false;
  if (p->end_pet_exp != 0 || p->end_pet_level != -1) return false;
  if (p->end_disguise != 0 && p->end_disguise != -1) return false;
  if (p->end_state == 0) {
    i32 last = FF_QS_BEGIN + 1;
    while (last < FF_QS_END && (p->states >> last) & 1) ++last;
    if (last - 1 != quest->state) return false;
  } else if (p->end_state != quest->state) return false;
  if (p->complete_oper == 1) {
    b32 any = false;
    for (u32 i = 0; i < 6; ++i) any |= ff_quest_complete(q, p->complete[i]);
    if (!any) return false;
  } else if (p->complete_oper == 2) {
    for (u32 i = 0; i < 6; ++i)
      if (p->complete[i] && !ff_quest_complete(q, p->complete[i])) return false;
  } else if (p->complete_oper != 0) return false;
  if (!ff_quest_party_ok(h, p->end_party, p->end_party_comp, p->end_party_num, p->end_party_leader, true)) return false;
  // SetEndCondOneItem (L9535-9590): any qualifying row with enough items satisfies the group; a row of the wrong sex,
  // job or holder item counts as skipped, and the group also holds when every row was skipped
  if (p->end_one_count) {
    b32 one = false;
    u32 skipped = 0, n = MIN(p->end_one_count, (u32)FF_MAX_QUESTCONDITEM);
    for (u32 i = 0; i < n && !one; ++i) {
      const FfQuestItem *it = &ff_quest_items[p->end_one_first + i];
      b32 skip;
      if (!ff_quest_item_applies(h, it, &skip) || skip) {
        skipped += skip;
        continue;
      }
      one = h->item_count(h->ctx, it->item) >= it->count;
    }
    if (!one && skipped != n) return false;
  }
  return ff_quest_items_hold(h, p->end_items_first, p->end_items_count, false);
}

// __SetQuest (ScriptHelper.cpp L910): state 0
static b32 ff_quest_begin(FfQuests *q, u32 id) {
  if (!ff_quest_set(q, id, FF_QS_BEGIN)) return false;
  if (q->host.event) q->host.event(q->host.ctx, "quest_begin", id, 0, 0);
  return true;
}

// __SetQuestState (ScriptHelper.cpp L886)
static b32 ff_quest_set_state(FfQuests *q, u32 id, i32 state) {
  if (!ff_quest_set(q, id, state)) return false;
  if (q->host.event) q->host.event(q->host.ctx, state == FF_QS_END ? "quest_complete" : "quest_state", id, state, 0);
  return true;
}

// __RunQuest (ScriptHelper.cpp L211): begin items and Penya, then the quest itself. False when any part cannot
// happen; the caller then keeps none of it
static b32 ff_quest_run(FfQuests *q, u32 id) {
  const FfQuestProp *p = ff_quest_prop(id);
  const FfQuestHost *h = &q->host;
  if (!p || !ff_quest_can_set(q, id, FF_QS_BEGIN)) return false;
  for (u32 i = 0; i < 4; ++i)
    if (p->add_item[i] && !h->create_item(h->ctx, p->add_item[i], p->add_item_num[i])) return false;
  if (p->add_gold && !h->add_gold(h->ctx, p->add_gold)) return false;
  return ff_quest_begin(q, id);
}

// __RemoveQuest (ScriptHelper.cpp L160)
static void ff_quest_cancel(FfQuests *q, u32 id) {
  if (!ff_quest_prop(id)) return;
  ff_quest_remove(q, id);
  if (q->host.event) q->host.event(q->host.ctx, "quest_remove", id, 0, 0);
}

// a reward or slot count for one QuestPropItem row, gated like the condition loops (ScriptHelper.cpp L253-286)
static b32 ff_quest_reward_applies(const FfQuestHost *h, const FfQuestItem *it) {
  if (it->sex != -1 && it->sex != h->sex(h->ctx)) return false;
  if (it->type == 0) return it->job_or_item == -1 || it->job_or_item == h->job(h->ctx);
  if (it->type == 1) return it->job_or_item == -1 || h->item_count(h->ctx, (u32)it->job_or_item);
  return false;
}

// __EndQuest (ScriptHelper.cpp L243-466): rewards, removals, then QS_END. pack_max maps an item to dwPackMax.
static b32 ff_quest_end(FfQuests *q, u32 id, b32 check, u32 (*pack_max)(u32 item)) {
  const FfQuestProp *p = ff_quest_prop(id);
  const FfQuestHost *h = &q->host;
  if (!p || !ff_quest_can_set(q, id, FF_QS_END)) return false;
  if (check && !ff_quest_end_condition(q, id)) return false;
  i32 slots = 0;
  for (u32 i = 0; i < p->rewards_count; ++i) {
    const FfQuestItem *it = &ff_quest_items[p->rewards_first + i];
    if (!it->item || !ff_quest_reward_applies(h, it)) continue;
    i32 pack = (i32)MAX(1u, pack_max(it->item));
    slots += it->count / pack + (it->count % pack != 0);
  }
  if (slots > h->empty_slots(h->ctx)) {
    if (h->event) h->event(h->ctx, "quest_no_space", id, slots, 0);
    return false;
  }
  for (u32 i = 0; i < p->rewards_count; ++i) {
    const FfQuestItem *it = &ff_quest_items[p->rewards_first + i];
    if (it->item && ff_quest_reward_applies(h, it) && !h->create_item(h->ctx, it->item, it->count)) return false;
  }
  if (p->gold_min && !h->add_gold(h->ctx, p->gold_min + (i32)h->random(h->ctx, (u32)(p->gold_max - p->gold_min + 1))))
    return false;
  if (p->exp_min) h->add_exp(h->ctx, p->exp_min + (i64)h->random(h->ctx, (u32)(p->exp_max - p->exp_min + 1)));
  if (p->skill_point) h->add_skill_points(h->ctx, p->skill_point);
  for (u32 i = 0; i < 8; ++i) {
    if (!p->remove_item[i]) continue;
    i32 n = p->remove_num[i];
    for (; n > 0x7fff; n -= 0x7fff) h->remove_item(h->ctx, p->remove_item[i], 0x7fff);
    h->remove_item(h->ctx, p->remove_item[i], n);
  }
  if (p->remove_gold && !h->add_gold(h->ctx, -(i32)MIN((i64)p->remove_gold, h->gold(h->ctx)))) return false;
  for (u32 i = 0; i < 12; ++i)
    if (p->remove_quest[i]) ff_quest_cancel(q, p->remove_quest[i]);
  return ff_quest_set_state(q, id, FF_QS_END);
}

// __QuestSort (ScriptHelper.cpp L971-1004): higher begin level first, then higher id
static void ff_quest_sort(u16 *ids, i32 n) {
  for (i32 i = 0; i < n; ++i)
    for (i32 j = i + 1; j < n; ++j) {
      const FfQuestProp *a = ff_quest_prop(ids[i]), *b = ff_quest_prop(ids[j]);
      b32 swap = a->level_min < b->level_min ||
                 (a->level_min == b->level_min && (a->level_max < b->level_max ||
                                                   (a->level_max == b->level_max && ids[i] < ids[j])));
      if (swap) {
        u16 t = ids[i];
        ids[i] = ids[j], ids[j] = t;
      }
    }
}

enum { FF_QUEST_LIST_NEW, FF_QUEST_LIST_NEXT, FF_QUEST_LIST_END, FF_QUEST_LIST_CURRENT, FF_QUEST_LISTS, FF_QUEST_LIST_MAX = 32 };
typedef struct { u16 ids[FF_QUEST_LISTS][FF_QUEST_LIST_MAX]; i32 count[FF_QUEST_LISTS]; } FfQuestLists;

// the m_awSrcQuest walk of __QuestEnd / __QuestBeginYes (ScriptHelper.cpp L547-576, L788-825)
static void ff_quest_lists(FfQuests *q, CString character, b32 current_needs_running, FfQuestLists *out) {
  *out = (FfQuestLists){0};
  const FfQuestSource *src = ff_quest_sources_of(character);
  for (u32 i = 0; src && i < src->count; ++i) {
    u16 id = ff_quest_source_ids[src->first + i];
    FfQuest *quest = ff_quest_get(q, id);
    i32 list = -1;
    if (!quest && !ff_quest_complete(q, id))
      list = ff_quest_begin_condition(q, id) ? FF_QUEST_LIST_NEW : ff_quest_next_level(q, id) ? FF_QUEST_LIST_NEXT : -1;
    else if (quest && !ff_quest_complete(q, id) && (!current_needs_running || quest->state != FF_QS_END))
      list = ff_quest_end_condition(q, id) ? FF_QUEST_LIST_END : FF_QUEST_LIST_CURRENT;
    if (list >= 0 && out->count[list] < FF_QUEST_LIST_MAX) out->ids[list][out->count[list]++] = id;
  }
  for (i32 l = 0; l < FF_QUEST_LISTS; ++l) ff_quest_sort(out->ids[l], out->count[l]);
}

// one quest drop row of CMover::DropItem (Mover.cpp L7408-7448) for the drop owner while its quest is in that state:
// xRandom(3000000000) <= probability, then xRandom(dwNumber) + 1 of the item; 0 when the roll fails
static i32 ff_quest_roll_count(const FfQuestHost *h, const FfQuestDrop *d) {
  if (h->random(h->ctx, 3000000000u) > d->probability) return 0;
  return (i32)h->random(h->ctx, (u32)MAX(1, d->number)) + 1;
}

// the rolled quest item to one holder (Mover.cpp L7449-7525): no room raises quest_item_no_space
static void ff_quest_give_drop(const FfQuestHost *h, const FfQuestDrop *d, i32 n) {
  if (h->create_item(h->ctx, d->item, n)) {
    if (h->event) h->event(h->ctx, "quest_item", d->quest, (i32)d->item, n);
  } else if (h->event) h->event(h->ctx, "quest_item_no_space", d->quest, (i32)d->item, n);
}

// the solo quest drops of CMover::DropItem for the drop owner
static void ff_quest_roll_drop(const FfQuestHost *h, const FfQuestDrop *d) {
  i32 n = ff_quest_roll_count(h, d);
  if (n) ff_quest_give_drop(h, d, n);
}

static void ff_quests_on_kill_items(FfQuests *q, u32 mover) {
  for (u32 i = 0; i < FF_QUEST_DROP_COUNT; ++i) {
    const FfQuestDrop *d = &ff_quest_drops[i];
    FfQuest *quest = d->mover == mover ? ff_quest_get(q, d->quest) : NULL;
    if (quest && quest->state == d->state) ff_quest_roll_drop(&q->host, d);
  }
}

// the kill counter of CMover::DoDie (Mover.cpp L5283-5330) for the final hitter; a party quest (m_nBeginCondParty 2)
// counts for the killer's party instead (ff_town_die)
static b32 ff_quest_counts_kill(const FfQuestProp *p, u32 mover, u32 slot, i32 count) {
  return p && p->party != 2 && p->kill_npc[slot] == mover && count < p->kill_num[slot];
}

static void ff_quests_on_kill(FfQuests *q, u32 mover) {
  for (u32 i = 0; i < q->quest_count; ++i) {
    FfQuest *quest = &q->quests[i];
    const FfQuestProp *p = ff_quest_prop(quest->id);
    if (!p) continue;
    for (u32 j = 0; j < 2; ++j) {
      if (!ff_quest_counts_kill(p, mover, j, quest->kills[j])) continue;
      ++quest->kills[j];
      if (q->host.event) q->host.event(q->host.ctx, "quest_kill", quest->id, (i32)j, quest->kills[j]);
    }
  }
}

// the patrol check of CMover::ProcessQuest (Mover.cpp L1043-1061): CRect::PtInRect on the truncated position
static b32 ff_quest_at_patrol(const FfQuestProp *p, u32 world, i32 x, i32 z) {
  return p && p->patrol_world && p->patrol_world == world && x >= p->patrol[0] && x < p->patrol[2] && z >= p->patrol[1] && z < p->patrol[3];
}

static void ff_quests_on_move(FfQuests *q, u32 world, f32 fx, f32 fz) {
  i32 x = (i32)fx, z = (i32)fz;
  for (u32 i = 0; i < q->quest_count; ++i) {
    FfQuest *quest = &q->quests[i];
    const FfQuestProp *p = ff_quest_prop(quest->id);
    if (!quest->patrol && ff_quest_at_patrol(p, world, x, z)) {
      quest->patrol = true;
      if (q->host.event) q->host.event(q->host.ctx, "quest_patrol", quest->id, 0, 0);
    }
  }
}

#endif
