#include "tests/test_framework.h"
#include "flyff/runtime.h"
#include "flyff/town_play.h"
#include "ff_frame_fixture.h"

static void ft_shortcut_key(AppMemory *m, App_InputEventType type, App_InputButtonType key) {
  m->input_events.events[m->input_events.len++] = (AppInputEvent){.type = type, .key.type = key};
}

static void ft_shortcut_draw(FlyffRuntime *s, AppMemory *m) {
  ff_play_frame(s, m);
  m->input_events.len = 0;
  m->total_time += m->dt;
}

static void ft_shortcut_point(AppMemory *m, FfAppletRect r) {
  m->input_events.mouse_x = (f32)(r.x + r.w / 2);
  m->input_events.mouse_y = (f32)(r.y + r.h / 2);
}

// Neuz.cpp:1301–1316,1444,1500; WndTaskBar.cpp:2401–2423: edit exception, modal capture and single-slot polling.
void test_ff_taskbar_shortcuts(void) {
  if (!is_main_thread()) return;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FlyffRuntime *s = ft_frame_runtime(&ta.allocator);
  AppMemory m = {.canvas_width = 1024, .canvas_height = 768};
  s->ecs = ecs_world_create();
  FfDraw draw = {.entity = ecs_entity_create(s->ecs)};
  FfPlayMob mob = {.model = {.count = 1, .draws = &draw}, .spec = &ff_mob_specs[0], .serial = 17,
                   .hp = 1, .state = FF_MOB_IDLE, .pos = s->focus};
  s->play.mobs = &mob;
  s->play.count = 1;
  s->play.target = 0;
  s->play.level = ff_skill_specs[0].level;
  s->play.clean_hit = 1;
  s->play.remote = true;
  test_check_true(ff_play_known(&s->play, 1));

  u32 item = ff_item_id("II_GEN_FOO_INS_LOLLIPOP");
  test_check_true(item != 0);
  s->items.items.bag.slots[1] = (FfItemElem){.item = item, .count = 2};
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_I);
  ft_shortcut_draw(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_INVENTORY, NULL) >= 0);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_I);
  ft_shortcut_point(&m, ff_item_cell(ff_item_bag_area(&s->applets), 1));
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, MOUSE_LEFT);
  ft_shortcut_draw(s, &m);
  test_check_true(s->items.press_src == FF_ITEM_SRC_BAG && s->items.press_index == 1);
  ft_shortcut_point(&m, ff_item_task_slot(0, m.canvas_width, m.canvas_height));
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, MOUSE_LEFT);
  ft_shortcut_draw(s, &m);
  test_check_true(s->hud.taskbar[0][0] == item && !s->asks.count);

  // First draw after the drop: the item displaced the basic attack, even with a live target and chat editing.
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_F1);
  ft_shortcut_draw(s, &m);
  FfInput wire = {0};
  ff_town_client_input(&s->seen, &s->asks, &wire, 1);
  test_check_true(s->applets.typing && s->asks.count == 1 && wire.seq && wire.op == FF_REQ_USE && wire.a == 1);
  test_check_true(s->interact.mode == FF_INTERACT_IDLE && s->play.cmd < 0 && s->play.request_slot < 0);
  s->seen.said.feed.ack = wire.seq;
  ff_town_client_input(&s->seen, &s->asks, &wire, 2);
  ft_shortcut_draw(s, &m);
  test_check_true(!s->asks.count && s->interact.mode == FF_INTERACT_IDLE);

  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_F1);
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_F1);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_F1);
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_F2);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_F2);
  ft_shortcut_draw(s, &m);
  test_check_true(!s->asks.count && s->interact.mode == FF_INTERACT_IDLE && s->play.cmd < 0 && s->play.request_slot < 0);

  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_shortcut_draw(s, &m);
  ff_item_ui_message(&s->items, &s->applets, "Modal");
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_F1);
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_F2);
  ft_shortcut_draw(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) >= 0 && !s->asks.count);
  test_check_true(s->interact.mode == FF_INTERACT_IDLE && s->play.cmd < 0 && s->play.request_slot < 0);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_F1);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_F2);
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_ESCAPE);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_ESCAPE);
  ft_shortcut_draw(s, &m);
  test_check_true(ff_applet_find_open(&s->applets, FF_APP_MESSAGEBOX, NULL) < 0 && s->play.target == 0);

  // Clean Hit, not a projected F2 edge: arrival at the selected mover issues REQ_USESKILL (MoverMove.cpp:186–204).
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_ENTER);
  ft_shortcut_key(&m, INPUT_EVENT_KEYUP, KEY_ENTER);
  ft_shortcut_key(&m, INPUT_EVENT_KEYDOWN, KEY_F2);
  m.dt = FF_STEP_SECONDS;
  ft_shortcut_draw(s, &m);
  test_check_true(s->applets.typing && s->play.request_slot == 1 && s->interact.mode == FF_INTERACT_IDLE);
  ff_town_client_combat(&s->seen, &s->asks, &s->play, &s->interact);
  ff_town_client_input(&s->seen, &s->asks, &wire, 3);
  test_check_true(s->asks.count == 1 && wire.op == FF_REQ_ATTACK && wire.a == 0 && wire.b == mob.serial &&
                  wire.c == ff_town_job_of_slot(1) && wire.c && !wire.d && s->items.items.bag.slots[1].count == 2);
  ecs_world_destroy(s->ecs);
  tctx_temp_allocator_end(ta);
}
