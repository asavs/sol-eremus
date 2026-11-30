// Kaigen Online's HUD panel over multiplayer's session: status, invite, a pending invite

hz_internal b32 mv_online_button(MvApp *a, u32 id, String label) {
  b32 hit = false;
  ui_element({.id = ui_idi("MvOnlineBtn", id),
              .layout = {.padding = {.left = 8, .right = 8, .top = 2, .bottom = 2}},
              .background_color = ui_hovered() ? (HzUIColor){70, 54, 26, 255} : (HzUIColor){40, 32, 20, 255},
              .corner_radius = ui_corner_radius(3),
              .border = {.color = {196, 150, 64, 255}, .width = ui_border_all(1)}}) {
    mv_line(label, 13, ui_hovered() ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){255, 215, 120, 255});
    hit = ui_hovered() && a->clicked;
  }
  return hit;
}

// top centre while Kaigen Online is on: who is signed in, the session's state, the host's invite and a friend's invite to join
hz_internal void mv_online_panel(MvApp *a, Allocator *ta, f32 cw) {
  OnlineGame *og = multiplayer_online(a->ng);
  OnlineGameState st = og ? online_game_state(og) : ONLINE_GAME_OFF;
  if (st == ONLINE_GAME_OFF)
    return;
  OnlinePlayer me;
  b32 signed_in = online_player(online_game_services(og), &me);
  String status = multiplayer_status(a->ng), invite = multiplayer_invite(a->ng, ta), session, from;
  b32 pending = st == ONLINE_GAME_WAITING && online_game_invite_pending(og, &session, &from);
  HzUIColor ink = {235, 228, 210, 255}, dim = {170, 165, 150, 255};
  ui_element({.id = ui_id("MvOnline"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT, .attach_points = {.element = UI_ATTACH_POINT_CENTER_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP}, .offset = {cw * 0.5f, 6.0f}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .padding = {.left = 10, .right = 10, .top = 4, .bottom = 5}, .child_gap = 3, .child_alignment = {.x = UI_ALIGN_X_CENTER}},
              .background_color = {14, 16, 24, 200},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {120, 100, 62, 220}, .width = ui_border_all(1)}}) {
    if (signed_in && st == ONLINE_GAME_HOSTING)
      mv_line(str_format(ta, "Kaigen Online: % hosts Hearthvale, % connected", fmt_str(me.display_name), fmt_u32(multiplayer_players(a->ng))), 13, ink);
    else if (signed_in && st == ONLINE_GAME_PLAYING)
      mv_line(str_format(ta, "Kaigen Online: % in Hearthvale", fmt_str(me.display_name)), 13, ink);
    if (status.len)
      mv_line(status, 13, st == ONLINE_GAME_FAILED ? (HzUIColor){255, 120, 100, 255} : dim);
    if (invite.len && st != ONLINE_GAME_ENDING)
      ui_element({.layout = {.child_gap = 8, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
        mv_line(str_format(ta, "Invite: %", fmt_str(invite)), 13, (HzUIColor){255, 215, 120, 255});
        if (mv_online_button(a, 0, STR_FROM_CSTR("Copy")))
          os_clipboard_set_text(invite.value, invite.len);
      }
    if (pending)
      ui_element({.layout = {.child_gap = 8, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
        mv_line(str_format(ta, "% invited you", fmt_str(from)), 13, (HzUIColor){255, 220, 90, 255});
        if (mv_online_button(a, 1, STR_FROM_CSTR("Join")))
          online_game_join(og, session, from);
      }
  }
}
