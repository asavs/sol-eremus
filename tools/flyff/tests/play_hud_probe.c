#include "engine/ui/ui.h"
#undef assert
#include <assert.h>
#include <string.h>

typedef struct { GpuTexture textures[128]; } FfMedia;
enum { FF_PLACEMENTS_COUNT = 3 };
typedef struct { struct {u32 count;} model; i32 hp,max_hp,level; v3 pos; u32 serial; CString name; } FfPlayMob;
typedef struct {
  FfPlayMob *mobs;
  i32 target,hp,mp,fp,max_hp,max_mp,max_fp,level,next_action,cmd,cmd_target,pending_slot,request_slot,queue_slot;
  i64 xp,next_xp;
  u32 count;
  b32 assist, remote, jumping, casting;
  f32 time;
  struct { b32 active; } swing;
} FfPlay;
static b32 accepted;
static i32 uses, last;
// ff_play_use's contract: false refuses; true makes the skill the command (the swing-in-progress reservation is the
// play_interact probe's to check)
static b32 ff_play_use(FfPlay *p,i32 slot) { ++uses; last=slot; if (accepted) p->cmd=slot; return accepted; }
static b32 ff_play_targetable(const FfPlayMob *m) { return m->hp>0 && m->model.count; }
// ff_play_learned's contract here: every skill shortcut is learned (the native tests check the rank gate)
static b32 ff_play_learned(const FfPlay *p,i32 slot) { (void)p; return slot>0; }
static i32 stops, room;
// the request queue: room requests fit before it is full
static b32 ask_stop(void *ctx) { (void)ctx; if (!room) return false; --room; ++stops; return true; }
// the job skill tree's shape: ff_hud_job_shortcut's melee skill holds spec slot 1
typedef struct { u32 id; const char *symbol; } FfJobSkill;
static const FfJobSkill ff_job_skills[] = {{1u, "SI_VAG_ONE_CLEANHIT"}, {44u, "SI_ASS_HEAL_HEALING"}};
static const struct { u32 id; } ff_skill_specs[] = {{1u}};
enum { FF_JOB_SKILL_COUNT = 2, FF_SKILL_SPEC_COUNT = 1 };
#undef log_info
#define log_info(...) ((void)0)
#include "play_hud.h"

static void revival(void) {
  InputSystem in={0};
  FfPlayMob mob={.hp=2,.model.count=1,.serial=52};
  FfPlay p={.hp=1,.mobs=&mob,.count=1,.next_action=-1,.cmd=-1,.pending_slot=-1,.request_slot=-1};
  // finding 6: the revival window opens from the server's HP alone and its Lodestar button, 12,12-152,32 in a 176-wide
  // window centred at y 70 (resdata.inc:10964-10974; WndField.cpp:12205-12208), asks once per click
  FfPlayHud dead={0};
  p.remote=true; p.hp=0;
  assert(ff_hud_revival_open(&p));
  in.mouse_pos=(v2){523,92};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  assert(ff_play_hud_input(&dead,&p,&in,1200,900));
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  in.mouse_pos=(v2){524,82};
  ff_play_hud_input(&dead,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].released_this_frame=false;
  assert(!dead.revive);
  for (i32 click=0; click<2; ++click) {
    in.mouse_pos=(v2){click ? 663 : 524, click ? 101 : 82};
    in.buttons[MOUSE_LEFT].pressed_this_frame=true;
    assert(ff_play_hud_input(&dead,&p,&in,1200,900) && !dead.revive && dead.revival_down);
    in.buttons[MOUSE_LEFT].pressed_this_frame=false;
    in.buttons[MOUSE_LEFT].released_this_frame=true;
    ff_play_hud_input(&dead,&p,&in,1200,900);
    in.buttons[MOUSE_LEFT].released_this_frame=false;
    assert(dead.revive && !dead.revival_down);
    // the runtime takes the click as FF_REQ_REVIVE; the window stays until the server's HP says otherwise
    dead.revive=false;
    ff_play_hud_input(&dead,&p,&in,1200,900);
    assert(!dead.revive && ff_hud_revival_open(&p));
  }
  // a press that leaves the button before release asks nothing
  in.mouse_pos=(v2){600,90};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  ff_play_hud_input(&dead,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  in.mouse_pos=(v2){600,150};
  ff_play_hud_input(&dead,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].released_this_frame=false;
  assert(!dead.revive);
  // the server revives the avatar: the window is gone and the same click asks nothing
  p.hp=46;
  assert(!ff_hud_revival_open(&p));
  in.mouse_pos=(v2){600,90};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  ff_play_hud_input(&dead,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  ff_play_hud_input(&dead,&p,&in,1200,900);
  assert(!dead.revive);
  // solo play has no server window: Enter revives locally
  p.remote=false; p.hp=0;
  assert(!ff_hud_revival_open(&p));
}

// a taskbar SHORTCUT_SKILL (UseSkillShortCut, WndManager.cpp:6808-6850): nothing while the Action Slot runs; a melee
// skill runs as its spec slot's shortcut; a buff or heal in network play waits for the cast request, its job skill + 1
static void job_shortcut(void) {
  FfPlayMob mob={.hp=2,.model.count=1,.serial=52};
  FfPlay p={.hp=1,.mobs=&mob,.count=1,.next_action=-1,.cmd=-1,.pending_slot=-1,.request_slot=-1,.remote=true};
  FfPlayHud hud={0};
  hud.running=true;
  ff_hud_job_shortcut(&hud,&p,1);
  ff_hud_job_shortcut(&hud,&p,2);
  assert(!uses && !hud.cast_job);
  hud.running=false, accepted=true;
  ff_hud_job_shortcut(&hud,&p,1);
  assert(uses==1 && last==1 && !hud.cast_job);
  ff_hud_job_shortcut(&hud,&p,2);
  assert(uses==1 && hud.cast_job==2);
  ff_hud_job_shortcut(&hud,&p,3);
  assert(hud.cast_job==2);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "revival")) {
    revival();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "job_shortcut")) {
    job_shortcut();
    return 0;
  }
  FfPlayHud hud={0};
  FfPlayMob mob={.hp=2,.model.count=1,.serial=52};
  FfPlay p={.hp=1,.mobs=&mob,.count=1,.next_action=-1,.cmd=-1,.pending_slot=-1,.request_slot=-1};
  InputSystem in={0};
  in.mouse_pos=(v2){149,82};
  assert(ff_play_hud_over(&in,1200,900,0));
  in.mouse_pos=(v2){500,350};
  assert(!ff_play_hud_over(&in,1200,900,0));
  // F1 approaches the target for the general attack; F2 offers Clean Hit, which this probe refuses
  for (int i=0; i<9; i++) ff_hud_skill_shortcut(&hud,&p,i);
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
  in.buttons[KEY_C].released_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].released_this_frame=false;
  assert(hud.running && hud.next==0 && uses==1);
  ff_play_hud_step(&hud,&p);
  assert(hud.running && p.next_action==1 && hud.sent);
  // the step's dispatch refused it: the slot stops
  p.next_action=-1;
  ff_play_hud_step(&hud,&p);
  assert(!hud.running && hud.notice_seq==2 && hud.notices[1].text);
  in.buttons[KEY_C].released_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].released_this_frame=false;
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
  p.swing.active=false;
  in.mouse_pos=(v2){80,869};
  in.buttons[MOUSE_LEFT].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].pressed_this_frame=false;
  in.buttons[MOUSE_LEFT].released_this_frame=true;
  in.mouse_pos=(v2){419,869};
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[MOUSE_LEFT].released_this_frame=false;
  // the edit is a draft until the server holds it: the bar drawn and launched is still the empty one
  assert(hud.count==0 && hud.draft_count==1 && hud.draft[0]==1 && hud.bar_dirty && hud.drafting);
  in.buttons[KEY_C].released_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].released_this_frame=false;
  assert(!hud.launch && !hud.intent && hud.notice_seq==2);
  // accepted and shown as [Clean Hit]; then Brandish's slot appended: C waits until the server shows the new bar,
  // so it never runs [Clean Hit, Brandish] while [Clean Hit] is drawn
  hud.queue[0]=1, hud.count=1, hud.bar_dirty=hud.drafting=false;
  ff_hud_place(&hud,&p,2);
  assert(hud.count==1 && hud.draft_count==2 && hud.drafting);
  in.buttons[KEY_C].released_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].released_this_frame=false;
  assert(!hud.launch && !hud.intent && hud.notice_seq==2);
  // the server refused the edit: the bar drawn, [Clean Hit], is the one C runs
  hud.bar_dirty=hud.drafting=false;
  // C held does nothing; it runs as it comes up
  in.buttons[KEY_C].pressed_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].pressed_this_frame=false;
  assert(!hud.launch && !hud.intent);
  // an attack in progress refuses it without a word
  p.swing.active=true;
  in.buttons[KEY_C].released_this_frame=true;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  assert(!hud.launch && !hud.intent && hud.notice_seq==2);
  p.swing.active=false;
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].released_this_frame=false;
  assert(hud.launch && hud.intent && !hud.running && uses==1);
  ff_play_hud_step(&hud,&p);
  assert(p.next_action<0 && !hud.sent);
  // the start is in flight: a second C, a shortcut and an edit are all refused
  hud.launch=false;
  in.buttons[KEY_C].released_this_frame=true;
  ff_hud_skill_shortcut(&hud,&p,0);
  ff_play_hud_input(&hud,&p,&in,1200,900);
  in.buttons[KEY_C].released_this_frame=false;
  assert(!hud.launch && !hud.approach);
  ff_hud_place(&hud,&p,1);
  assert(!hud.bar_dirty && !hud.drafting);
  // a click before the server shows the bar running still stops it
  ff_play_hud_interrupt(&hud);
  assert(hud.stop && !hud.running);
  // idle again, the skill tree's double-click places a skill after the last one
  hud.stop=hud.intent=false;
  ff_hud_place(&hud,&p,2);
  assert(hud.count==1 && hud.draft_count==2 && hud.draft[1]==2 && hud.bar_dirty);
  // F4 and F5 are not retail shortcuts for Brandish and Over Cutter
  p.assist=false;
  assert(!ff_hud_bound(&hud,&p,3) && !ff_hud_bound(&hud,&p,4));
  // network play over a delayed snapshot: C, then a click before any snapshot shows the bar running. The approach
  // was never sent, so the start is dropped and nothing is asked
  hud=(FfPlayHud){.queue={1},.count=1};
  p.cmd=p.cmd_target=p.request_slot=-1, p.queue_slot=0, room=8, stops=0;
  hud.launch=hud.intent=true;
  hud.launch=false, p.queue_slot=1, p.cmd=1, p.cmd_target=0;
  ff_hud_remote_intent(&hud,&p,false,false,ask_stop,NULL);
  assert(hud.intent && p.queue_slot==1);
  ff_play_hud_interrupt(&hud);
  ff_hud_remote_intent(&hud,&p,false,false,ask_stop,NULL);
  assert(!hud.stop && !hud.intent && !p.queue_slot && p.cmd<0 && p.cmd_target<0 && !stops);
  // its request sent and unanswered, a click with the request queue full: the stop waits for room, then goes
  hud.intent=true, p.queue_slot=0, room=0;
  ff_hud_remote_intent(&hud,&p,false,true,ask_stop,NULL);
  assert(hud.intent);
  ff_play_hud_interrupt(&hud);
  ff_hud_remote_intent(&hud,&p,false,true,ask_stop,NULL);
  assert(hud.stop && !stops);
  room=1;
  ff_hud_remote_intent(&hud,&p,false,true,ask_stop,NULL);
  assert(!hud.stop && !hud.intent && hud.halting && stops==1);
  ff_hud_remote_intent(&hud,&p,false,false,ask_stop,NULL);
  assert(!hud.halting && !hud.running && stops==1);
  // the approach given up by a move: its queue tag goes, and a standalone Clean Hit is not a queue start
  hud.intent=true, p.queue_slot=1, p.cmd=1;
  p.cmd=-1;
  ff_hud_remote_intent(&hud,&p,false,false,ask_stop,NULL);
  assert(!p.queue_slot && !hud.intent);
  accepted=true;
  ff_hud_use(&hud,&p,1);
  ff_hud_remote_intent(&hud,&p,false,false,ask_stop,NULL);
  assert(p.cmd==1 && !p.queue_slot);
  // a running bar shown by the server is stopped through the queue too
  ff_play_hud_interrupt(&hud);
  assert(!hud.stop);
  ff_hud_remote_intent(&hud,&p,true,false,ask_stop,NULL);
  ff_play_hud_interrupt(&hud);
  room=1;
  ff_hud_remote_intent(&hud,&p,true,false,ask_stop,NULL);
  assert(stops==2 && hud.halting);
  return 0;
}
