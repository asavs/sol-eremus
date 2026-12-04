// Synthetic probe: applet creation notifications, native toggle/close, Start menu, chat entry.
#include <stdio.h>
#include "engine/ui/ui.h"
#undef assert
#include <assert.h>
#undef log_info
#define log_info(...) ((void)0)

typedef struct {
  i32 running, hide_mobs, confirm_reset, start_menu;
  i32 applet_created;
  u32 applet_serial, item_slots;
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

b32 cstr_equal(const char *a, const char *b) { return !strcmp(a,b); }
#include "items.h"
typedef struct {
  i32 level,job,sex,hp,mp,fp,max_hp,max_mp,max_fp,strength,stamina,dexterity,intelligence,adj_def,armor_min,armor_max,defense;
  u32 weapon_id;
  v3 position;
} FfPlay;
typedef struct { u32 count, op; } FfTownAsks;
enum { FF_REQ_USE, FF_REQ_TAKE_OFF, FF_REQ_BUY, FF_REQ_SELL, FF_REQ_BANK_OPEN, FF_REQ_BANK_CLOSE, FF_REQ_BANK_PENYA,
       FF_REQ_BANK_GET, FF_REQ_BANK_PUT, FF_MMI_TRADE, FF_MMI_BANKING, FF_NPC_COUNT = 1 };
static const struct { CString key; v3 position; u32 first_menu, menu_count; } ff_npcs[] = {{"MaFl_Luda",{0},0,1}};
static const struct { u32 id; } ff_npc_menus[] = {{FF_MMI_TRADE}};
static u32 ff_town_ask(FfTownAsks *q,u32 op,u32 a,u32 b,u32 c,u32 d) { q->op=op; return ++q->count; }
#define ff_hud_message(...) assert(0 && "shop drop must not use a HUD notice")
#define ff_play_pools(...) ((void)0)
#define ff_play_defense(...) 0
#define ff_play_weapon(...) ((void)0)
static const FfPlayHudRect ff_hud_slots[] = {{0}};
static FfPlayHudRect ff_hud_box(FfPlayHudRect r,f32 x,f32 y,f32 w,f32 h) {
  return (FfPlayHudRect){r.x+x,r.y+y,w,h,r.anchor};
}
#include "play_items.h"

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

static void shop(void) {
  FfApplets a = {0};
  FfTownAsks asks = {0};
  FfPlayHud hud = {0};
  FfPlay p = {.hp=230};
  FfItemUi u;
  ff_item_ui_start(&u,&asks);
  ff_applets_start(&a);
  ff_applets_place(&a,1280,720);
  ff_item_ui_npc(&u,&a,0,FF_MMI_TRADE);
  FfAppletRect stock = ff_item_shop_area(&a), bag = ff_item_bag_area(&a);
  for (u32 i=0; i<3; ++i) {
    u.items.penya = i ? 190 : 189;
    if (i==2)
      for (u32 j=0; j<u.items.bag.size; ++j) u.items.bag.slots[j]=(FfItemElem){.item=23,.count=1};
    InputSystem in = frame(MOUSE_LEFT);
    in.mouse_pos = (v2){stock.x+16,stock.y+16};
    assert(ff_item_ui_input(&u,&a,&p,&hud,&in,1280,720,1,1) && u.press_src==FF_ITEM_SRC_SHOP);
    in = frame(0);
    in.mouse_pos = (v2){bag.x+16,bag.y+16};
    in.buttons[MOUSE_LEFT].released_this_frame = true;
    assert(ff_item_ui_input(&u,&a,&p,&hud,&in,1280,720,.1f,0));
    assert((ff_applet_find_open(&a,FF_APP_MESSAGEBOX,NULL)>=0) == (i==0));
    assert((ff_applet_find_open(&a,FF_APP_CONFIRM_BUY,NULL)>=0) == (i==1));
    assert(asks.count == (i==2));
    if (i==2) break;
    i32 dialog = i ? FF_APP_CONFIRM_BUY : FF_APP_MESSAGEBOX;
    FfAppletRect ok = ff_item_control(&a,dialog,"WIDC_OK");
    assert(ok.w && ok.h);
    in = frame(MOUSE_LEFT);
    if (!i) {
      in.mouse_pos = (v2){stock.x+16,stock.y+16};
      assert(ff_item_ui_input(&u,&a,&p,&hud,&in,1280,720,.1f,1));
      assert(ff_applet_find_open(&a,dialog,NULL)>=0 && !u.press_src && asks.count==0);
    }
    in.mouse_pos = (v2){ok.x+ok.w/2,ok.y+ok.h/2};
    assert(ff_item_ui_input(&u,&a,&p,&hud,&in,1280,720,.1f,1));
    assert(ff_applet_find_open(&a,dialog,NULL)<0 && asks.count==i && (!i || asks.op==FF_REQ_BUY));
  }
}

int main(int argc, char **argv) {
  if (argc==2 && !strcmp(argv[1],"shop")) { shop(); return 0; }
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
