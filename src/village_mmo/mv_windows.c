// The micro-menu's windows: the character (what the hero wears, its stats), the spellbook, the quest log and the help; C, P, L and H open them too

hz_internal void mv_window_toggle(MvApp *a, u32 w) { a->window = a->window == w ? MV_WIN_NONE : w; }

hz_global const char *const mv_window_titles[] = {"", "Character", "Spellbook", "Quest Log", "Help"};

hz_internal const char *mv_class_name(u32 class_id) { return class_id == MV_MAGE ? "Mage" : "Warrior"; }

hz_internal void mv_win_heading(String s) { mv_line(s, 15, (HzUIColor){240, 220, 150, 255}); }

// a label at the left and its value at the right of the window's width
hz_internal void mv_win_row(String label, String value, HzUIColor value_color) {
  ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_gap = 8}}) {
    mv_line(label, 13, (HzUIColor){200, 200, 210, 255});
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
    mv_line(value, 13, value_color);
  }
}

hz_internal void mv_win_text(String s, u16 size, HzUIColor c) { ui_text(mv_text(s), ui_text_config({.fontSize = size, .textColor = c, .wrapMode = UI_TEXT_WRAP_WORDS})); }

// the hero's gear: the hero body's own clothes, and the class's weapons as its hands hold them (mv_weapon_paths)
hz_global const char *const mv_gear_slots[6] = {"Head", "Chest", "Legs", "Feet", "Main hand", "Off hand"};
hz_global const char *const mv_gear[MV_CLASS_COUNT][6] = {{"", "Blue tunic", "Trousers", "Leather boots", "Sword", "Shield"}, {"", "Blue tunic", "Trousers", "Leather boots", "Staff", ""}};

hz_internal void mv_character_page(MvApp *a, Allocator *ta, const MvUnit *u, const MvPurse *purse) {
  const MvLook *look = ecs_component_get(a->world, a->own_entity, MvLook);
  String name = look ? mv_who(a->world, a->own_entity, look) : STR_FROM_CSTR("You");
  mv_line(str_format(ta, "%", fmt_str(name)), 16, (HzUIColor){255, 209, 0, 255});
  mv_line(str_format(ta, "Level % %", fmt_u32(u->level), fmt_cstr(mv_class_name(u->class_id))), 13, (HzUIColor){230, 230, 235, 255});
  HzUIColor worn = {255, 255, 255, 255}, empty = {120, 120, 130, 255};
  mv_win_heading(STR_FROM_CSTR("Equipment"));
  for (u32 i = 0; i < ARRAY_SIZE(mv_gear_slots); i++) {
    const char *g = mv_gear[u->class_id == MV_MAGE][i];
    mv_win_row(str_format(ta, "%", fmt_cstr(mv_gear_slots[i])), g[0] ? str_format(ta, "%", fmt_cstr(g)) : STR_FROM_CSTR("Empty"), g[0] ? worn : empty);
  }
  mv_win_heading(STR_FROM_CSTR("Stats"));
  HzUIColor val = {255, 255, 255, 255};
  mv_win_row(STR_FROM_CSTR("Health"), str_format(ta, "% / %", fmt_i32(u->hp), fmt_i32(u->hp_max)), val);
  mv_win_row(u->class_id == MV_MAGE ? STR_FROM_CSTR("Mana") : STR_FROM_CSTR("Rage"), str_format(ta, "% / %", fmt_i32(u->power), fmt_i32(u->power_max)), val);
  f32 ap = mv_attack_power(u->class_id, u->level), speed = mv_weapon_speed(u->class_id), bonus = ap / 14.0f * speed;
  mv_win_row(STR_FROM_CSTR("Attack power"), str_format(ta, "%", fmt_u32((u32)ap)), val);
  mv_win_row(STR_FROM_CSTR("Damage"), str_format(ta, "% - %", fmt_i32(mv_weapon_lo(u->class_id) + (i32)bonus), fmt_i32(mv_weapon_hi(u->class_id) + (i32)bonus)), val);
  mv_win_row(STR_FROM_CSTR("Attack speed"), str_format(ta, "% sec", fmt_f32_p(speed, 1)), val);
  u32 need = u->level < 10u ? mv_xp_to_next[u->level - 1u] : 0u;
  mv_win_row(STR_FROM_CSTR("Experience"), need ? str_format(ta, "% / %", fmt_u32(purse->xp), fmt_u32(need)) : STR_FROM_CSTR("Highest level"), (HzUIColor){196, 140, 255, 255});
  if (purse->rested)
    mv_win_row(STR_FROM_CSTR("Rested"), str_format(ta, "%", fmt_u32(purse->rested)), (HzUIColor){120, 170, 255, 255});
  mv_win_row(STR_FROM_CSTR("Money"), mv_money(ta, purse->copper), (HzUIColor){255, 215, 120, 255});
}

// the class's skills as the trainer lists them: known from their level, with what each costs and does
hz_internal void mv_spellbook_page(Allocator *ta, const MvUnit *u) {
  mv_line(str_format(ta, "% skills", fmt_cstr(mv_class_name(u->class_id))), 15, (HzUIColor){240, 220, 150, 255});
  const char *res = u->class_id == MV_MAGE ? "mana" : "rage";
  for (u32 ab = 1; ab < MV_AB_AUTO; ab++) {
    const MvAbilityDef *d = &mv_abilities[ab];
    if (d->class_id != u->class_id)
      continue;
    b32 known = u->level >= d->level;
    ui_element({.id = ui_idi("MvSpell", ab), .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_grow(0)}, .padding = {.top = 4, .bottom = 4}, .child_gap = 1}}) {
      mv_win_row(str_format(ta, "%", fmt_cstr(d->name)), known ? STR_FROM_CSTR("Known") : str_format(ta, "Level %", fmt_u32(d->level)),
                 known ? (HzUIColor){120, 230, 120, 255} : (HzUIColor){255, 90, 80, 255});
      String cast = d->cast_ticks ? str_format(ta, "% sec cast", fmt_f32_p((f32)d->cast_ticks / (f32)MV_TICK_HZ, 1)) : STR_FROM_CSTR("Instant");
      String range = d->melee ? STR_FROM_CSTR("melee") : str_format(ta, "% yd", fmt_u32((u32)d->range_yd));
      String cost = d->cost ? str_format(ta, "% %, ", fmt_i32(d->cost), fmt_cstr(res)) : STR_FROM_CSTR("");
      String cd = d->cd_ticks ? str_format(ta, ", % sec cooldown", fmt_u32(d->cd_ticks / MV_TICK_HZ)) : STR_FROM_CSTR("");
      String dmg = d->dmg_max ? (d->dmg_min == d->dmg_max ? str_format(ta, ", % damage", fmt_i32(d->dmg_max)) : str_format(ta, ", %-% damage", fmt_i32(d->dmg_min), fmt_i32(d->dmg_max))) : STR_FROM_CSTR("");
      mv_line(str_format(ta, "%%, %%%", fmt_str(cost), fmt_str(cast), fmt_str(range), fmt_str(cd), fmt_str(dmg)), 12, (HzUIColor){180, 180, 190, 255});
    }
  }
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
      mv_line(str_format(ta, "%", fmt_cstr(qr->title)), 15, (HzUIColor){255, 209, 0, 255});
      mv_win_text(cstr_to_str(qr->text), 13, (HzUIColor){230, 230, 235, 255});
      mv_line(st == MV_QUEST_MET ? str_format(ta, "%: %/% (Complete): return to %", fmt_cstr(qr->goal), fmt_u32(qr->need), fmt_u32(qr->need), fmt_cstr(mv_npcs[qr->giver % MV_NPC_COUNT].name))
                                 : str_format(ta, "%: %/%", fmt_cstr(qr->goal), fmt_u32(purse->quest_kills[q]), fmt_u32(qr->need)),
              13, st == MV_QUEST_MET ? (HzUIColor){120, 230, 120, 255} : (HzUIColor){236, 230, 214, 255});
      mv_line(str_format(ta, "Rewards: % experience, %", fmt_u32(qr->xp), fmt_str(mv_money(ta, qr->copper))), 12, (HzUIColor){150, 220, 150, 255});
    }
  }
  if (!shown)
    mv_line(STR_FROM_CSTR("You have no quests. Look for a (!) over a villager."), 13, (HzUIColor){200, 200, 210, 255});
  for (u32 q = 0; q < MV_QUEST_COUNT; q++)
    if (purse->quest_state[q] == MV_QUEST_DONE)
      mv_line(str_format(ta, "% (completed)", fmt_cstr(mv_quests[q].title)), 13, (HzUIColor){150, 150, 160, 255});
}

hz_global const char *const mv_help_keys[][2] = {{"W / S", "run forward / back"}, {"A / D", "turn (strafe with the right button held)"}, {"Q / E", "strafe"}, {"Space", "jump"},
                                                 {"Left Ctrl", "walk"}, {"Right mouse", "steer and look; click an NPC to talk"}, {"Both buttons", "run forward"}, {"Mouse wheel", "zoom"},
                                                 {"Tab", "target the next enemy"}, {"X", "attack"}, {"1 - 3", "your skills"}, {"F", "talk, loot"}, {"Enter", "chat"},
                                                 {"B", "backpack"}, {"C / P / L / H", "character, spellbook, quest log, help"}, {"Esc", "close a window, then the game menu"}};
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
                           .offset = {x, 0.14f * ch}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(a->window == MV_WIN_HELP ? 702.0f : 350.0f)}, .padding = {.left = 12, .right = 12, .top = 8, .bottom = 10}, .child_gap = 4},
              .background_color = {14, 16, 24, 240},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(1)}}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
      mv_line(str_format(ta, "%", fmt_cstr(mv_window_titles[a->window % ARRAY_SIZE(mv_window_titles)])), 17, (HzUIColor){255, 209, 0, 255});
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
              .background_color = {10, 12, 20, 245},
              .corner_radius = ui_corner_radius(3),
              .border = {.color = {120, 120, 140, 255}, .width = ui_border_all(1)}}) {
    mv_line(text, 13, (HzUIColor){255, 255, 255, 255});
  }
  UNUSED(ta);
}
