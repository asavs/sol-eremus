#include "tests/test_framework.h"
#include "flyff/runtime.h"
#include "flyff/town_play.h"
#include "ff_frame_fixture.h"

static FlyffRuntime *ft_ui_runtime(Allocator *a) {
  FlyffRuntime *s = ALLOC(a, FlyffRuntime);
  mem_zero(s, sizeof *s);
  s->play.hp = 1;
  s->play.target = -1;
  s->cam = ff_camera_start();
  ff_applets_attach(&s->applets, &s->hud);
  ff_applets_start(&s->applets);
  ff_applets_place(&s->applets, 1024, 768);
  ff_item_ui_start(&s->items, &s->asks);
  return s;
}

static void ft_ui_draw(FlyffRuntime *s, AppMemory *m) {
  input_update(&s->input, &m->input_events, m->total_time);
  ff_world_frame_inputs(s, m, false);
  m->input_events.len = 0;
}

static void ft_ui_key(AppMemory *m, App_InputEventType type, App_InputButtonType key) {
  m->input_events.events[m->input_events.len++] = (AppInputEvent){.type = type, .key.type = key};
}

static void ft_ui_char(AppMemory *m, u32 cp) {
  m->input_events.events[m->input_events.len++] = (AppInputEvent){.type = INPUT_EVENT_CHAR, .character.codepoint = cp};
}

void test_ff_pin_pointer_order(void) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (i32 order = 0; order < 2; ++order) {
    FlyffRuntime *s = ft_frame_runtime(&ta.allocator);
    AppMemory m = {.canvas_width = 1024, .canvas_height = 768};
    s->items.bank_locked = true;
    test_check_true(ff_item_ui_npc(&s->items, &s->applets, 0, FF_MMI_BANKING) == NULL);
    ft_ui_char(&m, '1');
    ft_ui_char(&m, '2');
    ft_ui_char(&m, '3');
    ff_play_frame(s, &m);
    test_check_true(cstr_equal(s->items.entry, "123"));
    FfAppletRect ok = ff_item_control(&s->applets, FF_APP_CONFIRM_BANK, "WIDC_OK");
    m.input_events = (AppInputEvents){.mouse_x = (f32)(ok.x + ok.w / 2), .mouse_y = (f32)(ok.y + ok.h / 2)};
    if (order) ft_ui_char(&m, '4');
    ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
    ft_ui_key(&m, INPUT_EVENT_KEYUP, MOUSE_LEFT);
    if (!order) ft_ui_char(&m, '4');
    ff_play_frame(s, &m);
    FfInput wire = {0};
    ff_town_client_input(&s->seen, &s->asks, &wire, 1);
    if (!order) {
      test_check_true(ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) >= 0);
      test_check_true(cstr_equal(s->items.message, FF_ITEM_PIN_DIGITS) && !s->items.entry[0]);
      test_check_true(!s->asks.count && !wire.action.count);
    } else {
      test_check_true(ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) < 0);
      test_check_true(s->asks.count == 1 && wire.action.count == 1 && wire.op == FF_REQ_BANK_OPEN);
      test_check_true(wire.a == 0 && wire.b == 1234 && wire.seq == s->items.pin_pending);
    }
    m.input_events.len = 0;
    ff_play_frame(s, &m);
    test_check_true(!s->input.buttons[MOUSE_LEFT].is_pressed &&
                    !s->input.buttons[MOUSE_LEFT].released_this_frame && s->asks.count == (u32)order);
    test_check_true((ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) >= 0) == !order);
  }
  FlyffRuntime *s = ft_frame_runtime(&ta.allocator);
  AppMemory m = {.canvas_width = 1024, .canvas_height = 768};
  ff_item_ui_pin_prompt(&s->items, &s->applets);
  FfAppletRect change = ff_item_control(&s->applets, FF_APP_CONFIRM_BANK, "WIDC_CHANGE_PASS");
  m.input_events.mouse_x = (f32)(change.x + change.w / 2);
  m.input_events.mouse_y = (f32)(change.y + change.h / 2);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
  ff_play_frame(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_CONFIRM_BANK, NULL) >= 0);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_BANK_PASSWORD, NULL) < 0);
  m.input_events.len = 0;
  ft_ui_key(&m, INPUT_EVENT_KEYUP, MOUSE_LEFT);
  ft_ui_char(&m, '5');
  ff_play_frame(s, &m);
  test_check_true(s->applets.focus == FF_APP_BANK_PASSWORD && cstr_equal(s->items.pin[0], "5"));
  for (i32 vanish = 0; vanish < 2; ++vanish) {
    s = ft_frame_runtime(&ta.allocator);
    m = (AppMemory){.canvas_width = 1024, .canvas_height = 768};
    ff_item_ui_pin_prompt(&s->items, &s->applets);
    change = ff_item_control(&s->applets, FF_APP_CONFIRM_BANK, "WIDC_CHANGE_PASS");
    m.input_events.mouse_x = (f32)(change.x + change.w / 2);
    m.input_events.mouse_y = (f32)(change.y + change.h / 2);
    ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
    ff_play_frame(s, &m);
    m.input_events.len = 0;
    if (vanish) ff_applets_close(&s->applets, FF_APP_CONFIRM_BANK);
    ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
    ff_play_frame(s, &m);
    test_check_true(s->applets.typing && s->applets.focus == 1014);
    m.input_events.len = 0;
    ft_ui_key(&m, INPUT_EVENT_KEYUP, MOUSE_LEFT);
    ff_play_frame(s, &m);
    test_check_true(s->applets.typing && s->applets.focus == 1014);
    test_check_true(ff_applet_find_open(&s->applets, FF_APP_BANK_PASSWORD, NULL) < 0);
    test_check_true(!s->asks.count);
  }
  s = ft_frame_runtime(&ta.allocator);
  m = (AppMemory){.canvas_width = 1024, .canvas_height = 768};
  ff_applets_open(&s->applets, FF_APP_INVENTORY);
  FfAppletRect inv;
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_INVENTORY, &inv) >= 0);
  FfAppletRect close = ff_applet_close_rect(inv);
  m.input_events.mouse_x = (f32)(close.x + close.w / 2);
  m.input_events.mouse_y = (f32)(close.y + close.h / 2);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
  ff_play_frame(s, &m);
  for (i32 i = 0; i < 2; ++i) {
    m.input_events.len = 0;
    ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_I);
    ff_play_frame(s, &m);
    test_check_true((ff_applet_find_open(&s->applets, FF_APP_INVENTORY, NULL) >= 0) == (i != 0));
    m.input_events.len = 0;
    ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_I);
    ff_play_frame(s, &m);
  }
  m.input_events.len = 0;
  ft_ui_key(&m, INPUT_EVENT_KEYUP, MOUSE_LEFT);
  ff_play_frame(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_INVENTORY, NULL) >= 0);
  tctx_temp_allocator_end(ta);
}

static void ft_ui_walk(FlyffRuntime *s) {
  for (u32 i = 0; i < 3; ++i)
    ff_motion_step(&s->motion, ff_world_motion_keys(&s->keys, false), ff_player_spec.speed, &ff_motion_world);
}

void test_ff_ui_chat_motion(void) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FlyffRuntime *s = ft_ui_runtime(&ta.allocator);
  AppMemory m = {.canvas_width = 1024, .canvas_height = 768};
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_W);
  ft_ui_draw(s, &m);
  test_check_true(s->keys.down[KEY_W]);
  s->interact.mode = FF_INTERACT_AUTO;
  s->play.skill_timer_stop = true;
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_S);
  ft_ui_char(&m, 's');
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_SPACE);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_I);
  ft_ui_char(&m, 'i');
  ft_ui_draw(s, &m);
  test_check_true(s->applets.typing && cstr_equal(s->applets.chat, "si"));
  test_check_true(!s->play.skill_timer_stop);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_INVENTORY, NULL) < 0);
  test_check_true(s->interact.mode == FF_INTERACT_AUTO && !s->keys.down[KEY_W] && !s->keys.down[KEY_S]);
  test_check_true(!s->input.buttons[KEY_SPACE].pressed_this_frame && !s->input.buttons[KEY_W].is_pressed);
  // The unobstructed opening steps of the §22 W route, with no previous movement to coast to a stop.
  s->motion = ff_motion_start((v3){7254,112.125f,-3046}, 0);
  v3 start = s->motion.pos;
  ft_ui_draw(s, &m);
  ft_ui_walk(s);
  test_check_true(s->motion.pos.x == start.x && s->motion.pos.z == start.z);
  test_check_true(!s->keys.down[KEY_W] && !s->keys.down[KEY_SPACE]);

  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_D);
  ft_ui_draw(s, &m);
  test_check_true(!s->applets.typing && s->applets.history_count == 1 && cstr_equal(s->applets.submitted, "si"));
  test_check_true(s->keys.down[KEY_D] && !s->keys.down[KEY_W] && !s->keys.down[KEY_S]);
  test_check_true(s->interact.mode != FF_INTERACT_AUTO);
  ft_ui_walk(s);
  test_check_true(s->motion.pos.x == start.x && s->motion.pos.z == start.z);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_D);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_W);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_W);
  ft_ui_draw(s, &m);
  ft_ui_walk(s);
  test_check_true(s->motion.pos.z > start.z);
  i32 chat = ff_applet_slot(1014);
  s->applets.pos[chat][0] = 10;
  s->applets.pos[chat][1] = 200;
  FfAppletRect entry = ff_applet_chat_entry(&s->applets, ff_applet_frame(&s->applets, chat));
  m.input_events.mouse_x = (f32)(entry.x + entry.w / 2);
  m.input_events.mouse_y = (f32)(entry.y + entry.h / 2);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_W);
  ft_ui_char(&m, 'w');
  ft_ui_draw(s, &m);
  test_check_true(s->applets.typing && cstr_equal(s->applets.chat, "w") && !s->keys.down[KEY_W]);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_F1);
  ft_ui_draw(s, &m);
  test_check_true(s->applets.typing && s->input.buttons[KEY_F1].pressed_this_frame);
  tctx_temp_allocator_end(ta);
}

void test_ff_ui_window_keys(void) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FlyffRuntime *s = ft_ui_runtime(&ta.allocator);
  AppMemory m = {.canvas_width = 1024, .canvas_height = 768};
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_I);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_I);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_W);
  ft_ui_draw(s, &m);
  test_check_true(s->applets.focus == FF_APP_INVENTORY && s->keys.down[KEY_W]);
  ff_item_ui_pin_prompt(&s->items, &s->applets);
  FfAppletRect inventory;
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_INVENTORY, &inventory) >= 0);
  m.input_events.mouse_x = (f32)(inventory.x + 20);
  m.input_events.mouse_y = (f32)(inventory.y + 20);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_W);
  ft_ui_char(&m, 'w');
  ft_ui_draw(s, &m);
  test_check_true(s->items.entry[0] == 0 && s->keys.down[KEY_W] && s->applets.focus == FF_APP_INVENTORY);
  FfAppletRect pin = ff_item_control(&s->applets, FF_APP_CONFIRM_BANK, "WIDC_EDIT1");
  m.input_events.mouse_x = (f32)(pin.x + pin.w / 2);
  m.input_events.mouse_y = (f32)(pin.y + pin.h / 2);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, MOUSE_LEFT);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
  s->play.skill_timer_stop = true;
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_D);
  ft_ui_char(&m, 'd');
  ft_ui_draw(s, &m);
  test_check_true(cstr_equal(s->items.entry, "d") && s->play.skill_timer_stop);
  test_check_true(!s->input.buttons[KEY_D].is_pressed && !s->keys.down[KEY_W]);

  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_F1);
  ft_ui_draw(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) >= 0);
  test_check_true(s->play.skill_timer_stop && !s->input.buttons[KEY_F1].pressed_this_frame);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ESCAPE);
  ft_ui_char(&m, '7');
  ft_ui_draw(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) < 0);
  test_check_true(cstr_equal(s->items.entry, "7") && !s->applets.typing);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ESCAPE);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_A);
  ft_ui_draw(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_CONFIRM_BANK, NULL) < 0);
  test_check_true(!s->applets.typing && s->keys.down[KEY_A] && !s->keys.down[KEY_W]);
  ff_applets_open(&s->applets, 1014);
  ff_item_ui_message(&s->items, &s->applets, "A test notice");
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_W);
  ft_ui_char(&m, 'w');
  ft_ui_draw(s, &m);
  test_check_true(s->applets.chat_return == FF_APP_MESSAGEBOX && s->applets.typing && !s->keys.down[KEY_W]);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_ui_key(&m, INPUT_EVENT_KEYDOWN, KEY_D);
  ft_ui_draw(s, &m);
  test_check_true(!s->applets.typing && cstr_equal(s->applets.submitted, "w"));
  test_check_true(s->applets.focus == FF_APP_MESSAGEBOX && !s->keys.down[KEY_D]);
  ff_applets_close(&s->applets, FF_APP_MESSAGEBOX);
  ff_item_open_centered(&s->applets, FF_APP_TRADE_GOLD);
  ff_item_ui_type(&s->items, &s->applets);
  s->input.mouse_pos = (v2){(f32)(inventory.x + 20), (f32)(inventory.y + 20)};
  s->input.buttons[MOUSE_LEFT].pressed_this_frame = true;
  ff_item_ui_frame(&s->items, &s->applets, &s->play, &s->hud, NULL, &s->input, 1024, 768, 0, 1,
                   true, false, false, true);
  test_check_true(s->applets.focus == FF_APP_TRADE_GOLD);
  tctx_temp_allocator_end(ta);
}
