#include <stdlib.h>
#include <string.h>
#include "lib/hzmath.h"
#include <assert.h>

typedef struct { u32 count; } FfModelInstance;
#define FF_MOTION_MARK
typedef struct FfMotionMark { i32 key; f32 frame; } FfMotionMark;
typedef struct {
  f32 duration, hit_time, rate;
  i32 frames;
  const FfMotionMark *marks;
  u32 mark_count;
} FfMotionDef;
typedef int EcsWorld;
typedef struct { Allocator allocator; } AssetSystem;
static const unsigned ff_player_type = 37;
static u32 starts, releases, hit_cues;
static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *a, u32 type, u32 id, i32 variant,
                                  Transform tr, FfModelInstance *model) {
  assert(type == ff_player_type && id == 71 && variant == -1);
  ++starts;
  model->count=1;
  return true;
}
static void ff_model_release(EcsWorld *w, AssetSystem *a,FfModelInstance *m) {
  releases+=m->count;
  m->count=0;
}
static i32 ff_model_play(EcsWorld *w,AssetSystem *a,FfModelInstance *m,CString token,b32 loop,b32 restart) {
  return m->count && token;
}
static void ff_model_set_transform(EcsWorld *w,FfModelInstance *m,Transform tr) {}
static f32 ff_equipment_gold_radius(i32 amount) { return .2f; }
static f32 ff_equipment_ground_radius(u32 item) { return .2f; }
static b32 ff_equipment_ground_spawn(EcsWorld *w,AssetSystem *a,u32 item,Transform tr,FfModelInstance *m) { return false; }
static b32 ff_equipment_gold_spawn(EcsWorld *w,AssetSystem *a,u32 amount,Transform tr,FfModelInstance *m) {
  ++starts;
  m->count=1;
  return true;
}
static const FfMotionDef *ff_model_motion_def(u32 type,u32 id,CString token) {
  static const FfMotionMark marks[] = {{9, 9}};
  static const FfMotionDef clip = {.duration = .7f, .hit_time = .3f, .rate = .5f, .frames = 22, .marks = marks,
                                   .mark_count = 1};
  return token ? &clip : NULL;
}
static b32 flyff_world_height(f32 x,f32 z,f32 *h) { *h=0; return true; }
static b32 flyff_ground_step(v3 *p,v3 d,f32 n) {
  f32 len = v3_length(v3_sub(d,*p));
  if (!len || n<=0) return false;
  *p = v3_add(*p,v3_scale(v3_sub(d,*p),m_minf(1,n/len)));
  return true;
}
#undef ALLOC_ARRAY
#undef ALLOC_FREE
#define ALLOC_ARRAY(a,t,n) ((t*)calloc(n,sizeof(t)))
#define ALLOC_FREE(a,p) free(p)
#include "play_sim.h"

// every slot alive at full HP, as the server's first snapshot shows them
static void spawn_all(FfPlay *p) {
  for (u32 i=0;i<p->count;i++) p->mobs[i].state=FF_MOB_IDLE, p->mobs[i].hp=p->mobs[i].max_hp, p->mobs[i].serial=1;
}

static u32 die_cues, posed;
static f32 posed_at;
static void cue(void *ctx,u32 id,i32 kind,CString token,u32 attacker) {
  if (kind==FF_CUE_HIT && attacker==ff_player_spec.id) ++hit_cues;
  if (kind==FF_CUE_DIE) ++die_cues;
}
static void pose_at(EcsWorld *w,FfModelInstance *m,f32 seconds) { ++posed, posed_at=seconds; }

// the server's ghost for a slot: alive with HP, or one of its two corpse phases
static FfPlayMobSaid said(u32 serial,i32 phase,i32 hp,u32 strikes,const i32 *damage) {
  return (FfPlayMobSaid){.pos={1,0,0},.phase=phase,.hp=hp,.max_hp=100,.serial=serial,.strike_seq=strikes,
                         .strike_ring=4,.strike_damage=damage};
}

// remote corpses follow the server's phases: the kill watched live, a corpse and a disappearing one first seen, and a slot
// that empties only when its ghost does (ActionMoverMsg.cpp:964-974, ActionMoverState.cpp:531-579)
static void mirror(void) {
  static const i32 damage[4]={40,60,0,0};
  FfPlay p;
  AssetSystem assets={0};
  ff_play_init(&p,&assets);
  p.remote=true, p.on_cue=cue, p.pose_at=pose_at;
  FfPlayMob *m=p.mobs;
  // a watched kill: the strike that lands plays DMG1, the killing one plays MTI_DIE1 from its first frame with the cue
  FfPlayMobSaid d=said(5,FF_MOB_IDLE,100,0,damage);
  ff_play_mob_said(&p,m,&d);
  assert(m->state==FF_MOB_IDLE && m->serial==5 && !m->motion);
  p.target=0;
  d=said(5,FF_MOB_CHASE,60,1,damage);
  ff_play_mob_said(&p,m,&d);
  assert(m->state==FF_MOB_CHASE && m->hp==60 && hit_cues==1 && !strcmp(m->motion,"MTI_DMG1"));
  ff_play_tick(&p,NULL,&assets,(v3){0},.05f);
  d=said(5,FF_MOB_CORPSE,0,2,damage);
  ff_play_mob_said(&p,m,&d);
  assert(m->state==FF_MOB_CORPSE && !strcmp(m->motion,"MTI_DIE1") && die_cues==1 && hit_cues==2 && p.target==-1);
  assert(m->motion_at==p.time && m->restart);
  posed=0;
  ff_play_tick(&p,NULL,&assets,(v3){0},.05f);
  assert(m->model.count && posed==1 && posed_at<.1f && !m->restart);
  // the clip ends locally long before the server's 180 dead steps: the corpse stays, lying at the last frame
  for (i32 i=0;i<50;i++) {
    ff_play_tick(&p,NULL,&assets,(v3){0},.1f);
    ff_play_mob_said(&p,m,&d);
  }
  assert(m->state==FF_MOB_CORPSE && m->model.count && !strcmp(m->motion,"MTI_DIE1") && die_cues==1);
  // OBJSTA_DISAPPEAR: still drawn as the corpse, no second death
  d.phase=FF_MOB_DISAPPEAR;
  for (i32 i=0;i<20;i++) {
    ff_play_mob_said(&p,m,&d);
    ff_play_tick(&p,NULL,&assets,(v3){0},.1f);
  }
  assert(m->state==FF_MOB_DISAPPEAR && m->model.count && !strcmp(m->motion,"MTI_DIE1") && die_cues==1);
  // the ghost goes EMPTY: only now the slot clears and the model goes
  u32 released=releases;
  ff_play_mob_lost(m);
  ff_play_tick(&p,NULL,&assets,(v3){0},.1f);
  assert(m->state==FF_MOB_EMPTY && !m->model.count && releases==released+1);
  // an observer joining mid-corpse sees it lying at MTI_DIE1's last frame, never standing, and no death cue
  FfPlayMob *late=p.mobs+1;
  d=said(9,FF_MOB_CORPSE,0,7,damage);
  ff_play_mob_said(&p,late,&d);
  assert(late->state==FF_MOB_CORPSE && !strcmp(late->motion,"MTI_DIE1") && !late->moving && die_cues==1);
  posed=0;
  ff_play_tick(&p,NULL,&assets,(v3){0},.016f);
  assert(late->model.count && posed==1 && fabsf(posed_at-.7f)<1e-5f);
  for (i32 i=0;i<40;i++) ff_play_tick(&p,NULL,&assets,(v3){0},.1f);
  assert(late->state==FF_MOB_CORPSE && late->model.count && posed==1);
  // a corpse whose model comes back into range lies down at the last frame again rather than dying a second time
  ff_play_tick(&p,NULL,&assets,(v3){1000,0,0},.016f);
  assert(!late->model.count);
  ff_play_tick(&p,NULL,&assets,(v3){0},.016f);
  assert(late->model.count && posed==2 && fabsf(posed_at-.7f)<1e-5f);
  // the corpse leaves relevance: cleared, not kept as a ghost marked dead
  ff_play_mob_lost(late);
  assert(late->state==FF_MOB_EMPTY);
  // joining during OBJSTA_DISAPPEAR: the same lying corpse
  FfPlayMob *fading=p.mobs+2;
  d=said(4,FF_MOB_DISAPPEAR,0,0,damage);
  ff_play_mob_said(&p,fading,&d);
  assert(fading->state==FF_MOB_DISAPPEAR && !strcmp(fading->motion,"MTI_DIE1") && die_cues==1);
  // the server reuses the slot for a new spawn: it stands, alive
  d=said(10,FF_MOB_IDLE,100,0,damage);
  ff_play_mob_said(&p,fading,&d);
  assert(fading->state==FF_MOB_IDLE && !fading->motion && fading->hp==100);
  ff_play_destroy(&p,NULL,&assets);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "mirror")) {
    mirror();
    return 0;
  }
  FfPlay p;
  AssetSystem assets={0};
  ff_play_init(&p,&assets);
  assert(p.level==1 && p.max_hp==230 && p.next_xp==32);
  ff_play_gain(&p,73);
  assert(p.level==3 && p.xp==8 && p.skill_points==4 && p.stat_points==6);
  assert(!ff_play_allocate(&p,4) && ff_play_allocate(&p,1) && p.stamina==16 && p.stat_points==5);
  assert(ff_combat_final(200,8)==141 && ff_combat_final(200,25)==19);
  spawn_all(&p);
  FfPlayMob *m=p.mobs;
  for (u32 i=0;i<p.count;i++) ff_play_display(&p,m+i,NULL,&assets);
  assert(starts==36);
  p.position=m->pos;
  p.target=0;
  assert(!ff_play_attack(&p,2,p.target));
  p.fp=0;
  assert(!ff_play_attack(&p,1,p.target) && p.skill_points==4);
  p.fp=p.max_fp;
  assert(!ff_play_attack(&p,1,p.target) && p.skill_points==4);
  p.clean_hit=true;
  assert(ff_play_attack(&p,1,p.target) && p.skill_points==4);
  assert(!ff_play_attack(&p,1,p.target) && m->hp==100 && ff_play_movement_locked(&p));
  i32 ticks=0;
  while (p.swing.fired<0) ff_play_swing(&p), ++ticks;
  assert(ticks==19 && m->hp<100 && m->state==FF_MOB_CHASE);
  ff_play_destroy(&p,NULL,&assets);
  ff_play_init(&p,&assets);
  ff_play_preset(&p,true);
  assert(p.level==28 && p.assist);
  p.on_cue=cue;
  ff_play_tick(&p,NULL,&assets,(v3){0},0);
  spawn_all(&p);
  m=p.mobs;
  for (u32 i=0;i<p.count;i++) {
    m[i].pos=(v3){1,0,0};
    m[i].hp=1;
  }
  m[34].pos.y=4.81f;
  m[35].pos.x=5.8f;
  p.position=(v3){0};
  p.target=0;
  i32 fp=p.fp;
  assert(ff_play_attack(&p,2,p.target) && p.fp==fp-8 && p.kills==0 && hit_cues==0);
  // the 0.3 s marker is motion frame 9: 18 advances of 0.5 cross it and the 19th client frame strikes
  for (i32 i=0;i<18;i++) ff_play_tick(&p,NULL,&assets,p.position,.016f);
  assert(!p.kills);
  ff_play_tick(&p,NULL,&assets,p.position,.016f);
  assert(p.kills==34 && hit_cues==34 && p.fp==fp-8 && p.target==-1 && p.swing.active);
  while (p.swing.active) ff_play_tick(&p,NULL,&assets,p.position,.016f);
  p.seed=7;
  assert(ff_play_place_coin(&p,77,0,5,m->pos,p.time+180));
  ff_play_coins(&p,NULL,&assets);
  const FfPlayCoin *c=p.coins;
  assert(c && c->amount==5 && c->serial==77);
  p.position=(v3){1000,0,0};
  assert(!ff_play_pickup(&p));
  p.position=c->pos;
  assert(ff_play_pickup(&p) && p.picked_count==1 && p.picked[0]==77 && !c->amount);
  for (i32 i=0;i<200;i++) ff_play_tick(&p,NULL,&assets,p.position,.1f);
  // the client spawns nothing: the dead stay gone until the server sends them again
  assert(m[0].state==FF_MOB_EMPTY && m[35].state==FF_MOB_IDLE && p.kills==34 && releases>=34);
  p.hp=0;
  ff_play_revive(&p);
  assert(p.hp==p.max_hp/5 && p.mp==p.max_mp/5 && p.position.x==ff_play_revival.x);
  ff_play_destroy(&p,NULL,&assets);
  assert(starts==releases);
  return 0;
}
