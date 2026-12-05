#include <stdio.h>
#include "lib/hzmath.h"
#include "player_motion.h"

// the host's input types, field for field where play_input.h reads them (hz/src/engine/input.h)
enum { KEY_W, KEY_S, KEY_ENTER, MOUSE_RIGHT, MOUSE_LEFT, MOUSE_MIDDLE, MOUSE_4, MOUSE_5, KEY_MAX };
enum { INPUT_EVENT_KEYDOWN, INPUT_EVENT_KEYUP, INPUT_EVENT_SCROLL };
typedef struct {
  u32 type;
  union {
    struct { u32 type; } key;
    struct { f32 delta_x, delta_y; } scroll;
  };
} AppInputEvent;
typedef struct {
  b32 focus_lost;
  u32 len;
  AppInputEvent events[20];
} AppInputEvents;
typedef struct { b32 is_pressed, pressed_this_frame, released_this_frame; } AppButton;
typedef struct {
  struct { f32 x, y; } mouse_delta;
  AppButton buttons[KEY_MAX];
} InputSystem;
#include "play_input.h"

static b32 height(void *context, f32 x, f32 z, f32 *y) {
  *y = 0;
  return true;
}
static b32 line(void *context, v3 from, v3 to, f32 *t) { return false; }

// one authored frame of messages, then the steps it leaves: the recentre before each world update reads the right
// button and the move keys as the frame's last message left them; prints the camera's yaw and zoom afterwards
static void frame(CString name, b32 w_held, const AppInputEvent *events, u32 count, f32 dx, f32 zoom) {
  FfMotionWorld world = {.height = height, .line = line};
  FfCamera cam = ff_camera_start();
  cam.zoom = zoom;
  f32 angle = 30, before = cam.rotx;
  InputSystem in = {.mouse_delta = {dx, 0}};
  AppInputEvents batch = {.len = count};
  for (u32 i = 0; i < count; ++i) {
    batch.events[i] = events[i];
    if (events[i].type == INPUT_EVENT_SCROLL) continue;
    AppButton *b = &in.buttons[events[i].key.type];
    if (events[i].type == INPUT_EVENT_KEYDOWN) {
      b->pressed_this_frame = !b->is_pressed;
      b->is_pressed = true;
    } else {
      b->released_this_frame = true;
    }
  }
  in.buttons[KEY_W].is_pressed |= w_held;
  FfKeys keys = {.down = {[KEY_W] = w_held}};
  ff_keys_update(&keys, &batch);
  b32 dragging = ff_camera_messages(&cam, &in, &batch, &keys);
  b32 wasd = keys.down[KEY_W] || keys.down[KEY_S];
  for (u32 step = 0; step < 10; ++step) {
    ff_camera_recentre(&cam, angle, dragging, wasd);
    ff_camera_update(&cam, angle, (v3){0}, (FfCameraKeys){0}, &world);
  }
  printf("%s %.6f %.6f %.6f\n", name, cam.rotx - before, cam.rotx, cam.zoom);
}

// W's level after each of a run of draws: the steps after a draw read it, and so does the next draw with no messages
static void levels(CString name, b32 lose_focus) {
  const AppInputEvent down = {.type = INPUT_EVENT_KEYDOWN, .key = {KEY_W}}, up = {.type = INPUT_EVENT_KEYUP, .key = {KEY_W}};
  AppInputEvents draws[4] = {{.len = 1, .events = {down}}, {.len = 2, .events = {up, down}}, {0}, {.focus_lost = lose_focus}};
  FfKeys keys = {0};
  printf("%s", name);
  for (u32 i = 0; i < 4; ++i) {
    ff_keys_update(&keys, &draws[i]);
    printf(" %d", keys.down[KEY_W] ? 1 : 0);
  }
  printf("\n");
}

// W down and a focus loss in one draw, then a draw with no messages: W's level after each
static void focus_batch(void) {
  AppInputEvents draws[2] = {{.focus_lost = true, .len = 1, .events = {{.type = INPUT_EVENT_KEYDOWN, .key = {KEY_W}}}},
                             {0}};
  FfKeys keys = {0};
  printf("focus_batch");
  for (u32 i = 0; i < 2; ++i) {
    ff_keys_update(&keys, &draws[i]);
    printf(" %d", keys.down[KEY_W] ? 1 : 0);
  }
  printf("\n");
}

// the right button held with no motion while the wheel goes + then - over two draws at zoom 6 and stored pitch 56:
// prints the effective pitch after them
static void still_wheel(void) {
  FfCamera cam = ff_camera_start();
  cam.zoom = 6;
  cam.roty = 56;
  FfKeys keys = {.down = {[MOUSE_RIGHT] = true}};
  InputSystem in = {0};
  in.buttons[MOUSE_RIGHT].is_pressed = true;
  for (i32 notch = 1; notch >= -1; notch -= 2) {
    AppInputEvents batch = {.len = 1, .events = {{.type = INPUT_EVENT_SCROLL, .scroll = {0, (f32)notch}}}};
    ff_camera_messages(&cam, &in, &batch, &keys);
  }
  printf("still_wheel_pitch %.6f %.6f\n", ff_camera_pitch(&cam), cam.zoom);
}

// W's level at the left button's down message, with W held from the frame before and let go in this one, before or
// after the click
static void click_levels(void) {
  const AppInputEvent w_down = {.type = INPUT_EVENT_KEYDOWN, .key = {KEY_W}},
                      w_up = {.type = INPUT_EVENT_KEYUP, .key = {KEY_W}},
                      l_down = {.type = INPUT_EVENT_KEYDOWN, .key = {MOUSE_LEFT}};
  AppInputEvents held = {.len = 1, .events = {w_down}}, up_first = {.len = 2, .events = {w_up, l_down}},
                 click_first = {.len = 2, .events = {l_down, w_up}};
  FfKeys a = {0}, b = {0};
  ff_keys_update(&a, &held);
  ff_keys_update(&a, &up_first);
  ff_keys_update(&b, &held);
  ff_keys_update(&b, &click_first);
  printf("click_w_level %d %d\n", ff_key_at(&a, &up_first, KEY_W, ff_key_down_message(&up_first, MOUSE_LEFT)) ? 1 : 0,
         ff_key_at(&b, &click_first, KEY_W, ff_key_down_message(&click_first, MOUSE_LEFT)) ? 1 : 0);
}

int main(void) {
  click_levels();
  still_wheel();
  levels("repress", false);
  levels("repress_focus_lost", true);
  focus_batch();
  const AppInputEvent wheel[] = {{.type = INPUT_EVENT_SCROLL, .scroll = {0, 1}},
                                 {.type = INPUT_EVENT_SCROLL, .scroll = {0, -1}}};
  const AppInputEvent drag[] = {{.type = INPUT_EVENT_KEYDOWN, .key = {MOUSE_RIGHT}},
                                {.type = INPUT_EVENT_KEYUP, .key = {MOUSE_RIGHT}}};
  frame("wheel_max", false, wheel, 2, 0, 7);
  frame("drag_release", false, drag, 2, 10, 6);
  frame("drag_release_w", true, drag, 2, 10, 6);
  return 0;
}
