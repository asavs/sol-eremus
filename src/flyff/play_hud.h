#ifndef FF_PLAY_HUD_H
#define FF_PLAY_HUD_H

typedef struct {
  f32 x,y,w,h;
  HzUIFloatingAttachPointType anchor;
} FfPlayHudRect;
typedef struct { FfPlayHudRect rect; i32 cap,height; u32 tex[3]; } FfPlayHudBar;
typedef struct { FfPlayHudRect rect; u32 tex[3]; } FfPlayHudButton;
typedef struct { u32 tex; i32 w,h; } FfPlayHudSprite;
typedef struct { i32 x,z; u32 tex; } FfPlayHudTile;

#include "private/play_hud.inc"

enum { FF_HUD_NOTICES = 9 };

// a line on the HUD until end: its text, or an NPC buff refusal formatted as it is drawn
typedef struct {
  CString text;
  u32 kind, skill;
  i32 row;
  f32 end;
} FfHudNotice;

typedef struct {
  i32 page, zoom, drag, queue[5], count, next, target;
  u32 serial;
  b32 running, hide_mobs, confirm_reset, start_menu;
  i32 applet_created;
  u32 applet_serial;
  const char *player_name;
  i32 button, down;
  u32 hidden;
  b32 approach, sent;
  b32 bar_dirty, launch, stop; // network play: an edit, a start and a stop of the Action Slot to ask the server for
  b32 intent;                  // network play: a start asked for that the server has not answered yet
  b32 halting;                 // network play: a stop sent that the server has not shown yet
  b32 drafting;                // network play: an edit on its way, which later edits build on
  i32 draft[5], draft_count;   // network play: the edit; queue and count stay the bar the server holds
  i32 action_point;            // network play: the server's Action Points
  FfHudNotice notices[FF_HUD_NOTICES];
  u32 notice_seq;
  String (*said)(Allocator *a, u32 kind, u32 skill, i32 row); // the game's words for an NPC buff refusal
  u32 item_slots;
  b32 revive, revival_down; // the Lodestar button was clicked since the runtime last asked; pressed on it
  f32 cast;                    // network play: how much of the server's item cast has run, 0 when none runs
  b32 cast_shown;              // the avatar is on screen: the gauge stands over the top of its bounds at cast_x, cast_y
  f32 cast_x, cast_y;
  b32 keys_held;               // chat, an amount or a PIN form holds the keyboard this frame (ff_hud_hold_keys)
  b32 keys_cut;                // the frame's buttons are the world's share of them until ff_hud_return_keys
} FfPlayHud;

static FfPlayHudRect ff_hud_box(FfPlayHudRect parent, f32 x, f32 y, f32 w, f32 h) {
  return (FfPlayHudRect){parent.x+x,parent.y+y,w,h,parent.anchor};
}

static b32 ff_hud_hit(FfPlayHudRect p, const InputSystem *in, f32 w, f32 h) {
  if (p.anchor == UI_ATTACH_POINT_RIGHT_TOP) p.x += w;
  if (p.anchor == UI_ATTACH_POINT_CENTER_TOP) p.x += w/2;
  if (p.anchor == UI_ATTACH_POINT_LEFT_BOTTOM) p.y += h;
  f32 x = in->mouse_pos.x-p.x, y = in->mouse_pos.y-p.y;
  return x >= 0 && x < p.w && y >= 0 && y < p.h;
}

// hidden: bit i set when HUD window i (Condition, taskbar, Navigator) is closed
static b32 ff_play_hud_over(const InputSystem *in, f32 w, f32 h, u32 hidden) {
  for (u32 i=0; i<ARRAY_SIZE(ff_hud_windows); ++i)
    if (!(hidden & (1u << i)) && ff_hud_hit(ff_hud_windows[i],in,w,h)) return true;
  return false;
}

static i32 ff_hud_slot_hit(const InputSystem *in, f32 w, f32 h, i32 row) {
  i32 step = row ? 28 : 32, count = row ? 5 : 9;
  for (i32 i=0; i<count; ++i)
    if (ff_hud_hit(ff_hud_box(ff_hud_slots[row],i*step,0,step,32),in,w,h)) return i;
  return -1;
}

static b32 ff_hud_bound(const FfPlayHud *hud, const FfPlay *play, i32 slot) {
  return slot >= 0 && hud->page == 0 && !(hud->item_slots & (1u << slot)) && (slot == 0 || (slot == 1 && !play->assist) || (slot == 2 && play->assist));
}

static void ff_hud_message(FfPlayHud *hud, const FfPlay *p, CString text) {
  hud->notices[hud->notice_seq++ % FF_HUD_NOTICES] = (FfHudNotice){.text = text, .end = p->time + 3};
  log_info("Flaris: notice %", fmt_cstr(text));
}

static void ff_hud_buff_said(FfPlayHud *hud, const FfPlay *p, u32 kind, u32 skill, i32 row) {
  hud->notices[hud->notice_seq++ % FF_HUD_NOTICES] = (FfHudNotice){.kind = kind, .skill = skill, .row = row, .end = p->time + 3};
}

// APP_REVIVAL, 176x128, centred at y 70 (resdata.inc:10964; WndField.cpp:12205-12208), shown while the server holds the
// avatar's HP at 0 and closed only when it revives it (DPClient.cpp:2040-2043, 3271-3273)
static const FfPlayHudRect ff_hud_revival = {-88,70,176,128,UI_ATTACH_POINT_CENTER_TOP};

static b32 ff_hud_revival_open(const FfPlay *p) { return p->remote && p->hp <= 0; }

// WIDC_REVIVAL_TO_LODESTAR at 12,12-152,32 (resdata.inc:10974)
static FfPlayHudRect ff_hud_lodestar(void) { return ff_hud_box(ff_hud_revival,12,12,140,20); }

// native: a world click clears the reserved skill and ends skill-bar execution
// (WndWorld.cpp:6976 m_dwNextSkill / SendEndSkillQueue) and A/S/D/W clears auto-attack
// (WndWorld.cpp:7739). The loaded shortcut slots stay; only execution stops.
static void ff_play_hud_interrupt(FfPlayHud *hud) {
  hud->stop = hud->stop || hud->running || hud->intent;
  hud->running = false;
  hud->next = 0;
  hud->target = -1;
  hud->drag = hud->down = 0;
}

// whatever holds the keyboard (chat, an amount, a PIN form) holds it from the game too: the HUD's shortcuts, the Action
// Slot's C and the world read none of the frame's keys while it does, the mouse kept unless a modal box holds that as
// well; a key whose messages run past end (ff_keys_world_end) has only those before it. held keeps the frame's
// buttons for ff_hud_return_keys
static void ff_hud_hold_keys(FfPlayHud *hud, InputSystem *in, AppButton *held, const AppInputEvents *events, b32 typing,
                             u32 end, b32 modal) {
  hud->keys_held = typing;
  hud->keys_cut = typing || end < events->len;
  if (!hud->keys_cut) return;
  mem_cpy(held, in->buttons, sizeof in->buttons);
  if (typing) {
    mem_set(in->buttons, 0, sizeof in->buttons);
    if (!modal) in->buttons[MOUSE_LEFT] = held[MOUSE_LEFT], in->buttons[MOUSE_RIGHT] = held[MOUSE_RIGHT];
    return;
  }
  for (u32 i = end; i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    u32 key = e->key.type;
    if ((e->type != INPUT_EVENT_KEYDOWN && e->type != INPUT_EVENT_KEYUP) || key >= KEY_MAX || key == MOUSE_LEFT ||
        key == MOUSE_RIGHT || key == MOUSE_MIDDLE || key == MOUSE_4 || key == MOUSE_5)
      continue;
    // the level before the frame is the opposite of the key's first message
    b32 first = true, level = false, down = false, up = false;
    for (u32 j = 0; j < events->len; ++j) {
      const AppInputEvent *f = &events->events[j];
      if ((f->type != INPUT_EVENT_KEYDOWN && f->type != INPUT_EVENT_KEYUP) || f->key.type != key) continue;
      if (first) level = f->type == INPUT_EVENT_KEYUP, first = false;
      if (j >= end) break;
      level = f->type == INPUT_EVENT_KEYDOWN, down = down || level, up = up || !level;
    }
    in->buttons[key] = (AppButton){.is_pressed = level || up, .pressed_this_frame = down, .released_this_frame = up};
  }
}

static void ff_hud_return_keys(const FfPlayHud *hud, InputSystem *in, const AppButton *held) {
  if (hud->keys_cut) mem_cpy(in->buttons, held, sizeof in->buttons);
}

// the Action Slot is busy from the start the player asked for until the server shows the bar stopped
static b32 ff_hud_busy(const FfPlayHud *hud) { return hud->running || hud->intent || hud->stop; }

// the bar an edit changes: local play edits its own; network play a draft of the bar the server holds, or of the edit
// still on its way, which the server must accept before it is drawn or launched
static i32 *ff_hud_edit(FfPlayHud *hud, const FfPlay *p, i32 **count) {
  if (!p->remote) {
    *count = &hud->count;
    return hud->queue;
  }
  if (!hud->drafting) {
    mem_cpy(hud->draft, hud->queue, sizeof hud->draft);
    hud->draft_count = hud->count;
  }
  hud->drafting = hud->bar_dirty = true;
  *count = &hud->draft_count;
  return hud->draft;
}

// the length of the bar an edit would change (ff_hud_edit), read without opening a draft
static i32 ff_hud_bar_count(const FfPlayHud *hud, const FfPlay *p) {
  return p->remote && hud->drafting ? hud->draft_count : hud->count;
}

// CWndSkillTreeEx::OnLButtonDblClk: a trained skill joins the Action Slot after its last skill while the bar is idle
// (WndField.cpp:8337-8346; SetSkillQueue, WndTaskBar.cpp:1784-1813); an unlearned one is refused without a word
static void ff_hud_place(FfPlayHud *hud, FfPlay *p, i32 action) {
  if (action <= 0 || ff_hud_busy(hud) || !ff_play_learned(p, action) || ff_hud_bar_count(hud, p) >= 5) return;
  i32 *count, *queue = ff_hud_edit(hud,p,&count);
  queue[(*count)++] = action;
}

// a shortcut only commands or reserves; the action starts in a later world step
static void ff_hud_use(FfPlayHud *hud, FfPlay *play, i32 slot) {
  hud->running = false;
  // the basic attack shortcut runs to a selected target and keeps attacking, like a second click on it
  if (slot == 0 && play->hp > 0 && play->target >= 0 && (u32)play->target < play->count &&
      ff_play_targetable(play->mobs+play->target)) {
    hud->approach = true;
    return;
  }
  if (slot && ff_play_use(play,slot)) return;
  ff_hud_message(hud,play,"Action unavailable: check target, skill and resources.");
}

static b32 ff_play_hud_input(FfPlayHud *hud, FfPlay *p, const InputSystem *in, f32 w, f32 h) {
  b32 over = ff_play_hud_over(in,w,h,hud->hidden);
  if (!ff_hud_revival_open(p)) hud->revival_down = false;
  else {
    // a button acts on a release over it after a press over it; the window stays until the server's revival
    b32 lodestar = ff_hud_hit(ff_hud_lodestar(),in,w,h);
    over = over || ff_hud_hit(ff_hud_revival,in,w,h);
    if (in->buttons[MOUSE_LEFT].pressed_this_frame) hud->revival_down = lodestar;
    if (in->buttons[MOUSE_LEFT].released_this_frame) {
      if (hud->revival_down && lodestar) hud->revive = true;
      hud->revival_down = false;
    }
  }
  if (hud->confirm_reset) { hud->running = false; hud->drag = 0; return true; }
  // while the bar runs no other shortcut is taken (WndManager.cpp:6819-6831)
  for (i32 i=0; i<9; ++i)
    if (in->buttons[KEY_F1+i].pressed_this_frame && ff_hud_bound(hud,p,i) && !ff_hud_busy(hud))
      ff_hud_use(hud,p,i);
  i32 hot = ff_hud_slot_hit(in,w,h,0), queued = ff_hud_slot_hit(in,w,h,1);
  hud->button = 0;
  for (u32 i=0; i<ARRAY_SIZE(ff_hud_buttons); ++i)
    if (!(i >= 3 && (hud->hidden & 4)) && ff_hud_hit(ff_hud_buttons[i].rect,in,w,h)) hud->button = (i32)i+1;
  b32 launcher = ff_hud_hit(ff_hud_box(ff_hud_slots[1],-37,0,32,32),in,w,h);
  if (in->buttons[MOUSE_LEFT].pressed_this_frame) {
    hud->drag = ff_hud_bound(hud,p,hot) ? hot+1 : 0;
    hud->down = launcher ? -1 : hud->button;
  }
  // C runs the bar as the key comes up (WndWorld.cpp:7615, 7712-7728)
  b32 launch = in->buttons[KEY_C].released_this_frame;
  if (in->buttons[MOUSE_LEFT].released_this_frame) {
    if (hud->drag && queued >= 0) {
      i32 action = hud->drag-1;
      // SetForbid: an unlearned skill or one CheckSkill refuses is not taken (WndTaskBar.cpp:1917-1924)
      b32 taken = action && !ff_hud_busy(hud) && ff_play_learned(p,action);
      if (action == 0)
        ff_hud_message(hud,p,"The action slot accepts skills, not basic attacks.");
      else if (!taken)
        ;
      else if (queued <= ff_hud_bar_count(hud,p)) {
        i32 *count, *queue = ff_hud_edit(hud,p,&count);
        queue[queued] = action;
        if (queued == *count) ++*count;
      } else ff_hud_message(hud,p,"Place skills in consecutive action slots.");
    } else if (hud->drag && hot == hud->drag-1 && !ff_hud_busy(hud)) ff_hud_use(hud,p,hot);
    else if (hud->button && hud->down == hud->button) {
      switch (hud->button) {
      case 1: hud->start_menu = true; break;
      case 2: hud->page = (hud->page+7)%8; break;
      case 3: hud->page = (hud->page+1)%8; break;
      case 4: hud->hide_mobs = !hud->hide_mobs; break;
      case 5: hud->zoom = MIN(3,hud->zoom+1); break;
      case 6: hud->zoom = MAX(-4,hud->zoom-1); break;
      }
    } else if (launcher && hud->down == -1) launch = true;
    hud->drag = hud->down = 0;
  }
  if (in->buttons[MOUSE_RIGHT].pressed_this_frame && queued >= 0 && queued < ff_hud_bar_count(hud,p) && !ff_hud_busy(hud)) {
    i32 *count, *queue = ff_hud_edit(hud,p,&count);
    for (i32 i=queued+1; i<*count; ++i) queue[i-1] = queue[i];
    --*count;
  }
  // UseSkillQueue refuses a bar already running, an attack in progress or a jump without a word (WndTaskBar.cpp:2213-2216);
  // network play also holds C while an edit is on its way, so the bar launched is the one drawn
  if (launch && (ff_hud_busy(hud) || hud->drafting || p->swing.active || p->jumping)) launch = false;
  if (launch) {
    if (!hud->count) ff_hud_message(hud,p,"Drag a skill from the shortcut bar into the action slot.");
    else if (p->casting) hud->launch = hud->intent = true;
    else if (p->target < 0 || (u32)p->target >= p->count) ff_hud_message(hud,p,"Select a target for the action slot.");
    else if (p->remote) hud->launch = hud->intent = true;
    else {
      hud->next = 0;
      hud->sent = false;
      hud->target = p->target;
      hud->serial = p->mobs[p->target].serial;
      hud->running = true;
    }
  }
  return over;
}

// network play, each frame: the Action Slot's start and stop against the bar the server shows (running) and whether a
// request of the start is still unanswered (pending). The start stays the player's intent until it is answered or
// given up; a stop given while it is in flight is still sent, after it, and kept until the request queue takes it
static void ff_hud_remote_intent(FfPlayHud *hud, FfPlay *p, b32 running, b32 pending, b32 (*ask_stop)(void *), void *ctx) {
  hud->running = running;
  if (hud->halting && !running && !pending) hud->halting = false;
  // the start's approach was given up before its request left (a click, a move, a new target): its queue tag must not
  // ride a later standalone use of the skill
  if (p->queue_slot && p->cmd != p->queue_slot && p->request_slot != p->queue_slot) p->queue_slot = 0;
  if (hud->intent && !p->queue_slot && !hud->launch && !pending) hud->intent = false;
  if (!hud->stop) return;
  if (hud->launch || p->queue_slot) {
    hud->launch = false, p->queue_slot = 0, p->cmd = p->cmd_target = -1;
    hud->stop = hud->intent = false;
  } else if (ask_stop(ctx)) {
    hud->stop = hud->intent = false;
    hud->halting = true;
  }
}

// NEXTSKILL_ACTIONSLOT, once per 16 ms step before the world: the running slot keeps its current skill reserved as the
// next skill, which the step's command phase dispatches and which vetoes the combo (WndWorld.cpp:8503-8509,
// ActionMoverState.cpp:827-831); the slot moves on once that skill has started
static void ff_play_hud_step(FfPlayHud *hud, FfPlay *p) {
  if (p->remote || !hud->running || p->next_action >= 0 || p->cmd >= 0 || p->request_slot >= 0) return;
  if (p->hp <= 0 || p->target != hud->target || (u32)p->target >= p->count ||
      p->mobs[p->target].serial != hud->serial || !ff_play_targetable(&p->mobs[p->target])) {
    hud->running = false;
    ff_hud_message(hud,p,"Action slot stopped: target unavailable.");
    return;
  }
  if (hud->sent) {
    if (!p->swing.active || p->pending_slot != hud->queue[hud->next]) {
      hud->running = false;
      ff_hud_message(hud,p,"Action slot stopped: skill unavailable.");
      return;
    }
    hud->sent = false;
    if (++hud->next >= hud->count) { hud->running = false; return; }
  }
  p->next_action = hud->queue[hud->next];
  hud->sent = true;
}

static HzUIElementDesc ff_hud_element(FfPlayHudRect p, i16 z) {
  return (HzUIElementDesc){
    .floating = {.attach_to=UI_ATTACH_TO_ROOT, .attach_points={.parent=p.anchor,.element=UI_ATTACH_POINT_LEFT_TOP},
                 .offset={p.x,p.y}, .z_index=z, .pointer_capture_mode=UI_POINTER_CAPTURE_MODE_PASSTHROUGH},
    .layout = {.sizing={.width=ui_sizing_fixed(p.w),.height=ui_sizing_fixed(p.h)}},
    .pointer_capture_mode=UI_POINTER_CAPTURE_MODE_PASSTHROUGH};
}

static void ff_hud_sprite(const FfMedia *m, FfPlayHudRect p, u32 tex, i16 z, f32 rotation) {
  if (!handle_is_valid(m->textures[tex]) || p.w<=0 || p.h<=0) return;
  HzUIElementDesc box = ff_hud_element(p,z);
  box.image.texture = m->textures[tex];
  if (rotation != 0) box.transform = opt_some(HzUITransform,((HzUITransform){.rotation=rotation}));
  ui_element_of(&box) {}
}

static void ff_hud_label(FfPlayHudRect p, String text, u16 size, i16 z) {
  HzUIElementDesc box = ff_hud_element(p,z);
  box.layout.child_alignment = (HzUIChildAlignment){.x=UI_ALIGN_X_CENTER,.y=UI_ALIGN_Y_CENTER};
  ui_element_of(&box) {
    ui_text(((HzUIString){.chars=text.value,.length=(i32)text.len}),
      ui_text_config({.fontSize=size,.textColor={255,255,255,255},.wrapMode=UI_TEXT_WRAP_NONE,
                      .outlineWidth=1,.outlineColor={0,0,0,220}}));
  }
}

static void ff_hud_gauge(const FfMedia *m, u32 which, f64 fraction, i16 z) {
  const FfPlayHudBar *g = ff_hud_bars+which;
  i32 width = (i32)(g->rect.w * m_clampf((f32)fraction,0,1));
  i32 cells = width/g->cap;
  if (cells < 2) return;
  for (i32 i=0,x=0; i<3; ++i) {
    i32 w = (i==1 ? cells-2 : 1)*g->cap;
    ff_hud_sprite(m,ff_hud_box(g->rect,(f32)x,0,(f32)w,(f32)g->height),g->tex[i],z,0);
    x += w;
  }
}

static void ff_hud_map(const FfPlayHud *hud, const FfMedia *m, const FfPlay *p, v3 pos, f32 yaw, i16 z) {
  FfPlayHudRect map = ff_hud_nav;
  f32 block = 256+32*hud->zoom, scale = block/FF_HUD_LAND_SPAN;
  f32 cx = map.w*.5f, cy = map.h*.5f;
  for (u32 i=0; i<ARRAY_SIZE(ff_hud_tiles); ++i) {
    const FfPlayHudTile *tile = ff_hud_tiles+i;
    f32 x = cx + tile->x*block - (i32)(pos.x*scale);
    f32 y = cy - (tile->z+1)*block - (i32)(pos.z*scale);
    f32 l = MAX(0,x), t = MAX(0,y), r = MIN(map.w,x+block), b = MIN(map.h,y+block);
    if (r<=l || b<=t || !handle_is_valid(m->textures[tile->tex])) continue;
    HzUIElementDesc clip = ff_hud_element(ff_hud_box(map,l,t,r-l,b-t),z);
    clip.clip = (HzUIClip){.horizontal=true,.vertical=true,.child_offset={x-l,y-t}};
    clip.opacity = opt_some(f32,200.0f/255.0f);
    ui_element_of(&clip) {
      ui_element({.layout={.sizing={.width=ui_sizing_fixed(block),.height=ui_sizing_fixed(block)}},
                  .image={.texture=m->textures[tile->tex]},.pointer_capture_mode=UI_POINTER_CAPTURE_MODE_PASSTHROUGH}) {}
    }
  }
  for (u32 i=0; !hud->hide_mobs && i<p->count; ++i) {
    const FfPlayMob *mob = &p->mobs[i];
    if (mob->hp<=0 || !mob->model.count) continue;
    f32 x = cx + (mob->pos.x-pos.x)*scale-2, y = cy + (mob->pos.z-pos.z)*scale-2;
    if (x<0 || y<0 || x+ff_hud_dot.w>map.w || y+ff_hud_dot.h>map.h) continue;
    ff_hud_sprite(m,ff_hud_box(map,x,y,ff_hud_dot.w,ff_hud_dot.h),ff_hud_dot.tex,z+1,0);
  }
  const FfPlayHudSprite *arrow = &ff_hud_icons[ARRAY_SIZE(ff_hud_icons)-1];
  ff_hud_sprite(m,ff_hud_box(map,cx-arrow->w*.5f,cy-arrow->h*.5f,arrow->w,arrow->h),
                arrow->tex,z+2,180.0f-yaw*57.29578f);
}

static void ff_play_hud_draw(const FfPlayHud *hud, const FfMedia *m, const FfPlay *p, v3 pos, f32 yaw) {
  Allocator a = tctx_temp_allocator(NULL);
  i16 z = (i16)(FF_PLACEMENTS_COUNT+2);
  f64 frac[4] = {p->max_hp ? (f64)p->hp/p->max_hp : 0, p->max_mp ? (f64)p->mp/p->max_mp : 0,
                 p->max_fp ? (f64)p->fp/p->max_fp : 0, p->next_xp ? (f64)p->xp/p->next_xp : 0};
  i32 val[3]={p->hp,p->mp,p->fp}, maximum[3]={p->max_hp,p->max_mp,p->max_fp};
  for (i32 i=0; i<4 && !(hud->hidden & 1); ++i) {
    if (!i) ff_hud_label(ff_hud_box(ff_hud_windows[0],4,1,184,21),
      str_format(&a,"% · Lv. %",fmt_cstr(ff_hud_status_title),fmt_i32(p->level)),13,z+1);
    ff_hud_gauge(m,i,frac[i],z);
    FfPlayHudRect r = ff_hud_bars[i].rect;
    r.y -= 2; r.h = 14;
    String label = i<3 ? str_format(&a,"% / %",fmt_i32(val[i]),fmt_i32(maximum[i]))
                       : str_format(&a,"%%",fmt_f64_p(frac[i]*100,2),fmt_cstr("%"));
    ff_hud_label(r,label,11,z+1);
  }
  if (p->target>=0 && (u32)p->target<p->count && ff_play_targetable(p->mobs+p->target)) {
    const FfPlayMob *target = &p->mobs[p->target];
    FfPlayHudRect r = ff_hud_bars[4].rect;
    ff_hud_gauge(m,4,1,z);
    ff_hud_gauge(m,5,target->max_hp ? (f64)target->hp/target->max_hp : 0,z+1);
    ff_hud_label(ff_hud_box(r,0,-20,r.w,18),
      str_format(&a,"% <Lvl %>",fmt_cstr(target->name),fmt_i32(target->level)),14,z+2);
    ff_hud_label(r,str_format(&a,"% / %",fmt_i32(target->hp),fmt_i32(target->max_hp)),11,z+2);
  }
  // CMover::RenderCasting (MoverRender.cpp:1962-2010): an 80-pixel gauge 48 pixels over the projected top of the
  // avatar's bounds, framed two pixels round, filling as the cast runs
  if (hud->cast > 0 && hud->cast_shown) {
    FfPlayHudRect frame = {hud->cast_x - 42, hud->cast_y - 48 - 5, 84, 9, UI_ATTACH_POINT_LEFT_TOP};
    HzUIElementDesc back = ff_hud_element(frame,z+2);
    back.background_color = (HzUIColor){20,24,40,210};
    ui_element_of(&back) {}
    HzUIElementDesc fill = ff_hud_element(ff_hud_box(frame,2,2,80*hud->cast,5),z+3);
    fill.background_color = (HzUIColor){230,190,60,255};
    ui_element_of(&fill) {}
  }
  if (!(hud->hidden & 4)) {
    ff_hud_map(hud,m,p,pos,yaw,z);
    ff_hud_label(ff_hud_box(ff_hud_windows[2],0,0,ff_hud_windows[2].w,20),
                 cstr_to_str(ff_hud_nav_title),13,z+3);
  }
  for (i32 i=0; i<9; ++i) {
    if (ff_hud_bound(hud,p,i))
      ff_hud_sprite(m,ff_hud_box(ff_hud_slots[0],32*i,0,32,32),ff_hud_icons[i].tex,z,0);
  }
  ff_hud_sprite(m,ff_hud_box(ff_hud_slots[1],-37,0,32,32),ff_hud_icons[ARRAY_SIZE(ff_hud_icons)-2].tex,z,0);
  for (i32 i=0; i<hud->count; ++i)
    ff_hud_sprite(m,ff_hud_box(ff_hud_slots[1],28*i,0,32,32),ff_hud_icons[hud->queue[i]].tex,z,0);
  if (p->remote)
    ff_hud_label(ff_hud_box(ff_hud_slots[1],28*5+4,8,48,16),str_format(&a,"AP %",fmt_i32(hud->action_point)),11,z+1);
  for (u32 i=0; i<ARRAY_SIZE(ff_hud_buttons); ++i) {
    if (i >= 3 && (hud->hidden & 4)) continue;
    const FfPlayHudButton *btn = &ff_hud_buttons[i];
    i32 state = hud->button==(i32)i+1 ? (hud->down==hud->button ? 2 : 1) : 0;
    ff_hud_sprite(m,btn->rect,btn->tex[state],z+4,0);
  }
  FfPlayHudRect up = ff_hud_buttons[1].rect;
  ff_hud_label(ff_hud_box(up,0,up.h-2,up.w,15),str_format(&a,"%",fmt_i32(hud->page+1)),11,z+5);
  if (ff_hud_revival_open(p)) {
    HzUIElementDesc panel = ff_hud_element(ff_hud_revival,z+6);
    panel.background_color = (HzUIColor){20,24,40,210};
    ui_element_of(&panel) {}
    FfPlayHudRect button = ff_hud_lodestar();
    HzUIElementDesc face = ff_hud_element(button,z+7);
    face.background_color = hud->revival_down ? (HzUIColor){90,110,170,255} : (HzUIColor){60,75,125,255};
    ui_element_of(&face) {}
    ff_hud_label(button,STR_FROM_CSTR("Return to Lodestar"),13,z+8);
    ff_hud_label(ff_hud_box(ff_hud_revival,0,48,176,40),STR_FROM_CSTR("You have died."),15,z+8);
  }
  FfPlayHudRect status = ff_hud_windows[0], caption = ff_hud_box(status,0,status.h+2,status.w,16);
  if (p->assist) ff_hud_label(caption,STR_FROM_CSTR("Assist training · test loadout"),13,z+1);
  if (hud->confirm_reset) {
    FfPlayHudRect line = {-250,-75,500,22,UI_ATTACH_POINT_CENTER_BOTTOM};
    ff_hud_label(line,cstr_to_str(p->assist ? "Enter: restart as level-one Vagrant · Esc: cancel" :
                                   "Enter: restart as level-28 Assist training · Esc: cancel"),15,z+6);
    return;
  }
  u32 first = hud->notice_seq > FF_HUD_NOTICES ? hud->notice_seq - FF_HUD_NOTICES : 0, shown = 0;
  for (u32 n = first; n < hud->notice_seq; ++n) shown += hud->notices[n % FF_HUD_NOTICES].end > p->time;
  for (u32 n = first; n < hud->notice_seq; ++n) {
    const FfHudNotice *e = &hud->notices[n % FF_HUD_NOTICES];
    if (e->end <= p->time) continue;
    FfPlayHudRect line = {-250,-75-22*(f32)--shown,500,22,UI_ATTACH_POINT_CENTER_BOTTOM};
    ff_hud_label(line,e->text ? cstr_to_str(e->text) : hud->said ? hud->said(&a,e->kind,e->skill,e->row) : (String){0},15,z+6);
  }
}

#endif
