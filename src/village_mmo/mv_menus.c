// The bags, the game menu (Esc) and its settings: the windows a player opens with B, Esc and the bag button


#define MV_BAG_COLS 4u

// a button of the menus: hover lights it, a left click returns true
hz_internal b32 mv_menu_button(MvApp *a, u32 id, String label, f32 width) {
  b32 hit = false;
  ui_element({.id = ui_idi("MvMenuBtn", id),
              .layout = {.sizing = {.width = ui_sizing_fixed(width), .height = ui_sizing_fixed(28.0f)}, .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
              .background_color = ui_hovered() ? (HzUIColor){120, 30, 24, 255} : (HzUIColor){90, 20, 16, 255},
              .corner_radius = ui_corner_radius(3),
              .border = {.color = {200, 170, 90, 255}, .width = ui_border_all(1)}}) {
    mv_line(label, 14, (HzUIColor){255, 209, 0, 255});
    hit = ui_hovered() && a->clicked;
  }
  return hit;
}

// one item's use, as the tooltip says it
hz_internal String mv_item_use_text(Allocator *ta, u32 item) {
  u32 kind = mv_items[item].kind;
  if (kind == 1u)
    return str_format(ta, "Use: restores % health over % sec. Must remain seated.", fmt_i32(MV_FOOD_HP), fmt_u32(MV_EAT_SECONDS));
  if (kind == 2u)
    return str_format(ta, "Use: restores % mana over % sec. Must remain seated.", fmt_i32(MV_DRINK_MANA), fmt_u32(MV_EAT_SECONDS));
  return STR_FROM_CSTR("");
}

// the backpack: 16 slots, the money under them; right-click uses food and drink, or sells to an open vendor
hz_internal void mv_bags_window(MvApp *a, Allocator *ta, f32 cw, f32 ch) {
  if (!a->bags_open || !a->own_entity)
    return;
  const MvPurse *purse = ecs_component_get(a->world, a->own_entity, MvPurse);
  if (!purse)
    return;
  u32 hot_slot = MV_BAG_SLOTS;
  ui_element({.id = ui_id("MvBags"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_RIGHT_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {cw - 0.02f * cw, ch - 0.11f * ch}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .padding = {.left = 8, .right = 8, .top = 6, .bottom = 8}, .child_gap = 4},
              .background_color = {14, 16, 24, 240},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(1)}}) {
    mv_line(STR_FROM_CSTR("Backpack"), 15, (HzUIColor){240, 220, 150, 255});
    for (u32 r = 0; r < MV_BAG_SLOTS / MV_BAG_COLS; r++) {
      ui_element({.layout = {.child_gap = 4}}) {
        for (u32 c = 0; c < MV_BAG_COLS; c++) {
          u32 s = r * MV_BAG_COLS + c, item = purse->item[s];
          ui_element({.id = ui_idi("MvBagSlot", s),
                      .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(64.0f), .height = ui_sizing_fixed(44.0f)}, .padding = {.left = 3, .right = 3, .top = 2, .bottom = 2},
                                 .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                      .background_color = ui_hovered() && item ? (HzUIColor){52, 46, 34, 255} : (HzUIColor){26, 22, 18, 235},
                      .border = {.color = {120, 100, 62, 255}, .width = ui_border_all(1)}}) {
            if (!item)
              continue;
            if (ui_hovered())
              hot_slot = s;
            String name = str_format(ta, "%", fmt_cstr(mv_items[item].name));
            String first = name;
            for (u32 k = 0; k < name.len; k++)
              if (name.value[k] == ' ') {
                first.len = k;
                break;
              }
            mv_line(first, 11, mv_items[item].kind ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){170, 170, 170, 255});
            mv_line(str_format(ta, "x%", fmt_u32(purse->count[s])), 11, (HzUIColor){255, 215, 120, 255});
          }
        }
      }
    }
    mv_line(str_format(ta, "Money: %", fmt_str(mv_money(ta, purse->copper))), 13, (HzUIColor){255, 215, 120, 255});
    if (hot_slot < MV_BAG_SLOTS) {
      u32 item = purse->item[hot_slot];
      ui_element({.id = ui_id("MvBagTip"), // floating over the bag's top edge: the slots never move under the pointer
                  .floating = {.attach_to = UI_ATTACH_TO_PARENT, .attach_points = {.element = UI_ATTACH_POINT_RIGHT_BOTTOM, .parent = UI_ATTACH_POINT_RIGHT_TOP}, .offset = {0.0f, -4.0f}},
                  .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(300.0f)}, .padding = {.left = 8, .right = 8, .top = 6, .bottom = 6}, .child_gap = 2},
                  .background_color = {10, 12, 20, 245},
                  .corner_radius = ui_corner_radius(4),
                  .border = {.color = {120, 120, 140, 255}, .width = ui_border_all(1)}}) {
        mv_line(str_format(ta, "% (x%)", fmt_cstr(mv_items[item].name), fmt_u32(purse->count[hot_slot])), 13, (HzUIColor){255, 255, 255, 255});
        if (a->vendor_open)
          mv_line(str_format(ta, "Right-click to sell for %", fmt_str(mv_money(ta, mv_items[item].sell))), 12, (HzUIColor){150, 220, 150, 255});
        else if (mv_items[item].kind)
          ui_text(mv_text(mv_item_use_text(ta, item)), ui_text_config({.fontSize = 12, .textColor = (HzUIColor){30, 255, 0, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
        else
          mv_line(str_format(ta, "Sell price: %", fmt_str(mv_money(ta, mv_items[item].sell))), 12, (HzUIColor){200, 200, 200, 255});
      }
      if (a->rclicked) {
        if (a->vendor_open) {
          a->cmd.trade_op = MV_TRADE_SELL;
          a->cmd.trade_arg = hot_slot;
        } else if (mv_items[item].kind) {
          a->cmd.use_slot = hot_slot + 1u;
        }
      }
    }
  }
}

// Esc with nothing else to close: the game menu, and its settings page
hz_internal void mv_game_menu(MvApp *a, Allocator *ta, f32 cw, f32 ch) {
  if (!a->menu)
    return;
  ui_element({.id = ui_id("MvMenu"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {cw * 0.5f, ch * 0.42f}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .padding = {.left = 16, .right = 16, .top = 12, .bottom = 14}, .child_gap = 8, .child_alignment = {.x = UI_ALIGN_X_CENTER}},
              .background_color = {14, 16, 24, 245},
              .corner_radius = ui_corner_radius(5),
              .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(2)}}) {
    if (a->menu == 1u) {
      mv_line(STR_FROM_CSTR("Game Menu"), 18, (HzUIColor){255, 209, 0, 255});
      if (mv_menu_button(a, 0, STR_FROM_CSTR("Settings"), 200.0f))
        a->menu = 2u;
      if (multiplayer_online(a->ng) && online_game_state(multiplayer_online(a->ng)) == ONLINE_GAME_ENDING)
        mv_line(STR_FROM_CSTR("Ending the session..."), 14, (HzUIColor){230, 230, 230, 255});
      else if (mv_menu_button(a, 1, STR_FROM_CSTR("Exit Game"), 200.0f))
        multiplayer_quit(a->ng);
      if (mv_menu_button(a, 2, STR_FROM_CSTR("Return to Game"), 200.0f))
        a->menu = 0u;
    } else {
      mv_line(STR_FROM_CSTR("Settings"), 18, (HzUIColor){255, 209, 0, 255});
      ui_element({.layout = {.child_gap = 8, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
        mv_line(str_format(ta, "Master volume: %%", fmt_u32((u32)(a->volume * 100.0f + 0.5f)), fmt_char('%')), 14, (HzUIColor){230, 230, 230, 255});
        if (mv_menu_button(a, 10, STR_FROM_CSTR("-"), 28.0f))
          a->volume = m_maxf(0.0f, a->volume - 0.1f);
        if (mv_menu_button(a, 11, STR_FROM_CSTR("+"), 28.0f))
          a->volume = m_minf(1.0f, a->volume + 0.1f);
      }
      ui_element({.layout = {.child_gap = 8, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
        mv_line(str_format(ta, "Mouse look speed: %", fmt_f32_p(a->look_speed, 1)), 14, (HzUIColor){230, 230, 230, 255});
        if (mv_menu_button(a, 12, STR_FROM_CSTR("-"), 28.0f))
          a->look_speed = m_maxf(0.2f, a->look_speed - 0.2f);
        if (mv_menu_button(a, 13, STR_FROM_CSTR("+"), 28.0f))
          a->look_speed = m_minf(3.0f, a->look_speed + 0.2f);
      }
      ui_element({.layout = {.child_gap = 8, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
        mv_line(str_format(ta, "Name plates: %", fmt_cstr(a->plates_off ? "Off" : "On")), 14, (HzUIColor){230, 230, 230, 255});
        if (mv_menu_button(a, 14, a->plates_off ? STR_FROM_CSTR("Show") : STR_FROM_CSTR("Hide"), 60.0f))
          a->plates_off = !a->plates_off;
      }
      if (mv_menu_button(a, 15, STR_FROM_CSTR("Done"), 200.0f))
        a->menu = 1u;
    }
  }
  if (a->snd)
    audio_bus_set_volume(&a->snd->sys, AUDIO_BUS_MASTER, a->volume);
}

// the windows that take the pointer's clicks
// the chat frame: its log, its tabs and its input line
hz_internal b32 mv_pointer_on_chat(void) {
  return ui_pointer_over(ui_id("MvChatLog")) || ui_pointer_over(ui_id("MvChatInput")) || ui_pointer_over(ui_idi("MvChatTab", 0)) || ui_pointer_over(ui_idi("MvChatTab", 1));
}

hz_internal b32 mv_pointer_on_micro(void) {
  for (u32 i = 0; i < 5u; i++)
    if (ui_pointer_over(ui_idi("MvMicro", i)))
      return true;
  return false;
}

hz_internal b32 mv_pointer_on_window(void) {
  return mv_pointer_on_chat() || ui_pointer_over(ui_id("MvGossip")) || ui_pointer_over(ui_id("MvVendor")) || ui_pointer_over(ui_id("MvBags")) || ui_pointer_over(ui_id("MvMenu")) ||
         ui_pointer_over(ui_idi("MvMiniZoom", 0)) || ui_pointer_over(ui_idi("MvMiniZoom", 1)) || ui_pointer_over(ui_idi("MvSlot", 1)) || ui_pointer_over(ui_idi("MvSlot", 2)) ||
         ui_pointer_over(ui_idi("MvSlot", 3)) || ui_pointer_over(ui_idi("MvBag", 0)) || ui_pointer_over(ui_id("MvWindow")) || ui_pointer_over(ui_idi("MvQuestBarBtn", 0)) ||
         ui_pointer_over(ui_idi("MvQuestBarBtn", 1)) || ui_pointer_over(ui_idi("MvChatBtn", 0)) || ui_pointer_over(ui_idi("MvChatBtn", 1)) || mv_pointer_on_micro();
}
