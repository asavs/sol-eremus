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
// Kaigen wiki/engine/input.md:112-121).
typedef enum { FF_KEY_WORLD, FF_KEY_CHAT, FF_KEY_EDITOR, FF_KEY_MODAL, FF_KEY_CHAT_FRAME } FfKeyOwner;

typedef struct {
  b32 down[KEY_MAX], pressed[KEY_MAX], released[KEY_MAX];
  b32 held[KEY_MAX]; // every key's level whoever owned its messages: a down message for a held key is a repeat
  b32 focus_lost, rmb_held_during, mmb_held_during;
} FfKeys;

static b32 ff_pointer_key(u32 key) {
  return key == MOUSE_LEFT || key == MOUSE_RIGHT || key == MOUSE_MIDDLE || key == MOUSE_4 || key == MOUSE_5;
}

// The edit filter exempts Escape and F1–F9; a modal returns before the world sees the message (Neuz.cpp:1301–16,1335–90).
static b32 ff_world_key(FfKeyOwner owner, u32 key) {
  if (owner == FF_KEY_MODAL) return false;
  return owner == FF_KEY_WORLD || owner == FF_KEY_CHAT_FRAME || ff_pointer_key(key) ||
         key == KEY_ESCAPE || (key >= KEY_F1 && key <= KEY_F9);
}

static void ff_keys_capture(FfKeys *k, FfKeyOwner owner) {
  if (owner == FF_KEY_WORLD) return;
  if (owner == FF_KEY_CHAT_FRAME) {
    // ControlGround clears movement for the focused chat frame even without an active edit (WndWorldControlPlayer.cpp:138–49).
    k->down[KEY_W] = k->down[KEY_A] = k->down[KEY_S] = k->down[KEY_D] = k->down[KEY_Q] = k->down[KEY_E] = false;
    return;
  }
  for (u32 key = 0; key < KEY_MAX; ++key)
    if (!ff_world_key(owner, key)) k->down[key] = false;
  if (owner == FF_KEY_MODAL) k->rmb_held_during = k->mmb_held_during = false;
}

static void ff_keys_begin(FfKeys *k, const AppInputEvents *events) {
  k->focus_lost = events->focus_lost;
  for (u32 key = 0; key < KEY_MAX; ++key) {
    if (k->focus_lost) k->down[key] = k->held[key] = false;
    k->pressed[key] = k->released[key] = false;
  }
  k->rmb_held_during = k->down[MOUSE_RIGHT];
  k->mmb_held_during = k->down[MOUSE_MIDDLE];
}

static void ff_keys_message(FfKeys *k, const AppInputEvent *e, b32 world_owns) {
  if (k->focus_lost || (e->type != INPUT_EVENT_KEYDOWN && e->type != INPUT_EVENT_KEYUP)) return;
  u32 key = e->key.type;
  if (key >= KEY_MAX) return;
  k->held[key] = e->type == INPUT_EVENT_KEYDOWN;
  if (e->type == INPUT_EVENT_KEYUP) {
    if (world_owns) k->released[key] = true;
    k->down[key] = false;
  } else if (world_owns) {
    k->pressed[key] |= !k->down[key];
    k->down[key] = true;
    if (key == MOUSE_RIGHT) k->rmb_held_during = true;
    if (key == MOUSE_MIDDLE) k->mmb_held_during = true;
  }
}

static void ff_keys_project(const FfKeys *k, InputSystem *in) {
  for (u32 key = 0; key < KEY_MAX; ++key) {
    in->buttons[key].is_pressed = k->down[key];
    in->buttons[key].pressed_this_frame = k->pressed[key];
    in->buttons[key].released_this_frame = k->released[key];
  }
}

static FfMotionInput ff_world_motion_keys(const FfKeys *k, b32 lock_walk) {
  return ff_motion_keys(k->down[KEY_W], k->down[KEY_S], k->down[KEY_A], k->down[KEY_D],
                        k->down[KEY_X] && !lock_walk, k->down[KEY_SPACE]);
}

// Kaigen reports one mouse delta per draw, not per message. Apply it once if the world held RMB during that draw
// (WndBase.cpp:1153-1156, 1432-1438; WndWorld.cpp:7515-7519, 7539-7584).
static b32 ff_camera_dragged(const InputSystem *in, const FfKeys *keys) {
  return keys->rmb_held_during && (in->mouse_delta.x || in->mouse_delta.y);
}

// Clamp each wheel message separately (WndWorld.cpp:7346-7387); recenter uses the final RMB level (8003-8009).
static void ff_camera_wheel_messages(FfCamera *cam, const AppInputEvents *events) {
  for (u32 i = 0; i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if (e->type == INPUT_EVENT_SCROLL && e->scroll.delta_y != 0) ff_camera_wheel(cam, e->scroll.delta_y > 0 ? 1 : -1);
  }
}

static b32 ff_camera_messages(FfCamera *cam, const InputSystem *in, const AppInputEvents *events, const FfKeys *keys) {
  if (ff_camera_dragged(in, keys)) ff_camera_drag(cam, in->mouse_delta.x, in->mouse_delta.y);
  ff_camera_wheel_messages(cam, events);
  return keys->down[MOUSE_RIGHT];
}
#endif
