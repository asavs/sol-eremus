#ifndef FLYFF_UI_KEY_MESSAGES_H
#define FLYFF_UI_KEY_MESSAGES_H

// The edit's child focus persists in its frame; GetWndEditCtrl clears on frame blur (WndBase.cpp:1675–97; WndEditCtrl.cpp:1300–12).
static b32 ff_ui_item_edit(const FlyffRuntime *s) {
  return s->items.typing && s->applets.focus > 0 && s->applets.focus == ff_item_edit_prompt(&s->applets);
}

// IsOpenModalWnd checks the focused frame's WBS_MODAL (WndBase.cpp:2123–26). KillWindow also captures the stat confirm.
static FfKeyOwner ff_ui_key_owner(const FlyffRuntime *s) {
  const FfApplets *a = &s->applets;
  i32 focus = ff_applet_find_open(a, a->focus, NULL);
  if (a->chat_return || ff_applet_find_open(a, FF_APP_MESSAGEBOX, NULL) >= 0 ||
      ff_party_ui_holds(&s->party, &s->seen.said.party) ||
      ff_applet_find_open(a, ff_build_window("APP_STATE_CONFIRM"), NULL) >= 0 ||
      (focus >= 0 && ff_applet_windows[focus].modal)) return FF_KEY_MODAL;
  if (s->hud.confirm_reset || s->play.hp <= 0) return FF_KEY_WORLD;
  if (ff_ui_item_edit(s)) return FF_KEY_EDITOR;
  if (a->typing) return FF_KEY_CHAT;
  return a->focus == 1014 ? FF_KEY_CHAT_FRAME : FF_KEY_WORLD;
}

// Focus belongs to the clicked frame or its child, never to a window merely under the pointer (WndBase.cpp:953–75).
static void ff_ui_key_focus(FlyffRuntime *s, f32 x, f32 y, FfKeyOwner owner) {
  FfApplets *a = &s->applets;
  i32 top = ff_applet_top(a, x, y);
  if (a->chat_return) return;
  if (owner == FF_KEY_MODAL && (top < 0 || ff_applet_windows[top].id != a->focus)) return;
  if (top >= 0) ff_applet_raise(a, top);
  ff_applet_focus(a, top >= 0 ? ff_applet_windows[top].id : -1);
  a->typing = a->focus == 1014 && ff_applet_inside(ff_applet_chat_entry(a, ff_applet_frame(a, top)), x, y);
  if (a->focus == FF_APP_CONFIRM_BANK && ff_item_hit(a, a->focus, "WIDC_EDIT1", x, y))
    ff_item_ui_type(&s->items, a);
  if (a->focus == FF_APP_BANK_PASSWORD) {
    static const char *const fields[] = {"WIDC_EDIT1", "WIDC_EDIT2", "WIDC_EDIT3"};
    for (i32 i = s->items.pin_change ? 0 : 1; i < 3; ++i)
      if (ff_item_hit(a, a->focus, fields[i], x, y)) {
        s->items.pin_field = i;
        ff_item_ui_type(&s->items, a);
      }
  }
}

enum { FF_UI_CLOSE = -1, FF_UI_APPLY = -2, FF_UI_PARTY_YES = -3, FF_UI_PARTY_NO = -4,
       FF_UI_MENU = -5, FF_UI_START = -6, FF_UI_PREV_PAGE = -7, FF_UI_NEXT_PAGE = -8 };

// Native child controls keep their identity from down until up (WndControl.cpp:612–615,647–655).
static i32 ff_ui_control_at(FlyffRuntime *s, i32 *window, f32 w, f32 h, b32 taskbar) {
  FfApplets *a = &s->applets;
  f32 x = s->input.mouse_pos.x, y = s->input.mouse_pos.y;
  if (ff_party_ui_holds(&s->party, &s->seen.said.party)) {
    FfAppletRect r = ff_party_confirm_rect(w, h);
    if (ff_applet_inside(ff_party_yes_rect(r), x, y)) return FF_UI_PARTY_YES;
    if (ff_applet_inside(ff_party_no_rect(r), x, y)) return FF_UI_PARTY_NO;
    return 0;
  }
  i32 slot = ff_applet_top(a, x, y);
  if (taskbar && ff_ui_key_owner(s) != FF_KEY_MODAL) {
    if (a->menu) return FF_UI_MENU;
    if ((slot < 0 || ff_applet_windows[slot].owned) && ff_applet_find_open(a,228,NULL) < 0) {
      i32 button = ff_hud_button_at(&s->hud,&s->input,w,h);
      if (button >= 1 && button <= 3) return FF_UI_START - (button-1);
    }
  }
  if (slot < 0 || a->chat_return) return 0;
  const FfAppletWindow *win = &ff_applet_windows[slot];
  *window = win->id;
  FfAppletRect f = ff_applet_frame(a, slot);
  if (ff_applet_inside(ff_applet_close_rect(f), x, y)) return FF_UI_CLOSE;
  if (!ff_applet_strcmp(win->symbol, "APP_CHARACTER3")) {
    FfAppletRect r = ff_build_stat_rect(112);
    return ff_applet_inside(ff_applet_at(f, r.x, r.y, r.w, r.h), x, y) ? FF_UI_APPLY : 0;
  }
  b32 skill = !ff_applet_strcmp(win->symbol, "APP_SKILL3");
  if (!skill && win->id != FF_APP_MESSAGEBOX && win->id != FF_APP_CONFIRM_BANK &&
      win->id != FF_APP_BANK_PASSWORD && win->id != FF_APP_TRADE_GOLD &&
      win->id != FF_APP_CONFIRM_BUY && win->id != FF_APP_CONFIRM_SELL &&
      ff_applet_strcmp(win->symbol, "APP_STATE_CONFIRM") && ff_applet_strcmp(win->symbol, "APP_QUEITMWARNING")) return 0;
  for (u32 i = 0; i < ARRAY_SIZE(ff_applet_controls); ++i) {
    const FfAppletControl *c = &ff_applet_controls[i];
    if (c->window != win->id || c->kind != 3 || (skill && ff_applet_strcmp(c->symbol, "WIDC_BUTTON4"))) continue;
    FfAppletRect r = c->rect;
    if (ff_applet_inside(ff_applet_at(f, r.x, r.y, r.w, r.h), x, y)) return (i32)i + 1;
  }
  return 0;
}

static b32 ff_ui_pointer_button(FlyffRuntime *s, b32 down, f32 w, f32 h, b32 taskbar) {
  FfItemUi *u = &s->items;
  FfApplets *a = &s->applets;
  f32 x = s->input.mouse_pos.x, y = s->input.mouse_pos.y;
  i32 window = 0, control = ff_ui_control_at(s,&window,w,h,taskbar);
  if (down) {
    if (control != FF_UI_MENU) ff_ui_key_focus(s,x,y,ff_ui_key_owner(s));
    s->applets.pushed_window = control && window == s->applets.focus ? window : 0;
    u->pushed_control = control;
    if (control) {
      ++u->used_down;
      if (control == FF_UI_MENU) ff_applet_menu_press(a,ff_applet_menu_at(h,x,y));
      if (control <= FF_UI_START) s->hud.down = 1 + FF_UI_START - control;
      if (window == ff_item_edit_prompt(&s->applets) && window) u->typing = false;
    }
    return control != 0;
  }
  if (!u->pushed_control) {
    if (u->press_src == FF_ITEM_SRC_NONE) return false;
    if (ff_ui_key_owner(s) == FF_KEY_MODAL) u->press_src = FF_ITEM_SRC_NONE;
    else ff_item_ui_release(u,&s->applets,&s->play,s->input.mouse_pos.x,s->input.mouse_pos.y,w,h);
    ++u->used_up;
    return true;
  }
  b32 clicked = control == u->pushed_control && window == s->applets.pushed_window;
  if (u->pushed_control <= FF_UI_START) s->hud.down = 0;
  u->pushed_control = 0;
  s->applets.pushed_window = 0;
  ++u->used_up;
  if (!clicked || control == FF_UI_MENU) return true;
  if (control == FF_UI_START) ff_applet_start_menu(a);
  else if (control == FF_UI_PREV_PAGE || control == FF_UI_NEXT_PAGE)
    s->hud.page = (s->hud.page + (control == FF_UI_NEXT_PAGE ? 1 : 7)) % 8;
  else if (control == FF_UI_PARTY_YES || control == FF_UI_PARTY_NO)
    ff_party_confirm_answer(&s->party.confirm, &s->seen.said.party, &s->asks, control == FF_UI_PARTY_YES);
  else if (ff_build_click(&s->build, a, &s->play, x, y)) return true;
  else if (control == FF_UI_CLOSE || window == FF_APP_MESSAGEBOX) ff_applets_close(a, window);
  else ff_item_ui_click_confirm(u, a, &s->play, &s->hud, window, x, y);
  return true;
}

// Dispatch the focused edit/window first, then report whether Neuz forwards this message to CWndWorld.
static b32 ff_ui_key_message(FlyffRuntime *s, const AppInputEvent *e, f32 w, f32 h, b32 taskbar) {
  FfApplets *a = &s->applets;
  FfKeyOwner owner = ff_ui_key_owner(s);
  b32 down = e->type == INPUT_EVENT_KEYDOWN, character = e->type == INPUT_EVENT_CHAR;
  if (!down && !character && e->type != INPUT_EVENT_KEYUP) return owner != FF_KEY_MODAL;
  u32 key = character ? KEY_MAX : (u32)e->key.type;
  if (!character && key >= KEY_MAX) return false;
  if (ff_pointer_key(key)) {
    if (down && !s->hud.confirm_reset && s->play.hp > 0) {
      ff_applets_place(a, w, h);
      if (key != MOUSE_LEFT && !a->menu) ff_ui_key_focus(s,s->input.mouse_pos.x,s->input.mouse_pos.y,owner);
    }
    if (key == MOUSE_LEFT && !s->hud.confirm_reset && s->play.hp > 0 && ff_ui_pointer_button(s,down,w,h,taskbar)) return false;
    if (down && ff_applets_over(a, &s->input, w, h)) return false;
    return owner != FF_KEY_MODAL;
  }
  b32 pass = !character && ff_world_key(owner, key);
  if (!down && !character) {
    if (key >= KEY_A && key <= KEY_Z) a->shortcut_keys &= ~(1u << (key - KEY_A));
    return pass;
  }
  b32 answer = down && (key == KEY_ENTER || key == KEY_ESCAPE);
  b32 yes = key == KEY_ENTER;
  // the host's auto-repeat is a down message for a key already down; only a new press opens the chat line
  b32 repeat = down && s->keys.held[key];
  if (a->chat_return) {
    if (character) ff_applet_chat_char(a, e->character.codepoint);
    else if (yes) {
      ff_applet_chat_key(a, key);
      if (ff_applet_find_open(a, a->chat_return, NULL) >= 0) ff_applets_open(a, a->chat_return);
      a->chat_return = 0;
    } else if (key != KEY_ESCAPE) ff_applet_chat_key(a, key);
    return false;
  }
  i32 focus = ff_applet_find_open(a, a->focus, NULL);
  i32 state = ff_applet_find_open(a, ff_build_window("APP_STATE_CONFIRM"), NULL);
  // An already-open chat temporarily replaces a modal with no active edit (Neuz.cpp:1345–64; WndCommunication.cpp:850–56).
  if (yes && !repeat && state < 0 && focus >= 0 && ff_applet_windows[focus].modal && a->focus != FF_APP_TRADE_GOLD &&
      ff_applet_find_open(a, 1014, NULL) >= 0) {
    a->chat_return = a->focus;
    ff_applets_chat_open(a);
    return false;
  }
  if (ff_applet_find_open(a, FF_APP_MESSAGEBOX, NULL) >= 0) {
    if (answer) ff_applets_close(a, FF_APP_MESSAGEBOX);
    return false;
  }
  if (ff_party_ui_holds(&s->party, &s->seen.said.party)) {
    if (answer) ff_party_confirm_answer(&s->party.confirm, &s->seen.said.party, &s->asks, yes);
    return false;
  }
  if (s->hud.confirm_reset || s->play.hp <= 0) return !character;
  if (state >= 0) {
    if (answer) ff_build_answer(&s->build, a, &s->play, state, yes);
    return false;
  }
  u32 cp = character ? e->character.codepoint : 0;
  if (ff_ui_item_edit(s)) {
    ff_item_edit_message(&s->items, a, ff_item_edit_prompt(a), key, cp);
  } else if (a->typing) {
    if (character) ff_applet_chat_char(a, cp);
    else ff_applet_chat_key(a, key);
  } else if (down && owner != FF_KEY_MODAL) {
    if (key == KEY_ESCAPE && a->menu) a->menu = 0;
    else if (key == KEY_ESCAPE && ff_applet_find_open(a, 228, NULL) >= 0) ff_applets_close(a, 228);
    else if (key == KEY_ENTER) {
      if (!repeat) ff_applets_chat_open(a);
    } else if (key >= KEY_A && key <= KEY_Z) a->shortcut_keys |= 1u << (key - KEY_A);
  }
  // EN_RETURN runs first and the edit returns FALSE (WndEditCtrl.cpp:1690–1701); a modal opened by submit stops forwarding.
  if (down && yes) return ff_ui_key_owner(s) != FF_KEY_MODAL && owner != FF_KEY_MODAL;
  return pass;
}

// CWndTaskBar::Process reads each hotkey's level once, then clears it (WndTaskBar.cpp:2358–81).
static void ff_ui_applet_shortcuts(FlyffRuntime *s) {
  FfKeyOwner owner = ff_ui_key_owner(s);
  if (!s->keys.focus_lost && (owner == FF_KEY_WORLD || owner == FF_KEY_CHAT_FRAME)) {
    for (u32 key = KEY_A; key <= KEY_Z; ++key)
      if (s->applets.shortcut_keys & (1u << (key - KEY_A))) ff_applet_hotkey(&s->applets, key);
  }
  s->applets.shortcut_keys = 0;
}

static void ff_ui_pointer_only(InputSystem *in) {
  for (u32 key = 0; key < KEY_MAX; ++key)
    if (!ff_pointer_key(key)) in->buttons[key] = (AppButton){0};
  in->chars_len = 0;
}
#endif
