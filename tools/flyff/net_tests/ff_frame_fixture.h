#ifndef FF_FRAME_FIXTURE_H
#define FF_FRAME_FIXTURE_H

#include "flyff/runtime.h"

static FlyffRuntime *ft_frame_runtime(Allocator *a) {
  FlyffRuntime *s = ALLOC(a, FlyffRuntime);
  s->allocator = *a;
  s->play = (FfPlay){.hp=1,.max_hp=1,.level=1,.target=-1,.cmd=-1,.cmd_target=-1,
                     .pending_slot=-1,.request_slot=-1,.next_action=-1,.allocator=a};
  s->focus = ff_play_start;
  s->motion = ff_motion_start(s->focus,0);
  s->cam = ff_camera_start();
  s->tutorial.hidden = true;
  s->tutorial.index = -1;
  ff_npcs_init(&s->town);
  ff_applets_attach(&s->applets,&s->hud);
  ff_applets_start(&s->applets);
  ff_applets_place(&s->applets,1024,768);
  ff_item_ui_start(&s->items,&s->asks);
  s->build.asks = &s->asks;
  return s;
}

#endif
