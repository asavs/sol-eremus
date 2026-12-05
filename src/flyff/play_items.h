#ifndef FLYFF_PLAY_ITEMS_H
#define FLYFF_PLAY_ITEMS_H

// client item windows (WndField.cpp, WndShop.cpp, WndBank.cpp, WndTaskBar.cpp); server rules live in items.h

enum {
  FF_APP_CONFIRM_SELL = 114, FF_APP_CONFIRM_BANK = 256, FF_APP_SHOP = 280, FF_APP_CONFIRM_BUY = 306,
  FF_APP_BANK = 396, FF_APP_MESSAGEBOX = 500, FF_APP_INVENTORY = 1003, FF_ITEM_LOG = 32, FF_ITEM_CELL = 32,
  FF_APP_TRADE_GOLD = 116, // ResData.h:21
  FF_APP_BANK_PASSWORD = 248,
};

// the bank prompts' messages (textClient.txt.txt): TID_DIAG_0025 (:420), TID_DIAG_0022 (:417), TID_DIAG_0028 (:423)
#define FF_ITEM_PIN_DIGITS "Password should have 4 digits. Please try again."
#define FF_ITEM_PIN_DIFFERENT "Your new password is different from the password you confirmed. Please try again."
#define FF_ITEM_PIN_WRONG "Wrong password.  Please try again."
#define FF_ITEM_BANK_IN_USE "You are already using the bank."        // TID_GAME_BANKSTILLUSING
#define FF_ITEM_BANK_TRADING "You cannot use the bank while trading" // TID_GAME_BANKNOTRADE
#define FF_ITEM_MOVE_COUNT "Move how many items?"                     // TID_GAME_MOVECOUNT
#define FF_ITEM_MOVE_NUMBER "Number:"                                 // TID_GAME_NUMCOUNT
typedef struct { u32 item; u32 tex; } FfItemIcon;
#include "private/icons.inc"

enum { FF_ITEM_SRC_NONE, FF_ITEM_SRC_BAG, FF_ITEM_SRC_SHOP, FF_ITEM_SRC_BANK, FF_ITEM_SRC_EQUIP, FF_ITEM_SRC_GOLD, FF_ITEM_SRC_BANK_GOLD };

// MAX_BUY_ITEMCOUNT (WndShop.cpp:422); charms and arrows take 9999
#define FF_MAX_BUY_ITEMCOUNT 99

static const char *const ff_parts_names[FF_PARTS_MAX] = {
  "PARTS_HEAD", "PARTS_HAIR", "PARTS_UPPER_BODY", "PARTS_LOWER_BODY", "PARTS_HAND", "PARTS_FOOT", "PARTS_CAP",
  "PARTS_ROBE", "PARTS_CLOAK", "PARTS_LWEAPON", "PARTS_RWEAPON", "PARTS_SHIELD", "PARTS_MASK", "PARTS_RIDE",
  "PARTS_CAP2", "PARTS_UPPER2", "PARTS_LOWER2", "PARTS_HAND2", "PARTS_FOOT2", "PARTS_NECKLACE1", "PARTS_RING1",
  "PARTS_RING2", "PARTS_EARRING1", "PARTS_EARRING2", "PARTS_PROPERTY", "PARTS_BULLET", "PARTS_HAT", "PARTS_CLOTH",
  "PARTS_GLOVE", "PARTS_BOOTS", "PARTS_CLOAK2",
};

// CWndInventory::OnInitialUpdate (WndField.cpp:1544): m_InvenRect per part; the fashion set uses WIDC_CUSTOM11-19
static const struct { i32 part; const char *control; } ff_item_equip_cells[] = {
  {6, "WIDC_CUSTOM1"}, {2, "WIDC_CUSTOM2"}, {4, "WIDC_CUSTOM3"}, {5, "WIDC_CUSTOM4"}, {10, "WIDC_CUSTOM5"},
  {11, "WIDC_CUSTOM6"}, {9, "WIDC_CUSTOM6"}, {25, "WIDC_CUSTOM7"}, {8, "WIDC_CUSTOM8"}, {12, "WIDC_CUSTOM9"},
  {13, "WIDC_CUSTOM10"}, {20, "WIDC_CUSTOM11"}, {22, "WIDC_CUSTOM12"}, {19, "WIDC_CUSTOM13"}, {23, "WIDC_CUSTOM14"},
  {21, "WIDC_CUSTOM15"}, {26, "WIDC_CUSTOM16"}, {27, "WIDC_CUSTOM17"}, {28, "WIDC_CUSTOM18"}, {29, "WIDC_CUSTOM19"},
};

typedef struct { u32 seq; CString event; u32 item; i32 count; } FfItemEvent;

typedef struct {
  FfItems items;
  char entry[8], gold[12]; // what the PIN and the Penya prompts hold
  char pin[3][8];          // APP_BANK_PASSWORD's old, new and confirmed PIN
  i32 pin_field;           // the one being typed
  b32 pin_change;          // CWndBankPassword flag 1: the old PIN is typed, else it is 0000
  CString message;         // what the open message box says
  u32 pin_pending;         // the PIN request in flight (its sequence), 0 when none: its form stays up and takes no other
  b32 pending_open;        // that request is BANK_OPEN, whose success comes as the session rather than a feed answer
  i32 move_src, move_slot; // the amount prompt's item stack (FF_ITEM_SRC_BAG or _BANK), else it moves Penya
  b32 bank_closing;        // the bank window closed: ff_town_client_bank owes the server its close
  i32 bank_npc;            // the banker the PIN prompt answers
  u32 bank_open;           // FfBank.open: the server's bank session, banker npc + 1
  b32 bank_locked;         // FfBank.locked: opening asks for the PIN
  b32 bank_shown;          // the bank window was open last frame
  b32 gold_deposit;        // the Penya prompt puts into the bank, else takes out
  i32 shop_npc, shop_tab, scroll, shop_scroll, bank_scroll;
  b32 typing;
  i32 pushed_control;
  u32 used_down, used_up;
  i32 press_src, press_index;
  f32 press_at[2];
  f32 click_time;
  i32 click_src, click_index;
  i32 buy_entry, buy_count, sell_slot, sell_count, bonus[4];
  FfItemEvent log[FF_ITEM_LOG];
  u32 log_seq;
  f32 time;
  FfTownAsks *asks; // where changes go to the server; the bag above is the server's last word plus this frame's
} FfItemUi;

static void ff_item_ui_logged(FfItemUi *u, CString event, u32 item, i32 count) {
  FfItemEvent *e = &u->log[u->log_seq % FF_ITEM_LOG];
  *e = (FfItemEvent){.seq = ++u->log_seq, .event = event, .item = item, .count = count};
  const FfItemProp *p = ff_item_prop(item);
  log_info("Flaris: item % % %", fmt_cstr(event), fmt_cstr(p ? p->symbol : "PENYA"), fmt_i32(count));
}

static FfItemsWearer ff_item_ui_wearer(FfItemUi *u, FfPlay *p) {
  return (FfItemsWearer){.level = p->level, .job = p->job, .sex = p->sex,
                         .points = {&p->hp, &p->mp, &p->fp}, .max_points = {p->max_hp, p->max_mp, p->max_fp},
                         .now = u->time};
}

// the panels before the server's first snapshot: an empty bag; the character arrives from ff_town_join
static void ff_item_ui_start(FfItemUi *u, FfTownAsks *asks) {
  *u = (FfItemUi){.shop_npc = -1, .buy_entry = -1, .sell_slot = -1, .bank_npc = -1, .click_src = FF_ITEM_SRC_NONE, .asks = asks};
  ff_items_init(&u->items);
}

// CNpcChecker::IsCloseNpc (WORLDSERVER/npchecker.cpp:56): the server rechecks for an NPC with that menu
// inside MAX_LEN_MOVER_MENU (npchecker.h:4, squared metres) whenever a trade or bank packet arrives
static i32 ff_item_ui_close_npc(u32 menu, v3 player) {
  for (i32 i = 0; i < FF_NPC_COUNT; ++i)
    for (u32 m = 0; m < ff_npcs[i].menu_count; ++m)
      if (ff_npc_menus[ff_npcs[i].first_menu + m].id == menu && v3_distancesq(ff_npcs[i].position, player) < 1024.0f)
        return i;
  return -1;
}

// ---------- geometry ----------

static FfAppletRect ff_item_cell(FfAppletRect area, i32 i) {
  i32 cols = MAX(1, area.w / FF_ITEM_CELL);
  return (FfAppletRect){area.x + (i % cols) * FF_ITEM_CELL, area.y + (i / cols) * FF_ITEM_CELL, FF_ITEM_CELL, FF_ITEM_CELL};
}

static FfAppletRect ff_item_control(const FfApplets *a, i32 window, const char *symbol) {
  FfAppletRect f;
  if (ff_applet_find_open(a, window, &f) < 0) return (FfAppletRect){0};
  return ff_applet_area(a, window, symbol, (FfAppletRect){0});
}

static b32 ff_item_hit(const FfApplets *a, i32 window, const char *symbol, f32 x, f32 y) {
  return ff_applet_inside(ff_item_control(a, window, symbol), x, y);
}

static i32 ff_item_top_id(const FfApplets *a, f32 x, f32 y) {
  i32 slot = ff_applet_top(a, x, y);
  return slot >= 0 ? ff_applet_windows[slot].id : -1;
}

static i32 ff_item_grid_at(FfAppletRect area, f32 x, f32 y) {
  if (!area.w || !ff_applet_inside(area, x, y)) return -1;
  return ((i32)y - area.y) / FF_ITEM_CELL * MAX(1, area.w / FF_ITEM_CELL) + ((i32)x - area.x) / FF_ITEM_CELL;
}

static FfAppletRect ff_item_bag_area(const FfApplets *a) { return ff_item_control(a, FF_APP_INVENTORY, "WIDC_INVENTORY"); }

static i32 ff_item_bag_visible(const FfApplets *a) {
  FfAppletRect area = ff_item_bag_area(a);
  return (area.w / FF_ITEM_CELL) * (area.h / FF_ITEM_CELL);
}

static i32 ff_item_bag_at(const FfItemUi *u, const FfApplets *a, f32 x, f32 y) {
  FfAppletRect area = ff_item_bag_area(a);
  i32 i = ff_item_grid_at(area, x, y);
  if (i < 0 || i >= ff_item_bag_visible(a)) return -1;
  i += u->scroll * MAX(1, area.w / FF_ITEM_CELL);
  return i < (i32)u->items.bag.size ? i : -1;
}

// the part a click on the equipment pane hits; a shared cell answers with whichever part is worn
static i32 ff_item_equip_at(const FfItemUi *u, const FfApplets *a, f32 x, f32 y) {
  i32 hit = -1;
  for (u32 i = 0; i < ARRAY_SIZE(ff_item_equip_cells); ++i) {
    if (!ff_item_hit(a, FF_APP_INVENTORY, ff_item_equip_cells[i].control, x, y)) continue;
    if (hit < 0 || u->items.equip[ff_item_equip_cells[i].part].item) hit = ff_item_equip_cells[i].part;
  }
  return hit;
}

// CWndShop's tab control: the item grid with four tabs along its bottom edge
static FfAppletRect ff_item_shop_area(const FfApplets *a) {
  FfAppletRect area = ff_item_control(a, FF_APP_SHOP, "WIDC_INVENTORY");
  area.h = MAX(0, area.h - 22);
  return area;
}

static FfAppletRect ff_item_shop_tab(const FfApplets *a, i32 tab) {
  FfAppletRect area = ff_item_shop_area(a);
  i32 w = area.w / 4;
  return (FfAppletRect){area.x + tab * w, area.y + area.h + 2, w - 2, 18};
}

static i32 ff_item_shop_count(const FfItemUi *u) {
  i32 n = 0;
  while (u->shop_npc >= 0 && ff_shop_find(ff_npcs[u->shop_npc].key, u->shop_tab, n) >= 0) ++n;
  return n;
}

// CWndItemCtrl scrolls by rows (WndItemCtrl.cpp:442): the first item a scrolled grid shows
static i32 ff_item_grid_first(FfAppletRect area, i32 scroll) { return scroll * MAX(1, area.w / FF_ITEM_CELL); }

static i32 ff_item_shop_at(const FfItemUi *u, const FfApplets *a, f32 x, f32 y) {
  FfAppletRect area = ff_item_shop_area(a);
  i32 i = ff_item_grid_at(area, x, y);
  if (i < 0 || u->shop_npc < 0 || i >= MAX(1, area.w / FF_ITEM_CELL) * (area.h / FF_ITEM_CELL)) return -1;
  return ff_shop_find(ff_npcs[u->shop_npc].key, u->shop_tab, ff_item_grid_first(area, u->shop_scroll) + i);
}

static FfAppletRect ff_item_bank_area(const FfApplets *a) { return ff_item_control(a, FF_APP_BANK, "WIDC_BANK_0"); }

static i32 ff_item_bank_at(const FfItemUi *u, const FfApplets *a, f32 x, f32 y) {
  FfAppletRect area = ff_item_bank_area(a);
  i32 i = ff_item_grid_at(area, x, y);
  if (i < 0 || i >= MAX(1, area.w / FF_ITEM_CELL) * (area.h / FF_ITEM_CELL)) return -1;
  i += ff_item_grid_first(area, u->bank_scroll);
  return i < (i32)u->items.bank[0].size ? i : -1;
}

static FfAppletRect ff_item_task_slot(i32 i, f32 w, f32 h) {
  FfPlayHudRect r = ff_hud_box(ff_hud_slots[0], (f32)(32 * i), 0, 32, 32);
  if (r.anchor == UI_ATTACH_POINT_RIGHT_TOP) r.x += w;
  if (r.anchor == UI_ATTACH_POINT_LEFT_BOTTOM) r.y += h;
  return (FfAppletRect){(i32)r.x, (i32)r.y, (i32)r.w, (i32)r.h};
}

// ---------- commands ----------

// CWndNeuz::MoveParentCenter: the count and PIN prompts open in the middle of the screen
static void ff_item_open_centered(FfApplets *a, i32 id) {
  i32 slot = ff_applet_slot(id);
  if (slot < 0) return;
  ff_applets_open(a, id);
  a->pos[slot][0] = (f32)(i32)((a->vp[0] - (f32)ff_applet_windows[slot].w) / 2);
  a->pos[slot][1] = (f32)(i32)((a->vp[1] - (f32)ff_applet_windows[slot].h) / 2);
}

// CWndShop::OnInitialUpdate (WndShop.cpp:809) and CWndBank::OnInitialUpdate (WndBank.cpp:111) dock beside the
// inventory: on its left when the inventory sits right of the given threshold, else on its right
static void ff_item_dock(FfApplets *a, i32 id, i32 threshold, i32 left) {
  FfAppletRect inv;
  i32 slot = ff_applet_slot(id);
  if (slot < 0 || ff_applet_find_open(a, FF_APP_INVENTORY, &inv) < 0) return;
  a->pos[slot][0] = (f32)(inv.x > threshold ? inv.x - left : inv.x + inv.w);
  a->pos[slot][1] = (f32)inv.y;
}

static void ff_item_open_bank(FfApplets *a) {
  ff_applets_open(a, FF_APP_INVENTORY);
  ff_applets_open(a, FF_APP_BANK);
  FfAppletRect inv;
  if (ff_applet_find_open(a, FF_APP_INVENTORY, &inv) >= 0) ff_item_dock(a, FF_APP_BANK, (i32)(a->vp[0] / 2), (i32)(inv.w * 2.525f));
}

static void ff_item_ui_message(FfItemUi *u, FfApplets *a, CString text) {
  u->message = text;
  ff_item_open_centered(a, FF_APP_MESSAGEBOX);
}

// an item editor takes the keyboard: chat lets go of it and drops its draft
static void ff_item_ui_type(FfItemUi *u, FfApplets *a) {
  u->typing = true, a->typing = false, a->chat[0] = 0;
}

// the player left the PIN request in flight: its answer replaces nothing, and a dropped OPEN owes a close
// (ff_town_client_bank), which keeps any session it won unseen; with nothing open or asked for, none is sent
static void ff_item_ui_drop_pin(FfItemUi *u) {
  if (u->pin_pending && u->pending_open) u->bank_closing = true;
  u->pin_pending = 0;
}

// APP_CONFIRM_BANK, empty (CDPClient::OnBankWindow mode 1, DPClient.cpp:2974-2998)
static void ff_item_ui_pin_prompt(FfItemUi *u, FfApplets *a) {
  ff_applets_close(a, FF_APP_BANK_PASSWORD);
  u->entry[0] = 0;
  ff_item_open_centered(a, FF_APP_CONFIRM_BANK);
  ff_item_ui_type(u, a);
  ff_item_ui_drop_pin(u);
}

// APP_BANK_PASSWORD: flag 0 sets the first PIN with the old field at 0000 (WndBank.cpp:563-566), flag 1 changes it
static void ff_item_ui_password(FfItemUi *u, FfApplets *a, b32 change) {
  ff_applets_close(a, FF_APP_CONFIRM_BANK);
  mem_set(u->pin, 0, sizeof u->pin);
  if (!change) mem_cpy(u->pin[0], "0000", 5);
  u->pin_change = change, u->pin_field = change ? 0 : 1;
  ff_item_open_centered(a, FF_APP_BANK_PASSWORD);
  ff_item_ui_type(u, a);
  ff_item_ui_drop_pin(u);
}

// a PIN form is open: it holds the keyboard
static b32 ff_item_ui_pin_open(const FfApplets *a) {
  return ff_applet_find_open(a, FF_APP_CONFIRM_BANK, NULL) >= 0 || ff_applet_find_open(a, FF_APP_BANK_PASSWORD, NULL) >= 0;
}

// an item editor holds the keyboard; the app samples this as a frame begins, before a snapshot can close the editor
static b32 ff_item_ui_holds_keys(const FfItemUi *u, const FfApplets *a) { return u->typing || ff_item_ui_pin_open(a); }

// MMI_TRADE (CDPSrvr::OnOpenShopWnd) opens the shop with the inventory beside it; MMI_BANKING
// (CDPSrvr::OnOpenBankWnd, DPSrvr.cpp:3198-3225) asks for the PIN, or to set one while the server says it is still 0000
// (AddBankWindow(0), :3216-3220). The bank window opens only once the server holds the session (ff_item_ui_bank)
static CString ff_item_ui_npc(FfItemUi *u, FfApplets *a, i32 npc, u32 command) {
  if (command == FF_MMI_TRADE) {
    if (!ff_shop_any(ff_npcs[npc].key)) return NULL;
    u->shop_npc = npc;
    u->shop_tab = 0, u->shop_scroll = 0;
    ff_applets_open(a, FF_APP_INVENTORY);
    ff_applets_open(a, FF_APP_SHOP);
    i32 w = ff_applet_windows[ff_applet_slot(FF_APP_SHOP)].w;
    ff_item_dock(a, FF_APP_SHOP, w / 2, w);
    return NULL;
  }
  if (command != FF_MMI_BANKING) return NULL;
  // CWndWorld MMI_BANKING (WndWorld.cpp:5476-5499): an open shop or bank session keeps its windows and says why
  if (ff_applet_find_open(a, FF_APP_SHOP, NULL) >= 0) return FF_ITEM_BANK_TRADING;
  if (ff_applet_find_open(a, FF_APP_BANK, NULL) >= 0 || ff_item_ui_pin_open(a)) return FF_ITEM_BANK_IN_USE;
  u->bank_npc = npc;
  if (ff_town_bank_menu(u->bank_locked) == FF_TOWN_BANK_ASK_SET) ff_item_ui_password(u, a, false);
  else ff_item_ui_pin_prompt(u, a);
  return NULL;
}

// four typed digits as a number, else -1 (CWndConfirmBank / CWndBankPassword check, WndBank.cpp:473-510, :630-685)
static i32 ff_item_pin_value(const char *text) {
  if (cstr_len(text) != 4) return -1;
  i32 pin = 0;
  for (u32 i = 0; i < 4; ++i) {
    if (text[i] < '0' || text[i] > '9') return -1;
    pin = pin * 10 + (text[i] - '0');
  }
  return pin;
}

// CWndConfirmBank OK -> SendConfirmBank (WndBank.cpp:473-510): anything but four digits says TID_DIAG_0025 and sends
// nothing; the server compares the PIN (CDPSrvr::OnConfirmBank, DPSrvr.cpp:3989)
static void ff_item_ui_confirm_bank(FfItemUi *u, FfApplets *a) {
  if (u->pin_pending || u->bank_closing) return;
  i32 pin = ff_item_pin_value(u->entry);
  if (pin < 0) {
    u->entry[0] = 0;
    ff_item_ui_message(u, a, FF_ITEM_PIN_DIGITS);
    return;
  }
  // the form stays up until the server answers (CDPClient::OnBankWindow replaces it, DPClient.cpp:3035-3052)
  if (u->bank_npc >= 0) u->pin_pending = ff_town_ask(u->asks, FF_REQ_BANK_OPEN, (u32)u->bank_npc, (u32)pin, 0, 0);
  u->pending_open = true;
}

// CWndBankPassword OK -> SendChangeBankPass (WndBank.cpp:630-685): three four-character fields, else TID_DIAG_0025 and
// all three reset; a confirmation unlike the new PIN says TID_DIAG_0022 and clears those two, keeping the old; then four
// digits each, else TID_DIAG_0025. Nothing is sent until all hold. With flag 0 the old PIN stays 0000 (:649-652)
static void ff_item_ui_password_ok(FfItemUi *u, FfApplets *a) {
  if (u->pin_pending) return;
  b32 sized = cstr_len(u->pin[0]) == 4 && cstr_len(u->pin[1]) == 4 && cstr_len(u->pin[2]) == 4;
  if (sized && !cstr_equal(u->pin[1], u->pin[2])) {
    u->pin[1][0] = u->pin[2][0] = 0, u->pin_field = 1;
    ff_item_ui_message(u, a, FF_ITEM_PIN_DIFFERENT);
    return;
  }
  if (!sized || ff_item_pin_value(u->pin[0]) < 0 || ff_item_pin_value(u->pin[1]) < 0) {
    ff_item_ui_password(u, a, u->pin_change);
    ff_item_ui_message(u, a, FF_ITEM_PIN_DIGITS);
    return;
  }
  u->pin_pending =
      ff_town_ask(u->asks, FF_REQ_BANK_PIN, (u32)ff_item_pin_value(u->pin[0]), (u32)ff_item_pin_value(u->pin[1]), 0, 0);
  u->pending_open = false;
}

// the server's answer to a PIN (ff_town_bank_answer), a refusal also saying TID_DIAG_0028. It answers only the PIN
// request in flight, by the sequence the feed entry carries (FfFeed.req), while its form is up: the answer to one a
// move, a cancel or a close dropped replaces nothing
static void ff_item_ui_bank_said(FfItemUi *u, FfApplets *a, u32 kind, u32 tid, i32 op, u32 req) {
  if (!ff_item_ui_pin_open(a)) ff_item_ui_drop_pin(u);
  u32 ask = ff_town_bank_answer(kind, tid, op);
  if (ask == FF_TOWN_BANK_ASK_NONE || !u->pin_pending || req != u->pin_pending) return;
  u->pin_pending = 0;
  if (ask == FF_TOWN_BANK_ASK_CHANGE) ff_item_ui_password(u, a, true);
  else ff_item_ui_pin_prompt(u, a);
  if (kind == FF_FEED_REFUSED) ff_item_ui_message(u, a, FF_ITEM_PIN_WRONG);
}

// a request the server acked with no answer (a throttled PIN, a refusal of another kind) leaves its form up for a retry
static void ff_item_ui_settle(FfItemUi *u) {
  if (u->pin_pending && !ff_town_asked(u->asks, u->pin_pending)) u->pin_pending = 0;
}

// CWndWorld::Process (WndWorld.cpp:8313-8337): the avatar moved, so the PIN forms close, and an open bank closes with
// its amount prompt and the inventory. The close request is ff_town_client_bank's: its latch hides the session from
// ff_item_ui_bank in the same frame, so the bank window sends none
static void ff_item_ui_moved(FfItemUi *u, FfApplets *a) {
  ff_applets_close(a, FF_APP_CONFIRM_BANK);
  ff_applets_close(a, FF_APP_BANK_PASSWORD);
  ff_item_ui_drop_pin(u);
  if (ff_applet_find_open(a, FF_APP_BANK, NULL) >= 0) {
    ff_applets_close(a, FF_APP_BANK);
    ff_applets_close(a, FF_APP_TRADE_GOLD);
    ff_applets_close(a, FF_APP_INVENTORY);
  }
  if (ff_applet_find_open(a, FF_APP_TRADE_GOLD, NULL) < 0) u->typing = false;
}

// the server's bank session: its window opens when the session does and closes with it; the player closing the window
// is CDPSrvr::OnCloseBankWnd
static void ff_item_ui_bank(FfItemUi *u, FfApplets *a, u32 open, b32 locked) {
  u->bank_locked = locked;
  if (u->pin_pending && !ff_item_ui_pin_open(a)) ff_item_ui_drop_pin(u);
  // a session a dropped OPEN won stays unseen until its owed close ends it
  if (open && !u->bank_open && u->bank_closing) return;
  if (open && !u->bank_open) {
    ff_applets_close(a, FF_APP_CONFIRM_BANK);
    u->typing = false, u->pin_pending = 0;
    ff_item_open_bank(a);
  }
  if (!open && u->bank_open) ff_applets_close(a, FF_APP_BANK), ff_applets_close(a, FF_APP_TRADE_GOLD);
  u->bank_open = open;
}

// CWndTradeGold::OnChildNotify (WndField.cpp:8451-8462, 8502-8523, 8592-8603): at least 1, no more than the stack,
// the purse or the bank slot holds, then SendPutItemBank / SendGetItemBank or SendPutGoldBank / SendGetGoldBank
static void ff_item_ui_gold_ok(FfItemUi *u, FfApplets *a) {
  u->typing = false;
  ff_applets_close(a, FF_APP_TRADE_GOLD);
  i64 n = 0;
  for (u32 i = 0; u->gold[i]; ++i) n = n * 10 + (u->gold[i] - '0');
  n = MAX(1, n);
  if (u->move_src != FF_ITEM_SRC_NONE) {
    b32 put = u->move_src == FF_ITEM_SRC_BAG;
    const FfItemElem *e = put ? &u->items.bag.slots[u->move_slot] : &u->items.bank[0].slots[u->move_slot];
    n = MIN(n, (i64)e->count);
    if (n > 0 && e->item && u->bank_open)
      ff_town_ask(u->asks, put ? FF_REQ_BANK_PUT : FF_REQ_BANK_GET, u->bank_open - 1, 0, (u32)u->move_slot, (u32)n);
    return;
  }
  n = MIN(n, u->gold_deposit ? (i64)u->items.penya : (i64)u->items.bank_penya[0]);
  if (n > 0 && u->bank_open)
    ff_town_ask(u->asks, FF_REQ_BANK_PENYA, u->bank_open - 1, 0, (u32)(i32)(u->gold_deposit ? n : -n), 0);
}

static i32 ff_item_ui_buy_max(const FfItemProp *p) {
  return p && (p->kind3 == FF_IK3_ARROW || p->kind3 == FF_IK3_BCHARM || p->kind3 == FF_IK3_RCHARM) ? 9999
                                                                                                      : FF_MAX_BUY_ITEMCOUNT;
}

static void ff_item_ui_use(FfItemUi *u, FfPlay *p, i32 slot) {
  if (p->hp <= 0 || slot < 0 || (u32)slot >= u->items.bag.size || !u->items.bag.slots[slot].item) return;
  ff_town_ask(u->asks, FF_REQ_USE, (u32)slot, 0, 0, 0);
}

// the server spent a consumable and healed the character's pools, which replicate with it
static void ff_item_ui_used(FfItemUi *u, u32 item) {
  const FfItemProp *ip = ff_item_prop(item);
  if (ip && !ip->permanence) ff_item_ui_logged(u, "item_remove", item, 1);
}

static void ff_item_ui_take_off(FfItemUi *u, i32 part) {
  if (part < 0 || part >= FF_PARTS_MAX || !u->items.equip[part].item) return;
  ff_town_ask(u->asks, FF_REQ_TAKE_OFF, (u32)part, 0, 0, 0);
}

static b32 ff_item_ui_trading(const FfApplets *a) {
  return ff_applet_find_open(a, FF_APP_SHOP, NULL) >= 0 || ff_applet_find_open(a, FF_APP_BANK, NULL) >= 0;
}

static CString ff_item_message_text(const FfItemUi *u, const FfApplets *a) {
  return ff_applet_find_open(a, FF_APP_MESSAGEBOX, NULL) >= 0 ? u->message : NULL;
}

static void ff_item_ui_drop(FfItemUi *u, FfApplets *a, FfPlay *p, f32 x, f32 y, f32 w, f32 h) {
  i32 target = ff_item_top_id(a, x, y);
  i32 src = u->press_src, index = u->press_index;
  if (src == FF_ITEM_SRC_SHOP && target == FF_APP_INVENTORY) {
    // CWndInventory::OnChildNotify (WndField.cpp:1756-1803): a shop item dropped in the bag asks how many to buy, but
    // only with GetGold() - GetCost() >= 0, else a message box says TID_DIAG_0048 ("Not enough penya."); with no room
    // in the bag for one nothing opens and nothing is sent (oracle shop.buy.longsword.fullbag). Both read the client's
    // copy only: the server checks both again on FF_REQ_BUY
    const FfItemProp *ip = index >= 0 ? ff_item_prop(ff_shop_items[index].item) : NULL;
    if (!ip) return;
    const u32 pre = ff_items_shop_preflight(u->items.penya, &u->items.bag, ip);
    if (pre == FF_SHOP_PREFLIGHT_PAY) {
      ff_item_ui_message(u, a, "Not enough penya.");
      return;
    }
    if (pre == FF_SHOP_PREFLIGHT_ROOM) return;
    u->buy_entry = index;
    u->buy_count = 1;
    ff_item_open_centered(a, FF_APP_CONFIRM_BUY);
    return;
  }
  if (src == FF_ITEM_SRC_BAG && target == FF_APP_SHOP && u->shop_npc >= 0) {
    // CWndShop::OnChildNotify: a bag item dropped on the shop asks how many to sell, the whole stack by default
    u->sell_slot = index;
    u->sell_count = u->items.bag.slots[index].count;
    ff_item_open_centered(a, FF_APP_CONFIRM_SELL);
    return;
  }
  // CWndBank::OnChildNotify (WndBank.cpp:230-250) and CWndInventory::OnChildNotify (WndField.cpp:1860-1880): one item
  // moves at once, a larger stack asks how many first, prefilled with all of it
  b32 put = src == FF_ITEM_SRC_BAG && target == FF_APP_BANK && ff_item_bank_at(u, a, x, y) >= 0;
  if (put || (src == FF_ITEM_SRC_BANK && target == FF_APP_INVENTORY)) {
    i32 count = put ? u->items.bag.slots[index].count : u->items.bank[0].slots[index].count;
    if (!u->bank_open || count < 1) return;
    if (count == 1) {
      ff_town_ask(u->asks, put ? FF_REQ_BANK_PUT : FF_REQ_BANK_GET, u->bank_open - 1, 0, (u32)index, 1);
      return;
    }
    u->move_src = src, u->move_slot = index;
    Allocator va = FF_APPLET_ALLOC();
    String all = str_format(&va, "%", fmt_i32(count));
    cstr_copy_bounded(u->gold, sizeof u->gold, all.value, all.len);
    ff_item_open_centered(a, FF_APP_TRADE_GOLD);
    ff_item_ui_type(u, a);
    return;
  }
  // the purse's Penya dropped on the bank, or the bank's on the inventory, asks how much (CWndTradeGold, prefilled
  // with all of it: OnInitialUpdate, WndField.cpp:8417-8431)
  if ((src == FF_ITEM_SRC_GOLD && target == FF_APP_BANK) || (src == FF_ITEM_SRC_BANK_GOLD && target == FF_APP_INVENTORY)) {
    u->gold_deposit = src == FF_ITEM_SRC_GOLD, u->move_src = FF_ITEM_SRC_NONE;
    Allocator va = FF_APPLET_ALLOC();
    String all = str_format(&va, "%", fmt_i32(u->gold_deposit ? u->items.penya : u->items.bank_penya[0]));
    cstr_copy_bounded(u->gold, sizeof u->gold, all.value, all.len);
    ff_item_open_centered(a, FF_APP_TRADE_GOLD);
    ff_item_ui_type(u, a);
    return;
  }
  if (src == FF_ITEM_SRC_EQUIP && target == FF_APP_INVENTORY && ff_item_bag_at(u, a, x, y) >= 0) {
    ff_item_ui_take_off(u, index);
    return;
  }
  if (src == FF_ITEM_SRC_BAG && target == FF_APP_INVENTORY && ff_item_equip_at(u, a, x, y) >= 0) {
    // CWndInventory::OnChildNotify (WndField.cpp:1740): bag to equipment pane is SendDoUseItem, refused while trading
    if (!ff_item_ui_trading(a)) ff_item_ui_use(u, p, index);
    return;
  }
  if (src != FF_ITEM_SRC_BAG || target >= 0) return;
  for (i32 i = 0; i < 9; ++i)
    if (ff_applet_inside(ff_item_task_slot(i, w, h), x, y)) {
      // CWndTaskBar::OnDropIcon: the slot keeps a shortcut to the item; the item stays in the bag
      a->hud->taskbar[a->hud->page][i] = u->items.bag.slots[index].item;
      return;
    }
}

static b32 ff_item_ui_release(FfItemUi *u, FfApplets *a, FfPlay *p, f32 x, f32 y, f32 w, f32 h) {
  if (u->press_src == FF_ITEM_SRC_NONE) return false;
  f32 dx = x - u->press_at[0], dy = y - u->press_at[1];
  if (dx * dx + dy * dy > 16) ff_item_ui_drop(u, a, p, x, y, w, h);
  u->press_src = FF_ITEM_SRC_NONE;
  return true;
}

static b32 ff_item_ui_click_confirm(FfItemUi *u, FfApplets *a, FfPlay *p, FfPlayHud *hud, i32 top, f32 x, f32 y) {
  if (top == FF_APP_CONFIRM_BUY) {
    const FfShopItem *it = u->buy_entry >= 0 ? &ff_shop_items[u->buy_entry] : NULL;
    const FfItemProp *ip = it ? ff_item_prop(it->item) : NULL;
    i32 cap = ff_item_ui_buy_max(ip);
    if (ff_item_hit(a, top, "WIDC_PLUS", x, y)) u->buy_count = MIN(cap, u->buy_count + 1);
    else if (ff_item_hit(a, top, "WIDC_MINUS", x, y)) u->buy_count = MAX(1, u->buy_count - 1);
    else if (ff_item_hit(a, top, "WIDC_MAX", x, y)) u->buy_count = cap;
    else if (ff_item_hit(a, top, "WIDC_CANCEL", x, y)) ff_applets_close(a, top);
    else if (ff_item_hit(a, top, "WIDC_OK", x, y)) {
      // CWndConfirmBuy::OnOK (WndShop.cpp:540): a total past the purse is refused before SendBuyItem
      if (ip && (i64)u->buy_count * MAX(1, (i32)ip->cost) > u->items.penya)
        ff_hud_message(hud, p, "You do not have enough Penya.");
      else if (it && u->shop_npc >= 0 && ff_item_ui_close_npc(FF_MMI_TRADE, p->position) >= 0)
        ff_town_ask(u->asks, FF_REQ_BUY, (u32)u->shop_npc, (u32)u->buy_entry, 0, (u32)u->buy_count);
      ff_applets_close(a, top);
    }
    return true;
  }
  if (top == FF_APP_CONFIRM_SELL) {
    if (ff_item_hit(a, top, "WIDC_OK", x, y)) {
      if (u->shop_npc >= 0 && ff_item_ui_close_npc(FF_MMI_TRADE, p->position) >= 0 &&
          u->sell_count > 0)
        ff_town_ask(u->asks, FF_REQ_SELL, (u32)u->shop_npc, (u32)u->sell_slot, (u32)u->sell_count, 0);
      ff_applets_close(a, top);
    } else if (ff_item_hit(a, top, "WIDC_CANCEL", x, y)) ff_applets_close(a, top);
    return true;
  }
  if (top == FF_APP_CONFIRM_BANK) {
    if (ff_item_hit(a, top, "WIDC_EDIT1", x, y)) ff_item_ui_type(u, a);
    else if (ff_item_hit(a, top, "WIDC_OK", x, y)) ff_item_ui_confirm_bank(u, a);
    else if (ff_item_hit(a, top, "WIDC_CHANGE_PASS", x, y)) ff_item_ui_password(u, a, true);
    else if (ff_item_hit(a, top, "WIDC_CANCEL", x, y)) {
      u->typing = false;
      ff_applets_close(a, top);
    }
    return true;
  }
  if (top == FF_APP_BANK_PASSWORD) {
    static const char *const fields[3] = {"WIDC_EDIT1", "WIDC_EDIT2", "WIDC_EDIT3"};
    for (i32 i = u->pin_change ? 0 : 1; i < 3; ++i)
      if (ff_item_hit(a, top, fields[i], x, y)) u->pin_field = i, ff_item_ui_type(u, a);
    if (ff_item_hit(a, top, "WIDC_OK", x, y)) ff_item_ui_password_ok(u, a);
    else if (ff_item_hit(a, top, "WIDC_CANCEL", x, y)) {
      u->typing = false;
      ff_applets_close(a, top);
    }
    return true;
  }
  if (top == FF_APP_TRADE_GOLD) {
    if (ff_item_hit(a, top, "WIDC_EDIT", x, y)) ff_item_ui_type(u, a);
    else if (ff_item_hit(a, top, "WIDC_OK", x, y)) ff_item_ui_gold_ok(u, a);
    else if (ff_item_hit(a, top, "WIDC_CANCEL", x, y)) {
      u->typing = false;
      ff_applets_close(a, top);
    }
    return true;
  }
  return false;
}

// left presses among a frame's input events: a slow frame can hold both halves of a double-click
// (a touch start also arrives as a MOUSE_LEFT key down, so the two are counted apart)
static u32 ff_item_ui_presses(const AppInputEvents *events) {
  u32 keys = 0, touches = 0;
  for (u32 i = 0; i < events->len; ++i) {
    keys += events->events[i].type == INPUT_EVENT_KEYDOWN && events->events[i].key.type == MOUSE_LEFT;
    touches += events->events[i].type == INPUT_EVENT_TOUCH_START;
  }
  return MAX(keys, touches);
}

static void ff_ui_pointer_begin(FfItemUi *u, b32 focus_lost) {
  u->used_down = u->used_up = 0;
  if (focus_lost) {
    u->pushed_control = 0;
    u->press_src = FF_ITEM_SRC_NONE;
  }
}

// A child dispatched during replay cannot press the window newly exposed beneath it in the late pointer pass.
static u32 ff_ui_remaining_pointer(const FfItemUi *u, InputSystem *in, const AppInputEvents *events) {
  u32 presses = ff_item_ui_presses(events);
  presses -= MIN(presses, u->used_down);
  if (u->used_down && !presses) in->buttons[MOUSE_LEFT].pressed_this_frame = false;
  if (u->used_up) {
    u32 releases = 0;
    for (u32 i = 0; i < events->len; ++i)
      releases += events->events[i].type == INPUT_EVENT_KEYUP && events->events[i].key.type == MOUSE_LEFT;
    if (releases <= u->used_up) in->buttons[MOUSE_LEFT].released_this_frame = false;
  }
  if (u->pushed_control) in->buttons[MOUSE_LEFT].is_pressed = false;
  return presses;
}

// CWndTaskBar::Process executes one shortcut on the current page and clears its level (WndTaskBar.cpp:2401–2423).
static void ff_taskbar_poll(FfItemUi *u, FfPlayHud *hud, FfPlay *p, b32 *down) {
  for (u32 i = 0; i < ARRAY_SIZE(hud->taskbar[0]); ++i) {
    if (!down[KEY_F1 + i]) continue;
    down[KEY_F1 + i] = false;
    if (hud->confirm_reset || p->hp <= 0) continue;
    u32 item = hud->taskbar[hud->page][i];
    if (item & FF_TASKBAR_SKILL) ff_hud_job_shortcut(hud, p, item & ~FF_TASKBAR_SKILL);
    else if (item) ff_item_ui_use(u, p, ff_items_find(&u->items.bag, item));
    else ff_hud_skill_shortcut(hud, p, (i32)i);
  }
}

static i32 ff_item_edit_prompt(const FfApplets *a) {
  if (ff_applet_find_open(a, FF_APP_BANK_PASSWORD, NULL) >= 0) return FF_APP_BANK_PASSWORD;
  if (ff_applet_find_open(a, FF_APP_CONFIRM_BANK, NULL) >= 0) return FF_APP_CONFIRM_BANK;
  if (ff_applet_find_open(a, FF_APP_TRADE_GOLD, NULL) >= 0) return FF_APP_TRADE_GOLD;
  return 0;
}

static void ff_item_edit_message(FfItemUi *u, FfApplets *a, i32 prompt, u32 key, u32 cp) {
  if (!prompt || !u->typing) return;
  b32 password = prompt == FF_APP_BANK_PASSWORD, pin = prompt == FF_APP_CONFIRM_BANK;
  char *text = password ? u->pin[u->pin_field] : pin ? u->entry : u->gold;
  i32 n = (i32)cstr_len(text), cap = password || pin ? (i32)sizeof u->entry - 1 : 10;
  if (cp && n < cap && (password || pin ? cp >= 0x20 && cp <= 0x7e : cp >= '0' && cp <= '9')) {
    text[n] = (char)cp;
    text[n + 1] = 0;
  }
  if (key == KEY_BACKSPACE && n) text[n - 1] = 0;
  if (key == KEY_ENTER)
    password ? ff_item_ui_password_ok(u, a) : pin ? ff_item_ui_confirm_bank(u, a) : ff_item_ui_gold_ok(u, a);
  else if (key == KEY_ESCAPE) {
    u->typing = false;
    ff_applets_close(a, prompt);
  }
}

// returns true when the input belonged to the item windows
static b32 ff_item_ui_input(FfItemUi *u, FfApplets *a, FfPlay *p, FfPlayHud *hud, const InputSystem *in, f32 w, f32 h,
                            f32 dt, u32 presses) {
  u->time += dt;
  if (u->pin_pending && !ff_item_ui_pin_open(a)) ff_item_ui_drop_pin(u);
  FfAppletRect box;
  if (ff_applet_find_open(a, FF_APP_MESSAGEBOX, &box) >= 0) {
    f32 x = in->mouse_pos.x, y = in->mouse_pos.y;
    if (in->buttons[KEY_ENTER].pressed_this_frame || in->buttons[KEY_ESCAPE].pressed_this_frame ||
        ((in->buttons[MOUSE_LEFT].pressed_this_frame || presses) &&
         (ff_item_hit(a, FF_APP_MESSAGEBOX, "WIDC_OK", x, y) || ff_applet_inside(ff_applet_close_rect(box), x, y))))
      ff_applets_close(a, FF_APP_MESSAGEBOX);
    return true;
  }
  if (ff_applet_find_open(a, FF_APP_SHOP, NULL) < 0) {
    u->shop_npc = -1;
    ff_applets_close(a, FF_APP_CONFIRM_BUY);
    ff_applets_close(a, FF_APP_CONFIRM_SELL);
  }
  // CWndInventory::OnDestroy (WndField.cpp:1099-1101): the bank goes with the inventory
  if (ff_applet_find_open(a, FF_APP_INVENTORY, NULL) < 0) ff_applets_close(a, FF_APP_BANK);
  b32 shown = ff_applet_find_open(a, FF_APP_BANK, NULL) >= 0;
  // the server's close goes the way a move's does (ff_town_client_bank), retried until the queue takes it
  if (u->bank_shown && !shown && u->bank_open) u->bank_closing = true, ff_applets_close(a, FF_APP_TRADE_GOLD);
  u->bank_shown = shown;
  i32 prompt = ff_item_edit_prompt(a);
  if (!prompt) u->typing = false;
  if (u->typing) {
    for (u32 i = 0; i < in->chars_len; ++i) ff_item_edit_message(u, a, prompt, KEY_MAX, in->chars[i]);
    for (u32 key = 0; key < KEY_MAX && u->typing; ++key)
      if (in->buttons[key].pressed_this_frame) ff_item_edit_message(u, a, prompt, key, 0);
  }
  f32 x = in->mouse_pos.x, y = in->mouse_pos.y;
  i32 top = ff_item_top_id(a, x, y);
  if (top == FF_APP_INVENTORY && in->scroll_delta.y != 0) {
    i32 cols = MAX(1, ff_item_bag_area(a).w / FF_ITEM_CELL);
    i32 rows = ((i32)u->items.bag.size + cols - 1) / cols, shown = ff_item_bag_visible(a) / cols;
    u->scroll = (i32)m_clampf((f32)u->scroll - in->scroll_delta.y, 0, (f32)MAX(0, rows - shown));
  }
  if ((top == FF_APP_SHOP || top == FF_APP_BANK) && in->scroll_delta.y != 0) {
    FfAppletRect area = top == FF_APP_SHOP ? ff_item_shop_area(a) : ff_item_bank_area(a);
    i32 cols = MAX(1, area.w / FF_ITEM_CELL), n = top == FF_APP_SHOP ? ff_item_shop_count(u) : (i32)u->items.bank[0].size;
    i32 *scroll = top == FF_APP_SHOP ? &u->shop_scroll : &u->bank_scroll;
    *scroll = (i32)m_clampf((f32)*scroll - in->scroll_delta.y, 0, (f32)MAX(0, (n + cols - 1) / cols - area.h / FF_ITEM_CELL));
  }
  // a frame holding a release and the next press keeps the button down, so pressed_this_frame misses it
  if (in->buttons[MOUSE_LEFT].pressed_this_frame || presses > 0) {
    u->press_src = FF_ITEM_SRC_NONE;
    u->press_at[0] = x, u->press_at[1] = y;
    if (ff_item_ui_click_confirm(u, a, p, hud, top, x, y)) return true;
    i32 index = -1, src = FF_ITEM_SRC_NONE;
    if (top == FF_APP_SHOP) {
      for (i32 t = 0; t < 4; ++t)
        if (ff_applet_inside(ff_item_shop_tab(a, t), x, y)) u->shop_tab = t, u->shop_scroll = 0;
      index = ff_item_shop_at(u, a, x, y), src = FF_ITEM_SRC_SHOP;
    } else if (top == FF_APP_INVENTORY) {
      index = ff_item_bag_at(u, a, x, y), src = FF_ITEM_SRC_BAG;
      if (index >= 0 && !u->items.bag.slots[index].item) index = -1;
      if (index < 0) {
        index = ff_item_equip_at(u, a, x, y), src = FF_ITEM_SRC_EQUIP;
        if (index >= 0 && !u->items.equip[index].item) index = -1;
      }
    } else if (top == FF_APP_BANK) {
      index = ff_item_bank_at(u, a, x, y), src = FF_ITEM_SRC_BANK;
      if (index >= 0 && !u->items.bank[0].slots[index].item) index = -1;
    }
    if (index < 0 && top == FF_APP_INVENTORY && ff_item_hit(a, top, "WIDC_GOLD", x, y) && u->items.penya > 0)
      index = 0, src = FF_ITEM_SRC_GOLD;
    if (index < 0 && top == FF_APP_BANK && ff_item_hit(a, top, "WIDC_BANKGOLD_0", x, y) && u->items.bank_penya[0] > 0)
      index = 0, src = FF_ITEM_SRC_BANK_GOLD;
    if (index < 0) return top >= 0;
    b32 twice = presses >= 2 || (u->click_src == src && u->click_index == index && u->time - u->click_time < 0.5f);
    u->click_src = twice ? FF_ITEM_SRC_NONE : src;
    u->click_index = index;
    u->click_time = u->time;
    if (twice && src == FF_ITEM_SRC_EQUIP) {
      // CWndInventory::OnLButtonDblClk (WndField.cpp:2742) -> SendDoEquip(item, part)
      ff_item_ui_take_off(u, index);
      return true;
    }
    if (twice && src == FF_ITEM_SRC_BAG) {
      // a bag double-click is SendDoUseItem(item, -1); the inventory refuses item use while trading
      if (!ff_item_ui_trading(a)) ff_item_ui_use(u, p, index);
      return true;
    }
    u->press_src = src;
    u->press_index = index;
    return true;
  }
  if (in->buttons[MOUSE_LEFT].released_this_frame && ff_item_ui_release(u, a, p, x, y, w, h)) return true;
  return u->press_src != FF_ITEM_SRC_NONE || u->typing;
}

// a frame of window input: the item windows, then the applets and chat. An editor that held the keyboard when the frame
// began (held: ff_item_ui_holds_keys sampled before the snapshot's handling) keeps every key from the applets, the
// Enter or Escape that closes it and a snapshot that closed it included; with the guide's window under the mouse only
// the keys reach the applets
static void ff_item_ui_frame(FfItemUi *u, FfApplets *a, FfPlay *p, FfPlayHud *hud, const FfAppletView *view,
                             const InputSystem *in, f32 w, f32 h, f32 dt, u32 presses, b32 items, b32 blocked,
                             b32 guide_over, b32 held) {
  if (a->chat_return) return;
  b32 keys = !held && !ff_item_ui_holds_keys(u, a);
  if (items) ff_item_ui_input(u, a, p, hud, in, w, h, dt, presses);
  keys = keys && !ff_item_ui_holds_keys(u, a);
  if (blocked || !guide_over) ff_applets_input(a, view, in, w, h, blocked, keys);
  else if (keys && !ff_applet_chat_keys(a, in) && !ff_applet_keys(a, in) && in->buttons[KEY_ENTER].pressed_this_frame)
    ff_applets_chat_open(a);
}

// ---------- draw ----------

static i16 ff_item_window_z(const FfApplets *a, i32 id) {
  i32 slot = ff_applet_slot(id);
  for (i32 i = 0; i < a->depth; ++i)
    if (a->order[i] == slot) return (i16)(FF_APPLET_Z + 2 + i * 4 + 3);
  return (i16)FF_APPLET_Z;
}

static void ff_item_box(FfAppletRect r, HzUIColor color, i16 z) {
  if (r.w <= 0 || r.h <= 0) return;
  HzUIElementDesc d = ff_applet_el(r, z);
  d.background_color = color;
  ui_element_of(&d) {}
}

// CItemBase::GetTexture (Item.cpp:114): the item's colour-keyed icon from Item/, -1 where the pack has none
static i32 ff_item_icon(u32 item) {
  i32 lo = 0, hi = FF_ITEM_ICON_COUNT - 1;
  while (lo <= hi) {
    i32 mid = (lo + hi) / 2;
    if (ff_item_icons[mid].item == item) return (i32)ff_item_icons[mid].tex;
    if (ff_item_icons[mid].item < item) lo = mid + 1;
    else hi = mid - 1;
  }
  return -1;
}

static void ff_item_draw_elem(const FfMedia *m, FfAppletRect r, const FfItemElem *e, b32 hover, i16 z) {
  Allocator ta = FF_APPLET_ALLOC();
  ff_item_box((FfAppletRect){r.x + 1, r.y + 1, r.w - 2, r.h - 2},
              hover ? (HzUIColor){92,84,64,200} : (HzUIColor){24,22,30,170}, z);
  if (!e || !e->item) return;
  i32 icon = ff_item_icon(e->item);
  if (icon >= 0) {
    // the 32x32 icon centred in its cell (CWndInventory draws it at the cell's corner, WndField.cpp:1414)
    ff_applet_pic(m, (FfAppletRect){r.x + (r.w - 32) / 2, r.y + (r.h - 32) / 2, 32, 32}, icon, (i16)(z + 1));
  } else {
    const FfItemProp *p = ff_item_prop(e->item);
    const char *tail = p ? p->symbol : "?";
    for (const char *c = tail; *c; ++c)
      if (*c == '_') tail = c + 1;
    ff_applet_label((FfAppletRect){r.x + 2, r.y + 2, r.w - 4, 12}, cstr_to_str(tail), 9, (HzUIColor){236,226,190,255},
                    (i16)(z + 1));
  }
  if (e->count > 1)
    ff_applet_label((FfAppletRect){r.x + 14, r.y + 18, r.w - 14, 13}, str_format(&ta, "%", fmt_i32(e->count)), 11,
                    (HzUIColor){176,176,240,255}, (i16)(z + 2));
}

static void ff_item_button(const FfApplets *a, i32 window, const char *symbol, const char *caption, i16 z) {
  FfAppletRect r = ff_item_control(a, window, symbol);
  const FfAppletControl *c = ff_applet_control(window, symbol);
  if (!r.w || (c && c->tex[0] >= 0)) return;
  b32 hover = ff_applet_inside(r, a->mouse[0], a->mouse[1]);
  ff_item_box(r, hover ? (HzUIColor){120,104,70,230} : (HzUIColor){62,56,46,230}, z);
  ff_applet_label((FfAppletRect){r.x + 4, r.y, r.w - 6, r.h}, cstr_to_str(caption), 11, (HzUIColor){255,255,255,255},
                  (i16)(z + 1));
}

static void ff_item_ui_draw(const FfItemUi *u, const FfApplets *a, const FfMedia *m, f32 w, f32 h) {
  Allocator ta = FF_APPLET_ALLOC();
  f32 mx = a->mouse[0], my = a->mouse[1];
  HzUIColor text = {232,228,216,255};
  CString message = ff_item_message_text(u, a);
  if (message) {
    i16 z = ff_item_window_z(a, FF_APP_MESSAGEBOX);
    ff_applet_label(ff_item_control(a, FF_APP_MESSAGEBOX, "WIDC_TEXT"), cstr_to_str(message), 12,
                    (HzUIColor){30,30,30,255}, z);
    ff_item_button(a, FF_APP_MESSAGEBOX, "WIDC_OK", "OK", z);
  }
  if (ff_applet_find_open(a, FF_APP_INVENTORY, NULL) >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_INVENTORY);
    FfAppletRect area = ff_item_bag_area(a);
    i32 shown = ff_item_bag_visible(a), first = u->scroll * MAX(1, area.w / FF_ITEM_CELL);
    for (i32 i = 0; i < shown && first + i < (i32)u->items.bag.size; ++i) {
      FfAppletRect r = ff_item_cell(area, i);
      ff_item_draw_elem(m, r, &u->items.bag.slots[first + i], ff_applet_inside(r, mx, my), z);
    }
    for (u32 i = 0; i < ARRAY_SIZE(ff_item_equip_cells); ++i) {
      FfAppletRect r = ff_item_control(a, FF_APP_INVENTORY, ff_item_equip_cells[i].control);
      i32 part = ff_item_equip_cells[i].part;
      if (!r.w || (part == FF_PARTS_LWEAPON && !u->items.equip[part].item)) continue;
      ff_item_draw_elem(m, r, &u->items.equip[part], ff_applet_inside(r, mx, my), z);
    }
  }
  if (ff_applet_find_open(a, FF_APP_SHOP, NULL) >= 0 && u->shop_npc >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_SHOP);
    FfAppletRect area = ff_item_shop_area(a);
    i32 hover = ff_item_shop_at(u, a, mx, my), cells = MAX(1, area.w / FF_ITEM_CELL) * (area.h / FF_ITEM_CELL);
    for (i32 i = 0; i < cells; ++i) {
      i32 at = ff_shop_find(ff_npcs[u->shop_npc].key, u->shop_tab, ff_item_grid_first(area, u->shop_scroll) + i);
      if (at < 0) break;
      FfItemElem e = {ff_shop_items[at].item, ff_shop_items[at].count, 0};
      ff_item_draw_elem(m, ff_item_cell(area, i), &e, hover == at, z);
    }
    for (i32 t = 0; t < 4; ++t) {
      FfAppletRect r = ff_item_shop_tab(a, t);
      ff_item_box(r, t == u->shop_tab ? (HzUIColor){120,104,70,230} : (HzUIColor){50,46,40,220}, z);
      ff_applet_label((FfAppletRect){r.x + 6, r.y, r.w - 8, r.h}, str_format(&ta, "%", fmt_i32(t + 1)), 11, text,
                      (i16)(z + 1));
    }
    const FfItemProp *p = hover >= 0 ? ff_item_prop(ff_shop_items[hover].item) : NULL;
    FfAppletRect cost = ff_item_control(a, FF_APP_SHOP, "WIDC_COST");
    if (p) ff_applet_label(cost, str_format(&ta, "%", fmt_u32(p->cost)), 12, text, (i16)(z + 1));
  }
  if (ff_applet_find_open(a, FF_APP_BANK, NULL) >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_BANK);
    FfAppletRect area = ff_item_bank_area(a);
    i32 shown = MAX(1, area.w / FF_ITEM_CELL) * (area.h / FF_ITEM_CELL), first = ff_item_grid_first(area, u->bank_scroll);
    for (i32 i = 0; i < shown && first + i < (i32)u->items.bank[0].size; ++i) {
      FfAppletRect r = ff_item_cell(area, i);
      ff_item_draw_elem(m, r, &u->items.bank[0].slots[first + i], ff_applet_inside(r, mx, my), z);
    }
    for (i32 b = 0; b < FF_BANK_SLOTS; ++b) {
      Allocator va = FF_APPLET_ALLOC();
      String id = str_format(&va, "WIDC_BANKGOLD_%", fmt_i32(b));
      ff_applet_label(ff_item_control(a, FF_APP_BANK, id.value), str_format(&ta, "%", fmt_i32(u->items.bank_penya[b])), 12,
                      text, (i16)(z + 1));
    }
  }
  if (ff_applet_find_open(a, FF_APP_CONFIRM_BUY, NULL) >= 0 && u->buy_entry >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_CONFIRM_BUY);
    const FfItemProp *p = ff_item_prop(ff_shop_items[u->buy_entry].item);
    ff_applet_label(ff_item_control(a, FF_APP_CONFIRM_BUY, "WIDC_STATIC"), cstr_to_str(p ? p->symbol : ""), 12, text, z);
    ff_applet_label(ff_item_control(a, FF_APP_CONFIRM_BUY, "WIDC_CONTROL2"), str_format(&ta, "%", fmt_i32(u->buy_count)),
                    12, text, z);
    ff_applet_label(ff_item_control(a, FF_APP_CONFIRM_BUY, "WIDC_STATIC2"),
                    str_format(&ta, "%", fmt_i64((i64)u->buy_count * (p ? MAX(1, (i64)p->cost) : 0))), 12, text, z);
    ff_item_button(a, FF_APP_CONFIRM_BUY, "WIDC_PLUS", "+", z);
    ff_item_button(a, FF_APP_CONFIRM_BUY, "WIDC_MINUS", "-", z);
    ff_item_button(a, FF_APP_CONFIRM_BUY, "WIDC_MAX", "Max", z);
    ff_item_button(a, FF_APP_CONFIRM_BUY, "WIDC_OK", "OK", z);
    ff_item_button(a, FF_APP_CONFIRM_BUY, "WIDC_CANCEL", "Cancel", z);
  }
  if (ff_applet_find_open(a, FF_APP_CONFIRM_SELL, NULL) >= 0 && u->sell_slot >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_CONFIRM_SELL);
    const FfItemProp *p = ff_item_prop(u->items.bag.slots[u->sell_slot].item);
    ff_applet_label(ff_item_control(a, FF_APP_CONFIRM_SELL, "WIDC_STATIC"), cstr_to_str(p ? p->symbol : ""), 12, text, z);
    ff_applet_label(ff_item_control(a, FF_APP_CONFIRM_SELL, "WIDC_EDITSELL"), str_format(&ta, "%", fmt_i32(u->sell_count)),
                    12, text, z);
    ff_applet_label(ff_item_control(a, FF_APP_CONFIRM_SELL, "WIDC_STATIC2"),
                    str_format(&ta, "%", fmt_i32(u->sell_count * MAX(1, p ? (i32)(p->cost / 4) : 0))), 12, text, z);
    ff_item_button(a, FF_APP_CONFIRM_SELL, "WIDC_OK", "OK", z);
    ff_item_button(a, FF_APP_CONFIRM_SELL, "WIDC_CANCEL", "Cancel", z);
  }
  if (ff_applet_find_open(a, FF_APP_CONFIRM_BANK, NULL) >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_CONFIRM_BANK);
    i32 n = (i32)cstr_len(u->entry);
    FfAppletRect edit = ff_item_control(a, FF_APP_CONFIRM_BANK, "WIDC_EDIT1");
    ff_item_box(edit, u->typing ? (HzUIColor){40,40,60,230} : (HzUIColor){24,22,30,200}, z);
    ff_applet_label((FfAppletRect){edit.x + 4, edit.y, edit.w - 6, edit.h},
                    str_format(&ta, "%%", fmt_cstr(&"*******"[7 - MIN(7, n)]), fmt_cstr(u->typing ? "_" : "")), 12,
                    text, (i16)(z + 1));
    ff_item_button(a, FF_APP_CONFIRM_BANK, "WIDC_OK", "OK", z);
    ff_item_button(a, FF_APP_CONFIRM_BANK, "WIDC_CANCEL", "Cancel", z);
    ff_item_button(a, FF_APP_CONFIRM_BANK, "WIDC_CHANGE_PASS", "Change", z);
  }
  if (ff_applet_find_open(a, FF_APP_BANK_PASSWORD, NULL) >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_BANK_PASSWORD);
    static const char *const fields[3] = {"WIDC_EDIT1", "WIDC_EDIT2", "WIDC_EDIT3"};
    for (i32 i = 0; i < 3; ++i) {
      i32 n = (i32)cstr_len(u->pin[i]);
      b32 typing = u->typing && u->pin_field == i;
      FfAppletRect edit = ff_item_control(a, FF_APP_BANK_PASSWORD, fields[i]);
      ff_item_box(edit, typing ? (HzUIColor){40,40,60,230} : (HzUIColor){24,22,30,200}, z);
      ff_applet_label((FfAppletRect){edit.x + 4, edit.y, edit.w - 6, edit.h},
                      str_format(&ta, "%%", fmt_cstr(&"*******"[7 - MIN(7, n)]), fmt_cstr(typing ? "_" : "")), 12,
                      text, (i16)(z + 1));
    }
    ff_item_button(a, FF_APP_BANK_PASSWORD, "WIDC_OK", "OK", z);
    ff_item_button(a, FF_APP_BANK_PASSWORD, "WIDC_CANCEL", "Cancel", z);
  }
  if (ff_applet_find_open(a, FF_APP_TRADE_GOLD, NULL) >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_TRADE_GOLD);
    FfAppletRect edit = ff_item_control(a, FF_APP_TRADE_GOLD, "WIDC_EDIT");
    if (u->move_src != FF_ITEM_SRC_NONE) {
      ff_applet_label(ff_item_control(a, FF_APP_TRADE_GOLD, "WIDC_STATIC"), cstr_to_str(FF_ITEM_MOVE_COUNT), 12, text, z);
      ff_applet_label(ff_item_control(a, FF_APP_TRADE_GOLD, "WIDC_CONTROL1"), cstr_to_str(FF_ITEM_MOVE_NUMBER), 12, text, z);
    }
    ff_item_box(edit, u->typing ? (HzUIColor){40,40,60,230} : (HzUIColor){24,22,30,200}, z);
    ff_applet_label((FfAppletRect){edit.x + 4, edit.y, edit.w - 6, edit.h},
                    str_format(&ta, "%%", fmt_cstr(u->gold), fmt_cstr(u->typing ? "_" : "")), 12, text, (i16)(z + 1));
    ff_item_button(a, FF_APP_TRADE_GOLD, "WIDC_OK", "OK", z);
    ff_item_button(a, FF_APP_TRADE_GOLD, "WIDC_CANCEL", "Cancel", z);
  }
  for (i32 i = 0; i < 9; ++i) {
    u32 item = a->hud->taskbar[a->hud->page][i];
    if (!item) continue;
    if (item & FF_TASKBAR_SKILL) {
      ff_applet_label(ff_item_task_slot(i, w, h), ff_hud_skill_label((item & ~FF_TASKBAR_SKILL) - 1), 9,
                      (HzUIColor){236,232,222,255}, (i16)(FF_APPLET_Z - 10));
      continue;
    }
    FfItemElem e = {item, ff_items_count(&u->items.bag, item), 0};
    ff_item_draw_elem(m, ff_item_task_slot(i, w, h), &e, false, (i16)(FF_APPLET_Z - 10));
  }
  if (u->press_src == FF_ITEM_SRC_NONE) return;
  f32 dx = mx - u->press_at[0], dy = my - u->press_at[1];
  if (dx * dx + dy * dy <= 16) return;
  FfItemElem e = {0};
  if (u->press_src == FF_ITEM_SRC_BAG) e = u->items.bag.slots[u->press_index];
  if (u->press_src == FF_ITEM_SRC_BANK) e = u->items.bank[0].slots[u->press_index];
  if (u->press_src == FF_ITEM_SRC_EQUIP) e = u->items.equip[u->press_index];
  if (u->press_src == FF_ITEM_SRC_SHOP) e = (FfItemElem){ff_shop_items[u->press_index].item, 1, 0};
  ff_item_draw_elem(m, (FfAppletRect){(i32)mx - 16, (i32)my - 16, 32, 32}, &e, true, (i16)(FF_APPLET_Z + 380));
}

#endif
