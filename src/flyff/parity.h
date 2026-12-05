#ifndef FF_PARITY_H
#define FF_PARITY_H

// Parity telemetry for the scenario runner (tools/flyff/parity). Four times a second the runtime
// writes what a player could read off the screen as JSON lines in the server frame of
// trace-schema.md (x east, z north: Kaigen's glTF z negated), plus the screen geometry the runner
// needs to aim ordinary mouse input. Nothing here feeds back into the game.

#include "lib/string_builder.h"

static void ff_par_str(StringBuilder *b, const char *v) {
  if (!v) { sb_append(b, "null"); return; }
  sb_append_char(b, '"');
  for (; *v; ++v)
    if (*v == '"' || *v == '\\') sb_append_char(b, '\\'), sb_append_char(b, *v);
    else if ((u8)*v >= 0x20 && (u8)*v < 0x7f) sb_append_char(b, *v);
  sb_append_char(b, '"');
}

static void ff_par_rect(StringBuilder *b, FfAppletRect r) {
  sb_append_format(b, "[%,%,%,%]", fmt_i32(r.x), fmt_i32(r.y), fmt_i32(r.w), fmt_i32(r.h));
}

static const char *ff_par_applet_symbol(i32 id) {
  // M opens APP_MAP (228), which shows the full-screen CWorldMap and is itself never a visible window
  if (id == 228) return "CWorldMap";
  // the client names these APP_SHOP_ and APP_CONFIRM_BUY_ (aliases of APP_SHOPEX and APP_CONFIRM_BUYEX)
  if (id == FF_APP_SHOP) return "APP_SHOP_";
  if (id == FF_APP_CONFIRM_BUY) return "APP_CONFIRM_BUY_";
  i32 slot = ff_applet_slot(id);
  return slot >= 0 ? ff_applet_windows[slot].symbol : NULL;
}

static void ff_par_list(StringBuilder *b, b32 *first, const char *v) {
  if (!*first) sb_append_char(b, ',');
  ff_par_str(b, v);
  *first = false;
}

// a quest by its QUEST_* symbol, or its id as a string for the request-box quests that have none
static void ff_par_quest(StringBuilder *b, u32 id) {
  const FfQuestProp *p = ff_quest_prop(id);
  if (p && p->symbol && p->symbol[0]) ff_par_str(b, p->symbol);
  else sb_append_format(b, "\"%\"", fmt_u32(id));
}

static void ff_par_line(StringBuilder *b) {
  log_info("Flaris: parity %", fmt_cstr(sb_get(b)));
  sb_clear(b);
}

static void ff_par_item_map(StringBuilder *b, const FfItemContainer *c) {
  sb_append_char(b, '{');
  b32 first = true;
  for (u32 i = 0; i < c->size; ++i) {
    u32 item = c->slots[i].item;
    if (!item || ff_items_find(c, item) != (i32)i) continue;
    ff_par_list(b, &first, ff_item_prop(item)->symbol);
    sb_append_format(b, ":%", fmt_i32(ff_items_count(c, item)));
  }
  sb_append_char(b, '}');
}

static void ff_par_target(StringBuilder *b, b32 *first, const char *name, FfAppletRect r) {
  if (r.w <= 0 || r.h <= 0 || sb_remaining(b) < 120) return;
  ff_par_list(b, first, name);
  sb_append_char(b, ':');
  ff_par_rect(b, r);
}

// trace-schema.md 3.2-3.8: bag, equipment, bank, shop, taskbar item slots and the item events, plus the
// screen rects the runner aims its item inputs at
static void ff_parity_items(FlyffRuntime *s, StringBuilder *b, f32 cw, f32 ch) {
  Allocator ta = tctx_temp_allocator(NULL);
  const FfItemUi *u = &s->items;
  const FfApplets *a = &s->applets;
  sb_append(b, "inventory {\"bag\":");
  ff_par_item_map(b, &u->items.bag);
  sb_append(b, ",\"slots\":[");
  b32 first = true;
  for (u32 i = 0; i < u->items.bag.size; ++i) {
    const FfItemElem *e = &u->items.bag.slots[i];
    if (!e->item) continue;
    sb_append_format(b, "%[%,", fmt_cstr(first ? "" : ","), fmt_u32(i));
    ff_par_str(b, ff_item_prop(e->item)->symbol);
    sb_append_format(b, ",%,%]", fmt_i32(e->count), fmt_i32(e->hitpoint));
    first = false;
  }
  sb_append(b, "]}");
  ff_par_line(b);

  sb_append(b, "equipment {\"parts\":{");
  first = true;
  for (u32 i = 0; i < FF_PARTS_MAX; ++i) {
    ff_par_list(b, &first, ff_parts_names[i]);
    sb_append_char(b, ':');
    ff_par_str(b, u->items.equip[i].item ? ff_item_prop(u->items.equip[i].item)->symbol : NULL);
  }
  sb_append(b, "},\"hitpoint\":{");
  first = true;
  for (u32 i = 0; i < FF_PARTS_MAX; ++i) {
    ff_par_list(b, &first, ff_parts_names[i]);
    if (u->items.equip[i].item) sb_append_format(b, ":%", fmt_i32(u->items.equip[i].hitpoint));
    else sb_append(b, ":null");
  }
  sb_append(b, "}}");
  ff_par_line(b);

  sb_append_format(b, "bank {\"open\":%,\"items\":", fmt_cstr(ff_applet_find_open(a, FF_APP_BANK, NULL) >= 0 ? "true" : "false"));
  ff_par_item_map(b, &u->items.bank[0]);
  sb_append_format(b, ",\"penya\":%}", fmt_i32(u->items.bank_penya[0]));
  ff_par_line(b);

  CString npc = u->shop_npc >= 0 ? ff_npcs[u->shop_npc].key : NULL;
  sb_append(b, "shop {\"npc\":");
  ff_par_str(b, npc);
  sb_append(b, ",\"tabs\":{");
  for (i32 t = 0; npc && t < 4; ++t) {
    sb_append_format(b, "%\"%\":[", fmt_cstr(t ? "," : ""), fmt_i32(t));
    first = true;
    for (i32 i = 0, at; (at = ff_shop_find(npc, t, i)) >= 0 && sb_remaining(b) > 80; ++i)
      ff_par_list(b, &first, ff_item_prop(ff_shop_items[at].item)->symbol);
    sb_append_char(b, ']');
  }
  sb_append(b, "}}");
  ff_par_line(b);
  sb_append(b, "shop_prices {");
  for (i32 t = 0; npc && t < 4; ++t) {
    sb_append_format(b, "%\"%\":{", fmt_cstr(t ? "," : ""), fmt_i32(t));
    first = true;
    for (i32 i = 0, at; (at = ff_shop_find(npc, t, i)) >= 0 && sb_remaining(b) > 80; ++i) {
      const FfItemProp *p = ff_item_prop(ff_shop_items[at].item);
      ff_par_list(b, &first, p->symbol);
      sb_append_format(b, ":%", fmt_u32(MAX(1u, p->cost)));
    }
    sb_append_char(b, '}');
  }
  sb_append_char(b, '}');
  ff_par_line(b);

  sb_append(b, "taskbar {\"slots\":{");
  for (i32 i = 0; i < 9; ++i) {
    sb_append_format(b, "%\"F%\":", fmt_cstr(i ? "," : ""), fmt_i32(i + 1));
    u32 item = s->hud.taskbar[s->hud.page][i];
    if (item & FF_TASKBAR_SKILL)
      sb_append_format(b, "\"skill:%\"", fmt_cstr(ff_job_skills[(item & ~FF_TASKBAR_SKILL) - 1].symbol));
    else if (item) sb_append_format(b, "\"item:%\"", fmt_cstr(ff_item_prop(item)->symbol));
    else sb_append(b, "null");
  }
  sb_append(b, "}}");
  ff_par_line(b);

  sb_append(b, "item_events [");
  first = true;
  for (u32 n = u->log_seq > FF_ITEM_LOG ? u->log_seq - FF_ITEM_LOG : 0; n < u->log_seq; ++n) {
    const FfItemEvent *e = &u->log[n % FF_ITEM_LOG];
    const FfItemProp *p = ff_item_prop(e->item);
    sb_append_format(b, "%[%,", fmt_cstr(first ? "" : ","), fmt_u32(e->seq));
    ff_par_str(b, e->event);
    sb_append_char(b, ',');
    ff_par_str(b, p ? p->symbol : NULL);
    sb_append_format(b, ",%]", fmt_i32(e->count));
    first = false;
  }
  sb_append_char(b, ']');
  ff_par_line(b);

  sb_append(b, "targets {");
  first = true;
  ff_par_target(b, &first, "control:APP_INVENTORY.bag", ff_item_bag_area(a));
  i32 shown = ff_item_bag_visible(a), cols = MAX(1, ff_item_bag_area(a).w / FF_ITEM_CELL);
  for (i32 i = 0; i < shown && u->scroll * cols + i < (i32)u->items.bag.size; ++i) {
    u32 item = u->items.bag.slots[u->scroll * cols + i].item;
    if (item && ff_items_find(&u->items.bag, item) == u->scroll * cols + i)
      ff_par_target(b, &first, str_format(&ta, "inventory_item:%", fmt_cstr(ff_item_prop(item)->symbol)).value,
                    ff_item_cell(ff_item_bag_area(a), i));
  }
  for (u32 i = 0; i < ARRAY_SIZE(ff_item_equip_cells); ++i)
    ff_par_target(b, &first,
                  str_format(&ta, "control:APP_INVENTORY.equip_slot:%", fmt_cstr(ff_parts_names[ff_item_equip_cells[i].part])).value,
                  ff_item_control(a, FF_APP_INVENTORY, ff_item_equip_cells[i].control));
  FfAppletRect shop = ff_item_shop_area(a);
  for (i32 t = 0; t < 4 && shop.w; ++t)
    ff_par_target(b, &first, str_format(&ta, "control:APP_SHOP_.tab%", fmt_i32(t)).value, ff_item_shop_tab(a, t));
  for (i32 i = 0, at; npc && (at = ff_shop_find(npc, u->shop_tab, ff_item_grid_first(shop, u->shop_scroll) + i)) >= 0; ++i) {
    FfAppletRect r = ff_item_cell(shop, i);
    if (r.y + r.h > shop.y + shop.h) break;
    ff_par_target(b, &first, str_format(&ta, "shop_item:%", fmt_cstr(ff_item_prop(ff_shop_items[at].item)->symbol)).value, r);
  }
  FfAppletRect bank = ff_item_bank_area(a);
  ff_par_target(b, &first, "control:APP_COMMON_BANK.slot0", bank);
  for (i32 i = 0, shown = ff_item_grid_first(bank, u->bank_scroll); bank.w && shown + i < (i32)u->items.bank[0].size; ++i) {
    u32 item = u->items.bank[0].slots[shown + i].item;
    FfAppletRect r = ff_item_cell(bank, i);
    if (r.y + r.h > bank.y + bank.h) break;
    if (item && ff_items_find(&u->items.bank[0], item) == shown + i)
      ff_par_target(b, &first, str_format(&ta, "bank_item:%", fmt_cstr(ff_item_prop(item)->symbol)).value, r);
  }
  static const struct { i32 window; const char *app, *control; } buttons[] = {
    {FF_APP_CONFIRM_BUY, "APP_CONFIRM_BUY_", "WIDC_OK"}, {FF_APP_CONFIRM_BUY, "APP_CONFIRM_BUY_", "WIDC_CANCEL"},
    {FF_APP_CONFIRM_BUY, "APP_CONFIRM_BUY_", "WIDC_PLUS"}, {FF_APP_CONFIRM_BUY, "APP_CONFIRM_BUY_", "WIDC_MINUS"},
    {FF_APP_CONFIRM_BUY, "APP_CONFIRM_BUY_", "WIDC_MAX"}, {FF_APP_CONFIRM_SELL, "APP_CONFIRM_SELL", "WIDC_OK"},
    {FF_APP_CONFIRM_SELL, "APP_CONFIRM_SELL", "WIDC_CANCEL"}, {FF_APP_CONFIRM_BANK, "APP_CONFIRM_BANK", "WIDC_EDIT1"},
    {FF_APP_CONFIRM_BANK, "APP_CONFIRM_BANK", "WIDC_OK"}, {FF_APP_CONFIRM_BANK, "APP_CONFIRM_BANK", "WIDC_CANCEL"},
    {FF_APP_CONFIRM_BANK, "APP_CONFIRM_BANK", "WIDC_CHANGE_PASS"}, {FF_APP_BANK_PASSWORD, "APP_BANK_PASSWORD", "WIDC_EDIT1"},
    {FF_APP_BANK_PASSWORD, "APP_BANK_PASSWORD", "WIDC_EDIT2"}, {FF_APP_BANK_PASSWORD, "APP_BANK_PASSWORD", "WIDC_EDIT3"},
    {FF_APP_BANK_PASSWORD, "APP_BANK_PASSWORD", "WIDC_OK"}, {FF_APP_BANK_PASSWORD, "APP_BANK_PASSWORD", "WIDC_CANCEL"},
  };
  for (u32 i = 0; i < ARRAY_SIZE(buttons); ++i)
    ff_par_target(b, &first, str_format(&ta, "control:%.%", fmt_cstr(buttons[i].app), fmt_cstr(buttons[i].control)).value,
                  ff_item_control(a, buttons[i].window, buttons[i].control));
  for (i32 i = 0; i < 9; ++i)
    ff_par_target(b, &first, str_format(&ta, "control:APP_TASKBAR.slot:F%", fmt_i32(i + 1)).value, ff_item_task_slot(i, cw, ch));
  sb_append_char(b, '}');
  ff_par_line(b);
}

static void ff_parity_report(FlyffRuntime *s, f32 cw, f32 ch) {
  static char buffer[4096];
  StringBuilder b;
  sb_init(&b, buffer, sizeof buffer);
  FfPlay *p = &s->play;
  FfNpcs *n = &s->town;
  FfTutorial *t = &s->tutorial;
  const FfGuideStep *step = ff_tut_step(t);
  f32 moved = ff_play_xz(s->focus, s->parity_last);
  s->parity_last = s->focus;
  CString motion = p->hp <= 0 ? "die" : s->motion.jump != FF_JUMP_NONE ? "jump" : p->swing.active ? "attack"
                 : moved > 0.0004f ? (s->motion.walk ? "walk" : "run") : "stand";
  f32 angle = m_fmodf(s->heading * 57.29578f + 720.0f, 360.0f);

  sb_append_format(&b, "player {\"world_id\":1,\"layer\":0,\"pos\":{\"x\":%,\"y\":%,\"z\":%},\"angle\":%,\"motion\":",
                   fmt_f32_p(s->focus.x, 3), fmt_f32_p(s->focus.y, 3), fmt_f32_p(-s->focus.z, 3),
                   fmt_f32_p(angle, 1));
  ff_par_str(&b, motion);
  sb_append_format(&b, ",\"level\":%,\"job\":\"%\",\"exp\":%,\"penya\":%,\"hp\":%,\"hp_max\":%,\"mp\":%,\"mp_max\":%,"
                   "\"fp\":%,\"fp_max\":%,", fmt_i32(p->level), fmt_cstr(ff_play_job(p)->symbol),
                   fmt_i64(p->xp), fmt_i32(s->items.items.penya), fmt_i32(p->hp), fmt_i32(p->max_hp), fmt_i32(p->mp),
                   fmt_i32(p->max_mp), fmt_i32(p->fp), fmt_i32(p->max_fp));
  FfTownBuffView shown = ff_town_buffs_shown(s);
  ff_build_parity_buffs(&b, &shown);
  sb_append_format(&b, "\"stats\":{\"str\":%,\"sta\":%,\"dex\":%,\"int\":%,\"remain_gp\":%},\"skill_points\":%,"
                   "\"attack_range\":[%,%],\"defense\":%,\"dead\":%,\"alive\":%,\"mode\":0}",
                   fmt_i32(p->strength), fmt_i32(p->stamina), fmt_i32(p->dexterity), fmt_i32(p->intelligence),
                   fmt_i32(p->stat_points), fmt_i32(p->skill_points), fmt_i32(p->attack_min), fmt_i32(p->attack_max),
                   fmt_i32(p->defense), fmt_cstr(p->hp <= 0 ? "true" : "false"), fmt_cstr(p->hp > 0 ? "true" : "false"));
  ff_par_line(&b);

  // the chapter's end leaves no current step: sequence 0 at the last level (CWndGuideSystem). Kaigen keeps
  // no saved tutorial level (the server's m_nTutorialState), so tutorial_level stays at the session's 0.
  b32 text = step && t->bubble;
  sb_append(&b, "guide {\"sequence\":");
  if (step) sb_append_format(&b, "%", fmt_i32(step->sequence));
  else sb_append(&b, t->completed ? "0" : "null");
  sb_append_format(&b, ",\"level\":%,\"tutorial_level\":%,\"text_visible\":%,\"next_visible\":%,\"text_key\":",
                   fmt_i32(step ? step->level : t->completed), fmt_i32(0),
                   fmt_cstr(text ? "true" : "false"), fmt_cstr(text && step->condition == 0 ? "true" : "false"));
  ff_par_str(&b, step ? step->key : NULL);
  sb_append(&b, "}");
  ff_par_line(&b);

  sb_append(&b, "windows {\"open\":[");
  b32 first = true;
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) {
    i32 id = ff_applet_windows[i].id;
    if (id != 1014 && ff_applet_find_open(&s->applets, id, NULL) >= 0) ff_par_list(&b, &first, ff_par_applet_symbol(id));
  }
  if (!t->hidden && t->mode != 2) ff_par_list(&b, &first, "APP_GUIDE");
  if (text) ff_par_list(&b, &first, "APP_GUIDE_TEXT");
  if (n->dialog_npc >= 0) ff_par_list(&b, &first, "APP_DIALOG"), ff_par_list(&b, &first, "APP_DIALOG_EX");
  sb_append(&b, "],\"message_box_text\":");
  ff_par_str(&b, ff_item_message_text(&s->items, &s->applets));
  sb_append(&b, ",\"focus\":");
  ff_par_str(&b, s->applets.focus > 0 ? ff_par_applet_symbol(s->applets.focus) : NULL);
  sb_append(&b, ",\"rects\":{");
  first = true;
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) {
    FfAppletRect r;
    if (ff_applet_find_open(&s->applets, ff_applet_windows[i].id, &r) < 0) continue;
    ff_par_list(&b, &first, ff_par_applet_symbol(ff_applet_windows[i].id));
    sb_append_char(&b, ':');
    ff_par_rect(&b, r);
  }
  if (n->dialog_npc >= 0 && n->placed) {
    ff_par_list(&b, &first, "APP_DIALOG");
    sb_append_char(&b, ':');
    ff_par_rect(&b, ff_npc_frame(n));
  }
  sb_append_format(&b, "},\"menu_mover\":%,\"start_menu\":%}", fmt_cstr(n->menu_npc >= 0 ? "true" : "false"),
                   fmt_cstr(s->applets.menu ? "true" : "false"));
  ff_par_line(&b);

  sb_append(&b, "dialog {\"npc\":");
  ff_par_str(&b, n->parity_npc >= 0 ? ff_npcs[n->parity_npc].key : NULL);
  sb_append(&b, ",\"say_ids\":[");
  for (i32 i = 0; i < n->parity_says; ++i) sb_append_format(&b, "%%", fmt_cstr(i ? "," : ""), fmt_i32(n->parity_say[i]));
  sb_append(&b, "],\"speak_ids\":[");
  for (i32 i = 0; i < n->parity_speaks; ++i)
    sb_append_format(&b, "%%", fmt_cstr(i ? "," : ""), fmt_i32(n->parity_speak[i]));
  sb_append(&b, "],\"keys_shown\":[");
  first = true;
  for (i32 i = 0; i < n->parity_shown; ++i) ff_par_list(&b, &first, n->parity_keys[i]);
  sb_append(&b, "],\"menu_items\":");
  if (n->parity_menu < 0) sb_append(&b, "null");
  else {
    sb_append_char(&b, '[');
    first = true;
    for (i32 i = 0; i < n->parity_menu; ++i) ff_par_list(&b, &first, ff_npc_menus[n->parity_menu_items[i]].symbol);
    sb_append_char(&b, ']');
  }
  sb_append(&b, ",\"present\":[");
  first = true;
  for (i32 i = 0; i < FF_NPC_COUNT; ++i)
    if (ff_npcs[i].character && ff_npc_instance(&s->field, &ff_npcs[i]) &&
        ff_play_xz(ff_npcs[i].position, s->focus) <= 60.0f * 60.0f) ff_par_list(&b, &first, ff_npcs[i].key);
  sb_append(&b, "]}");
  ff_par_line(&b);

  // quest state as the original's QUEST arrays: active quests with state and kills, completed ids
  const FfQuests *q = &s->quests;
  sb_append(&b, "quests {\"quests\":{");
  for (u32 i = 0; i < q->quest_count; ++i) {
    if (i) sb_append_char(&b, ',');
    ff_par_quest(&b, q->quests[i].id);
    sb_append_format(&b, ":{\"state\":%,\"kills\":[%,%]}", fmt_i32(q->quests[i].state), fmt_i32(q->quests[i].kills[0]),
                     fmt_i32(q->quests[i].kills[1]));
  }
  sb_append(&b, "},\"completed\":[");
  for (u32 i = 0; i < q->completed_count; ++i) {
    if (i) sb_append_char(&b, ',');
    ff_par_quest(&b, q->completed[i]);
  }
  sb_append(&b, "]}");
  ff_par_line(&b);

  ff_build_parity_skills(&b, &s->build.skills);
  ff_par_line(&b);

  // screen geometry the runner aims at; never part of a trace
  sb_append_format(&b, "ui {\"size\":[%,%],\"start_button\":[26,%,64,20]", fmt_i32((i32)cw), fmt_i32((i32)ch),
                   fmt_i32((i32)ch - 34));
  if (text && step->condition == 0) {
    FfTutLayout l;
    ff_tut_layout(t, s->ui, cw, ch, &l);
    sb_append_format(&b, ",\"guide_next\":[%,%,%,%]", fmt_i32((i32)l.nx), fmt_i32((i32)l.ny), fmt_i32(ff_guide_next.w),
                     fmt_i32(ff_guide_next.h));
  }
  if (s->applets.menu) {
    FfAppletRect box = ff_applet_menu_box(ch);
    sb_append(&b, ",\"start_rows\":{");
    first = true;
    for (i32 i = 0; i < FF_APPLET_MENU_COUNT; ++i) {
      ff_par_list(&b, &first, ff_par_applet_symbol(ff_applet_menu[i].id));
      sb_append_char(&b, ':');
      ff_par_rect(&b, ff_applet_menu_row(box, i));
    }
    sb_append_char(&b, '}');
  }
  if (n->menu_npc >= 0) {
    sb_append(&b, ",\"menu_rows\":{");
    first = true;
    for (i32 i = 0; i < n->menu_count; ++i) {
      ff_par_list(&b, &first, ff_npc_menus[n->menu_items[i]].symbol);
      sb_append_char(&b, ':');
      ff_par_rect(&b, ff_npc_menu_row(n, i));
    }
    sb_append_char(&b, '}');
  }
  if (n->dialog_npc >= 0 && n->placed) {
    sb_append(&b, ",\"dialog_close\":");
    ff_par_rect(&b, ff_applet_close_rect(ff_npc_frame(n)));
    if (n->page + 1 < n->page_count) {
      sb_append(&b, ",\"dialog_next\":");
      ff_par_rect(&b, ff_npc_at(n, ff_npc_dialog.enter));
    }
    sb_append_format(&b, ",\"dialog_ready\":%,\"dialog_keys\":{", fmt_cstr(n->timer <= 0 ? "true" : "false"));
    first = true;
    for (i32 i = 0; i < n->key_count; ++i) {
      ff_par_list(&b, &first, n->keys[i].key);
      sb_append_char(&b, ':');
      ff_par_rect(&b, n->keys[i].rect);
    }
    sb_append(&b, "},\"dialog_answers\":{");
    first = true;
    for (i32 i = 0; i < n->answer_count; ++i) {
      ff_par_list(&b, &first, n->answers[i].key);
      sb_append_char(&b, ':');
      ff_par_rect(&b, n->answers[i].rect);
    }
    sb_append(&b, "},\"dialog_quests\":{");
    for (i32 i = 0; n->list >= 0 && i < n->row_count[n->list]; ++i) {
      if (i) sb_append_char(&b, ',');
      ff_par_quest(&b, n->rows[n->list][i].id);
      sb_append_char(&b, ':');
      ff_par_rect(&b, n->rows[n->list][i].rect);
    }
    sb_append_char(&b, '}');
  }
  ff_build_parity_controls(&b, &s->applets, s->play.job);
  sb_append(&b, ",\"close\":{");
  first = true;
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) {
    FfAppletRect r;
    if (ff_applet_windows[i].owned || ff_applet_find_open(&s->applets, ff_applet_windows[i].id, &r) < 0) continue;
    ff_par_list(&b, &first, ff_par_applet_symbol(ff_applet_windows[i].id));
    sb_append_char(&b, ':');
    ff_par_rect(&b, ff_applet_close_rect(r));
  }
  // where the ground 2, 4, 8 and 16 m ahead along the player's facing (the way W runs) shows on screen
  sb_append_format(&b, "},\"camera\":[%,%,%],\"ahead\":[", fmt_f32_p(s->yaw * 57.29578f, 1),
                   fmt_f32_p(s->pitch * 57.29578f, 1), fmt_f32_p(s->distance, 1));
  for (i32 i = 0; i < 4; ++i) {
    f32 d = (f32)(2 << i), sp[2];
    vec3 g = {s->focus.x + m_sinf(s->heading) * d, s->focus.y, s->focus.z + m_cosf(s->heading) * d};
    flyff_world_height(g.x, g.z, &g.y);
    camera_project_to_screen(s->camera.view_proj, g, cw, ch, sp);
    sb_append_format(&b, "%[%,%,%]", fmt_cstr(i ? "," : ""), fmt_i32((i32)d), fmt_i32((i32)sp[0]), fmt_i32((i32)sp[1]));
  }
  // the camera's view-projection, so the runner can find where a ground point it wants to click shows
  sb_append(&b, "],\"view_proj\":[");
  const f32 *vp = (const f32 *)&s->camera.view_proj;
  for (i32 i = 0; i < 16; ++i) sb_append_format(&b, "%%", fmt_cstr(i ? "," : ""), fmt_f32_p(vp[i], 6));
  sb_append(&b, "]}");
  ff_par_line(&b);

  sb_append(&b, "npcs [");
  first = true;
  for (i32 i = 0; i < FF_NPC_COUNT && sb_remaining(&b) > 200; ++i) {
    const FfModelInstance *model = ff_npc_instance(&s->field, &ff_npcs[i]);
    if (!ff_npcs[i].character || !model || ff_play_xz(ff_npcs[i].position, s->focus) > 80.0f * 80.0f ||
        v3_dot(v3_sub(ff_npcs[i].position, s->camera.pos), camera_forward(&s->camera)) <= 0) continue;
    FfAppletRect r = ff_npc_screen_bounds(s->ecs, s->renderer, model, &s->camera, cw, ch);
    if (r.w <= 0 || r.x + r.w < 0 || r.y + r.h < 0 || r.x >= (i32)cw || r.y >= (i32)ch) continue;
    if (!first) sb_append_char(&b, ',');
    sb_append(&b, "{\"key\":");
    ff_par_str(&b, ff_npcs[i].key);
    sb_append(&b, ",\"rect\":");
    ff_par_rect(&b, r);
    sb_append_format(&b, ",\"x\":%,\"z\":%}", fmt_f32_p(ff_npcs[i].position.x, 1), fmt_f32_p(-ff_npcs[i].position.z, 1));
    first = false;
  }
  sb_append_char(&b, ']');
  ff_par_line(&b);

  // live monsters within 60 m for a pilot's text layer: mover id, level, position, health, whether it is
  // chasing the player, and where it shows on screen; never part of a trace
  sb_append_format(&b, "movers {\"kills\":%,\"target\":%,\"list\":[", fmt_u32(p->kills), fmt_i32(p->target));
  first = true;
  for (u32 i = 0; i < p->count && sb_remaining(&b) > 160; ++i) {
    const FfPlayMob *m = &p->mobs[i];
    if (m->hp <= 0 || m->state == FF_MOB_EMPTY || m->state == FF_MOB_CORPSE || ff_play_xz(m->pos, s->focus) > 60.0f * 60.0f)
      continue;
    f32 sp[2] = {-1, -1};
    if (v3_dot(v3_sub(m->pos, s->camera.pos), camera_forward(&s->camera)) > 0)
      camera_project_to_screen(s->camera.view_proj, (vec3){m->pos.x, m->pos.y + 0.8f, m->pos.z}, cw, ch, sp);
    if (!first) sb_append_char(&b, ',');
    sb_append_format(&b, "{\"i\":%,\"id\":%,\"level\":%,\"x\":%,\"z\":%,\"hp_pct\":%,\"chasing\":%,\"screen\":[%,%]}",
                     fmt_u32(i), fmt_u32(m->spec->id), fmt_i32(m->level), fmt_f32_p(m->pos.x, 1), fmt_f32_p(-m->pos.z, 1),
                     fmt_i32(m->max_hp > 0 ? m->hp * 100 / m->max_hp : 0), fmt_cstr(m->state == FF_MOB_CHASE ? "true" : "false"),
                     fmt_i32((i32)sp[0]), fmt_i32((i32)sp[1]));
    first = false;
  }
  sb_append(&b, "]}");
  ff_par_line(&b);

  // what lies on the ground within 60 m as the server placed it: serial, item (0 Penya), amount and where it shows
  sb_append(&b, "ground [");
  first = true;
  for (const FfPlayCoin *c = p->coins; c && sb_remaining(&b) > 120; c = c->next) {
    if (!ff_play_coin_live(p, c) || ff_play_xz(c->pos, s->focus) > 60.0f * 60.0f) continue;
    f32 sp[2] = {-1, -1};
    if (v3_dot(v3_sub(c->pos, s->camera.pos), camera_forward(&s->camera)) > 0)
      camera_project_to_screen(s->camera.view_proj, (vec3){c->pos.x, c->pos.y, c->pos.z}, cw, ch, sp);
    if (!first) sb_append_char(&b, ',');
    sb_append_format(&b, "{\"serial\":%,\"item\":%,\"amount\":%,\"screen\":[%,%]}", fmt_u64(c->serial),
                     fmt_u32(c->item), fmt_i32(c->amount), fmt_i32((i32)sp[0]), fmt_i32((i32)sp[1]));
    first = false;
  }
  sb_append(&b, "]");
  ff_par_line(&b);
  ff_parity_items(s, &b, cw, ch);
  log_info("Flaris: parity end");
}

#endif
