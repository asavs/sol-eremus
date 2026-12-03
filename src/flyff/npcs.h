#ifndef FLYFF_NPCS_H
#define FLYFF_NPCS_H

// Flaris town NPCs: CWndWorld::ShowMoverMenu, CWndMenu, CWndDialog (APP_DIALOG_EX) and the
// WorldDialog scripts, translated from NukeZero/Flyff-v15 937ca24f. The script half stands in for the
// world server: ff_npc_run is CNpcProperty::RunDialog (NpcProperty.cpp L67-96, called from DPSrvr.cpp L933) and
// each dialog op (Say, AddKey, RemoveKey, Exit) is the RunScriptFunc that CDPClient::OnRunScriptFunc
// (Neuz/DPClient.cpp L14202) applies; Speak travels as chat instead (NpcScriptHelper.cpp L2902-2908).

#include "models.h"
#include "world.h"
#include "items.h"
#include "quests.h"

#include "npc_data.h"

enum { FF_NPC_PAGES = 8, FF_NPC_PAGE_TEXT = 1200, FF_NPC_KEYS = 32, FF_NPC_MENU_MAX = 32, FF_NPC_Z = 600 };

typedef struct { CString word, key; FfAppletRect rect; u32 quest; } FfNpcKey;
enum { FF_NPC_ANSWERS = 6, FF_NPC_QLIST_NEW = 0, FF_NPC_QLIST_CURRENT = 1 };
typedef struct { u16 id; b32 next_level, complete; FfAppletRect rect; } FfNpcQuestRow;

typedef struct {
  i32 menu_npc, menu_items[FF_NPC_MENU_MAX], menu_count, menu_hover;
  FfAppletRect menu_rect;
  i32 dialog_npc, page, page_count, key_count, key_selected, key_hover, laid_out;
  char pages[FF_NPC_PAGES][FF_NPC_PAGE_TEXT];
  FfNpcKey keys[FF_NPC_KEYS];
  b32 say;
  CString group;
  f32 x, y, drag_x, drag_y, timer;
  b32 placed, dragging;
  i32 open_window;
  u32 item_command;
  i32 item_npc;
  u32 buff_request;
  // the quest half: the character's quests, the dwParam2 of the running script, answer buttons and the two quest lists
  FfQuests *quests;
  FfTownAsks *asks;
  u32 quest;
  u32 waiting_op, waiting_quest; // the quest request the dialog waits on: its lines follow the server's answer
  i32 waiting_depth;
  FfNpcKey answers[FF_NPC_ANSWERS];
  i32 answer_count, answer_hover;
  FfNpcQuestRow rows[2][FF_QUEST_LIST_MAX];
  i32 row_count[2], list, empty_list, row_hover;
  FfQuestLists lists;
  // what the last dialog said and the last popup menu listed, for the parity runner
  i32 parity_npc, parity_say[FF_NPC_KEYS], parity_says, parity_speak[FF_NPC_KEYS], parity_speaks;
  CString parity_keys[FF_NPC_KEYS];
  i32 parity_shown, parity_menu, parity_menu_items[FF_NPC_MENU_MAX];
} FfNpcs;

static void ff_npcs_init(FfNpcs *n) {
  *n = (FfNpcs){.menu_npc = -1, .dialog_npc = -1, .key_selected = -1, .key_hover = -1, .menu_hover = -1,
                .parity_npc = -1, .parity_menu = -1, .list = -1, .empty_list = -1, .answer_hover = -1, .row_hover = -1};
}

static b32 ff_npc_streq(CString a, CString b) {
  if (!a || !b) return a == b;
  while (*a && *a == *b) ++a, ++b;
  return *a == *b;
}

// several NPCs share one model, so the placement is matched by position as well as typed index
static const FfModelInstance *ff_npc_instance(const FlyffWorldState *world, const FfNpc *npc) {
  for (u32 s = 0; s < ARRAY_SIZE(world->slots); s++) {
    const FlyffTileSlot *slot = &world->slots[s];
    if (!slot->tile || !slot->objects) continue;
    for (u32 j = 0; j < slot->spawned; j++) {
      const FlyffPlacement *p = &slot->tile->placements[j];
      if (p->type_id == npc->type_id && p->index == npc->index &&
          v3_distancesq(p->transform.position, npc->position) < 1e-4f)
        return slot->objects[j].count ? &slot->objects[j] : NULL;
    }
  }
  return NULL;
}

static i32 ff_npc_pick(const FlyffWorldState *world, EcsWorld *ecs, RendererState *renderer, v3 origin, v3 dir,
                       f32 *limit) {
  i32 hit = -1;
  for (i32 i = 0; i < FF_NPC_COUNT; ++i) {
    const FfModelInstance *model = ff_npc_instance(world, &ff_npcs[i]);
    if (!model) continue;
    f32 t = ff_interact_model(ecs, renderer, model, origin, dir, *limit);
    if (t < *limit) *limit = t, hit = i;
  }
  return hit;
}

// CWndWorld::GetBoundRect: the screen rectangle of the mover's world bounds
static FfAppletRect ff_npc_screen_bounds(EcsWorld *ecs, RendererState *renderer, const FfModelInstance *model,
                                         const Camera *camera, f32 w, f32 h) {
  f32 x0 = w, y0 = h, x1 = 0, y1 = 0;
  Camera view = *camera;
  for (u32 j = 0; model && j < model->count; j++) {
    const EcsModelInstance *draw = ecs_component_get(ecs, model->draws[j].entity, EcsModelInstance);
    const RendererModelInstance *inst = draw ? renderer_model_instance(renderer, draw->instance) : NULL;
    if (!inst) continue;
    aabb b = inst->world_bounds;
    for (i32 c = 0; c < 8; ++c) {
      vec3 p = {c & 1 ? b.max.x : b.min.x, c & 2 ? b.max.y : b.min.y, c & 4 ? b.max.z : b.min.z};
      f32 sp[2];
      camera_project_to_screen(view.view_proj, p, w, h, sp);
      x0 = m_minf(x0, sp[0]), y0 = m_minf(y0, sp[1]), x1 = m_maxf(x1, sp[0]), y1 = m_maxf(y1, sp[1]);
    }
  }
  return x1 < x0 ? (FfAppletRect){(i32)(w / 2), (i32)(h / 2), 0, 0} : (FfAppletRect){(i32)x0, (i32)y0, (i32)(x1 - x0), (i32)(y1 - y0)};
}

// ---------- server half: CNpcProperty::RunDialog and the NpcScriptHelper bodies ----------

static i32 ff_npc_key_index(CString key) {
  for (u32 i = 0; i < ARRAY_SIZE(ff_npc_keys); ++i)
    if (ff_npc_keys[i] < FF_NPC_LINE_COUNT && ff_npc_streq(ff_npc_lines[ff_npc_keys[i]], key)) return (i32)ff_npc_keys[i];
  return -1;
}

static const FfNpcFn *ff_npc_find(i32 script, CString key) {
  i32 index = ff_npc_key_index(key);
  if (script < 0 || index < 0) return NULL;
  const FfNpcScript *sc = &ff_npc_scripts[script];
  for (u32 i = 0; i < sc->fn_count; ++i)
    if (ff_npc_fns[sc->first_fn + i].key == (u32)index) return &ff_npc_fns[sc->first_fn + i];
  return NULL;
}

static CString ff_npc_line(i32 i) { return i >= 0 && i < FF_NPC_LINE_COUNT ? ff_npc_lines[i] : ""; }

// CWndDialog::Say (WndDialog.cpp L423-450): "  " + text with each literal \n made a line break.
// ParsingString (L452-560) shows a [word][key] pair as the bold word and hides the key.
static void ff_npc_say(FfNpcs *n, CString text) {
  if (n->page_count >= FF_NPC_PAGES) return;
  char *out = n->pages[n->page_count++];
  u32 o = 0;
  out[o++] = ' ', out[o++] = ' ';
  for (u32 i = 0; text[i] && o + 8 < FF_NPC_PAGE_TEXT; ++i) {
    if (text[i] == '\\' && text[i + 1] == 'n') { out[o++] = '\n'; out[o++] = ' '; out[o++] = ' '; ++i; continue; }
    if (text[i] == '[') {
      out[o++] = '#', out[o++] = 'b';
      while (text[i + 1] && text[i + 1] != ']' && o + 8 < FF_NPC_PAGE_TEXT) out[o++] = text[++i];
      out[o++] = '#', out[o++] = 'n', out[o++] = 'b';
      if (text[i + 1] == ']') ++i;
      if (text[i + 1] == '[')
        while (text[i + 1] && text[++i] != ']') {}
      continue;
    }
    out[o++] = text[i];
  }
  out[o] = 0;
  n->say = true;
  n->page = 0;
  n->laid_out = 0;
}

// CWndDialog::AddKeyButton (WndDialog.cpp L689-708) ignores a word that is already listed
static void ff_npc_add_key(FfNpcs *n, CString word, CString key, u32 quest) {
  for (i32 i = 0; i < n->key_count; ++i)
    if (ff_npc_streq(n->keys[i].word, word)) return;
  if (n->key_count < FF_NPC_KEYS) n->keys[n->key_count++] = (FfNpcKey){word, key, {0, 0, 0, 0}, quest};
  n->laid_out = 0;
  for (i32 i = 0; i < n->parity_shown; ++i)
    if (ff_npc_streq(n->parity_keys[i], key)) return;
  if (n->parity_shown < FF_NPC_KEYS) n->parity_keys[n->parity_shown++] = key;
}

static void ff_npc_run(FfNpcs *n, FfApplets *a, CString key, u32 quest, i32 depth);

// CWndDialog::RemoveAllKeyButton (WndDialog.cpp L710-719): the keys and both quest lists
static void ff_npc_remove_all_keys(FfNpcs *n) {
  n->key_count = 0;
  n->row_count[0] = n->row_count[1] = 0;
  n->list = -1;
  n->laid_out = 0;
}

// CWndDialog::AddAnswerButton (WndDialog.cpp L742-753)
static void ff_npc_add_answer(FfNpcs *n, CString word, CString key, u32 quest) {
  if (n->answer_count < FF_NPC_ANSWERS) n->answers[n->answer_count++] = (FfNpcKey){word, key, {0, 0, 0, 0}, quest};
}

// AddNewQuestList / AddCurrentQuestList (WndDialog.cpp L1003-1040): one key per list, then the row
static void ff_npc_add_quest_row(FfNpcs *n, i32 list, u16 id, b32 next_level, b32 complete) {
  CString caption = list == FF_NPC_QLIST_NEW ? ff_quest_text.new_quest : ff_quest_text.current_quest;
  ff_npc_add_key(n, caption, caption, 0);
  if (n->row_count[list] < FF_QUEST_LIST_MAX) n->rows[list][n->row_count[list]++] = (FfNpcQuestRow){id, next_level, complete, {0}};
}

// __SayQuest (ScriptHelper.cpp L193-209): a quest's own dialog line, skipped when empty
static void ff_npc_say_quest(FfNpcs *n, u32 quest, i32 index) {
  const FfQuestProp *p = ff_quest_prop(quest);
  if (p && p->dialog[index] && p->dialog[index][0]) ff_npc_say(n, p->dialog[index]);
}

// the list send of __QuestEnd and __QuestBeginYes (ScriptHelper.cpp L578-585, L828-836)
static b32 ff_npc_send_quest_lists(FfNpcs *n, b32 current_needs_running, FfQuestLists *l) {
  ff_quest_lists(n->quests, ff_npcs[n->dialog_npc].key, current_needs_running, l);
  for (i32 i = 0; i < l->count[FF_QUEST_LIST_NEW]; ++i) ff_npc_add_quest_row(n, FF_NPC_QLIST_NEW, l->ids[FF_QUEST_LIST_NEW][i], false, false);
  for (i32 i = 0; i < l->count[FF_QUEST_LIST_NEXT]; ++i) ff_npc_add_quest_row(n, FF_NPC_QLIST_NEW, l->ids[FF_QUEST_LIST_NEXT][i], true, false);
  for (i32 i = 0; i < l->count[FF_QUEST_LIST_END]; ++i) ff_npc_add_quest_row(n, FF_NPC_QLIST_CURRENT, l->ids[FF_QUEST_LIST_END][i], false, true);
  for (i32 i = 0; i < l->count[FF_QUEST_LIST_CURRENT]; ++i)
    ff_npc_add_quest_row(n, FF_NPC_QLIST_CURRENT, l->ids[FF_QUEST_LIST_CURRENT][i], false, false);
  return l->count[FF_QUEST_LIST_NEW] > 0;
}

// __QuestBegin (ScriptHelper.cpp L496-516, __VER 15)
static void ff_npc_quest_begin(FfNpcs *n, FfApplets *a, u32 quest, i32 depth) {
  for (i32 i = FF_QSAY_BEGIN1; i <= FF_QSAY_BEGIN5; ++i) ff_npc_say_quest(n, quest, i);
  ff_npc_add_answer(n, "__YES__", "QUEST_BEGIN_YES", quest);
  ff_npc_add_answer(n, "__NO__", "QUEST_BEGIN_NO", quest);
  ff_npc_run(n, a, "#questBegin", quest, depth + 1);
}

// __QuestEnd (ScriptHelper.cpp L518-662, __IMPROVE_QUEST_INTERFACE)
static void ff_npc_quest_end(FfNpcs *n, FfApplets *a, u32 quest, b32 butt_ok, i32 depth) {
  const FfNpc *npc = &ff_npcs[n->dialog_npc];
  FfQuests *q = n->quests;
  ff_npc_remove_all_keys(n);
  ff_npc_run(n, a, "#addKey", 0, depth + 1);
  if (!q) return;
  FfQuestLists *l = &n->lists;
  b32 new_quest = ff_npc_send_quest_lists(n, true, l);
  b32 dialog_text = true, complete_check = true;
  const FfQuestProp *p = quest ? ff_quest_prop(quest) : NULL;
  FfQuest *running = quest ? ff_quest_get(q, quest) : NULL;
  if (running && running->state != FF_QS_END && p) {
    complete_check = false;
    if (!butt_ok) {
      b32 done = ff_quest_str_ieq(p->end_character, npc->key) && ff_quest_end_condition(q, quest);
      for (i32 i = 0; i < 3; ++i) ff_npc_say_quest(n, quest, (done ? FF_QSAY_END_COMPLETE1 : FF_QSAY_END_FAILURE1) + i);
      ff_npc_add_answer(n, "__OK__", done ? "QUEST_END_COMPLETE" : "QUEST_END_FAIL", quest);
      dialog_text = false;
    }
  }
  for (u32 i = 0; complete_check && i < q->quest_count; ++i) {
    FfQuest *it = &q->quests[i];
    const FfQuestProp *ip = ff_quest_prop(it->id);
    if (!ip || !ff_quest_str_ieq(ip->end_character, npc->key) || it->state == FF_QS_END || !ff_quest_end_condition(q, it->id)) continue;
    for (i32 k = 0; k < 3; ++k) ff_npc_say_quest(n, it->id, FF_QSAY_END_COMPLETE1 + k);
    ff_npc_add_answer(n, "__OK__", "QUEST_END_COMPLETE", it->id);
    dialog_text = false;
    break;
  }
  if (!dialog_text) return;
  if (new_quest && l->count[FF_QUEST_LIST_NEW] == 1 && complete_check) ff_npc_quest_begin(n, a, l->ids[FF_QUEST_LIST_NEW][0], depth);
  else ff_npc_run(n, a, new_quest ? "#yesQuest" : "#noQuest", 0, depth + 1);
}

// __QuestBeginYes (ScriptHelper.cpp L756-840): the server begins the quest; ff_npc_quest_answer says the rest
static void ff_npc_quest_begin_yes(FfNpcs *n, FfApplets *a, u32 quest, i32 depth) {
  FfQuests *q = n->quests;
  UNUSED(a);
  if (!q || n->waiting_op || !ff_quest_begin_condition(q, quest)) return;
  if (!ff_town_ask(n->asks, FF_REQ_QUEST_BEGIN, (u32)n->dialog_npc, quest, 0, 0)) return;
  n->waiting_op = FF_REQ_QUEST_BEGIN, n->waiting_quest = quest, n->waiting_depth = depth;
}

// __QuestEndComplete (ScriptHelper.cpp L848-880): the server runs __EndQuest; TID_QUEST_NOINVENTORYSPACE comes back
// as a refusal
static void ff_npc_quest_end_complete(FfNpcs *n, FfApplets *a, u32 quest, i32 depth) {
  FfQuests *q = n->quests;
  UNUSED(a);
  if (!q || n->waiting_op || !ff_quest_get(q, quest) || ff_quest_complete(q, quest) || !ff_quest_end_condition(q, quest)) return;
  if (!ff_town_ask(n->asks, FF_REQ_QUEST_END, (u32)n->dialog_npc, quest, 0, 0)) return;
  n->waiting_op = FF_REQ_QUEST_END, n->waiting_quest = quest, n->waiting_depth = depth;
}

// the server's answer to the quest request the dialog sent: once the quest log shows the quest begun or completed the
// dialog says what __QuestBeginYes or __QuestEndComplete says next; a refusal says nothing more (its text is the HUD's)
static void ff_npc_quest_answer(FfNpcs *n, FfApplets *a, u32 refused_op) {
  FfQuests *q = n->quests;
  if (!n->waiting_op || !q) return;
  u32 quest = n->waiting_quest, op = n->waiting_op;
  i32 depth = n->waiting_depth;
  b32 accepted = op == FF_REQ_QUEST_BEGIN ? ff_quest_get(q, quest) != NULL : ff_quest_complete(q, quest);
  if (!accepted && refused_op != op) return;
  n->waiting_op = 0;
  if (!accepted || n->dialog_npc < 0) return;
  if (op == FF_REQ_QUEST_BEGIN) {
    ff_npc_say_quest(n, quest, FF_QSAY_BEGIN_YES);
    ff_npc_remove_all_keys(n);
    ff_npc_run(n, a, "#addKey", 0, depth + 1);
    ff_npc_send_quest_lists(n, false, &n->lists);
    ff_npc_run(n, a, "#questBeginYes", quest, depth + 1);
    return;
  }
  ff_npc_run(n, a, "#questEndComplete", quest, depth + 1);
  ff_npc_quest_end(n, a, quest, true, depth);
}

// RunPredefineKey (ScriptHelper.cpp L56-96): true when the key was one of the quest keys
static b32 ff_npc_predefined(FfNpcs *n, FfApplets *a, CString key, u32 quest, i32 depth) {
  if (ff_npc_streq(key, "QUEST_END")) ff_npc_quest_end(n, a, quest, false, depth);
  else if (ff_npc_streq(key, "QUEST_BEGIN")) ff_npc_quest_begin(n, a, quest, depth);
  else if (ff_npc_streq(key, "QUEST_BEGIN_YES")) ff_npc_quest_begin_yes(n, a, quest, depth);
  else if (ff_npc_streq(key, "QUEST_BEGIN_NO")) {
    ff_npc_say_quest(n, quest, FF_QSAY_BEGIN_NO);
    ff_npc_run(n, a, "#questBeginNo", quest, depth + 1);
  } else if (ff_npc_streq(key, "QUEST_END_COMPLETE")) ff_npc_quest_end_complete(n, a, quest, depth);
  else if (ff_npc_streq(key, "QUEST_END_FAIL")) ff_npc_quest_end(n, a, quest, true, depth);
  else return false;
  return true;
}

static void ff_npc_run(FfNpcs *n, FfApplets *a, CString key, u32 quest, i32 depth) {
  if (n->dialog_npc < 0 || depth > 4) return;
  const FfNpc *npc = &ff_npcs[n->dialog_npc];
  if (npc->script < 0) {
    log_info("Flaris: npc % has no translated dialog script; key % not run", fmt_cstr(npc->key), fmt_cstr(key));
    return;
  }
  if (ff_npc_predefined(n, a, key, quest, depth)) return;
  n->quest = quest;
  const FfNpcFn *fn = ff_npc_find(npc->script, key);
  CString name = ff_npc_scripts[npc->script].name;
  if (!fn) {
    log_info("Flaris: npc script % has no function for key %", fmt_cstr(name), fmt_cstr(key));
    return;
  }
  if (fn->needs) {
    log_info("Flaris: npc script %_% not run (needs %)", fmt_cstr(name), fmt_u32(fn->key), fmt_cstr(fn->needs));
    return;
  }
  log_info("Flaris: npc script %_% runs for key %", fmt_cstr(name), fmt_u32(fn->key), fmt_cstr(key));
  for (u32 i = 0; i < fn->op_count && n->dialog_npc >= 0; ++i) {
    const FfNpcOp *op = &ff_npc_ops[fn->first_op + i];
    switch (op->op) {
    case FF_NPC_SAY:
      ff_npc_say(n, ff_npc_line(op->a));
      if (n->parity_says < FF_NPC_KEYS) n->parity_say[n->parity_says++] = op->a;
      log_info("Flaris: npc say line %", fmt_i32(op->a));
      break;
    case FF_NPC_ADDKEY: {
      CString word = ff_npc_line(op->a), k = op->b >= 0 ? ff_npc_line(op->b) : word;
      // the server's AddKey drops a key the script has no function for (ScriptLib.cpp L95-112)
      if (!ff_npc_find(npc->script, k)) {
        log_info("Flaris: npc key error % %", fmt_cstr(name), fmt_cstr(k));
        break;
      }
      ff_npc_add_key(n, word, k, 0);
      break;
    }
    case FF_NPC_SPEAK: {
      // CDPClient::OnChat puts "name : text" in the chat window (DPClient.cpp)
      Allocator ta = FF_APPLET_ALLOC();
      String line = str_format(&ta, "% : %", fmt_cstr(npc->name), fmt_cstr(ff_npc_line(op->a)));
      ff_applets_line(a, line.value, 0xffffffff);
      if (n->parity_speaks < FF_NPC_KEYS) n->parity_speak[n->parity_speaks++] = op->a;
      log_info("Flaris: npc speak line %", fmt_i32(op->a));
      break;
    }
    case FF_NPC_EXIT:
      log_info("Flaris: npc dialog closed by script");
      n->dialog_npc = -1;
      break;
    case FF_NPC_LAUNCHQUEST:
      ff_npc_quest_end(n, a, 0, false, depth);
      break;
    case FF_NPC_REMOVEALLKEY:
      ff_npc_remove_all_keys(n);
      break;
    case FF_NPC_REMOVEKEY:
      for (i32 k = 0; k < n->key_count; ++k)
        if (ff_npc_streq(n->keys[k].key, ff_npc_line(op->a))) {
          for (i32 j = k; j + 1 < n->key_count; ++j) n->keys[j] = n->keys[j + 1];
          --n->key_count;
          break;
        }
      break;
    }
  }
  n->laid_out = 0;
}

// CWndDialog::BeginText + RunScript: pages and answer buttons empty and further clicks wait one second
static void ff_npc_request(FfNpcs *n, FfApplets *a, CString key, u32 quest) {
  n->page_count = n->page = 0;
  n->answer_count = 0;
  n->empty_list = -1;
  n->timer = 1.0f;
  ff_npc_run(n, a, key && key[0] ? key : "#init", quest, 0);
}

// ---------- client half ----------

static void ff_npc_command(FfNpcs *n, FfApplets *a, i32 npc, u32 id) {
  const FfNpc *def = &ff_npcs[npc];
  n->menu_npc = -1;
  if (id == FF_MMI_DIALOG) {
    // MMI_DIALOG (WndWorld.cpp L5163-5179); CWndDialog::OnInitialUpdate closes the inventory and
    // titles the group box with TID_GAME_DIALOG (WndDialog.cpp L242-312)
    ff_applets_close(a, 1003);
    n->dialog_npc = npc;
    n->key_count = 0;
    n->key_selected = -1;
    n->list = n->empty_list = -1;
    n->say = false;
    n->group = ff_npc_dialog.group;
    n->placed = false;
    n->parity_npc = npc;
    n->parity_says = n->parity_speaks = n->parity_shown = 0;
    log_info("Flaris: npc dialog open % (%)", fmt_cstr(def->key), fmt_cstr(def->script >= 0 ? ff_npc_scripts[def->script].name : "no script"));
    ff_npc_request(n, a, "", 0);
    return;
  }
  if (id == FF_MMI_BANKING || id == FF_MMI_TRADE) {
    n->item_command = id;
    n->item_npc = npc;
    log_info("Flaris: npc command % on %", fmt_cstr(id == FF_MMI_TRADE ? "trade" : "banking"), fmt_cstr(def->key));
    return;
  }
  // MMI_NPC_BUFF sends SendNPCBuff and opens nothing (WndWorld.cpp:5132); the cast is server-side (buffs.h)
  for (u32 i = 0; i < def->menu_count; ++i)
    if (ff_npc_menus[def->first_menu + i].id == id && ff_npc_streq(ff_npc_menus[def->first_menu + i].symbol, "MMI_NPC_BUFF")) {
      n->buff_request = (u32)npc + 1;
      log_info("Flaris: npc command buff on %", fmt_cstr(def->key));
      return;
    }
  log_info("Flaris: npc command % on % not run", fmt_u32(id), fmt_cstr(def->key));
}

// CWndWorld::ShowMoverMenu (WndWorld.cpp L6517-6709). Returns false when the NPC is out of the 20 m
// menu range, where the caller walks to it instead (SetDestObj) and a later click opens the menu.
static b32 ff_npc_click(FfNpcs *n, FfApplets *a, UISystem *ui, i32 npc, v3 player, b32 base_job,
                        FfAppletRect bound) {
  const FfNpc *def = &ff_npcs[npc];
  f32 d = v3_distancesq(def->position, player);
  log_info("Flaris: npc click % (%) distance %", fmt_cstr(def->key), fmt_cstr(def->name), fmt_i32((i32)m_sqrtf(d)));
  if (d >= (f32)FF_NPC_MENU_RANGE * FF_NPC_MENU_RANGE) return false;
  if (!def->character) return true;
  n->menu_npc = -1;
  n->parity_menu = -1;
  if (def->menu_count <= 1) {
    ff_npc_command(n, a, npc, def->menu_count ? ff_npc_menus[def->first_menu].id : FF_MMI_DIALOG);
    return true;
  }
  n->menu_count = 0;
  f32 large = 0;
  for (u32 i = 0; i < def->menu_count && n->menu_count < FF_NPC_MENU_MAX; ++i) {
    const FfNpcMenu *m = &ff_npc_menus[def->first_menu + i];
    // MMI_GUILDBANKING needs a guild; MMI_ARENA_ENTER needs a job past the base one
    if (m->id == FF_MMI_GUILDBANKING || (m->id == FF_MMI_ARENA_ENTER && base_job)) continue;
    n->menu_items[n->menu_count++] = (i32)(def->first_menu + i);
    large = m_maxf(large, ff_tut_width(ui, m->caption, ff_tut_strlen(m->caption), 12) + 60);
  }
  // CWndMenu::AppendMenu: rows 22 px apart, window 10 + 22 n tall, at the bound's right/top
  n->menu_rect = (FfAppletRect){bound.x + bound.w, bound.y, (i32)large, 10 + 22 * n->menu_count};
  n->menu_npc = npc;
  n->menu_hover = -1;
  n->parity_menu = n->menu_count;
  memcpy(n->parity_menu_items, n->menu_items, sizeof n->menu_items);
  Allocator ta = FF_APPLET_ALLOC();
  String ids = STR_FROM_CSTR("");
  for (i32 i = 0; i < n->menu_count; ++i) ids = str_format(&ta, "%%%", fmt_str(ids), fmt_cstr(i ? "," : ""),
                                                          fmt_u32(ff_npc_menus[n->menu_items[i]].id));
  log_info("Flaris: npc menu % at %,% size %,% items %", fmt_cstr(def->key), fmt_i32(n->menu_rect.x),
           fmt_i32(n->menu_rect.y), fmt_i32(n->menu_rect.w), fmt_i32(n->menu_rect.h), fmt_str(ids));
  return true;
}

static FfAppletRect ff_npc_menu_row(const FfNpcs *n, i32 i) {
  return (FfAppletRect){n->menu_rect.x + 3 + 2, n->menu_rect.y + 3 + 2 + 22 * i, n->menu_rect.w - 6, 20};
}

static FfAppletRect ff_npc_frame(const FfNpcs *n) {
  return (FfAppletRect){(i32)n->x, (i32)n->y, ff_npc_dialog.w, ff_npc_dialog.h};
}

static FfAppletRect ff_npc_at(const FfNpcs *n, FfNpcRect r) {
  return (FfAppletRect){(i32)n->x + r.x, (i32)n->y + r.y, r.w, r.h};
}

static b32 ff_npcs_over(const FfNpcs *n, const InputSystem *in) {
  f32 x = in->mouse_pos.x, y = in->mouse_pos.y;
  return (n->menu_npc >= 0 && ff_applet_inside(n->menu_rect, x, y)) || n->dialog_npc >= 0;
}

// Returns true when the mouse belongs to the menu or the (modal) dialog this frame.
static b32 ff_npcs_input(FfNpcs *n, FfApplets *a, const InputSystem *in, f32 w, f32 h, f32 dt) {
  f32 x = in->mouse_pos.x, y = in->mouse_pos.y;
  b32 press = in->buttons[MOUSE_LEFT].pressed_this_frame, release = in->buttons[MOUSE_LEFT].released_this_frame;
  n->timer = m_maxf(0, n->timer - dt);
  if (n->menu_npc >= 0) {
    n->menu_hover = -1;
    for (i32 i = 0; i < n->menu_count; ++i)
      if (ff_applet_inside(ff_npc_menu_row(n, i), x, y)) n->menu_hover = i;
    if (press) {
      i32 npc = n->menu_npc;
      n->menu_npc = -1;
      if (n->menu_hover >= 0) {
        ff_npc_command(n, a, npc, ff_npc_menus[n->menu_items[n->menu_hover]].id);
        return true;
      }
      log_info("Flaris: npc menu closed");
    }
    if (ff_applet_inside(n->menu_rect, x, y)) return true;
  }
  if (n->dialog_npc < 0) return false;
  if (!n->placed) {
    // centred horizontally at y = 10 (CWndDialog::OnInitialUpdate)
    n->x = m_floorf((w - (f32)ff_npc_dialog.w) / 2), n->y = 10, n->placed = true;
  }
  FfAppletRect f = ff_npc_frame(n);
  if (n->dragging) {
    if (in->buttons[MOUSE_LEFT].is_pressed) {
      n->x = m_clampf(x - n->drag_x, -(f32)f.w + 40, w - 40), n->y = m_clampf(y - n->drag_y, 0, h - 24);
      return true;
    }
    n->dragging = false;
  }
  n->key_hover = -1;
  for (i32 i = 0; i < n->key_count; ++i)
    if (ff_applet_inside(n->keys[i].rect, x, y)) n->key_hover = i;
  if (press && ff_applet_inside(f, x, y)) {
    if (ff_applet_inside(ff_applet_close_rect(f), x, y)) {
      log_info("Flaris: npc dialog closed");
      n->dialog_npc = -1;
      return true;
    }
    if (y < f.y + 22) n->dragging = true, n->drag_x = x - f.x, n->drag_y = y - f.y;
    return true;
  }
  if (release && ff_applet_inside(f, x, y)) {
    FfAppletRect enter = ff_npc_at(n, ff_npc_dialog.enter);
    if (n->page + 1 < n->page_count && ff_applet_inside(enter, x, y)) {
      ++n->page;
      n->laid_out = 0;
      log_info("Flaris: npc dialog page %/%", fmt_i32(n->page + 1), fmt_i32(n->page_count));
      return true;
    }
    if (n->timer > 0) return true;
    // CWndDialog::OnChildNotify WIDC_OK/YES/NO (WndDialog.cpp L930-940): an answer runs its key with its quest
    // CWndDialog::UpdateButtonEnable (WndDialog.cpp L808-819): answers show only on the last page
    for (i32 i = 0; i < n->answer_count && n->page + 1 >= n->page_count; ++i)
      if (ff_applet_inside(n->answers[i].rect, x, y)) {
        FfNpcKey k = n->answers[i];
        log_info("Flaris: npc answer % (%) quest %", fmt_cstr(k.word), fmt_cstr(k.key), fmt_u32(k.quest));
        ff_npc_request(n, a, k.key, k.quest);
        return true;
      }
    // WIDC_CUSTOM1 (WndDialog.cpp L944-985): a quest row runs QUEST_BEGIN or QUEST_END; next-level rows do nothing
    if (n->list >= 0)
      for (i32 i = 0; i < n->row_count[n->list]; ++i) {
        const FfNpcQuestRow *r = &n->rows[n->list][i];
        if (!ff_applet_inside(r->rect, x, y) || r->next_level) continue;
        log_info("Flaris: npc quest row %", fmt_u32(r->id));
        CString key = n->list == FF_NPC_QLIST_NEW ? "QUEST_BEGIN" : "QUEST_END";
        n->list = -1;
        n->say = false;
        ff_npc_request(n, a, key, r->id);
        return true;
      }
    // CWndDialog::OnLButtonUp (WndDialog.cpp L348-399): a quest key opens its list, any other key runs its script
    if (n->key_hover >= 0) {
      FfNpcKey k = n->keys[n->key_hover];
      n->key_selected = n->key_hover;
      n->group = k.word;
      n->say = false;
      log_info("Flaris: npc key % (%)", fmt_cstr(k.word), fmt_cstr(k.key));
      i32 list = ff_npc_streq(k.word, ff_quest_text.new_quest) ? FF_NPC_QLIST_NEW
               : ff_npc_streq(k.word, ff_quest_text.current_quest) ? FF_NPC_QLIST_CURRENT : -1;
      if (list >= 0) {
        n->page_count = n->page = 0;
        n->answer_count = 0;
        n->list = n->row_count[list] ? list : -1;
        n->empty_list = n->row_count[list] ? -1 : list;
        n->laid_out = 0;
        return true;
      }
      n->list = n->empty_list = -1;
      ff_npc_request(n, a, k.key, k.quest);
    }
  }
  return true;
}

// CWndDialog::MakeKeyButton (__IMPROVE_QUEST_INTERFACE): text width + 16, rows font height + 6
static void ff_npc_layout_keys(FfNpcs *n, UISystem *ui) {
  FfAppletRect area = ff_npc_at(n, ff_npc_dialog.keys);
  i32 x = 0, y = 0, row = 12 + 6;
  for (i32 i = 0; i < n->key_count; ++i) {
    i32 cx = (i32)ff_tut_width(ui, n->keys[i].word, ff_tut_strlen(n->keys[i].word), 12) + 16;
    FfAppletRect r = {area.x + x, area.y + y * row, cx, 14};
    if (r.x + r.w > area.x + area.w) x = 0, ++y, r = (FfAppletRect){area.x, area.y + y * row, cx, 14};
    n->keys[i].rect = r;
    x = r.x - area.x + cx;
  }
  // CWndAnswer buttons sit along the bottom right of the text area; list rows fill it from the top
  FfAppletRect t = ff_npc_at(n, ff_npc_dialog.text);
  for (i32 i = 0; i < n->answer_count; ++i)
    n->answers[i].rect = (FfAppletRect){t.x + t.w - 64 * (n->answer_count - i), t.y + t.h - 22, 60, 20};
  for (i32 l = 0; l < 2; ++l)
    for (i32 i = 0; i < n->row_count[l]; ++i) n->rows[l][i].rect = (FfAppletRect){t.x, t.y + i * 18, t.w, 16};
  if (n->laid_out) return;
  n->laid_out = 1;
  for (i32 i = 0; i < n->key_count; ++i)
    log_info("Flaris: npc dialog key % % at %,%", fmt_i32(i), fmt_cstr(n->keys[i].word),
             fmt_i32(n->keys[i].rect.x + n->keys[i].rect.w / 2), fmt_i32(n->keys[i].rect.y + 7));
  log_info("Flaris: npc dialog state npc % page %/% keys % text %", fmt_cstr(ff_npcs[n->dialog_npc].key),
           fmt_i32(n->page_count ? n->page + 1 : 0), fmt_i32(n->page_count), fmt_i32(n->key_count),
           fmt_i32(n->say && n->page_count ? (i32)ff_tut_strlen(n->pages[n->page]) : 0));
}

static void ff_npcs_draw(FfNpcs *n, const FfMedia *m, UISystem *ui, f32 mx, f32 my) {
  if (n->dialog_npc >= 0 && n->placed) {
    i16 z = FF_NPC_Z;
    const FfNpc *npc = &ff_npcs[n->dialog_npc];
    FfAppletRect f = ff_npc_frame(n);
    ff_applet_pic(m, f, ff_npc_dialog.plate, z);
    ff_applet_label((FfAppletRect){f.x + 10, f.y + 3, f.w - 50, 18}, cstr_to_str(ff_npc_dialog.title), 13,
                    (HzUIColor){255,255,255,255}, (i16)(z + 1));
    FfAppletRect close = ff_applet_close_rect(f);
    ff_applet_pic(m, close, ff_applet_close_tex[ff_applet_inside(close, mx, my) ? 1 : 0], (i16)(z + 2));
    FfAppletRect g = ff_npc_at(n, ff_npc_dialog.group_rect);
    // the group box title is drawn in ARGB(255,128,0,64), centred (WSS_ALIGNHCENTER)
    f32 gw = ff_tut_width(ui, n->group, ff_tut_strlen(n->group), 12);
    ff_tut_text((f32)g.x + m_maxf(0, ((f32)g.w - gw) / 2), (f32)g.y + 3, gw + 2, 16, n->group, ff_tut_strlen(n->group),
                0xff800040u, 0, 12, (i16)(z + 1));
    if (npc->portrait >= 0) {
      FfAppletRect p = ff_npc_at(n, ff_npc_dialog.portrait);
      ff_applet_pic(m, (FfAppletRect){p.x, p.y, npc->portrait_w, npc->portrait_h}, npc->portrait, (i16)(z + 1));
    }
    if (n->say && n->page < n->page_count) {
      FfAppletRect t = ff_npc_at(n, ff_npc_dialog.text);
      FfTutFlow flow;
      ff_tut_flow_in(ui, &flow, n->pages[n->page], (f32)t.w, 12, 0xff000000u);
      for (i32 i = 0; i < flow.lines_used && (i + 1) * 18 <= t.h + 4; ++i)
        for (i32 k = 0; k < flow.lines[i].count; ++k) {
          const FfTutSpan *s = &flow.spans[flow.lines[i].first + k];
          ff_tut_text((f32)t.x + s->x, (f32)t.y + (f32)i * 18, s->w + 1, 18, s->s, s->len, s->color, s->weight, 12,
                      (i16)(z + 1));
        }
    }
    if (n->page + 1 < n->page_count) {
      FfAppletRect e = ff_npc_at(n, ff_npc_dialog.enter);
      ff_applet_pic(m, e, ff_npc_dialog.enter_tex[ff_applet_inside(e, mx, my) ? 1 : 0], (i16)(z + 2));
    }
    ff_npc_layout_keys(n, ui);
    for (i32 i = 0; i < n->key_count; ++i) {
      const FfNpcKey *k = &n->keys[i];
      // selected 0xff8000ff, hovered 0xff1010ff with an underline, otherwise 0xff505050
      u32 color = i == n->key_hover ? 0xff1010ffu : i == n->key_selected ? 0xff8000ffu : 0xff505050u;
      ff_tut_text((f32)k->rect.x, (f32)k->rect.y, (f32)k->rect.w, 16, k->word, ff_tut_strlen(k->word), color, 700, 12,
                  (i16)(z + 1));
      if (i == n->key_hover)
        ff_tut_fill((f32)k->rect.x, (f32)k->rect.y + 14, (f32)k->rect.w - 16, 1, color, (i16)(z + 1));
    }
    for (i32 i = 0; i < n->answer_count && n->page + 1 >= n->page_count; ++i) {
      const FfNpcKey *k = &n->answers[i];
      CString word = ff_npc_streq(k->word, "__YES__") ? "Yes" : ff_npc_streq(k->word, "__NO__") ? "No" : "OK";
      b32 over = ff_applet_inside(k->rect, mx, my);
      ff_tut_fill((f32)k->rect.x, (f32)k->rect.y, (f32)k->rect.w, (f32)k->rect.h, over ? 0xffd8c8b8u : 0xffe8dccfu, (i16)(z + 2));
      f32 ww = ff_tut_width(ui, word, ff_tut_strlen(word), 12);
      ff_tut_text((f32)k->rect.x + ((f32)k->rect.w - ww) / 2, (f32)k->rect.y + 3, ww + 2, 16, word, ff_tut_strlen(word),
                  0xff000000u, 700, 12, (i16)(z + 3));
    }
    // RenderNewQuestListIcon / RenderCurrentQuestListIcon (WndDialog.cpp L129-132): green new, red next level,
    // yellow complete, gray running; the paper icons are drawn as their colour swatch
    if (n->list >= 0)
      for (i32 i = 0; i < n->row_count[n->list]; ++i) {
        const FfNpcQuestRow *r = &n->rows[n->list][i];
        const FfQuestProp *p = ff_quest_prop(r->id);
        // AddQuestList (WndDialog.cpp L1053-1073): "[min~max] title"; a current row turns complete once its end conditions hold
        Allocator ta = FF_APPLET_ALLOC();
        String title = str_format(&ta, "[%~%] %", fmt_i32(p ? p->level_min : 0), fmt_i32(p ? p->level_max : 0),
                                  fmt_cstr(p ? p->title : ""));
        b32 complete = n->list == FF_NPC_QLIST_CURRENT && n->quests && ff_quest_end_condition(n->quests, r->id);
        u32 icon = n->list == FF_NPC_QLIST_NEW ? (r->next_level ? 0xffc04040u : 0xff40a040u) : complete ? 0xffd0b020u : 0xff909090u;
        b32 over = ff_applet_inside(r->rect, mx, my);
        ff_tut_fill((f32)r->rect.x + 2, (f32)r->rect.y + 3, 10, 10, icon, (i16)(z + 2));
        ff_tut_text((f32)r->rect.x + 16, (f32)r->rect.y, (f32)r->rect.w - 16, 16, title.value, (u32)title.len,
                    over && !r->next_level ? 0xff1010ffu : 0xff000000u, 0, 12, (i16)(z + 2));
      }
    else if (n->empty_list >= 0) {
      // WndDialog.cpp L76-79: the empty list says so in the text area
      FfAppletRect t = ff_npc_at(n, ff_npc_dialog.text);
      CString s = n->empty_list == FF_NPC_QLIST_NEW ? ff_quest_text.empty_new : ff_quest_text.empty_current;
      ff_tut_text((f32)t.x + 10, (f32)t.y + 10, (f32)t.w - 10, 16, s, ff_tut_strlen(s), 0xff000000u, 0, 12, (i16)(z + 1));
    }
  }
  if (n->menu_npc >= 0) {
    // CWndMenu::PaintFrame / OnEraseBkgnd and the WBS_MENUITEM branch of CWndButton::OnDraw
    i16 z = FF_NPC_Z + 50;
    FfAppletRect r = n->menu_rect;
    ff_tut_fill((f32)r.x, (f32)r.y, (f32)r.w, (f32)r.h, 0xffe2c6b5u, z);
    ff_tut_fill((f32)r.x + 3, (f32)r.y + 3, (f32)r.w - 6, (f32)r.h - 6, 0xffffffffu, (i16)(z + 1));
    for (i32 i = 0; i < n->menu_count; ++i) {
      FfAppletRect row = ff_npc_menu_row(n, i);
      if (i == n->menu_hover) ff_tut_fill((f32)row.x, (f32)row.y, (f32)row.w, (f32)row.h, 0x9bc8c8c8u, (i16)(z + 2));
      CString caption = ff_npc_menus[n->menu_items[i]].caption;
      ff_tut_text((f32)row.x + 24, (f32)row.y + 4, (f32)row.w - 24, 16, caption, ff_tut_strlen(caption), 0xff000000u, 0, 12,
                  (i16)(z + 3));
    }
  }
}

#endif
