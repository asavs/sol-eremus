#include <stdlib.h>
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

static void cue(void *ctx,u32 id,i32 kind,CString token,u32 attacker) {
  if (kind==FF_CUE_HIT && attacker==ff_player_spec.id) ++hit_cues;
}

int main(void) {
  FfPlay p;
  AssetSystem assets={0};
  ff_play_init(&p,&assets);
  assert(p.level==1 && p.max_hp==230 && p.next_xp==32);
  ff_play_gain(&p,73);
  assert(p.level==3 && p.xp==8 && p.skill_points==4 && p.stat_points==6);
  assert(!ff_play_allocate(&p,4) && ff_play_allocate(&p,1) && p.stamina==16 && p.stat_points==5);
  assert(ff_combat_final(200,8)==141 && ff_combat_final(200,25)==19);
  ff_play_population(&p);
  FfPlayMob *m=p.mobs;
  for (u32 i=0;i<p.count;i++) {
    assert(!m[i].aggressive && m[i].pos.x>=20 && m[i].pos.x<40 && m[i].pos.z>-50 && m[i].pos.z<=-40);
    ff_play_display(&p,m+i,NULL,&assets);
  }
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
  m->pos=m->home=(v3){0,0,0};
  m->damage_anchor=(v3){-120,200,0};
  m->motion=NULL;
  ff_play_brain(&p,m,0);
  assert(m->state==FF_MOB_CHASE);
  m->pos=(v3){.02f,0,0};
  m->home=(v3){35,0,0};
  ff_play_brain(&p,m,.1f);
  assert(m->state==FF_MOB_RETURN && m->pos.x>.02f);
  p.time+=20;
  ff_play_brain(&p,m,.1f);
  assert(m->state==FF_MOB_IDLE && m->hp==m->max_hp && m->pos.x==35);
  // the cooked speed is fSpeed already halved for AII_MONSTER; one 16 ms step of roam, chase and return moves it
  // times the AI's speed factor 1, 2 and 2.66 (AIMonster.cpp:156-164, 286-297, 2344-2350; MoverParam.cpp:3262-3264)
  {
    f32 base=m->spec->speed;
    assert(base==.05f);
    m->aggressive=false;
    m->state=FF_MOB_IDLE;
    m->pause_until=p.time;
    m->pos=m->home=(v3){0,0,0};
    m->destination=(v3){10,0,0};
    p.position=(v3){500,0,500};
    ff_play_brain(&p,m,FF_STEP_SECONDS);
    f32 roam=m->pos.x;
    m->state=FF_MOB_CHASE;
    m->pos=m->home=m->damage_anchor=(v3){0,0,0};
    p.position=(v3){50,0,0};
    ff_play_brain(&p,m,FF_STEP_SECONDS);
    f32 chase=m->pos.x;
    m->state=FF_MOB_RETURN;
    m->return_start=p.time;
    m->pos=(v3){0,0,0};
    m->home=(v3){30,0,0};
    ff_play_brain(&p,m,FF_STEP_SECONDS);
    f32 back=m->pos.x;
    assert(m_absf(roam-base)<1e-6f && m_absf(chase-2*base)<1e-6f && m_absf(back-2.66f*base)<1e-6f);
  }
  ff_play_destroy(&p,NULL,&assets);
  ff_play_init(&p,&assets);
  ff_play_preset(&p,true);
  assert(p.level==28 && p.assist);
  p.on_cue=cue;
  ff_play_tick(&p,NULL,&assets,(v3){0},0);
  m=p.mobs;
  for (u32 i=0;i<p.count;i++) {
    m[i].pos=m[i].home=m[i].destination=(v3){1,0,0};
    m[i].hp=1;
    m[i].pause_until=100;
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
  assert(m[0].hp==100 && m[0].serial==2 && p.kills==34 && releases>=70);
  p.hp=0;
  ff_play_revive(&p);
  assert(p.hp==p.max_hp/5 && p.mp==p.max_mp/5 && p.position.x==ff_play_revival.x);
  ff_play_destroy(&p,NULL,&assets);
  assert(starts==releases);
  return 0;
}
