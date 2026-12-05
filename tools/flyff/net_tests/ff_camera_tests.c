#include "tests/test_framework.h"
#include "flyff/runtime.h"

static b32 ft_camera_draw(FlyffRuntime *s, AppMemory *memory, InputSystem *host, AppInputEvents events) {
  memory->input_events = events;
  memory->total_time += FF_STEP_SECONDS;
  input_update(host, &memory->input_events, memory->total_time);
  s->input = *host;
  ff_world_frame_inputs(s, memory, false);
  return s->keys.down[MOUSE_RIGHT];
}

void test_ff_camera_rmb_repress(void) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FlyffRuntime *s = ALLOC(&ta.allocator, FlyffRuntime);
  AppMemory *memory = ALLOC(&ta.allocator, AppMemory);
  memory->canvas_width = 1024;
  memory->canvas_height = 768;
  ff_play_preset(&s->play, false);
  ff_npcs_init(&s->town);
  ff_applets_attach(&s->applets, &s->hud);
  ff_applets_start(&s->applets);
  s->cam = ff_camera_start();
  InputSystem host = {.mouse_pos = {400, 350}};
  AppInputEvent down = {.type = INPUT_EVENT_KEYDOWN, .key.type = MOUSE_RIGHT};
  AppInputEvent up = {.type = INPUT_EVENT_KEYUP, .key.type = MOUSE_RIGHT};
  AppInputEvents press = {.len = 1, .events = {down}, .mouse_x = 400, .mouse_y = 350};
  test_check_true(ft_camera_draw(s, memory, &host, press));

  // WndBase.cpp:1153-1156, 1432-1438: the later down survives the release and is still held on the next draw.
  AppInputEvents repress = {.len = 2, .events = {up, down}, .mouse_x = 405, .mouse_y = 350, .mouse_dx = 5};
  test_check_true(ft_camera_draw(s, memory, &host, repress));
  test_check_true(s->cam.rotx == 1);
  AppInputEvents move = {.mouse_x = 415, .mouse_y = 350, .mouse_dx = 10};
  b32 held = ft_camera_draw(s, memory, &host, move);
  test_check_true(held);
  ff_camera_recentre(&s->cam, 30, held, true);
  test_check_true(s->cam.rotx == 3); // WndWorld.cpp:7515-7519, 7539-7563, 8003-8009: drag 10px, no recenter.

  AppInputEvents release = {.len = 1, .events = {up}, .mouse_x = 420, .mouse_y = 350, .mouse_dx = 5};
  test_check_true(!ft_camera_draw(s, memory, &host, release));
  test_check_true(s->cam.rotx == 4);
  move.mouse_x = 430;
  test_check_true(!ft_camera_draw(s, memory, &host, move));
  test_check_true(s->cam.rotx == 4);
  tctx_temp_allocator_end(ta);
}
