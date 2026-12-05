#ifndef FLYFF_PLAY_INPUT_H
#define FLYFF_PLAY_INPUT_H

// The frame's input messages as v15 reads them. The host batches a frame's messages: a released button keeps
// is_pressed for the frame it was let go in (Kaigen wiki/engine/input.md:112-115) and mouse motion is one summed delta,
// while v15 acts on each message as it arrives (WndBase.cpp:1153-1156). So completed motion and the wheel are taken
// from the messages, and what the steps after them read is each button's level after the frame's last message.

// v15's key table: each key message writes the key's level, which holds until that key's next message
// (Neuz.cpp:1444, 1500). The host's release is two-phase and clears is_pressed on the next frame even when the key went
// down again in the same frame (Kaigen wiki/engine/input.md:112-118), so the levels are folded from the ordered
// messages instead. A focus loss, whose releases the host synthesizes without messages, wins over the draw's messages
// and drops every level, as v15 clears the movement keys of an inactive window (WndWorldControlPlayer.cpp:138-149;
// Kaigen wiki/engine/input.md:112-121). was holds the levels before this frame's messages
typedef struct {
  b32 down[KEY_MAX], was[KEY_MAX];
  u32 end; // the frame's keyboard messages this table reads: those before end (ff_keys_world)
} FfKeys;

static b32 ff_key_mouse(u32 key) {
  return key == MOUSE_LEFT || key == MOUSE_RIGHT || key == MOUSE_MIDDLE || key == MOUSE_4 || key == MOUSE_5;
}

static void ff_keys_update(FfKeys *k, const AppInputEvents *events) {
  k->end = events->len;
  for (u32 key = 0; key < KEY_MAX; ++key) k->was[key] = k->down[key];
  for (u32 i = 0; i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if ((e->type == INPUT_EVENT_KEYDOWN || e->type == INPUT_EVENT_KEYUP) && e->key.type < KEY_MAX)
      k->down[e->key.type] = e->type == INPUT_EVENT_KEYDOWN;
  }
  if (events->focus_lost)
    for (u32 key = 0; key < KEY_MAX; ++key) k->down[key] = false;
}

// a key's level as the frame's message at index at found it, after the messages before it
static b32 ff_key_at(const FfKeys *k, const AppInputEvents *events, u32 key, u32 at) {
  b32 level = k->was[key];
  if (!ff_key_mouse(key)) at = MIN(at, k->end);
  for (u32 i = 0; i < at && i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if ((e->type == INPUT_EVENT_KEYDOWN || e->type == INPUT_EVENT_KEYUP) && e->key.type == key)
      level = e->type == INPUT_EVENT_KEYDOWN;
  }
  return level;
}

// the world's share of the frame's messages: none while an editor holds the keyboard; when Enter opens the chat line
// (enter_chat: nothing else takes it, ff_applets_input) the messages after that Enter are the line's
static u32 ff_keys_world_end(const AppInputEvents *events, b32 held, b32 enter_chat) {
  if (held) return 0;
  for (u32 i = 0; enter_chat && i < events->len; ++i)
    if (events->events[i].type == INPUT_EVENT_KEYDOWN && events->events[i].key.type == KEY_ENTER) return i + 1;
  return events->len;
}

// the world's view of the key table t (WndWorld only gets the keys it holds the focus for): an editor holding the
// keyboard (held) leaves the world every key level down but the mouse's, and the messages from end on are not the
// world's. t keeps every message, so a key let go inside an editor is up when the world gets the keyboard back
static void ff_keys_world(FfKeys *w, const FfKeys *t, const AppInputEvents *events, b32 held, u32 end) {
  w->end = held ? 0 : end;
  for (u32 key = 0; key < KEY_MAX; ++key) {
    b32 mouse = ff_key_mouse(key);
    w->was[key] = (mouse || !held) && t->was[key];
    w->down[key] = mouse ? t->down[key] : !held && !events->focus_lost && ff_key_at(t, events, key, end);
  }
}

// OnKeyDown runs m_SkillTimer's pacing and OnKeyUp stops it; the world's last key message decides (WndWorld.cpp:7734,
// 7756)
static b32 ff_keys_skill_timer(const FfKeys *k, const AppInputEvents *events, b32 stop) {
  for (u32 i = 0; i < k->end && i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if ((e->type == INPUT_EVENT_KEYDOWN || e->type == INPUT_EVENT_KEYUP) && !ff_key_mouse(e->key.type))
      stop = e->type == INPUT_EVENT_KEYUP;
  }
  return stop;
}

// the index of the frame's last down message for key, or the message count when there is none
static u32 ff_key_down_message(const AppInputEvents *events, u32 key) {
  u32 at = events->len;
  for (u32 i = 0; i < events->len; ++i)
    if (events->events[i].type == INPUT_EVENT_KEYDOWN && events->events[i].key.type == key) at = i;
  return at;
}

// the camera's mouse messages: a right drag the frame held the button for is credited even when the button was let
// go in it, but only a draw with mouse motion is a drag, since its pitch clamp runs on the motion message alone
// (WndWorld.cpp:7515-7519, 7539, 7580-7584); each wheel message is one notch by its sign, clamped on its own
// (WndWorld.cpp:7346-7387, 7549-7584); returns the right button's level after them, which the recentre before each world update reads
// (WndWorld.cpp:8003-8009)
static b32 ff_camera_messages(FfCamera *cam, const InputSystem *in, const AppInputEvents *events, const FfKeys *keys) {
  if (in->buttons[MOUSE_RIGHT].is_pressed && (in->mouse_delta.x || in->mouse_delta.y))
    ff_camera_drag(cam, in->mouse_delta.x, in->mouse_delta.y);
  for (u32 i = 0; i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if (e->type == INPUT_EVENT_SCROLL && e->scroll.delta_y != 0) ff_camera_wheel(cam, e->scroll.delta_y > 0 ? 1 : -1);
  }
  return keys->down[MOUSE_RIGHT];
}
#endif
