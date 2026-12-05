#ifndef FF_GUIDE_APPLETS_H

#define FF_GUIDE_APPLETS_H

static u32 ff_applet_strcmp(const char *a, const char *b) {
  while (*a && *a == *b) { ++a; ++b; }
  return (u8)*a - (u8)*b;
}

static u32 ff_applet_strncmp(const char *a, const char *b, u32 n) {
  for (u32 i = 0; i < n; ++i) {
    if (a[i] != b[i]) return (u8)a[i] - (u8)b[i];
    if (!a[i]) return 0;
  }
  return 0;
}

// Native applet windows: resdata plates and control anchors, the procedural Start menu, the
// world-map overlay and the local chat entry. Include after play_hud.h.
// Contract: ~/.capy/work/guide-applets.md. Source: FlyFF-v15 937ca24f (_Interface).

// host probes supply their own allocator seam; the app uses the frame temp allocator
#ifndef FF_APPLET_ALLOC
#define FF_APPLET_ALLOC() tctx_temp_allocator(NULL)
#endif

typedef struct { i32 x,y,w,h; } FfAppletRect;
typedef struct {
  i32 id, key, plate, w, h, x, y, cw, ch, owned;
  const char *symbol, *title;
  b32 modal;
} FfAppletWindow;
typedef struct { i32 window, kind; FfAppletRect rect; const char *symbol, *caption; i32 tex[3]; } FfAppletControl;
typedef struct { const char *caption; i32 id; } FfAppletMenuItem;
typedef struct { const char *name; i32 count, tex; } FfAppletItem;

typedef struct {
  const char *name, *job, *area;
  i32 level, hp, mp, fp, max_hp, max_mp, max_fp,
      strength, stamina, dexterity, intelligence, stat_points, skill_points,
      attack_min, attack_max, defense, penya;
  i64 xp, next_xp;
  const FfAppletItem *items;
  i32 item_count;
  const char *const *motions;
  i32 motion_count;
  const char *weapon;
  i32 weapon_icon;
} FfAppletView;

#include "private/applets.inc"

enum { FF_APPLET_LINES = 64, FF_APPLET_HISTORY = 8, FF_APPLET_Z = 400 };

typedef struct {
  u32 open, shortcut_keys;
  i32 order[FF_APPLET_WINDOW_COUNT], depth, focus, pushed_window;
  i32 chat_return;
  f32 pos[FF_APPLET_WINDOW_COUNT][2];
  i32 menu, menu_hover, drag, event;
  f32 drag_off[2], mouse[2], vp[2];
  b32 placed;
  b32 typing;
  i32 history_count, history_at;
  char chat[121], history[FF_APPLET_HISTORY][121], submitted[121];
  b32 submitted_now;
  struct { char text[160]; u32 color; } lines[FF_APPLET_LINES];
  i32 line_count, line_first;
  FfPlayHud *hud;
} FfApplets;

static i32 ff_applet_slot(i32 id) {
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i)
    if (ff_applet_windows[i].id == id) return i;
  return -1;
}

static b32 ff_applet_is_open(const FfApplets *a, i32 slot) { return (a->open & (1u << slot)) != 0; }

// Condition (577) and Navigator (1000) are drawn by the HUD, so their frames are the HUD windows they appear in
static FfAppletRect ff_applet_frame(const FfApplets *a, i32 slot) {
  i32 id = ff_applet_windows[slot].id;
  if (ff_applet_windows[slot].owned && (id == 577 || id == 1000)) {
    FfPlayHudRect r = ff_hud_windows[id == 577 ? 0 : 2];
    if (r.anchor == UI_ATTACH_POINT_RIGHT_TOP) r.x += a->vp[0];
    if (r.anchor == UI_ATTACH_POINT_LEFT_BOTTOM) r.y += a->vp[1];
    return (FfAppletRect){(i32)r.x, (i32)r.y, (i32)r.w, (i32)r.h};
  }
  return (FfAppletRect){(i32)a->pos[slot][0],(i32)a->pos[slot][1],
                        ff_applet_windows[slot].w,ff_applet_windows[slot].h};
}

static b32 ff_applet_inside(FfAppletRect r, f32 x, f32 y) {
  return x >= (f32)r.x && y >= (f32)r.y && x < (f32)(r.x + r.w) && y < (f32)(r.y + r.h);
}

static FfAppletRect ff_applet_at(FfAppletRect r, i32 x, i32 y, i32 w, i32 h) {
  return (FfAppletRect){r.x + x, r.y + y, w, h};
}

// CWndNeuz titlebar: close is a 16x16 button, Replace() places it at (w - 16*n - 7, 4)
static FfAppletRect ff_applet_close_rect(FfAppletRect w) {
  return (FfAppletRect){w.x + w.w - 23, w.y + 4, 16, 16};
}

static i32 ff_applet_top(const FfApplets *a, f32 x, f32 y) {
  // WndBase.cpp:963–68 keeps pointer focus within the current modal, including the late window-control pass.
  i32 focus = ff_applet_slot(a->focus);
  if (focus >= 0 && ff_applet_is_open(a, focus) && (ff_applet_windows[focus].modal || a->chat_return))
    return ff_applet_inside(ff_applet_frame(a, focus), x, y) ? focus : -1;
  for (i32 i = a->depth - 1; i >= 0; --i)
    if (ff_applet_inside(ff_applet_frame(a, a->order[i]), x, y)) return a->order[i];
  return -1;
}

static i32 ff_applet_find_open(const FfApplets *a, i32 id, FfAppletRect *frame) {
  i32 slot = ff_applet_slot(id);
  if (slot < 0 || !ff_applet_is_open(a, slot)) return -1;
  if (frame) *frame = ff_applet_frame(a, slot);
  return slot;
}

static FfAppletRect ff_applet_menu_box(f32 vh) {
  return (FfAppletRect){0,(i32)vh - 48 - ff_applet_menu_size[1],ff_applet_menu_size[0],ff_applet_menu_size[1]};
}

static FfAppletRect ff_applet_menu_row(FfAppletRect menu, i32 i) {
  return (FfAppletRect){menu.x + ff_applet_menu_x, menu.y + ff_applet_menu_y + ff_applet_menu_pitch * i,
                        ff_applet_menu_w, ff_applet_menu_h};
}

static void ff_applet_raise(FfApplets *a, i32 slot) {
  i32 at = -1;
  for (i32 i = 0; i < a->depth; ++i) if (a->order[i] == slot) { at = i; break; }
  if (at < 0) {
    if (a->depth < FF_APPLET_WINDOW_COUNT) a->order[a->depth++] = slot;
    return;
  }
  for (i32 i = at; i + 1 < a->depth; ++i) a->order[i] = a->order[i + 1];
  a->order[a->depth - 1] = slot;
}

static void ff_applet_notify(FfApplets *a, i32 id) {
  a->event = id;
  if (a->hud) { a->hud->applet_created = id; ++a->hud->applet_serial; }
}

static void ff_applets_attach(FfApplets *a, FfPlayHud *hud) { a->hud = hud; }

static void ff_applets_start(FfApplets *a) {
  FfPlayHud *hud = a->hud;
  *a = (FfApplets){.hud = hud, .focus = -1, .event = -1, .menu_hover = -1};
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i)
    a->pos[i][0] = (f32)ff_applet_windows[i].x, a->pos[i][1] = (f32)ff_applet_windows[i].y;
  // the client creates Condition and Navigator on entering the field; both stay HUD-drawn
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i)
    if (ff_applet_windows[i].owned) {
      a->open |= 1u << i;
      a->order[a->depth++] = i;
      ff_applet_notify(a, ff_applet_windows[i].id);
    }
}

// the catalog anchors a window's x/y at a viewport edge when negative (right/bottom)
static void ff_applets_place(FfApplets *a, f32 w, f32 h) {
  if (a->placed && a->vp[0] == w && a->vp[1] == h) return;
  if (!a->placed)
    for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) {
      if (a->pos[i][0] < 0) a->pos[i][0] += w;
      if (a->pos[i][1] < 0) a->pos[i][1] += h;
    }
  a->vp[0] = w, a->vp[1] = h, a->placed = true;
}

static void ff_applets_line(FfApplets *a, const char *text, u32 color) {
  if (!text || !*text) return;
  i32 slot;
  if (a->line_count < FF_APPLET_LINES) slot = (a->line_first + a->line_count++) % FF_APPLET_LINES;
  else { slot = a->line_first; a->line_first = (a->line_first + 1) % FF_APPLET_LINES; }
  cstr_copy_bounded(a->lines[slot].text, sizeof a->lines[slot].text, (CString)text, cstr_len(text));
  a->lines[slot].color = color;
}

static void ff_applet_focus(FfApplets *a, i32 id) {
  if (id != a->focus) a->pushed_window = 0;
  a->focus = id;
}

static b32 ff_applets_open(FfApplets *a, i32 id) {
  i32 slot = ff_applet_slot(id);
  if (slot < 0) return false;
  ff_applet_focus(a, id);
  if (ff_applet_is_open(a, slot)) { ff_applet_raise(a, slot); return true; }
  a->open |= 1u << slot;
  ff_applet_raise(a, slot);
  ff_applet_notify(a, id);
  return true;
}

static void ff_applets_close(FfApplets *a, i32 id) {
  i32 slot = ff_applet_slot(id);
  if (slot < 0 || !ff_applet_is_open(a, slot)) return;
  a->open &= ~(1u << slot);
  for (i32 i = 0; i < a->depth; ++i) if (a->order[i] == slot) {
    for (i32 j = i; j + 1 < a->depth; ++j) a->order[j] = a->order[j + 1];
    --a->depth;
    break;
  }
  if (a->focus == id) ff_applet_focus(a, a->depth ? ff_applet_windows[a->order[a->depth - 1]].id : -1);
  if (a->drag == id) a->drag = 0;
  if (id == 1014) { a->typing = false; a->chat[0] = 0; }
  if (id == 1014 || id == a->chat_return) a->chat_return = 0;
}

static b32 ff_applets_toggle(FfApplets *a, i32 id) {
  i32 slot = ff_applet_slot(id);
  if (slot < 0) return false;
  if (!ff_applet_is_open(a, slot)) return ff_applets_open(a, id);
  // the guide counts every invocation of a field window, closing ones included (SOER-5)
  if (ff_applet_windows[slot].owned) ff_applet_notify(a, id);
  ff_applets_close(a, id);
  return true;
}

static void ff_applet_start_menu(FfApplets *a) {
  a->menu = !a->menu;
  log_info("Flaris: start menu %", fmt_cstr(a->menu ? "open" : "closed"));
}

static i32 ff_applet_menu_at(f32 h, f32 x, f32 y) {
  FfAppletRect box = ff_applet_menu_box(h);
  for (i32 i = 0; i < FF_APPLET_MENU_COUNT; ++i)
    if (ff_applet_inside(ff_applet_menu_row(box,i),x,y)) return i;
  return -1;
}

static void ff_applet_menu_press(FfApplets *a, i32 row) {
  a->menu = 0;
  if (row >= 0) ff_applets_toggle(a,ff_applet_menu[row].id);
}

static i32 ff_applets_event(FfApplets *a) {
  i32 id = a->event;
  a->event = -1;
  return id;
}

static b32 ff_applets_over(const FfApplets *a, const InputSystem *in, f32 w, f32 h) {
  (void)w;
  if (a->menu && ff_applet_inside(ff_applet_menu_box(h), in->mouse_pos.x, in->mouse_pos.y)) return true;
  return ff_applet_find_open(a, 228, NULL) >= 0 || ff_applet_top(a, in->mouse_pos.x, in->mouse_pos.y) >= 0;
}

static void ff_applet_submit(FfApplets *a, const char *text) {
  Allocator ta = FF_APPLET_ALLOC();
  if (!text || !*text) return;
  cstr_copy_bounded(a->submitted, sizeof a->submitted, (CString)text, cstr_len(text));
  a->submitted_now = true;
  if (a->history_count < FF_APPLET_HISTORY)
    cstr_copy_bounded(a->history[a->history_count++], sizeof a->history[0], (CString)text, cstr_len(text));
  else {
    for (i32 i = 1; i < FF_APPLET_HISTORY; ++i) memcpy(a->history[i - 1], a->history[i], sizeof a->history[0]);
    cstr_copy_bounded(a->history[FF_APPLET_HISTORY - 1], sizeof a->history[0], (CString)text, cstr_len(text));
  }
  if (text[0] == '/') {
    // /s is shout and every other channel is server-routed (FuncTextCmd.cpp "shout","s")
    ff_applets_line(a, "That channel needs the game server; this session can say locally.", 0xffffffa0);
    return;
  }
  String line = a->hud && a->hud->player_name
      ? str_format(&ta, "% : %", fmt_cstr(a->hud->player_name), fmt_cstr(text))
      : str_format(&ta, "%", fmt_cstr(text));
  ff_applets_line(a, line.value, 0xffffffff);
}

// the catalog stores the native hotkey as its uppercase letter (FuncApplet.cpp)
static b32 ff_applet_hotkey(FfApplets *a, u32 button) {
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) {
    i32 key = ff_applet_windows[i].key;
    if (key < 'A' || key > 'Z') continue;
    if (button == KEY_A + (u32)(key - 'A')) {
      ff_applets_toggle(a, ff_applet_windows[i].id);
      return true;
    }
  }
  return false;
}

static b32 ff_applet_keys(FfApplets *a, const InputSystem *in) {
  for (u32 key = KEY_A; key <= KEY_Z; ++key)
    if (in->buttons[key].pressed_this_frame && ff_applet_hotkey(a, key)) return true;
  return false;
}

static void ff_applet_chat_char(FfApplets *a, u32 cp) {
  i32 n = (i32)cstr_len(a->chat);
  if (cp >= 0x20 && cp <= 0x7e && n < (i32)sizeof a->chat - 1) {
    a->chat[n] = (char)cp;
    a->chat[n + 1] = 0;
  }
}

static void ff_applet_chat_key(FfApplets *a, u32 key) {
  if (key == KEY_BACKSPACE) {
    i32 n = (i32)cstr_len(a->chat);
    if (n) a->chat[n - 1] = 0;
  } else if (key == KEY_ESCAPE || key == KEY_ENTER) {
    if (key == KEY_ENTER) ff_applet_submit(a, a->chat);
    a->typing = false;
    ff_applet_focus(a, -1);
    a->chat[0] = 0;
  } else if (key == KEY_UP && a->history_count) {
    a->history_at = a->history_at ? a->history_at - 1 : a->history_count - 1;
    cstr_copy_bounded(a->chat, sizeof a->chat, a->history[a->history_at], cstr_len(a->history[a->history_at]));
  } else if (key == KEY_DOWN && a->history_at < a->history_count) {
    if (++a->history_at < a->history_count)
      cstr_copy_bounded(a->chat, sizeof a->chat, a->history[a->history_at], cstr_len(a->history[a->history_at]));
    else a->chat[0] = 0;
  }
}

static b32 ff_applet_chat_keys(FfApplets *a, const InputSystem *in) {
  if (!a->typing) return false;
  for (u32 i = 0; i < in->chars_len; ++i) ff_applet_chat_char(a, in->chars[i]);
  for (u32 key = 0; key < KEY_MAX && a->typing; ++key)
    if (in->buttons[key].pressed_this_frame) ff_applet_chat_key(a, key);
  return true;
}

static void ff_applets_chat_open(FfApplets *a) {
  ff_applets_open(a, 1014);
  a->typing = true;
  a->history_at = a->history_count;
}

// keys false: another editor holds the keyboard this frame, so chat, hotkeys and Enter see nothing; the mouse still works
static b32 ff_applets_input(FfApplets *a, const FfAppletView *v, const InputSystem *in, f32 w, f32 h, b32 blocked, b32 keys) {
  (void)v;
  ff_applets_place(a, w, h);
  a->mouse[0] = in->mouse_pos.x;
  a->mouse[1] = in->mouse_pos.y;
  if (blocked) { a->typing = false; a->menu = 0; a->drag = 0; return true; }
  if (keys && ff_applet_chat_keys(a, in)) return true;
  if (!a->menu && ff_applet_find_open(a, 228, NULL) >= 0 &&
      ((keys && in->buttons[KEY_ESCAPE].pressed_this_frame) || in->buttons[MOUSE_RIGHT].pressed_this_frame)) {
    ff_applets_close(a, 228);
    return true;
  }
  if (a->menu) {
    FfAppletRect box = ff_applet_menu_box(h);
    a->menu_hover = ff_applet_menu_at(h,a->mouse[0],a->mouse[1]);
    if (keys && in->buttons[KEY_ESCAPE].pressed_this_frame) { a->menu = 0; return true; }
    if (in->buttons[MOUSE_LEFT].pressed_this_frame) {
      ff_applet_menu_press(a,a->menu_hover);
      return true;
    }
    return ff_applet_inside(box, a->mouse[0], a->mouse[1]);
  }
  if (keys && ff_applet_keys(a, in)) return true;
  i32 top = ff_applet_top(a, a->mouse[0], a->mouse[1]);
  // the HUD-drawn Condition and Navigator take no keys, so Enter over them still opens the chat line
  if (keys && in->buttons[KEY_ENTER].pressed_this_frame && (top < 0 || ff_applet_windows[top].owned)) {
    ff_applets_chat_open(a);
    return true;
  }
  if (top < 0) { a->drag = 0; return false; }
  if (in->buttons[MOUSE_LEFT].pressed_this_frame) {
    ff_applet_focus(a, ff_applet_windows[top].id);
    ff_applet_raise(a, top);
    FfAppletRect f = ff_applet_frame(a, top);
    if (ff_applet_inside(ff_applet_close_rect(f), a->mouse[0], a->mouse[1])) {
      ff_applets_close(a, a->focus);
      return true;
    }
    a->drag = a->mouse[1] < (f32)f.y + 22 ? a->focus : 0;
    a->drag_off[0] = a->mouse[0] - (f32)f.x;
    a->drag_off[1] = a->mouse[1] - (f32)f.y;
    return true;
  }
  if (a->drag && in->buttons[MOUSE_LEFT].is_pressed) {
    i32 slot = ff_applet_slot(a->drag);
    if (slot >= 0) {
      a->pos[slot][0] = m_clampf(a->mouse[0] - a->drag_off[0], -(f32)ff_applet_windows[slot].w + 40, w - 40);
      a->pos[slot][1] = m_clampf(a->mouse[1] - a->drag_off[1], 0, h - 24);
    }
  }
  if (in->buttons[MOUSE_LEFT].released_this_frame) a->drag = 0;
  return true;
}

// ---------- draw ----------

static HzUIElementDesc ff_applet_el(FfAppletRect r, i16 z) {
  return (HzUIElementDesc){
      .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                   .attach_points = {.parent = UI_ATTACH_POINT_LEFT_TOP, .element = UI_ATTACH_POINT_LEFT_TOP},
                   .offset = {(f32)r.x,(f32)r.y}, .z_index = z,
                   .pointer_capture_mode = UI_POINTER_CAPTURE_MODE_PASSTHROUGH},
      .layout = {.sizing = {.width = ui_sizing_fixed((f32)r.w), .height = ui_sizing_fixed((f32)r.h)}},
      .pointer_capture_mode = UI_POINTER_CAPTURE_MODE_PASSTHROUGH};
}

static void ff_applet_pic(const FfMedia *m, FfAppletRect r, i32 tex, i16 z) {
  if (tex < 0 || !handle_is_valid(m->textures[tex]) || r.w <= 0 || r.h <= 0) return;
  HzUIElementDesc d = ff_applet_el(r, z);
  d.image.texture = m->textures[tex];
  ui_element_of(&d) {}
}

static void ff_applet_label(FfAppletRect r, String text, u16 size, HzUIColor color, i16 z) {
  if (!text.value || !text.len || r.w <= 0) return;
  HzUIElementDesc d = ff_applet_el(r, z);
  d.layout.child_alignment = (HzUIChildAlignment){.x = UI_ALIGN_X_LEFT, .y = UI_ALIGN_Y_CENTER};
  ui_element_of(&d) {
    ui_text(((HzUIString){.chars = text.value, .length = (i32)text.len}),
            ui_text_config({.fontSize = size, .textColor = color, .wrapMode = UI_TEXT_WRAP_NONE,
                            .outlineWidth = 1, .outlineColor = {0,0,0,200}}));
  }
}

static const FfAppletControl *ff_applet_control(i32 window, const char *symbol) {
  for (i32 i = 0; i < (i32)(sizeof ff_applet_controls / sizeof ff_applet_controls[0]); ++i)
    if (ff_applet_controls[i].window == window && !ff_applet_strcmp(ff_applet_controls[i].symbol, symbol))
      return ff_applet_controls + i;
  return NULL;
}

static FfAppletRect ff_applet_area(const FfApplets *a, i32 id, const char *symbol, FfAppletRect tail) {
  FfAppletRect f;
  if (ff_applet_find_open(a, id, &f) < 0) return (FfAppletRect){0,0,0,0};
  const FfAppletControl *c = ff_applet_control(id, symbol);
  return c ? ff_applet_at(f, c->rect.x, c->rect.y, c->rect.w, c->rect.h) : tail;
}

static FfAppletRect ff_applet_chat_entry(const FfApplets *a, FfAppletRect f) {
  return ff_applet_area(a, 1014, "WIDC_EDIT", ff_applet_at(f, 120, 110, 362, 14));
}

static void ff_applet_notice(FfAppletRect f, const char *text, i16 z) {
  ff_applet_label(ff_applet_at(f, 16, 120, f.w - 32, 16), cstr_to_str(text), 12,
                  (HzUIColor){210,200,186,255}, z);
}

static void ff_applet_body(const FfApplets *a, const FfMedia *m, const FfAppletView *v,
                           const FfAppletWindow *win, FfAppletRect f, i16 z) {
  Allocator ta = FF_APPLET_ALLOC();
  String rows[10];
  i32 n = 0;
  if (win->id == 764) {
    FfAppletRect area = ff_applet_area(a, 764, "WIDC_TABCTRL1", ff_applet_at(f, 12, 34, 196, 454));
    rows[n++] = str_format(&ta, "Name    %", fmt_cstr(v->name ? v->name : ""));
    rows[n++] = str_format(&ta, "Level   %", fmt_i32(v->level));
    rows[n++] = str_format(&ta, "Job     %", fmt_cstr(v->job ? v->job : ""));
    rows[n++] = str_format(&ta, "STR %  STA %", fmt_i32(v->strength), fmt_i32(v->stamina));
    rows[n++] = str_format(&ta, "DEX %  INT %", fmt_i32(v->dexterity), fmt_i32(v->intelligence));
    rows[n++] = str_format(&ta, "Attack  % - %", fmt_i32(v->attack_min), fmt_i32(v->attack_max));
    rows[n++] = str_format(&ta, "Defense %", fmt_i32(v->defense));
    rows[n++] = str_format(&ta, "Stat points  %", fmt_i32(v->stat_points));
    rows[n++] = str_format(&ta, "Skill points %", fmt_i32(v->skill_points));
    for (i32 i = 0; i < n; ++i)
      ff_applet_label((FfAppletRect){area.x, area.y + i * 16, area.w, 16}, rows[i], 12,
                      (HzUIColor){232,228,216,255}, (i16)(z + 1));
    return;
  }
  if (win->id == 172) {
    FfAppletRect area = ff_applet_area(a, 172, "WIDC_TABCTRL1", ff_applet_at(f, 8, 8, 292, 274));
    for (i32 i = 0; i < v->motion_count && i < area.h / 14; ++i) {
      const char *name = v->motions[i] ? v->motions[i] : "";
      ff_applet_label((FfAppletRect){area.x + 4, area.y + i * 14, area.w - 8, 14}, cstr_to_str(name), 12,
                      (HzUIColor){232,228,216,255}, (i16)(z + 1));
    }
    if (!v->motion_count)
      ff_applet_label(ff_applet_at(area, 4, 4, area.w - 8, 16), STR_FROM_CSTR("No motions bound"), 12,
                      (HzUIColor){210,200,186,255}, (i16)(z + 1));
    return;
  }
  // the party window (195) is drawn by play_party.h from the server's view
  if (win->id == 195) return;
  if (win->id == 302) {
    ff_applet_label(ff_applet_at(f, 16, 250, f.w - 32, 16),
                    STR_FROM_CSTR("Friend list needs the game server."), 12,
                    (HzUIColor){210,200,186,255}, (i16)(z + 1));
    return;
  }
  // the inventory (1003) and the bank (396) contents are drawn by play_items.h
  if (win->id == 591) {
    ff_applet_notice(f, "Private shop trading needs the game server.", (i16)(z + 1));
    return;
  }
  if (win->id == 859) {
    ff_applet_notice(f, "The quest log is server-authored; this session has no quests.", (i16)(z + 1));
    return;
  }
  (void)m;
}

static void ff_applets_draw(FfApplets *a, const FfMedia *m, const FfAppletView *v, f32 w, f32 h) {
  ff_applets_place(a, w, h);
  i16 z = (i16)FF_APPLET_Z;
  FfAppletRect map;
  i32 map_slot = ff_applet_find_open(a, 228, &map);
  if (map_slot >= 0) {
    ff_applet_pic(m, (FfAppletRect){0,0,(i32)w,(i32)h}, ff_applet_windows[map_slot].plate, z);
    ff_applet_label((FfAppletRect){16,(i32)h - 26,(i32)w - 32,18},
                    STR_FROM_CSTR("Right-click or press Escape to close the map"), 13,
                    (HzUIColor){255,255,255,255}, (i16)(z + 1));
  }
  for (i32 i = 0; i < a->depth; ++i) {
    i32 slot = a->order[i];
    const FfAppletWindow *win = &ff_applet_windows[slot];
    if (win->owned || win->id == 228) continue;
    FfAppletRect f = ff_applet_frame(a, slot);
    i16 wz = (i16)(z + 2 + i * 4);
    ff_applet_pic(m, f, win->plate, wz);
    ff_applet_label((FfAppletRect){f.x + 10, f.y + 3, f.w - 50, 18}, cstr_to_str(win->title), 13,
                    (HzUIColor){255,255,255,255}, (i16)(wz + 1));
    FfAppletRect close = ff_applet_close_rect(f);
    ff_applet_pic(m, close, ff_applet_close_tex[ff_applet_inside(close, a->mouse[0], a->mouse[1]) ? 1 : 0],
                  (i16)(wz + 2));
    for (i32 c = 0; c < (i32)(sizeof ff_applet_controls / sizeof ff_applet_controls[0]); ++c) {
      const FfAppletControl *ctrl = ff_applet_controls + c;
      if (ctrl->window != win->id || ctrl->kind == 6) continue;
      FfAppletRect r = ff_applet_at(f, ctrl->rect.x, ctrl->rect.y, ctrl->rect.w, ctrl->rect.h);
      if (ctrl->kind == 0 && ctrl->caption && ctrl->caption[0]) {
        ff_applet_label(r, cstr_to_str(ctrl->caption), 12, (HzUIColor){214,206,190,255}, (i16)(wz + 1));
      } else if (ctrl->kind == 1) {
        Allocator va = FF_APPLET_ALLOC();
        String value = STR_FROM_CSTR("");
        if (!ff_applet_strcmp(ctrl->symbol, "WIDC_GOLD_NUM")) value = str_format(&va, "%", fmt_i32(v->penya));
        else if (!ff_applet_strcmp(ctrl->symbol, "WIDC_NAME")) value = str_format(&va, "%", fmt_cstr(v->name ? v->name : ""));
        else if (!ff_applet_strcmp(ctrl->symbol, "WIDC_LEVEL")) value = str_format(&va, "%", fmt_i32(v->level));
        else if (!ff_applet_strcmp(ctrl->symbol, "WIDC_EXP")) value = str_format(&va, "%", fmt_i64(v->xp));
        else if (!ff_applet_strcmp(ctrl->symbol, "WIDC_POINT")) value = str_format(&va, "%", fmt_i32(v->stat_points));
        ff_applet_label(r, value, 12, (HzUIColor){255,255,255,255}, (i16)(wz + 1));
      } else if (ctrl->kind == 3 && ctrl->tex[0] >= 0) {
        i32 state = ff_applet_inside(r, a->mouse[0], a->mouse[1]) ? 1 : 0;
        ff_applet_pic(m, r, ctrl->tex[state], (i16)(wz + 1));
      }
    }
    ff_applet_body(a, m, v, win, f, (i16)(wz + 3));
  }
  if (a->menu) {
    FfAppletRect box = ff_applet_menu_box(h);
    ff_applet_pic(m, box, ff_applet_menu_tex, (i16)(z + 300));
    for (i32 i = 0; i < FF_APPLET_MENU_COUNT; ++i) {
      FfAppletRect row = ff_applet_menu_row(box, i);
      ff_applet_label(ff_applet_at(row, 6, 0, row.w - 8, row.h), cstr_to_str(ff_applet_menu[i].caption), 12,
                      a->menu_hover == i ? (HzUIColor){255,214,90,255} : (HzUIColor){236,232,222,255},
                      (i16)(z + 301));
    }
  }
  if (a->typing) {
    Allocator va = FF_APPLET_ALLOC();
    FfAppletRect f;
    if (ff_applet_find_open(a, 1014, &f) >= 0) {
      FfAppletRect entry = ff_applet_chat_entry(a, f);
      ff_applet_label(entry, str_format(&va, "% ", fmt_cstr(a->chat)), 12,
                      (HzUIColor){255,255,255,255}, (i16)(z + 402));
      FfAppletRect log = ff_applet_area(a, 1014, "WIDC_CUSTOM1", ff_applet_at(f, 0, 12, 512, 70));
      i32 capacity = log.h / 14;
      for (i32 i = 0; i < capacity && i < a->line_count; ++i) {
        i32 at = (a->line_first + a->line_count - 1 - i) % FF_APPLET_LINES;
        ff_applet_label((FfAppletRect){log.x + 4, log.y + (capacity - 1 - i) * 14, log.w - 8, 14},
                        cstr_to_str(a->lines[at].text), 12,
                        (HzUIColor){(u8)(a->lines[at].color >> 16),(u8)(a->lines[at].color >> 8),
                                    (u8)a->lines[at].color,(u8)(a->lines[at].color >> 24)},
                        (i16)(z + 401));
      }
    }
  }
}
#endif
