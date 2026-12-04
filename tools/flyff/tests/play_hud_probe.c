#include "engine/ui/ui.h"
#undef assert
#include <assert.h>

typedef struct { GpuTexture textures[128]; } FfMedia;
enum { FF_PLACEMENTS_COUNT = 3 };
typedef struct { struct {u32 count;} model; i32 hp,max_hp,level; v3 pos; u32 serial; CString name; } FfPlayMob;
typedef struct {
  FfPlayMob *mobs;
  i32 target,hp,mp,fp,max_hp,max_mp,max_fp,level,next_action,cmd,pending_slot,request_slot;
  i64 xp,next_xp;
  u32 count;
  b32 assist, remote;
  f32 time;
  struct { b32 active; } swing;
} FfPlay;
static b32 accepted;
static i32 uses, last;
// ff_play_use's contract: false refuses; true makes the skill the command (the swing-in-progress reservation is the
// play_interact probe's to check)
static b32 ff_play_use(FfPlay *p,i32 slot) { ++uses; last=slot; if (accepted) p->cmd=slot; return accepted; }
static b32 ff_play_targetable(const FfPlayMob *m) { return m->hp>0 && m->model.count; }
#undef log_info
#define log_info(...) ((void)0)
#include "play_hud.h"

int main(void) {
  FfPlayHud hud={0};
  FfPlayMob mob={.hp=2,.model.count=1,.serial=52};
  FfPlay p={.hp=1,.mobs=&mob,.count=1,.next_action=-1,.cmd=-1,.pending_slot=-1,.request_slot=-1};
  InputSystem in={0};
  in.mouse_pos=(v2){149,82};
  assert(ff_play_hud_over(&in,1200,900,0));
  in.mouse_pos=(v2){500,350};
  assert(!ff_play_hud_over(&in,1200,900,0));
  // F1 approaches the target for the general attack; F2 offers Clean Hit, which this probe refuses
  for (int i=0; i<9; i++) {
    in.buttons[KEY_F1+i].pressed_this_frame=true;
    ff_play_hud_input(&hud,&p,&in,1200,900);
    in.buttons[KEY_F1+i].pressed_this_frame=false;
  }
  assert(hud.approach && uses==1 && last==1 && hud.notice_seq==1 && hud.notices[0].text && p.cmd<0);
  hud.approach=false;
  in.mouse_pos=(v2){80,869};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  in.mouse_pos=(v2){419,869};
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(hud.count==1 && hud.queue[0]==1 && uses==1);
  in.buttons[MOUSE_LEFT].released_this_frame=false;
  // launching only runs the slot; each step reserves its current skill as the next skill
  in.buttons[KEY_C].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].pressed_this_frame=false;
  assert(hud.running && hud.next==0 && uses==1);
  ff_play_hud_step(&hud,&p);
  assert(hud.running && p.next_action==1 && hud.sent);
  // the step's dispatch refused it: the slot stops
  p.next_action=-1;
  ff_play_hud_step(&hud,&p);
  assert(!hud.running && hud.notice_seq==2 && hud.notices[1].text);
  in.buttons[KEY_C].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].pressed_this_frame=false;
  ff_play_hud_step(&hud,&p);
  assert(hud.running && p.next_action==1);
  // dispatched as the command, the slot waits through arrival, then moves on once the skill plays
  p.next_action=-1; p.cmd=1;
  ff_play_hud_step(&hud,&p);
  assert(hud.running && hud.next==0 && p.next_action<0);
  p.cmd=-1; p.swing.active=true; p.pending_slot=1;
  ff_play_hud_step(&hud,&p);
  assert(!hud.running && hud.next==1 && p.next_action<0);
  in.buttons[MOUSE_RIGHT].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(hud.count==0);
  in.buttons[MOUSE_RIGHT].pressed_this_frame=false;
  // network play: the server holds the bar, so an edit and a launch are asked for and the step reserves nothing
  p.remote=true;
  in.mouse_pos=(v2){80,869};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  in.mouse_pos=(v2){419,869};
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].released_this_frame=false;
  assert(hud.count==1 && hud.queue[0]==1 && hud.bar_dirty);
  in.buttons[KEY_C].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].pressed_this_frame=false;
  assert(hud.launch && !hud.running && uses==1);
  ff_play_hud_step(&hud,&p);
  assert(p.next_action<0 && !hud.sent);
  hud.running=true;
  ff_play_hud_interrupt(&hud);
  assert(hud.stop && !hud.running);
  return 0;
}
