#include <stdio.h>
#include "lib/hzmath.h"
#include "player_motion.h"

// the host's input types, field for field where play_input.h reads them (hz/src/engine/input.h)
enum { KEY_W, KEY_S, MOUSE_RIGHT, KEY_MAX };
enum { INPUT_EVENT_KEYDOWN, INPUT_EVENT_KEYUP, INPUT_EVENT_SCROLL };
typedef struct {
  u32 type;
  union {
    struct { u32 type; } key;
    struct { f32 delta_x, delta_y; } scroll;
  };
} AppInputEvent;
typedef struct {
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
  b32 dragging = ff_camera_messages(&cam, &in, &batch);
  b32 wasd = ff_key_level(&in, &batch, KEY_W) || ff_key_level(&in, &batch, KEY_S);
  for (u32 step = 0; step < 10; ++step) {
    ff_camera_recentre(&cam, angle, dragging, wasd);
    ff_camera_update(&cam, angle, (v3){0}, (FfCameraKeys){0}, &world);
  }
  printf("%s %.6f %.6f %.6f\n", name, cam.rotx - before, cam.rotx, cam.zoom);
}

int main(void) {
  const AppInputEvent wheel[] = {{.type = INPUT_EVENT_SCROLL, .scroll = {0, 1}},
                                 {.type = INPUT_EVENT_SCROLL, .scroll = {0, -1}}};
  const AppInputEvent drag[] = {{.type = INPUT_EVENT_KEYDOWN, .key = {MOUSE_RIGHT}},
                                {.type = INPUT_EVENT_KEYUP, .key = {MOUSE_RIGHT}}};
  frame("wheel_max", false, wheel, 2, 0, 7);
  frame("drag_release", false, drag, 2, 10, 6);
  frame("drag_release_w", true, drag, 2, 10, 6);
  return 0;
}
