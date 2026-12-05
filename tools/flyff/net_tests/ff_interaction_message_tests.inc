#include "ff_frame_fixture.h"

// WndWorld.cpp:6855,6989-7001,7104-7112; WndWorldControlPlayer.cpp:76,151-155,313-334,383-402.
void test_ff_target_click_controls(void) {
  if (!is_main_thread()) return;
  EcsWorld *ecs = ecs_world_create();
  FfDraw draw = {.entity=ecs_entity_create(ecs)};
  FfModelInstance model = {.count=1,.draws=&draw};
  FfPlayMob mob = {.model=model,.spec=&ff_mob_specs[0],.serial=17,.hp=1,.state=FF_MOB_IDLE};
  FfPlayCoin coin = {.model=model,.serial=23,.amount=1,.ticks=3600};
  FfPlay p = {.remote=true,.hp=1,.target=0,.request_slot=-1,.cmd_target=-1,.count=1,.mobs=&mob,.coins=&coin};
  FfInteraction i = {0};
  FfMotion m = ff_motion_start(V3_ZERO,0);
  FfPick monster = {.mob=0}, item = {.mob=-1,.coin=coin.serial};
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){.ahead=1},monster,NULL);
  test_check_true(p.target == 0 && i.mode != FF_INTERACT_AUTO && i.dropped);
  test_check_true(m.move == FF_MOVE_FORWARD && !m.has_dest && p.cmd < 0 && p.next_action < 0);

  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){.ahead=-1},item,NULL);
  test_check_true(m.move == FF_MOVE_BACK && i.dropped && !m.has_dest);
  ff_play_step(&p,&i,&m,(FfMotionInput){0},true,ff_player_spec.speed,&ff_motion_world,ecs,NULL);
  test_check_true(i.dropped && !m.has_dest && !coin.asked && !p.picked_count);
  ff_play_step(&p,&i,&m,(FfMotionInput){0},false,ff_player_spec.speed,&ff_motion_world,ecs,NULL);
  test_check_true(!i.dropped);

  v3 previous = {8,0,7};
  ff_motion_set_dest(&m,previous);
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},item,NULL);
  test_check_true(i.mode == FF_INTERACT_LOOT && i.coin == coin.serial && !i.dropped);
  test_check_true(m.has_dest && v3_distancesq(m.dest,previous) == 0);
  p.swing.active = true;
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){.ahead=1,.jump=true},monster,NULL);
  test_check_true(i.dropped && m.locked && m.move == FF_MOVE_STAND && m.jump == FF_JUMP_NONE);
  test_check_true(m.has_dest && v3_distancesq(m.dest,previous) == 0);
  p.swing.active = false;
  p.request_slot = 1;
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){.ahead=1,.jump=true},monster,NULL);
  test_check_true(i.mode == FF_INTERACT_AUTO && !i.dropped && m.jump == FF_JUMP_NONE && m.move == FF_MOVE_STAND);
  p.request_slot = -1;
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){.jump=true},item,NULL);
  test_check_true(!i.dropped && m.jump == FF_JUMP_TAKEOFF && !m.has_dest);

  // ClearCmd spends the command, not its destination object (Mover.h:1768-1773).
  m = ff_motion_start(V3_ZERO,0);
  mob.pos = (v3){0,0,12};
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},monster,NULL);
  ff_play_command(&p,0);
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},item,NULL);
  test_check_true(p.cmd < 0 && p.cmd_target == 0 && m.has_dest && v3_distancesq(m.dest,mob.pos) == 0);
  ff_play_step(&p,&i,&m,(FfMotionInput){.ahead=1},false,ff_player_spec.speed,&ff_motion_world,ecs,NULL);
  test_check_true(!m.has_dest && p.cmd_target < 0);
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},item,NULL);
  test_check_true(!m.has_dest && p.cmd_target < 0);
  ecs_world_destroy(ecs);
}

// WndWorld.cpp:6378-6383,6911-6915,7736-7740; WndWorldControlPlayer.cpp:383-402; WndManager.cpp:3328-3334.
void test_ff_move_key_keeps_next_target(void) {
  if (!is_main_thread()) return;
  EcsWorld *ecs = ecs_world_create();
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfDraw draw = {.entity=ecs_entity_create(ecs)};
  FfPlayMob *mobs = ALLOC_ARRAY(&ta.allocator,FfPlayMob,2);
  for (u32 k=0; k<2; ++k)
    mobs[k] = (FfPlayMob){.model={.count=1,.draws=&draw},.spec=&ff_mob_specs[0],.serial=11+k,.hp=1,.state=FF_MOB_IDLE};
  FfPlay p = {.remote=true,.hp=1,.target=-1,.request_slot=-1,.cmd_target=-1,.mobs=mobs,.count=2};
  FfInteraction i = {0};
  FfMotion m = ff_motion_start(V3_ZERO,0);
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},(FfPick){.mob=0},NULL);
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},(FfPick){.mob=0},NULL);
  ff_play_resolved_click(&p,&i,&m,(FfMotionInput){0},(FfPick){.mob=1},NULL);
  test_check_true(p.target == 0 && i.mode == FF_INTERACT_AUTO && i.has_next && i.next == 1);
  ff_interact_move_key(&i);
  test_check_true(i.mode == FF_INTERACT_IDLE && i.has_next && i.next == 1 && i.next_serial == mobs[1].serial);
  ff_play_step(&p,&i,&m,(FfMotionInput){.ahead=1},false,ff_player_spec.speed,&ff_motion_world,ecs,NULL);
  test_check_true(p.target == 0 && i.has_next && i.next == 1 && i.next_serial == mobs[1].serial);
  test_check_true(m.move == FF_MOVE_FORWARD && !p.chain && p.cmd < 0);
  ff_play_escape(&p,&i,&m);
  test_check_true(!i.has_next && p.target == 0);
  tctx_temp_allocator_end(ta);
  ecs_world_destroy(ecs);
}

void test_ff_frame_move_keeps_next_target(void) {
  if (!is_main_thread()) return;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FlyffRuntime *s = ft_frame_runtime(&ta.allocator);
  s->ecs = ecs_world_create();
  s->play.remote = true;
  s->play.count = 2;
  s->play.mobs = ALLOC_ARRAY(&ta.allocator,FfPlayMob,2);
  for (u32 k=0; k<2; ++k) {
    FfDraw *draw = ALLOC(&ta.allocator,FfDraw);
    draw->entity = ecs_entity_create(s->ecs);
    s->play.mobs[k] = (FfPlayMob){.model={.count=1,.draws=draw},.spec=&ff_mob_specs[0],
                                 .serial=11+k,.hp=1,.state=FF_MOB_IDLE,.pos=s->focus};
  }
  s->play.target = 0;
  s->interact = (FfInteraction){.mode=FF_INTERACT_AUTO,.mob=0,.mob_serial=11,.has_next=true,.next=1,.next_serial=12};
  AppMemory m = {.dt=FF_STEP_SECONDS,.canvas_width=1024,.canvas_height=768,
                 .input_events={.len=1,.events={{.type=INPUT_EVENT_KEYDOWN,.key.type=KEY_W}}}};
  ff_play_frame(s,&m);
  test_check_true(s->keys.down[KEY_W] && s->motion.move == FF_MOVE_FORWARD);
  test_check_true(s->interact.mode == FF_INTERACT_IDLE && !s->play.chain && s->play.target == 0);
  test_check_true(s->interact.has_next && s->interact.next == 1 && s->interact.next_serial == 12);
  m.input_events.events[0].key.type = KEY_ESCAPE;
  ff_play_frame(s,&m);
  test_check_true(!s->interact.has_next && s->play.target == 0);
  ecs_world_destroy(s->ecs);
  tctx_temp_allocator_end(ta);
}
