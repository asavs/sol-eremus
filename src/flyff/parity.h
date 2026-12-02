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
  CString motion = p->hp <= 0 ? "die" : s->airborne ? "jump" : p->player_motion && p->time < p->motion_end ? "attack"
                 : moved > 0.0004f ? (s->walk_mode ? "walk" : "run") : "stand";
  f32 angle = m_fmodf(s->heading * 57.29578f + 720.0f, 360.0f);

  sb_append_format(&b, "player {\"world_id\":1,\"layer\":0,\"pos\":{\"x\":%,\"y\":%,\"z\":%},\"angle\":%,\"motion\":",
                   fmt_f32_p(s->focus.x, 3), fmt_f32_p(s->focus.y + s->jump_y, 3), fmt_f32_p(-s->focus.z, 3),
                   fmt_f32_p(angle, 1));
  ff_par_str(&b, motion);
  sb_append_format(&b, ",\"level\":%,\"job\":\"%\",\"exp\":%,\"penya\":%,\"hp\":%,\"hp_max\":%,\"mp\":%,\"mp_max\":%,"
                   "\"fp\":%,\"fp_max\":%,", fmt_i32(p->level), fmt_cstr(p->assist ? "JOB_ASSIST" : "JOB_VAGRANT"),
                   fmt_i64(p->xp), fmt_i32(p->penya), fmt_i32(p->hp), fmt_i32(p->max_hp), fmt_i32(p->mp),
                   fmt_i32(p->max_mp), fmt_i32(p->fp), fmt_i32(p->max_fp));
  ff_build_parity_buffs(&b, &s->build.buffs);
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
  sb_append(&b, "],\"focus\":");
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
  ff_build_parity_controls(&b, &s->applets);
  sb_append(&b, ",\"close\":{");
  first = true;
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) {
    FfAppletRect r;
    if (ff_applet_windows[i].owned || ff_applet_find_open(&s->applets, ff_applet_windows[i].id, &r) < 0) continue;
    ff_par_list(&b, &first, ff_par_applet_symbol(ff_applet_windows[i].id));
    sb_append_char(&b, ':');
    ff_par_rect(&b, ff_applet_close_rect(r));
  }
  // where the ground 2, 4, 8 and 16 m ahead along the camera yaw (the way W runs) shows on screen
  sb_append_format(&b, "},\"camera\":[%,%,%],\"ahead\":[", fmt_f32_p(s->yaw * 57.29578f, 1),
                   fmt_f32_p(s->pitch * 57.29578f, 1), fmt_f32_p(s->distance, 1));
  for (i32 i = 0; i < 4; ++i) {
    f32 d = (f32)(2 << i), sp[2];
    vec3 g = {s->focus.x + m_sinf(s->yaw) * d, s->focus.y, s->focus.z + m_cosf(s->yaw) * d};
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
  log_info("Flaris: parity end");
}

#endif
