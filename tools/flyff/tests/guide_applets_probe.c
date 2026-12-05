// Synthetic probe: applet creation notifications, native toggle/close, Start menu, chat entry.
#include <stdio.h>
#include "engine/ui/ui.h"
#undef assert
#include <assert.h>
#undef log_info
#define log_info(...) ((void)0)

typedef struct {
  i32 running, hide_mobs, confirm_reset;
  i32 applet_created;
  u32 applet_serial, page, taskbar[8][9];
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
typedef struct { u32 count, acked, op, a, b, c, d; } FfTownAsks;
enum { FF_REQ_USE, FF_REQ_TAKE_OFF, FF_REQ_BUY, FF_REQ_SELL, FF_REQ_BANK_OPEN, FF_REQ_BANK_CLOSE, FF_REQ_BANK_PENYA,
       FF_REQ_BANK_GET, FF_REQ_BANK_PUT, FF_REQ_BANK_PIN, FF_MMI_TRADE, FF_MMI_BANKING, FF_NPC_COUNT = 1 };
enum { FF_FEED_REFUSED = 1, FF_FEED_BANK_PIN };
enum { FF_TOWN_BANK_ASK_NONE, FF_TOWN_BANK_ASK_PIN, FF_TOWN_BANK_ASK_SET, FF_TOWN_BANK_ASK_CHANGE };
// town.h's mapping is tested on the server's feed (ff_town_tests.c); here the probe names the prompt in tid
static u32 ff_town_bank_menu(b32 locked) { return locked ? FF_TOWN_BANK_ASK_PIN : FF_TOWN_BANK_ASK_SET; }
static u32 ff_town_bank_answer(u32 kind, u32 tid, i32 op) { (void)kind, (void)op; return tid; }
static const struct { CString key; v3 position; u32 first_menu, menu_count; } ff_npcs[] = {{"MaFl_Luda",{0},0,1}};
static const struct { u32 id; } ff_npc_menus[] = {{FF_MMI_TRADE}};
static u32 ff_town_ask(FfTownAsks *q,u32 op,u32 a,u32 b,u32 c,u32 d) { q->op=op, q->a=a, q->b=b, q->c=c, q->d=d; return ++q->count; }
// the probe's server acks every request up to acked
static b32 ff_town_asked(const FfTownAsks *q, u32 seq) { return seq > q->acked; }
#define ff_hud_message(...) assert(0 && "shop drop must not use a HUD notice")
#define ff_hud_skill_shortcut(...) assert(0 && "the bank's item shortcut must not execute a skill")
#define FF_TASKBAR_SKILL 0x80000000u
#define ff_hud_job_shortcut(...) assert(0 && "the bank's item shortcut must not cast a job skill")
#define ff_hud_skill_label(i) STR_FROM_CSTR("skill")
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
    ff_applets_input(a, NULL, &in, 1024, 768, false, true);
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

static b32 is_open(const FfApplets *a, i32 id) { return ff_applet_find_open(a, id, NULL) >= 0; }

// one app frame in flyff.c.in's order: which editor held the keys as it began (ff_item_ui_holds_keys), then the
// snapshot's handling (step, as ff_town_client runs it), then the window dispatch (ff_item_ui_frame: the item windows,
// then the applets and chat); an open message box blocks the applets as funds_box does
static void app_frame(FfItemUi *u, FfApplets *a, InputSystem *in, u32 presses, void (*step)(FfItemUi *, FfApplets *)) {
  FfPlay p = {.hp=230};
  b32 held = ff_item_ui_holds_keys(u,a), blocked = is_open(a,FF_APP_MESSAGEBOX);
  b32 down[KEY_MAX] = {0};
  down[KEY_F1] = in->buttons[KEY_F1].pressed_this_frame && !held && !blocked;
  ff_taskbar_poll(u,a->hud,&p,down);
  if (step) step(u,a);
  ff_item_ui_frame(u,a,&p,a->hud,NULL,in,1280,720,.1f,presses,true,blocked,false,held);
}

static void ui_frame(FfItemUi *u, FfApplets *a, InputSystem *in, u32 presses) { app_frame(u,a,in,presses,NULL); }

// snapshot steps: the avatar moved (ff_town_client_bank), the session opened (ff_item_ui_bank)
static void step_moved(FfItemUi *u, FfApplets *a) { ff_item_ui_moved(u,a); ff_item_ui_bank(u,a,0,true); }
static void step_opened(FfItemUi *u, FfApplets *a) { ff_item_ui_bank(u,a,1,true); }

// the frame after an X: the OPEN's ack retires, an unrelated feed entry comes, then the session the OPEN won
static void step_won_after_feed(FfItemUi *u, FfApplets *a) {
  u->asks->acked = u->asks->count;
  ff_item_ui_bank_said(u,a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_NONE,FF_REQ_USE,0);
  ff_item_ui_bank(u,a,1,true);
  ff_item_ui_settle(u);
}

// the same with no feed entry that frame
static void step_won(FfItemUi *u, FfApplets *a) {
  u->asks->acked = u->asks->count;
  ff_item_ui_bank(u,a,1,true);
  ff_item_ui_settle(u);
}

// Enter, the inventory's hotkey, a taskbar item's F1 and a character on the frame a snapshot step closes the editor
static void dismissed(FfItemUi *u, FfApplets *a, void (*step)(FfItemUi *, FfApplets *)) {
  InputSystem in = frame(KEY_ENTER);
  in.buttons[KEY_I].pressed_this_frame = true;
  in.buttons[KEY_F1].pressed_this_frame = true;
  in.mouse_pos = (v2){-100,-100};
  in.chars[in.chars_len++] = 'i';
  app_frame(u,a,&in,0,step);
}

// the characters typed this frame, then Enter when asked, the mouse over no window
static void bank_keys(FfItemUi *u, FfApplets *a, const char *text, b32 enter) {
  InputSystem in = frame(enter ? KEY_ENTER : 0);
  in.mouse_pos = (v2){-100,-100};
  for (const char *c = text; *c; ++c) in.chars[in.chars_len++] = (u32)*c;
  ui_frame(u,a,&in,0);
}

static void bank_key(FfItemUi *u, FfApplets *a, i32 key) {
  InputSystem in = frame(key);
  in.mouse_pos = (v2){-100,-100};
  ui_frame(u,a,&in,0);
}

static void bank_click(FfItemUi *u, FfApplets *a, i32 window, const char *control) {
  FfAppletRect r = ff_item_control(a,window,control);
  assert(r.w && r.h);
  InputSystem in = frame(MOUSE_LEFT);
  in.mouse_pos = (v2){r.x+r.w/2,r.y+r.h/2};
  ui_frame(u,a,&in,1);
}

// a drag from one grid cell to another, a second after the last press so it is no double-click
static void bank_drag(FfItemUi *u, FfApplets *a, FfAppletRect from, FfAppletRect to) {
  u->time += 1;
  InputSystem in = frame(MOUSE_LEFT);
  in.mouse_pos = (v2){from.x+16,from.y+16};
  ui_frame(u,a,&in,1);
  in = frame(0);
  in.mouse_pos = (v2){to.x+16,to.y+16};
  in.buttons[MOUSE_LEFT].released_this_frame = true;
  ui_frame(u,a,&in,0);
}

// nothing typed reached chat: no editing line, no history, no line written
static void no_chat(const FfApplets *a, u32 lines) {
  assert(!a->typing && !a->chat[0] && a->history_count==0 && a->line_count==lines);
}

// the four typed fields set the first PIN (flag 0)
static void set_pin(FfItemUi *u, FfApplets *a, const char *pin, const char *again) {
  bank_keys(u,a,pin,false);
  bank_click(u,a,FF_APP_BANK_PASSWORD,"WIDC_EDIT3");
  bank_keys(u,a,again,true);
}

// the bank's PIN forms (WndBank.cpp) through the app's keyboard dispatch: PIN keys never reach chat, what was typed is
// checked as typed, a form stays up while its request is in flight and after a silent ack, a move or a banker's menu
// with a session open, and the bank's amount prompt (WndBank.cpp:230-250, WndField.cpp:1860-1880)
static void bank(void) {
  FfApplets a = {0};
  FfPlayHud hud = {0};
  ff_applets_attach(&a,&hud);
  FfTownAsks asks = {0};
  FfItemUi u;
  ff_item_ui_start(&u,&asks);
  ff_applets_start(&a);
  ff_applets_place(&a,1280,720);
  // chat is already editing when the banker's menu opens: the PIN form takes the keyboard (EBS_PASSWORD, :553-566)
  bank_key(&u,&a,KEY_ENTER);
  bank_keys(&u,&a,"hi",false);
  assert(a.typing && !strcmp(a.chat,"hi"));
  u32 lines = a.line_count;
  ff_item_ui_bank(&u,&a,0,false);
  assert(!ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING));
  assert(is_open(&a,FF_APP_BANK_PASSWORD) && !strcmp(u.pin[0],"0000") && u.pin_field==1);
  no_chat(&a,lines);
  // three digits: TID_DIAG_0025, nothing sent, all three reset (:676-685)
  bank_keys(&u,&a,"123",true);
  assert(!strcmp(u.message,FF_ITEM_PIN_DIGITS) && asks.count==0 && !strcmp(u.pin[0],"0000") && !u.pin[1][0]);
  bank_key(&u,&a,KEY_ENTER);
  assert(!is_open(&a,FF_APP_MESSAGEBOX) && is_open(&a,FF_APP_BANK_PASSWORD));
  // eight digits and letters stay as typed, so OK refuses them instead of sending a four-digit prefix
  bank_keys(&u,&a,"12345678",false);
  assert(!strcmp(u.pin[1],"1234567"));
  bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT3");
  bank_keys(&u,&a,"12345678",true);
  assert(!strcmp(u.message,FF_ITEM_PIN_DIGITS) && asks.count==0 && !u.pin[1][0] && !u.pin[2][0]);
  bank_key(&u,&a,KEY_ENTER);
  set_pin(&u,&a,"12a34","12a34");
  assert(is_open(&a,FF_APP_MESSAGEBOX) && !strcmp(u.message,FF_ITEM_PIN_DIGITS) && asks.count==0);
  bank_key(&u,&a,KEY_ENTER);
  // a good new PIN with no confirmation is not sent either (:633-634: all three need four characters)
  set_pin(&u,&a,"1234","");
  assert(is_open(&a,FF_APP_MESSAGEBOX) && !strcmp(u.message,FF_ITEM_PIN_DIGITS) && asks.count==0 && !u.pin[1][0]);
  bank_key(&u,&a,KEY_ENTER);
  // the new PIN typed twice differently: TID_DIAG_0022 clears those two and keeps the old (:664-668)
  set_pin(&u,&a,"1234","4321");
  assert(!strcmp(u.message,FF_ITEM_PIN_DIFFERENT) && asks.count==0 && !strcmp(u.pin[0],"0000") && !u.pin[1][0] &&
         !u.pin[2][0] && u.pin_field==1);
  bank_key(&u,&a,KEY_ENTER);
  // the old field cannot be typed into while setting the first PIN
  bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT1");
  assert(u.pin_field==1);
  no_chat(&a,lines);
  // OK sends it and the form stays up while it is in flight; the Enter that sent it opens no chat line
  set_pin(&u,&a,"1234","1234");
  assert(asks.count==1 && asks.op==FF_REQ_BANK_PIN && asks.a==0 && asks.b==1234 && is_open(&a,FF_APP_BANK_PASSWORD));
  bank_key(&u,&a,KEY_ENTER);
  assert(asks.count==1);
  no_chat(&a,lines);
  // acked with no answer (the throttle): the form stays, no message, and OK sends it again
  asks.acked = asks.count;
  ff_item_ui_settle(&u);
  assert(is_open(&a,FF_APP_BANK_PASSWORD) && !is_open(&a,FF_APP_MESSAGEBOX));
  bank_key(&u,&a,KEY_ENTER);
  assert(asks.count==2 && asks.op==FF_REQ_BANK_PIN && asks.b==1234);
  // AddChangeBankPass(1) asks for the PIN (DPClient.cpp:3038-3043)
  ff_item_ui_bank_said(&u,&a,FF_FEED_BANK_PIN,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_PIN,asks.count);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_BANK_PASSWORD) && !is_open(&a,FF_APP_MESSAGEBOX));
  // the confirm right after the set: malformed entries send nothing (:473-510)
  bank_keys(&u,&a,"12345",true);
  assert(!strcmp(u.message,FF_ITEM_PIN_DIGITS) && asks.count==2 && !u.entry[0]);
  bank_key(&u,&a,KEY_ENTER);
  bank_keys(&u,&a,"1a234",true);
  assert(is_open(&a,FF_APP_MESSAGEBOX) && asks.count==2);
  bank_key(&u,&a,KEY_ENTER);
  // a fast confirm is acked unanswered, then retried from the same form, without the banker's menu
  bank_keys(&u,&a,"1234",true);
  assert(asks.count==3 && asks.op==FF_REQ_BANK_OPEN && asks.a==0 && asks.b==1234 && is_open(&a,FF_APP_CONFIRM_BANK));
  asks.acked = asks.count;
  ff_item_ui_settle(&u);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_MESSAGEBOX));
  bank_key(&u,&a,KEY_ENTER);
  assert(asks.count==4 && asks.op==FF_REQ_BANK_OPEN && asks.b==1234);
  // AddconfirmBankPass(0) reopens the PIN prompt with TID_DIAG_0028 (:3072-3078)
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,asks.count);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && is_open(&a,FF_APP_MESSAGEBOX) && !strcmp(u.message,FF_ITEM_PIN_WRONG));
  bank_key(&u,&a,KEY_ENTER);
  // the banker's menu again with a PIN form up keeps the form and says BANKSTILLUSING (WndWorld.cpp:5488-5499)
  bank_keys(&u,&a,"12",false);
  assert(!strcmp(ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING),FF_ITEM_BANK_IN_USE) && !strcmp(u.entry,"12"));
  bank_key(&u,&a,KEY_BACKSPACE);
  bank_key(&u,&a,KEY_BACKSPACE);
  no_chat(&a,lines);
  // WIDC_CHANGE_PASS opens APP_BANK_PASSWORD with flag 1: the old PIN is typed (:513-519)
  bank_click(&u,&a,FF_APP_CONFIRM_BANK,"WIDC_CHANGE_PASS");
  assert(is_open(&a,FF_APP_BANK_PASSWORD) && !is_open(&a,FF_APP_CONFIRM_BANK) && u.pin_change && u.pin_field==0 && !u.pin[0][0]);
  // a good old and new PIN with a confirmation of 0, 3, 5 or 7 characters: TID_DIAG_0025, all three reset, nothing sent
  static const char *const confirms[4] = {"", "567", "56789", "5678567"};
  for (u32 i = 0; i < 4; ++i) {
    bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT1");
    bank_keys(&u,&a,"1111",false);
    bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT2");
    bank_keys(&u,&a,"5678",false);
    bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT3");
    bank_keys(&u,&a,confirms[i],true);
    assert(!strcmp(u.message,FF_ITEM_PIN_DIGITS) && asks.count==4 && !u.pin[0][0] && !u.pin[1][0] && !u.pin[2][0]);
    bank_key(&u,&a,KEY_ENTER);
  }
  assert(u.pin_field==0);
  bank_keys(&u,&a,"1111",false);
  bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT2");
  bank_keys(&u,&a,"5678",false);
  bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT3");
  bank_keys(&u,&a,"8765",true);
  assert(!strcmp(u.message,FF_ITEM_PIN_DIFFERENT) && !strcmp(u.pin[0],"1111") && !u.pin[1][0] && asks.count==4);
  bank_key(&u,&a,KEY_ENTER);
  assert(u.pin_field==1);
  bank_keys(&u,&a,"5678",false);
  bank_click(&u,&a,FF_APP_BANK_PASSWORD,"WIDC_EDIT3");
  bank_keys(&u,&a,"5678",true);
  assert(asks.count==5 && asks.op==FF_REQ_BANK_PIN && asks.a==1111 && asks.b==5678);
  // AddChangeBankPass(0) reopens the change with TID_DIAG_0028 (:3044-3052)
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_CHANGE,FF_REQ_BANK_PIN,asks.count);
  assert(is_open(&a,FF_APP_BANK_PASSWORD) && u.pin_change && !strcmp(u.message,FF_ITEM_PIN_WRONG));
  bank_key(&u,&a,KEY_ENTER);
  no_chat(&a,lines);
  // a move closes the forms, and the answer to the PIN in flight then opens nothing (WndWorld.cpp:8331-8336)
  bank_key(&u,&a,KEY_ESCAPE);
  ff_item_ui_bank(&u,&a,0,true);
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  assert(asks.count==6 && is_open(&a,FF_APP_CONFIRM_BANK));
  ff_item_ui_moved(&u,&a);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_BANK_PASSWORD) && !u.typing);
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,asks.count);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_MESSAGEBOX) && u.bank_closing);
  no_chat(&a,lines);
  // the next frame's ff_town_client_bank takes the owed close
  u.bank_closing = false;
  // the session opens: the bank and the inventory replace the prompt; Enter is chat's again
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  ff_item_ui_bank(&u,&a,1,true);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && is_open(&a,FF_APP_BANK) && is_open(&a,FF_APP_INVENTORY) && !u.typing);
  no_chat(&a,lines);
  bank_key(&u,&a,KEY_ENTER);
  assert(a.typing);
  bank_key(&u,&a,KEY_ESCAPE);
  // the banker's menu with the bank open, or with the shop open, keeps them and says why (WndWorld.cpp:5470-5487)
  assert(!strcmp(ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING),FF_ITEM_BANK_IN_USE) && is_open(&a,FF_APP_BANK));
  ff_applets_open(&a,FF_APP_SHOP);
  assert(!strcmp(ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING),FF_ITEM_BANK_TRADING) && !is_open(&a,FF_APP_CONFIRM_BANK));
  ff_applets_close(&a,FF_APP_SHOP);
  u32 sent = asks.count;
  // one item moves at once; a stack asks how many, prefilled with all of it, and Cancel sends nothing
  u.items.bag.slots[0] = (FfItemElem){.item=23,.count=3};
  u.items.bag.slots[1] = (FfItemElem){.item=23,.count=1};
  u.items.bank[0].slots[0] = (FfItemElem){.item=23,.count=5};
  FfAppletRect bag = ff_item_bag_area(&a), vault = ff_item_bank_area(&a);
  FfAppletRect bag1 = {bag.x+FF_ITEM_CELL,bag.y,bag.w,bag.h}, vault1 = {vault.x+FF_ITEM_CELL,vault.y,vault.w,vault.h};
  bank_drag(&u,&a,bag1,vault1);
  assert(asks.count==sent+1 && asks.op==FF_REQ_BANK_PUT && asks.c==1 && asks.d==1 && !is_open(&a,FF_APP_TRADE_GOLD));
  bank_drag(&u,&a,bag,vault1);
  assert(asks.count==sent+1 && is_open(&a,FF_APP_TRADE_GOLD) && !strcmp(u.gold,"3") && u.typing);
  bank_key(&u,&a,KEY_ESCAPE);
  assert(!is_open(&a,FF_APP_TRADE_GOLD) && asks.count==sent+1);
  bank_drag(&u,&a,bag,vault1);
  bank_key(&u,&a,KEY_BACKSPACE);
  bank_keys(&u,&a,"2",true);
  assert(asks.count==sent+2 && asks.op==FF_REQ_BANK_PUT && asks.a==0 && asks.c==0 && asks.d==2);
  // more than the stack moves the stack (WndField.cpp:8515-8518)
  bank_drag(&u,&a,vault,bag1);
  assert(is_open(&a,FF_APP_TRADE_GOLD) && !strcmp(u.gold,"5"));
  bank_key(&u,&a,KEY_BACKSPACE);
  bank_keys(&u,&a,"9",true);
  assert(asks.count==sent+3 && asks.op==FF_REQ_BANK_GET && asks.c==0 && asks.d==5);
  no_chat(&a,lines);
  // a move closes the bank with its amount prompt and the inventory; the town client sends that close, not the window
  bank_drag(&u,&a,bag,vault1);
  ff_item_ui_moved(&u,&a);
  ff_item_ui_bank(&u,&a,0,true);
  bank_key(&u,&a,0);
  assert(!is_open(&a,FF_APP_BANK) && !is_open(&a,FF_APP_TRADE_GOLD) && !is_open(&a,FF_APP_INVENTORY) && !u.typing &&
         asks.count==sent+3);
  // closing the inventory closes the bank and its amount prompt (WndField.cpp:1099-1101); the server's close is owed to
  // ff_town_client_bank's retried path, not asked here where a full queue would drop it
  ff_item_ui_bank(&u,&a,1,true);
  bank_drag(&u,&a,bag,vault1);
  assert(is_open(&a,FF_APP_TRADE_GOLD));
  ff_applets_close(&a,FF_APP_INVENTORY);
  bank_key(&u,&a,0);
  bank_key(&u,&a,0);
  assert(!is_open(&a,FF_APP_BANK) && !is_open(&a,FF_APP_TRADE_GOLD) && u.bank_closing && asks.count==sent+3 && !u.typing);
  u.bank_closing = false;
  ff_item_ui_bank(&u,&a,0,true);
  no_chat(&a,lines);
  // a snapshot that opens the session closes the PIN form before the dispatch: that frame's Enter, hotkeys, F1 and
  // character still belong to the form, so chat stays shut, the inventory stays as it was and no item is used
  hud.taskbar[0][0] = 23;
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  u32 asked = asks.count;
  dismissed(&u,&a,step_opened);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && is_open(&a,FF_APP_BANK) && is_open(&a,FF_APP_INVENTORY));
  assert(asks.count==asked);
  no_chat(&a,lines);
  bank_key(&u,&a,KEY_F1);
  assert(asks.count==asked+1 && asks.op==FF_REQ_USE && asks.a==0);
  ff_item_ui_bank(&u,&a,0,true);
  // the same for a move that closes the form
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"12",false);
  asked = asks.count;
  dismissed(&u,&a,step_moved);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && is_open(&a,FF_APP_INVENTORY) && asks.count==asked);
  no_chat(&a,lines);
  // chat editing when the amount prompt opens lets go of the keyboard, and a move closing the prompt sends it nothing
  ff_item_ui_bank(&u,&a,1,true);
  bank_key(&u,&a,KEY_ENTER);
  bank_keys(&u,&a,"hi",false);
  assert(a.typing && !strcmp(a.chat,"hi"));
  bank_drag(&u,&a,bag,vault1);
  assert(is_open(&a,FF_APP_TRADE_GOLD) && u.typing);
  no_chat(&a,lines);
  u32 queued = asks.count;
  dismissed(&u,&a,step_moved);
  assert(!is_open(&a,FF_APP_TRADE_GOLD) && !is_open(&a,FF_APP_BANK) && asks.count==queued);
  no_chat(&a,lines);
  // an answer is taken by the request it names (FfFeed.req): after a move, a reopen and a new PIN, the old answer
  // leaves the new form as it is, still waiting; its own answer replaces it
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  u32 old = asks.count;
  dismissed(&u,&a,step_moved);
  assert(u.bank_closing);
  u.bank_closing = false;
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"4321",true);
  u32 now = asks.count;
  assert(now==old+1 && asks.b==4321);
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,old);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_MESSAGEBOX) && !strcmp(u.entry,"4321"));
  bank_key(&u,&a,KEY_ENTER);
  assert(asks.count==now);
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,now);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && !strcmp(u.message,FF_ITEM_PIN_WRONG) && !u.entry[0]);
  bank_key(&u,&a,KEY_ENTER);
  // Escape, Cancel or the X drop the request: its answer reopens nothing, and nothing after a reopen
  bank_keys(&u,&a,"1234",true);
  bank_key(&u,&a,KEY_ESCAPE);
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,asks.count);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_MESSAGEBOX));
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  bank_click(&u,&a,FF_APP_CONFIRM_BANK,"WIDC_CANCEL");
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,asks.count);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_MESSAGEBOX));
  bank_keys(&u,&a,"1234",true);
  ff_applets_close(&a,FF_APP_CONFIRM_BANK);
  bank_key(&u,&a,0);
  ff_item_ui_bank_said(&u,&a,FF_FEED_REFUSED,FF_TOWN_BANK_ASK_PIN,FF_REQ_BANK_OPEN,asks.count);
  assert(!is_open(&a,FF_APP_CONFIRM_BANK) && !is_open(&a,FF_APP_MESSAGEBOX));
  no_chat(&a,lines);
  // an OPEN is answered by the session alone, with no feed entry: dropping it while it waits owes the server a close,
  // which ff_town_client_bank queues behind it and which keeps that session unseen; one already settled owes none
  u.bank_closing = false;
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  bank_click(&u,&a,FF_APP_CONFIRM_BANK,"WIDC_CANCEL");
  bank_key(&u,&a,0);
  assert(u.bank_closing && !u.pin_pending);
  u.bank_closing = false;
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  asks.acked = asks.count;
  ff_item_ui_settle(&u);
  bank_key(&u,&a,KEY_ESCAPE);
  bank_key(&u,&a,0);
  assert(!u.bank_closing && !u.pin_pending);
  // the X closes the form as a frame ends; the next retires the OPEN's ack and brings an unrelated feed entry before
  // the session it won (play_controls.h's order): nothing opens and the close stays owed
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  ff_applets_close(&a,FF_APP_CONFIRM_BANK);
  InputSystem idle = frame(0);
  idle.mouse_pos = (v2){-100,-100};
  app_frame(&u,&a,&idle,0,step_won_after_feed);
  assert(!u.bank_open && !is_open(&a,FF_APP_BANK) && u.bank_closing && !u.pin_pending && !u.typing);
  u.bank_closing = false;
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  ff_applets_close(&a,FF_APP_CONFIRM_BANK);
  app_frame(&u,&a,&idle,0,step_won);
  assert(!u.bank_open && !is_open(&a,FF_APP_BANK) && u.bank_closing && !u.pin_pending && !u.typing);
  // Cancel then a replacement: OK sends nothing while the close is owed; once ff_town_client_bank holds it (its latch
  // keeps BANK_OPEN out of the queue until the close is acked) the form asks with its own request
  u.bank_closing = false;
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  bank_keys(&u,&a,"1234",true);
  bank_click(&u,&a,FF_APP_CONFIRM_BANK,"WIDC_CANCEL");
  ff_item_ui_npc(&u,&a,0,FF_MMI_BANKING);
  u32 held_back = asks.count;
  bank_keys(&u,&a,"4321",true);
  assert(u.bank_closing && asks.count==held_back && !u.pin_pending && is_open(&a,FF_APP_CONFIRM_BANK));
  u.bank_closing = false;
  bank_key(&u,&a,KEY_ENTER);
  assert(asks.count==held_back+1 && asks.op==FF_REQ_BANK_OPEN && asks.b==4321 && u.pin_pending==asks.count);
  ff_item_ui_bank(&u,&a,0,true);
  assert(is_open(&a,FF_APP_CONFIRM_BANK) && u.pin_pending==asks.count);
  ff_item_ui_moved(&u,&a);
  no_chat(&a,lines);
}

int main(int argc, char **argv) {
  if (argc==2 && !strcmp(argv[1],"shop")) { shop(); return 0; }
  if (argc==2 && !strcmp(argv[1],"bank")) { bank(); return 0; }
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
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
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
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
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
  ff_applet_start_menu(&a);
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
  assert(a.menu);
  ff_applets_input(&a, NULL, &in, 1024, 768, true, true);
  assert(!a.menu && !a.typing);

  // chat entry: Enter opens the chat window and typing submits a local say
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
  assert(a.typing);
  type_text(&a, "hello Flarisx");
  in = frame(KEY_BACKSPACE);
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
  assert(!strcmp(a.chat, "hello Flaris"));
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
  assert(!a.typing);
  assert(a.line_count == 1 && strstr(a.lines[a.line_first].text, "Vagrant : hello Flaris"));

  // a channel command is answered, never sent
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
  type_text(&a, "/s hello");
  in = frame(KEY_ENTER);
  ff_applets_input(&a, NULL, &in, 1024, 768, false, true);
  assert(a.line_count == 2);
  assert(strstr(a.lines[(a.line_first + 1) % FF_APPLET_LINES].text, "game server"));
  return 0;
}
