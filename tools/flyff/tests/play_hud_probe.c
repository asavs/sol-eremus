#include "engine/ui/ui.h"
#undef assert
#include <assert.h>

typedef struct { GpuTexture textures[128]; } FfMedia;
enum { FF_PLACEMENTS_COUNT = 3 };
typedef struct { struct {u32 count;} model; i32 hp,max_hp,level; v3 pos; u32 serial; CString name; } FfPlayMob;
typedef struct {
  FfPlayMob *mobs;
  i32 target,hp,mp,fp,max_hp,max_mp,max_fp,level;
  i64 xp,next_xp;
  u32 count;
  b32 assist;
  f32 time;
} FfPlay;
static b32 accepted, locked;
static i32 actions, last;
static b32 ff_play_action(FfPlay *p,i32 slot) { ++actions; last=slot; return accepted; }
static b32 ff_play_targetable(const FfPlayMob *m) { return m->hp>0 && m->model.count; }
static b32 ff_play_movement_locked(const FfPlay *p) { return locked; }
#define log_info(...) ((void)0)
#include "play_hud.h"

int main(void) {
  FfPlayHud hud={0};
  FfPlayMob mob={.hp=2,.model.count=1,.serial=52};
  FfPlay p={.hp=1,.mobs=&mob,.count=1};
  InputSystem in={0};
  in.mouse_pos=(v2){149,82};
  assert(ff_play_hud_over(&in,1200,900,0));
  in.mouse_pos=(v2){500,350};
  assert(!ff_play_hud_over(&in,1200,900,0));
  for (int i=0; i<9; i++) {
    in.buttons[KEY_F1+i].pressed_this_frame=true;
    ff_play_hud_input(&hud,&p,&in,1200,900);
    in.buttons[KEY_F1+i].pressed_this_frame=false;
  }
  assert(actions==2 && last==1);
  in.mouse_pos=(v2){80,869};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  in.mouse_pos=(v2){419,869};
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(hud.count==1 && hud.queue[0]==1 && actions==2);
  in.buttons[MOUSE_LEFT].released_this_frame=false;
  in.buttons[KEY_C].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(!hud.running && hud.next==0 && hud.count==1 && actions==3 && hud.notice);
  accepted=true; locked=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(hud.running && hud.next==0 && actions==3);
  locked=false; in.buttons[KEY_C].pressed_this_frame=false;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(!hud.running && hud.count==1 && hud.next==1 && actions==4);
  in.buttons[MOUSE_RIGHT].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(hud.count==0);
  return 0;
}
