#include "flyff/play_input.h"
#include "flyff/world_messages.h"

typedef struct {
  FfPlay play;
  FfMotion motion;
  FfInteraction interaction;
  FfKeys keys;
  u32 clicks;
} FtWorldMessages;

static b32 ft_world_route(void *ctx, const AppInputEvent *e) {
  (void)ctx;
  (void)e;
  return true;
}

static void ft_selected_mob_press(void *ctx, u32 key) {
  FtWorldMessages *f = ctx;
  if (key != MOUSE_LEFT) return;
  ++f->clicks;
  FfMotionInput keys = ff_world_motion_keys(&f->keys,false);
  ff_play_resolved_click(&f->play,&f->interaction,&f->motion,keys,(FfPick){.mob=0},NULL);
}

void test_ff_world_message_order(void) {
  FfPlayMob mob = {.model={.count=1},.hp=10,.serial=79,.state=FF_MOB_IDLE,.spec=&ff_mob_specs[0]};
  FtWorldMessages f = {.play={.hp=1,.count=1,.mobs=&mob,.target=0,.cmd=-1,.cmd_target=-1,.request_slot=-1},
                       .interaction={.mode=FF_INTERACT_AUTO,.mob=0,.mob_serial=79}};
  const AppInputEvent w = {.type=INPUT_EVENT_KEYDOWN,.key={KEY_W}}, up = {.type=INPUT_EVENT_KEYUP,.key={KEY_W}};
  const AppInputEvent click = {.type=INPUT_EVENT_KEYDOWN,.key={MOUSE_LEFT}},
                      release = {.type=INPUT_EVENT_KEYUP,.key={MOUSE_LEFT}};
  AppInputEvents after = {.len=3,.events={w,up,click}};
  ff_play_world_messages(&f.keys,&f.play,&f.interaction,&after,&f,ft_world_route,ft_selected_mob_press);
  test_check_true(f.clicks == 1 && f.interaction.mode == FF_INTERACT_AUTO && !f.keys.down[KEY_W]);
  AppInputEvents before = {.len=4,.events={release,click,w,up}};
  ff_play_world_messages(&f.keys,&f.play,&f.interaction,&before,&f,ft_world_route,ft_selected_mob_press);
  test_check_true(f.clicks == 2 && f.interaction.mode != FF_INTERACT_AUTO && f.play.target == 0);
  AppInputEvents both = {.len=6,.events={release,click,w,up,release,click}};
  ff_play_world_messages(&f.keys,&f.play,&f.interaction,&both,&f,ft_world_route,ft_selected_mob_press);
  test_check_true(f.clicks == 4 && f.interaction.mode == FF_INTERACT_AUTO && !f.keys.down[KEY_W]);
}
