// Synthetic probe: applet creation notifications, native toggle/close, Start menu, chat entry.
#include <stdio.h>
#include "engine/ui/ui.h"
#undef assert
#include <assert.h>
#define log_info(...) ((void)0)

typedef struct {
  i32 running, hide_mobs, confirm_reset, start_menu;
  i32 applet_created;
  u32 applet_serial;
  const char *player_name;
} FfPlayHud;
typedef struct { GpuTexture textures[8]; } FfMedia;
typedef struct { f32 x, y, w, h; HzUIFloatingAttachPointType anchor; } FfPlayHudRect;
static const FfPlayHudRect ff_hud_windows[] = {
  {0, 0, 220, 112, UI_ATTACH_POINT_LEFT_TOP}, {0, -48, 1024, 48, UI_ATTACH_POINT_LEFT_BOTTOM},
  {-144, 0, 144, 160, UI_ATTACH_POINT_RIGHT_TOP}};

static char slab[16][256];
static int slab_at;
Allocator FF_APPLET_ALLOC(void) { return (Allocator){0}; }
#define FF_APPLET_ALLOC() FF_APPLET_ALLOC()
void cstr_copy_bounded(char *dst, u32 cap, CString src, u32 len) {
  u32 n = len < cap - 1 ? len : cap - 1;
  for (u32 i = 0; i < n; ++i) dst[i] = src[i];
  dst[n] = 0;
}
static u32 put_i64(i64 value, char *out) {
  char tmp[24];
  int n = snprintf(tmp, sizeof tmp, "%lld", (long long)value);
  for (int i = 0; i < n; ++i) out[i] = tmp[i];
  return (u32)n;
}
String _str_format(Allocator *allocator, const char *fmt, const FmtArgs *args) {
  (void)allocator;
  char *out = slab[slab_at++ % 16];
  u32 n = 0, ai = 0;
  for (const char *p = fmt; *p; ++p) {
    if (*p != '%' || ai >= args->args_size) { out[n++] = *p; continue; }
    FmtArg a = args->args[ai++];
    if (a.type == FMTARG_STR) for (const char *c = a.value_str; c && *c; ++c) out[n++] = *c;
    else if (a.type == FMTARG_INT) n += put_i64(a.value_i64, out + n);
    else if (a.type == FMTARG_UINT) n += put_i64((i64)a.value_u64, out + n);
    else if (a.type == FMTARG_CHAR) out[n++] = a.value_char;
  }
  out[n] = 0;
  return (String){.value = out, .len = n};
}

#include "guide_applets.h"

static InputSystem frame(i32 key) {
  InputSystem in = {0};
  if (key) in.buttons[key].pressed_this_frame = true;
  return in;
}

// the browser and native shells deliver one keystroke's character per frame in chars[]
static void type_text(FfApplets *a, const char *text) {
  for (const char *c = text; *c; ++c) {
    InputSystem in = frame(0);
    in.chars[in.chars_len++] = (u32)*c;
    ff_applets_input(a, NULL, &in, 1024, 768, false);
  }
}

int main(void) {
  FfPlayHud hud = {.player_name = "Vagrant"};
  FfApplets a = {0};
  ff_applets_attach(&a, &hud);
  ff_applets_start(&a);
  // the client's field init creates Condition and Navigator, and both are HUD-drawn
  assert(a.open && ff_applets_event(&a) != -1);

  while (ff_applets_event(&a) != -1) {}
  i32 serial = (i32)hud.applet_serial;
  assert(ff_applets_open(&a, 1003) && hud.applet_created == 1003);
  assert(ff_applets_event(&a) == 1003);
  assert(ff_applets_open(&a, 1003) && hud.applet_serial == (u32)serial + 1);
  assert(ff_applets_event(&a) == -1);            // focusing an open window is not a creation

  assert(ff_applets_toggle(&a, 764) && ff_applets_event(&a) == 764);
  assert(ff_applets_toggle(&a, 764) && ff_applets_event(&a) == -1);
  {
    i32 s = 0;
    for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) if (ff_applet_windows[i].id == 764) s = i;
    assert(!ff_applet_is_open(&a, s));
  }

  InputSystem in = frame(KEY_I);                  // native FuncApplet hotkey
  in.mouse_pos = (v2){640, 300};
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(ff_applets_event(&a) == 1003 || ff_applets_event(&a) == -1);
  assert(ff_applets_toggle(&a, 1003));

  // close through the native titlebar button of the inventory window
  ff_applets_open(&a, 1003);
  FfAppletRect f = {0};
  i32 slot = 0;
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) if (ff_applet_windows[i].id == 1003) slot = i;
  f = ff_applet_frame(&a, slot);
  in = frame(0);
  in.mouse_pos = (v2){(f32)(f.x + f.w - 15), (f32)(f.y + 12)};
  in.buttons[MOUSE_LEFT].pressed_this_frame = true;
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(!ff_applet_is_open(&a, slot));

  // pointer over an open window blocks the world, off it does not
  ff_applets_open(&a, 764);
  i32 cs = 0;
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i) if (ff_applet_windows[i].id == 764) cs = i;
  FfAppletRect cf = ff_applet_frame(&a, cs);
  in = frame(0);
  in.mouse_pos = (v2){(f32)(cf.x + cf.w / 2), (f32)(cf.y + cf.h / 2)};
  assert(ff_applets_over(&a, &in, 1024, 768));
  in.mouse_pos = (v2){40, 200};
  assert(!ff_applets_over(&a, &in, 1024, 768));

  // cinematic/blocked state swallows the pointer and drops menus
  hud.start_menu = true;
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(a.menu);
  ff_applets_input(&a, NULL, &in, 1024, 768, true);
  assert(!a.menu && !a.typing);

  // chat entry: Enter opens the chat window and typing submits a local say
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(a.typing);
  type_text(&a, "hello Flarisx");
  in = frame(KEY_BACKSPACE);
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(!strcmp(a.chat, "hello Flaris"));
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(!a.typing);
  assert(a.line_count == 1 && strstr(a.lines[a.line_first].text, "Vagrant : hello Flaris"));

  // a channel command is answered, never sent
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  type_text(&a, "/s hello");
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false);
  assert(a.line_count == 2);
  assert(strstr(a.lines[(a.line_first + 1) % FF_APPLET_LINES].text, "game server"));
  return 0;
}
