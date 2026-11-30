// The micro-menu's windows: the character (what the hero wears, its stats), the spellbook, the quest log and the help; C, P, L and H open them too

hz_internal void mv_window_toggle(MvApp *a, u32 w) { a->window = a->window == w ? MV_WIN_NONE : w; }

hz_global const char *const mv_window_titles[] = {"", "Character status", "Skills", "Quest journal", "Field guide"};

hz_internal const char *mv_job_name(u32 job) { return job == 3u ? "Assist" : job == 1u ? "Mercenary" : "Vagrant"; }

hz_internal void mv_win_heading(String s) { mv_line(s, 14, (HzUIColor){137, 222, 221, 255}); }

hz_internal void mv_win_row(String label, String value, HzUIColor value_color) {
  ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_gap = 8}}) {
    mv_line(label, 13, (HzUIColor){186, 208, 220, 255});
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
    mv_line(value, 13, value_color);
  }
}

hz_internal void mv_win_text(String s, u16 size, HzUIColor c) { ui_text(mv_text(s), ui_text_config({.fontSize = size, .textColor = c, .wrapMode = UI_TEXT_WRAP_WORDS})); }

hz_global const char *const mv_stat_abbr[] = {"STR", "STA", "DEX", "INT"};
hz_global const char *const mv_stat_names[] = {"Strength", "Stamina", "Dexterity", "Intelligence"};

hz_internal void mv_character_page(MvApp *a, Allocator *ta, const MvUnit *u, const MvPurse *purse) {
  const MvLook *look = ecs_component_get(a->world, a->own_entity, MvLook);
  String name = look ? mv_who(a->world, a->own_entity, look) : STR_FROM_CSTR("Adventurer");
  const FFWeapon *weapon = ff_weapon(u->weapon_id);
  HzUIColor ink = {248, 249, 234, 255}, gold = {255, 212, 127, 255};
  mv_line(name, 20, ink);
  mv_win_row(str_format(ta, "Lv. %   %", fmt_u32(u->level), fmt_cstr(mv_job_name(u->job))), cstr_to_str(weapon ? weapon->name : "Unarmed"), ink);
  if (u->job == 0 && u->level >= 15u) {
    if (mv_menu_button(a, 30, STR_FROM_CSTR("Choose Mercenary"), 180) && !(u->flags & MV_UNIT_COMBAT))
      a->cmd.job_change = 1;
    mv_line(STR_FROM_CSTR("First job change  /  Leave combat to choose."), 11, (HzUIColor){186, 215, 223, 255});
  }
  if (u->job == 3u)
    mv_line(STR_FROM_CSTR("Practice build  /  F9 restores your adventurer."), 12, (HzUIColor){152, 221, 223, 255});
  mv_win_heading(STR_FROM_CSTR("Attributes"));
  mv_win_row(STR_FROM_CSTR("Unassigned points"), str_format(ta, "%", fmt_u32(purse->stat_points)), gold);
  for (u32 i = 0; i < 4; i++) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0), .height = ui_sizing_fixed(28)}, .padding = {.left = 8, .right = 3}, .child_gap = 10, .child_alignment = {.y = UI_ALIGN_Y_CENTER}},
                .background_color = {38, 65, 83, 255}, .corner_radius = ui_corner_radius(3)}) {
      mv_line(cstr_to_str(mv_stat_abbr[i]), 13, (HzUIColor){155, 230, 223, 255});
      mv_line(cstr_to_str(mv_stat_names[i]), 13, ink);
      ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
      mv_line(str_format(ta, "%", fmt_u32(purse->stats[i])), 15, ink);
      b32 hot = purse->stat_points && ui_pointer_over(ui_idi("MvStatPlus", i));
      ui_element({.id = ui_idi("MvStatPlus", i), .layout = {.sizing = {.width = ui_sizing_fixed(23), .height = ui_sizing_fixed(22)}, .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                  .background_color = hot ? (HzUIColor){85, 153, 163, 255} : purse->stat_points ? (HzUIColor){61, 120, 133, 255} : (HzUIColor){46, 77, 91, 255},
                  .corner_radius = ui_corner_radius(3)}) {
        mv_line(STR_FROM_CSTR("+"), 16, purse->stat_points ? ink : (HzUIColor){133, 153, 162, 255});
        if (hot && a->clicked) a->cmd.allocate = i + 1u;
      }
    }
  }
  mv_win_heading(STR_FROM_CSTR("Progress"));
  u32 need = mv_ff_next_xp(u->level);
  mv_win_row(STR_FROM_CSTR("Experience"), need ? str_format(ta, "% / %", fmt_u32(purse->xp), fmt_u32(need)) : STR_FROM_CSTR("Level cap"), ink);
  mv_win_row(STR_FROM_CSTR("Skill points"), str_format(ta, "%", fmt_u32(purse->skill_points)), ink);
  mv_win_row(STR_FROM_CSTR("Penya"), str_format(ta, "%", fmt_u32(purse->copper)), gold);
}

hz_internal const FFSkill *mv_shortcut_skill(u32 job, u32 shortcut) {
  return shortcut >= 2 && shortcut <= 4 ? ff_skill(mv_ff_skill_id(job, shortcut - 1u)) : NULL;
}

hz_internal void mv_spellbook_page(Allocator *ta, const MvUnit *u) {
  mv_win_heading(str_format(ta, "%  /  Combat skills", fmt_cstr(mv_job_name(u->job))));
  for (u32 s = 2; s <= 4; s++) {
    const FFSkill *skill = mv_shortcut_skill(u->job, s);
    if (!skill) continue;
    const FFSkillRank *rank = ff_rank(skill->id, 1);
    b32 known = (i32)u->level >= skill->requires_level;
    mv_win_row(str_format(ta, "F%   %", fmt_u32(s), fmt_cstr(skill->name)),
               known ? STR_FROM_CSTR("Available") : str_format(ta, "Level %", fmt_i32(skill->requires_level)),
               known ? (HzUIColor){135, 231, 178, 255} : (HzUIColor){226, 189, 151, 255});
    if (rank)
      mv_line(str_format(ta, "Rank 1   /   % FP   /   % MP", fmt_i32(rank->fp), fmt_i32(rank->mp)), 12, (HzUIColor){159, 188, 203, 255});
  }
  mv_win_text(STR_FROM_CSTR("Press C to execute the Action Slot against your selected monster."), 13, (HzUIColor){188, 218, 225, 255});
}

// the quests taken, as the tracker counts them, then the ones handed in
hz_internal void mv_quest_page(Allocator *ta, const MvPurse *purse) {
  u32 shown = 0;
  for (u32 q = 0; q < MV_QUEST_COUNT; q++) {
    u8 st = purse->quest_state[q];
    if (st != MV_QUEST_TAKEN && st != MV_QUEST_MET)
      continue;
    const MvQuestRow *qr = &mv_quests[q];
    shown++;
    ui_element({.id = ui_idi("MvLogQuest", q), .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_grow(0)}, .padding = {.top = 4, .bottom = 6}, .child_gap = 3}}) {
      mv_line(str_format(ta, "%", fmt_cstr(qr->title)), 15, (HzUIColor){255, 233, 187, 255});
      mv_win_text(cstr_to_str(qr->text), 13, (HzUIColor){230, 230, 235, 255});
      mv_line(st == MV_QUEST_MET ? str_format(ta, "%: %/% (Complete): return to %", fmt_cstr(qr->goal), fmt_u32(qr->need), fmt_u32(qr->need), fmt_cstr(mv_npcs[qr->giver % MV_NPC_COUNT].name))
                                 : str_format(ta, "%: %/%", fmt_cstr(qr->goal), fmt_u32(purse->quest_kills[q]), fmt_u32(qr->need)),
              13, st == MV_QUEST_MET ? (HzUIColor){120, 230, 120, 255} : (HzUIColor){236, 230, 214, 255});
      mv_line(str_format(ta, "Rewards: % experience, %", fmt_u32(qr->xp), fmt_str(mv_money(ta, qr->copper))), 12, (HzUIColor){150, 220, 150, 255});
    }
  }
  if (!shown)
    mv_win_text(STR_FROM_CSTR("No active quests. The Flaris guides offer field advice; speak with them to learn about the area."), 13, (HzUIColor){200, 220, 226, 255});
  for (u32 q = 0; q < MV_QUEST_COUNT; q++)
    if (purse->quest_state[q] == MV_QUEST_DONE)
      mv_line(str_format(ta, "% (completed)", fmt_cstr(mv_quests[q].title)), 13, (HzUIColor){150, 150, 160, 255});
}

hz_global const char *const mv_help_keys[][2] = {
    {"Ground click", "Move to a point"}, {"Monster click", "Select a target"}, {"Double click / F1", "Approach and attack"},
    {"Right drag / wheel", "Orbit / zoom"}, {"W / S", "Move forward / back"}, {"A / D", "Turn"}, {"Space / X", "Jump / toggle walk"},
    {"Tab", "Next monster"}, {"F2 / F3 / F4", "Use a combat skill"}, {"C", "Run the Action Slot"}, {"F / F5", "Interact or pick up"},
    {"F6 / F7 / F8", "Sit / wave / cheer"}, {"F9", "Enter or leave AoE practice"}, {"H / I / K / Q", "Status / items / skills / quests"},
    {"Enter / Esc", "Chat / close"}};
hz_global const char *const mv_help_cmds[][2] = {{"/s, /say", "say to those near"}, {"/y, /yell", "yell to the area"}, {"/1, /general", "the General channel"}, {"/2, /trade", "the Trade channel"},
                                                 {"/e, /emote", "describe what you do"}, {"/w name text", "whisper a player"}, {"/help", "this window"}};

// the controls beside the chat commands and emotes
hz_internal void mv_help_page(Allocator *ta) {
  ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_gap = 18}}) {
    ui_element({.id = ui_id("MvHelpKeys"), .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(360.0f)}, .child_gap = 3}}) {
      mv_win_heading(STR_FROM_CSTR("Controls"));
      for (u32 i = 0; i < ARRAY_SIZE(mv_help_keys); i++)
        mv_win_row(str_format(ta, "%", fmt_cstr(mv_help_keys[i][0])), str_format(ta, "%", fmt_cstr(mv_help_keys[i][1])), (HzUIColor){255, 255, 255, 255});
    }
    ui_element({.id = ui_id("MvHelpChat"), .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(300.0f)}, .child_gap = 3}}) {
      mv_win_heading(STR_FROM_CSTR("Chat commands"));
      for (u32 i = 0; i < ARRAY_SIZE(mv_help_cmds); i++)
        mv_win_row(str_format(ta, "%", fmt_cstr(mv_help_cmds[i][0])), str_format(ta, "%", fmt_cstr(mv_help_cmds[i][1])), (HzUIColor){255, 255, 255, 255});
      mv_win_heading(STR_FROM_CSTR("Emotes"));
      StringBuilder sb = sb_create(256, ta);
      for (u32 k = 0; k < MV_EMOTE_COUNT; k++)
        sb_append_format(&sb, "%/%", fmt_cstr(k ? ", " : ""), fmt_cstr(mv_emote_names[k]));
      mv_win_text(str_format(ta, "%", fmt_cstr(sb_get(&sb))), 13, (HzUIColor){230, 230, 235, 255});
    }
  }
}

// the open window, left of the screen beside an NPC's own window, in the gossip and vendor frame; its X closes it
hz_internal void mv_window(MvApp *a, Allocator *ta, f32 cw, f32 ch) {
  if (!a->window || !a->own_entity)
    return;
  const MvUnit *u = ecs_component_get(a->world, a->own_entity, MvUnit);
  const MvPurse *purse = ecs_component_get(a->world, a->own_entity, MvPurse);
  if (!u || !purse)
    return;
  f32 x = 0.05f * cw + (a->gossip || a->vendor_open ? 370.0f : 0.0f);
  ui_element({.id = ui_id("MvWindow"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x, m_maxf(126, 0.14f * ch)}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(a->window == MV_WIN_HELP ? 702.0f : 350.0f)}, .padding = {.left = 12, .right = 12, .top = 8, .bottom = 10}, .child_gap = 4},
              .background_color = {22, 43, 60, 246},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {140, 181, 193, 255}, .width = ui_border_all(1)}}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
      mv_line(str_format(ta, "%", fmt_cstr(mv_window_titles[a->window % ARRAY_SIZE(mv_window_titles)])), 17, (HzUIColor){255, 233, 187, 255});
      ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
      ui_element({.id = ui_id("MvWindowClose"), .layout = {.padding = {.left = 6, .right = 6}}}) {
        b32 hot = ui_hovered();
        mv_line(STR_FROM_CSTR("X"), 14, hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){200, 170, 120, 255});
        if (hot && a->clicked)
          a->window = MV_WIN_NONE;
      }
    }
    if (a->window == MV_WIN_CHARACTER)
      mv_character_page(a, ta, u, purse);
    else if (a->window == MV_WIN_SPELLBOOK)
      mv_spellbook_page(ta, u);
    else if (a->window == MV_WIN_QUESTS)
      mv_quest_page(ta, purse);
    else
      mv_help_page(ta);
  }
}

// a button's name and key over it while the pointer rests there, growing away from the screen edge it sits on
hz_internal void mv_button_tip(Allocator *ta, Clay_ElementId id, String text, b32 left_edge) {
  ui_element({.id = id,
              .floating = {.attach_to = UI_ATTACH_TO_PARENT, .z_index = 20,
                           .attach_points = left_edge ? (HzUIFloatingAttachPoints){.element = UI_ATTACH_POINT_LEFT_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP}
                                                      : (HzUIFloatingAttachPoints){.element = UI_ATTACH_POINT_RIGHT_BOTTOM, .parent = UI_ATTACH_POINT_RIGHT_TOP},
                           .offset = {0.0f, -6.0f}},
              .layout = {.padding = {.left = 8, .right = 8, .top = 4, .bottom = 4}},
              .background_color = {18, 38, 56, 248},
              .corner_radius = ui_corner_radius(3),
              .border = {.color = {117, 162, 178, 255}, .width = ui_border_all(1)}}) {
    mv_line(text, 13, (HzUIColor){255, 255, 255, 255});
  }
  UNUSED(ta);
}
