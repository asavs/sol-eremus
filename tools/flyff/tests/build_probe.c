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
static u32 starts, releases;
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
static f32 ff_equipment_ground_radius(u32 item) { return .3f; }
static b32 ff_equipment_ground_spawn(EcsWorld *w,AssetSystem *a,u32 item,Transform tr,FfModelInstance *m) {
  m->count=1;
  return true;
}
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
#define log_info(...) ((void)0)
#define log_warn(...) ((void)0)
#include "stats.h"
#include "skills.h"
#include "buffs.h"

int main(void) {
  FfPlay p;
  AssetSystem assets={0};
  ff_play_init(&p,&assets);
  p.level=6;
  p.strength=p.stamina=p.dexterity=p.intelligence=15;
  p.stat_points=10;
  ff_play_pools(&p,true);
  assert(p.max_hp==236 && p.max_mp==66 && p.max_fp==35);

  // S602: five points each to STR and STA through the character window, then APP_STATE_CONFIRM
  FfStatStage c={0};
  for (int i=0;i<5;i++) assert(ff_stats_plus(&c,&p,FF_STAT_STR) && ff_stats_plus(&c,&p,FF_STAT_STA));
  assert(!ff_stats_plus(&c,&p,FF_STAT_DEX) && !ff_stats_minus(&c,FF_STAT_INT));
  assert(ff_stats_minus(&c,FF_STAT_STA) && ff_stats_plus(&c,&p,FF_STAT_STA));
  assert(ff_stats_apply(&c) && !ff_stats_plus(&c,&p,FF_STAT_STR));
  assert(!ff_stats_confirm(&c,&p,false) && p.stat_points==10 && c.count[FF_STAT_STR]==5);
  assert(ff_stats_apply(&c) && ff_stats_confirm(&c,&p,true) && !ff_stats_staged(&c));
  assert(p.strength==20 && p.stamina==20 && p.stat_points==0 && p.max_hp==286 && p.max_fp==45 && p.hp==236);
  assert(!ff_stats_modify(&p,1,0,0,0) && !ff_stats_modify(&p,-1,1,0,0) && !ff_stats_apply(&c));

  // S558: eight points into Clean Hit at level 5, refused below dwReqDisLV 3
  FfSkills sk={0};
  p.level=2;
  p.skill_points=8;
  ff_skills_open(&sk,&p);
  assert(!ff_skills_select(&sk,&p,0) && !ff_skills_plus(&sk,&p));
  p.level=5;
  assert(ff_skills_select(&sk,&p,0) && !ff_skills_check(&sk,&p,1));
  for (int i=0;i<8;i++) assert(ff_skills_plus(&sk,&p));
  assert(!ff_skills_plus(&sk,&p) && sk.points==0 && ff_skills_check(&sk,&p,1));
  assert(ff_skills_minus(&sk,&p) && sk.points==1 && ff_skills_plus(&sk,&p));
  assert(!p.clean_hit && ff_skills_finish(&sk,&p,true) && sk.warning && sk.close_tree);
  assert(!ff_skills_confirm(&sk,&p,false) && !sk.warning && !sk.close_tree && sk.points==0);
  assert(ff_skills_finish(&sk,&p,false) && sk.warning && !sk.close_tree);
  assert(ff_skills_confirm(&sk,&p,true) && sk.level[0]==8 && p.skill_points==0 && p.clean_hit && !sk.warning);
  // S602: two more at level 6 reach ExpertMax 10
  p.level=6;
  p.skill_points=2;
  ff_skills_open(&sk,&p);
  assert(!ff_skills_minus(&sk,&p) && ff_skills_select(&sk,&p,0));
  assert(!ff_skills_minus(&sk,&p) && ff_skills_plus(&sk,&p) && ff_skills_plus(&sk,&p) && !ff_skills_plus(&sk,&p));
  assert(ff_skills_finish(&sk,&p,false) && ff_skills_confirm(&sk,&p,true) && sk.level[0]==10 && p.skill_points==0);
  // lowering a prerequisite refunds what depends on it
  FfSkills t={0};
  p.level=10;
  p.skill_points=6;
  ff_skills_open(&t,&p);
  assert(ff_skills_select(&t,&p,0) && ff_skills_plus(&t,&p) && ff_skills_plus(&t,&p) && ff_skills_plus(&t,&p));
  assert(ff_skills_select(&t,&p,1) && ff_skills_plus(&t,&p) && ff_skills_plus(&t,&p) && t.points==1);
  assert(ff_skills_select(&t,&p,0) && ff_skills_minus(&t,&p) && t.staged[1]==0 && t.points==4);
  ff_skills_reset(&t,&p);
  assert(t.points==6 && !t.focus && !ff_skills_finish(&t,&p,true));
  i32 lower[FF_JOB_SKILL_COUNT]={9,0,0}, over[FF_JOB_SKILL_COUNT]={10,11,0};
  assert(!ff_skills_use_points(&sk,&p,lower) && !ff_skills_use_points(&sk,&p,over) && p.skill_points==6);
  p.level=6;
  p.skill_points=0;

  // S390: the Buff Pang's nine buffs, 3600000 ms each; HEAPUP STA+14, PATIENCE HP+80, MENTALSIGN INT+7
  FfPlayBuffs bs={0};
  assert(ff_buffs_npc(&bs,&p,"MaFl_Helper_ver12",(v3){0,0,40},(v3){0,0,0})==0 && bs.count==0);
  assert(ff_buffs_npc(&bs,&p,"MaFl_Helper_ver12",(v3){3,0,0},(v3){0,0,0})==9 && bs.count==9);
  assert(p.max_hp==507 && p.max_mp==85 && p.max_fp==75 && p.stamina==20 && p.hp==236);
  // buffed stats feed combat through GetStr..GetInt while the base stays put
  assert(p.strength==20 && ff_play_stat(&p,FF_STAT_STR)==27 && ff_play_stat(&p,FF_STAT_DEX)==22);
  assert(ff_play_stat(&p,FF_STAT_STA)==34 && ff_play_stat(&p,FF_STAT_INT)==22);
  // MaFl_Helper's event buffs are skipped while the matching Assist buffs are up
  assert(ff_buffs_npc(&bs,&p,"MaFl_Helper",(v3){3,0,0},(v3){0,0,0})==0 && bs.count==9);
  FfPlay q=p;
  FfPlayBuffs ev={0};
  q.adj_str=q.adj_sta=q.adj_dex=q.adj_int=q.adj_hp_max=q.adj_mp_max=q.adj_fp_max=0;
  assert(ff_buffs_npc(&ev,&q,"MaFl_Helper",(v3){3,0,0},(v3){0,0,0})==2 && ev.count==2 && q.adj_sta==10);
  assert(ff_buffs_npc(&ev,&q,"MaFl_Helper_ver12",(v3){3,0,0},(v3){0,0,0})==9 && ev.count==11 && q.adj_sta==24);
  FfPlayBuffs late={0};
  q.level=31;
  assert(ff_buffs_npc(&late,&q,"MaFl_Helper",(v3){3,0,0},(v3){0,0,0})==0 && ff_buffs_npc(&late,&q,"MaFl_Helper_ver12",(v3){3,0,0},(v3){0,0,0})==9);
  ff_buffs_tick(&bs,&p,1.0f);
  assert(ff_buff_remain(&bs,&bs.items[0])==3599000 && bs.count==9);
  assert(ff_buffs_npc(&bs,&p,"MaFl_Helper_ver12",(v3){3,0,0},(v3){0,0,0})==9 && bs.count==9);
  assert(ff_buff_remain(&bs,&bs.items[0])==3600000 && p.max_hp==507);
  FfPlayBuffs old={0};
  p.level=61;
  assert(ff_buffs_npc(&old,&p,"MaFl_Helper_ver12",(v3){3,0,0},(v3){0,0,0})==0);
  p.level=6;
  ff_buffs_tick(&bs,&p,3599.5f);
  assert(bs.count==9 && ff_buff_remain(&bs,&bs.items[0])==500);
  ff_buffs_tick(&bs,&p,0.5f);
  assert(bs.count==0 && p.max_hp==286 && p.max_mp==66 && p.max_fp==45 && !p.adj_sta && !p.adj_hp_max);
  return 0;
}
