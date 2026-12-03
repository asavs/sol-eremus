#ifndef FLYFF_PLAY_INPUT_H
#define FLYFF_PLAY_INPUT_H

// The frame's input messages as v15 reads them. The host batches a frame's messages: a released button keeps
// is_pressed for the frame it was let go in (Kaigen wiki/engine/input.md:112-115) and mouse motion is one summed delta,
// while v15 acts on each message as it arrives (WndBase.cpp:1153-1156). So completed motion and the wheel are taken
// from the messages, and what the steps after them read is each button's level after the frame's last message.

// a button's level once the frame's messages are done: a release in this frame counts unless a later press follows
static b32 ff_key_level(const InputSystem *in, const AppInputEvents *events, u32 key) {
  if (!in->buttons[key].released_this_frame) return in->buttons[key].is_pressed;
  b32 level = false;
  for (u32 i = 0; i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if ((e->type == INPUT_EVENT_KEYDOWN || e->type == INPUT_EVENT_KEYUP) && e->key.type == key)
      level = e->type == INPUT_EVENT_KEYDOWN;
  }
  return level;
}

// the camera's mouse messages: a right drag the frame held the button for is credited even when the button was let
// go in it, and each wheel message is one notch by its sign, clamped on its own (WndWorld.cpp:7346-7387, 7549-7584);
// returns the right button's level after them, which the recentre before each world update reads
// (WndWorld.cpp:8003-8009)
static b32 ff_camera_messages(FfCamera *cam, const InputSystem *in, const AppInputEvents *events) {
  if (in->buttons[MOUSE_RIGHT].is_pressed) ff_camera_drag(cam, in->mouse_delta.x, in->mouse_delta.y);
  for (u32 i = 0; i < events->len; ++i) {
    const AppInputEvent *e = &events->events[i];
    if (e->type == INPUT_EVENT_SCROLL && e->scroll.delta_y != 0) ff_camera_wheel(cam, e->scroll.delta_y > 0 ? 1 : -1);
  }
  return ff_key_level(in, events, MOUSE_RIGHT);
}
#endif
