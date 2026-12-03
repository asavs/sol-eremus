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
} FfKeys;

static void ff_keys_update(FfKeys *k, const AppInputEvents *events) {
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
  for (u32 i = 0; i < at && i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if ((e->type == INPUT_EVENT_KEYDOWN || e->type == INPUT_EVENT_KEYUP) && e->key.type == key)
      level = e->type == INPUT_EVENT_KEYDOWN;
  }
  return level;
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
