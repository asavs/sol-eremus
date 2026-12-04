#ifndef FLYFF_PLAY_PARTY_H
#define FLYFF_PLAY_PARTY_H

// the party window (APP_PARTY) and the invite confirm (CWndPartyConfirm, DPClient.cpp:4483-4518), drawn from the
// server's FfParty view and the characters this client's world replicates (FfIdentity); every button is one request on
// the town queue and nothing here changes a party. A character is "Character N", its roster slot + 1: this port's
// characters have no names
#define FF_APP_PARTY 195
#define FF_PARTY_NEAR 8
#define FF_PARTY_NOTES FF_HUD_NOTICES

typedef struct {
  u32 slot; // roster slot + 1
  i32 level;
} FfPartyNear;

typedef struct {
  FfPartyNear near[FF_PARTY_NEAR]; // the other characters this client sees, by slot
  u32 near_count;
  u32 selected; // the member picked in the list, roster slot + 1
  FfPartyConfirm confirm;
  char *note[FF_PARTY_NOTES]; // the HUD keeps a notice's pointer, so its text lives here until the ring comes round
  u32 note_seq;
  b32 online;   // a networked session: a solo one has no party
} FfPartyUi;

// a session's start: the notice buffers are made once and kept by a restart
static void ff_party_ui_start(FfPartyUi *u, Allocator *a, b32 online) {
  for (u32 i = 0; i < FF_PARTY_NOTES; ++i)
    if (!u->note[i]) u->note[i] = ALLOC_ARRAY(a, char, 128);
  u->near_count = u->selected = u->note_seq = 0, u->online = online;
  u->confirm = (FfPartyConfirm){0};
}

// the characters beside this one in the client's world, nearest roster slot first
static void ff_party_nearby(FfPartyUi *u, EcsWorld *w, EcsEntity own) {
  u->near_count = 0;
  ecs_query_foreach(ecs_query(w, EcsIn(FfIdentity), EcsIn(FfCharacter)), it) {
    const FfIdentity *id = ecs_iter_get_component(&it, FfIdentity, 0);
    const FfCharacter *c = ecs_iter_get_component(&it, FfCharacter, 1);
    for (i32 i = 0; i < it.count; ++i) {
      if (it.entities[i] == own || !id[i].slot || u->near_count == FF_PARTY_NEAR) continue;
      u32 at = u->near_count++;
      for (; at > 0 && u->near[at - 1].slot > id[i].slot; --at) u->near[at] = u->near[at - 1];
      u->near[at] = (FfPartyNear){id[i].slot, c[i].level};
    }
  }
}

// the request behind each party button (SendPartyMemberRequest, SendAddPartyMember, SendPartyMemberCancle,
// SendRemovePartyMember, SendPartyChangeLeader, SendChangeShareItem)
static b32 ff_party_ask(FfTownAsks *asks, u32 op, u32 a) { return ff_town_ask(asks, op, a, 0, 0, 0) != 0; }

// a member's place in the view, -1 for none
static i32 ff_party_index_of(const FfParty *v, u32 slot) {
  for (u32 i = 0; slot && i < v->size; ++i)
    if (v->member[i] == slot) return (i32)i;
  return -1;
}

static b32 ff_party_leads(const FfParty *v) { return v->id && v->member[0] == v->me; }

// the confirm is modal while it shows: it owns the pointer and the keyboard, as the funds message box does
static b32 ff_party_ui_holds(const FfPartyUi *u, const FfParty *v) { return u->online && ff_party_confirming(&u->confirm, v); }

// ---------- layout ----------

enum { FF_PARTY_LEAVE_BUTTON, FF_PARTY_KICK_BUTTON, FF_PARTY_LEADER_BUTTON, FF_PARTY_ITEM_BUTTON, FF_PARTY_BUTTONS };

static FfAppletRect ff_party_member_rect(FfAppletRect f, u32 i) { return ff_applet_at(f, 10, 52 + (i32)i * 18, f.w - 20, 17); }
static FfAppletRect ff_party_button_rect(FfAppletRect f, u32 i) {
  i32 w = (f.w - 20 - 3 * 4) / 4;
  return ff_applet_at(f, 10 + (i32)i * (w + 4), 202, w, 20);
}
static FfAppletRect ff_party_near_rect(FfAppletRect f, u32 i) { return ff_applet_at(f, 10, 246 + (i32)i * 18, f.w - 20, 17); }
static FfAppletRect ff_party_confirm_rect(f32 w, f32 h) { return (FfAppletRect){(i32)(w * 0.5f) - 150, (i32)(h * 0.3f), 300, 92}; }
static FfAppletRect ff_party_yes_rect(FfAppletRect c) { return ff_applet_at(c, 60, 60, 80, 22); }
static FfAppletRect ff_party_no_rect(FfAppletRect c) { return ff_applet_at(c, 160, 60, 80, 22); }

// ---------- input ----------

// the confirm takes Yes/No by click, Enter or Escape on a frame that began with it owning the input (held), and spends
// every click while it shows; on the party window a click is spent only by a party control, so its title bar still
// closes and drags it
static void ff_party_ui_input(FfPartyUi *u, const FfApplets *a, const FfParty *v, InputSystem *in, FfTownAsks *asks, f32 w,
                              f32 h, b32 held) {
  if (!u->online) return;
  f32 x = in->mouse_pos.x, y = in->mouse_pos.y;
  b32 click = in->buttons[MOUSE_LEFT].pressed_this_frame;
  if (held || ff_party_ui_holds(u, v)) {
    FfAppletRect c = ff_party_confirm_rect(w, h);
    b32 yes = in->buttons[KEY_ENTER].pressed_this_frame || (click && ff_applet_inside(ff_party_yes_rect(c), x, y));
    b32 no = in->buttons[KEY_ESCAPE].pressed_this_frame || (click && ff_applet_inside(ff_party_no_rect(c), x, y));
    u32 answer = ff_party_confirm_key(&u->confirm, v, held, yes, no);
    if (answer) ff_party_confirm_answer(&u->confirm, v, asks, answer == 1);
    if (held) in->buttons[MOUSE_LEFT].pressed_this_frame = false;
    return;
  }
  if (!click) return;
  FfAppletRect f;
  if (ff_applet_find_open(a, FF_APP_PARTY, &f) < 0 || ff_applet_top(a, x, y) != ff_applet_slot(FF_APP_PARTY)) return;
  b32 hit = false;
  for (u32 i = 0; i < v->size; ++i)
    if (ff_applet_inside(ff_party_member_rect(f, i), x, y)) u->selected = v->member[i], hit = true;
  b32 leads = ff_party_leads(v), picked = ff_party_index_of(v, u->selected) > 0;
  for (u32 b = 0; b < FF_PARTY_BUTTONS; ++b) {
    if (!ff_applet_inside(ff_party_button_rect(f, b), x, y)) continue;
    hit = true;
    if (b == FF_PARTY_LEAVE_BUTTON && v->id) ff_party_ask(asks, FF_REQ_PARTY_LEAVE, 0);
    if (b == FF_PARTY_KICK_BUTTON && leads && picked) ff_party_ask(asks, FF_REQ_PARTY_KICK, u->selected);
    if (b == FF_PARTY_LEADER_BUTTON && leads && picked) ff_party_ask(asks, FF_REQ_PARTY_LEADER, u->selected);
    if (b == FF_PARTY_ITEM_BUTTON && leads) ff_party_ask(asks, FF_REQ_PARTY_ITEM, (v->share_item + 1) % 4);
  }
  for (u32 i = 0; i < u->near_count; ++i)
    if (ff_applet_inside(ff_party_near_rect(f, i), x, y)) ff_party_ask(asks, FF_REQ_PARTY_INVITE, u->near[i].slot), hit = true;
  if (hit) in->buttons[MOUSE_LEFT].pressed_this_frame = false;
}

// ---------- what the server said ----------

static String ff_party_name(Allocator *a, u32 slot) { return str_format(a, "Character %", fmt_u32(slot)); }

static void ff_party_note(FfPartyUi *u, FfPlayHud *hud, const FfPlay *p, String text) {
  char *note = u->note[u->note_seq++ % FF_PARTY_NOTES];
  u32 n = MIN(text.len, 127u);
  mem_cpy(note, text.value, n);
  note[n] = 0;
  ff_hud_message(hud, p, note);
}

// a party feed entry as the v15 client words it (DPClient.cpp:4338-4481, 4531-4582, 4929-4941; TID_GAME_REAPITEM)
static void ff_party_said(FfPartyUi *u, FfPlayHud *hud, const FfPlay *p, u32 kind, u32 a, i32 b) {
  if (kind != FF_FEED_PARTY && kind != FF_FEED_REAP_FROM) return;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  Allocator *al = &ta.allocator;
  String who = ff_party_name(al, (u32)b), text = {0};
  if (kind == FF_FEED_REAP_FROM) text = str_format(al, "% took the item.", fmt_str(who));
  else if (a == FF_PARTY_INVITED) text = str_format(al, "% invites you to a party.", fmt_str(who));
  else if (a == FF_PARTY_CREATE) text = STR_FROM_CSTR("You formed a party.");
  else if (a == FF_PARTY_JOIN1) text = str_format(al, "% joined the party.", fmt_str(who));
  else if (a == FF_PARTY_JOIN2) text = str_format(al, "You joined %'s party.", fmt_str(who));
  else if (a == FF_PARTY_REMOVE) text = str_format(al, "% left the party.", fmt_str(who));
  else if (a == FF_PARTY_EXIT) text = STR_FROM_CSTR("You left the party.");
  else if (a == FF_PARTY_DESTROY) text = STR_FROM_CSTR("The party was disbanded.");
  else if (a == FF_PARTY_LEADER) text = str_format(al, "% now leads the party.", fmt_str(who));
  else if (a == FF_PARTY_OFFLINE) text = str_format(al, "% went offline.", fmt_str(who));
  else if (a == FF_PARTY_ONLINE) text = str_format(al, "% is back.", fmt_str(who));
  else if (a == FF_PARTY_LEVEL) text = str_format(al, "The party reached level %.", fmt_i32(b));
  else if (a == FF_PARTY_DECLINED) text = str_format(al, "% declined the invitation.", fmt_str(who));
  else if (a == FF_PARTY_DENIED) text = str_format(al, "% refuses party invitations.", fmt_str(who));
  if (text.len) ff_party_note(u, hud, p, text);
  tctx_temp_allocator_end(ta);
}

// the party refusals' texts (WndWorld.cpp:11225-11254; DPClient.cpp:4246-4269, 4531-4582; DPCacheSrvr.cpp:720-1102)
static CString ff_party_refused_text(u32 tid) {
  return tid == FF_TID_PARTY_LEADER       ? "Only the party leader can invite."
         : tid == FF_TID_FULLPARTY1 || tid == FF_TID_FULLPARTY2 || tid == FF_TID_FULLPARTY3 ? "The party is full."
         : tid == FF_TID_PARTY_OTHERSVR   ? "That character is not connected."
         : tid == FF_TID_PARTY_OTHER      ? "That character is in another party."
         : tid == FF_TID_PARTY_EXISTCHR   ? "That character is already in your party."
         : tid == FF_TID_BATTLE_NOTPARTY  ? "That character is in battle."
         : tid == FF_TID_PARTY_DIFFERENT  ? "That character is not in your party."
         : tid == FF_TID_PARTY_NOINVITE   ? "The invitation lapsed: its sender no longer leads a party."
         : tid == FF_TID_PARTY_MASTER     ? "You already lead the party."
         : tid == FF_TID_PARTY_NOTMEMBER  ? "That character is not a party member."
         : tid == FF_TID_PARTY_NONE       ? "You are not in a party."
                                          : NULL;
}

// ---------- draw ----------

static void ff_party_box(FfAppletRect r, HzUIColor color, i16 z) {
  HzUIElementDesc d = ff_applet_el(r, z);
  d.background_color = color;
  ui_element_of(&d) {}
}

static void ff_party_button(FfAppletRect r, CString text, b32 live, i16 z) {
  ff_party_box(r, live ? (HzUIColor){70, 62, 48, 230} : (HzUIColor){40, 38, 34, 200}, z);
  ff_applet_label(ff_applet_at(r, 6, 0, r.w - 8, r.h), cstr_to_str(text), 12,
                  live ? (HzUIColor){240, 232, 214, 255} : (HzUIColor){140, 134, 122, 255}, (i16)(z + 1));
}

static void ff_party_ui_draw(const FfPartyUi *u, const FfApplets *a, const FfParty *v, f32 w, f32 h) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  Allocator *al = &ta.allocator;
  HzUIColor text = {232, 228, 216, 255}, dim = {170, 164, 150, 255};
  FfAppletRect f;
  if (ff_applet_find_open(a, FF_APP_PARTY, &f) >= 0) {
    i16 z = ff_item_window_z(a, FF_APP_PARTY);
    if (!u->online) {
      ff_applet_label(ff_applet_at(f, 16, 120, f.w - 32, 16), STR_FROM_CSTR("Solo session - party play needs the game server."),
                      12, dim, z);
    } else {
      String head = v->id ? str_format(al, "Party level % EXP % Points %", fmt_i32(v->level), fmt_i32(v->exp), fmt_i32(v->point))
                          : STR_FROM_CSTR("No party");
      ff_applet_label(ff_applet_at(f, 10, 30, f.w - 20, 16), head, 12, text, z);
      for (u32 i = 0; i < v->size; ++i) {
        FfAppletRect r = ff_party_member_rect(f, i);
        if (v->member[i] == u->selected) ff_party_box(r, (HzUIColor){90, 80, 50, 160}, z);
        b32 away = (v->offline >> i) & 1;
        String row = str_format(al, "% % Lv % %", fmt_cstr(i == 0 ? "*" : " "), fmt_str(ff_party_name(al, v->member[i])),
                                fmt_i32(v->member_level[i]), fmt_cstr(away ? "(away)" : ""));
        ff_applet_label(r, row, 12, away ? dim : text, (i16)(z + 1));
      }
      b32 leads = ff_party_leads(v), picked = ff_party_index_of(v, u->selected) > 0;
      ff_party_button(ff_party_button_rect(f, FF_PARTY_LEAVE_BUTTON), "Leave", v->id != 0, (i16)(z + 1));
      ff_party_button(ff_party_button_rect(f, FF_PARTY_KICK_BUTTON), "Kick", leads && picked, (i16)(z + 1));
      ff_party_button(ff_party_button_rect(f, FF_PARTY_LEADER_BUTTON), "Leader", leads && picked, (i16)(z + 1));
      ff_party_button(ff_party_button_rect(f, FF_PARTY_ITEM_BUTTON), v->share_item == 1   ? "Item: in turn"
                      : v->share_item == 2 ? "Item: leader"
                      : v->share_item == 3 ? "Item: random"
                                           : "Item: own",
                      leads, (i16)(z + 1));
      ff_applet_label(ff_applet_at(f, 10, 228, f.w - 20, 16), STR_FROM_CSTR("Nearby - click to invite"), 12, dim, z);
      for (u32 i = 0; i < u->near_count; ++i)
        ff_applet_label(ff_party_near_rect(f, i),
                        str_format(al, "% Lv %", fmt_str(ff_party_name(al, u->near[i].slot)), fmt_i32(u->near[i].level)),
                        12, text, (i16)(z + 1));
    }
  }
  if (ff_party_ui_holds(u, v)) {
    FfAppletRect c = ff_party_confirm_rect(w, h);
    i16 z = (i16)(FF_APPLET_Z + 200);
    ff_party_box(c, (HzUIColor){24, 22, 20, 235}, z);
    ff_applet_label(ff_applet_at(c, 12, 14, c.w - 24, 18),
                    str_format(al, "% (Lv %) invites you to a party.", fmt_str(ff_party_name(al, v->invite_from)),
                               fmt_i32(v->invite_level)),
                    13, text, (i16)(z + 1));
    ff_party_button(ff_party_yes_rect(c), "Yes", true, (i16)(z + 1));
    ff_party_button(ff_party_no_rect(c), "No", true, (i16)(z + 1));
  }
  tctx_temp_allocator_end(ta);
}

#endif
