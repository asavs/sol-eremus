#include <stdlib.h>
#include <string.h>
#include "lib/hzmath.h"
#include <assert.h>

typedef struct { u32 entity; } FfDrawRef;
typedef struct { u32 count; FfDrawRef *draws; const aabb *pick_box; } FfModelInstance;
#define FF_MOTION_MARK
typedef struct FfMotionMark { i32 key; f32 frame; } FfMotionMark;
typedef struct {
  f32 duration, hit_time, rate;
  i32 frames;
  const FfMotionMark *marks;
  u32 mark_count;
} FfMotionDef;
typedef int EcsWorld;
typedef u32 EcsEntity;
typedef int RendererState;
typedef struct { Allocator allocator; } AssetSystem;
static const unsigned ff_player_type = 37;
typedef struct { u32 instance; } EcsModelInstance;
typedef EcsModelInstance EcsSubMeshInstance;
typedef struct { b32 visible; } EcsVisibility;
static EcsModelInstance probe_components[64];
static void *probe_component(EcsWorld *w, u32 entity) { return &probe_components[entity]; }
#define ecs_component_get(world, entity, T) ((const T*)probe_component((world), (entity)))
static void ff_model_release(EcsWorld *w, AssetSystem *a, FfModelInstance *m) { m->count = 0; }
static b32 ff_model_spawn_binding(EcsWorld *w, AssetSystem *a, u32 type, u32 id, i32 variant,
                                  Transform tr, FfModelInstance *m) {
  assert(type == ff_player_type && id == 71 && variant == -1);
  m->count = 1;
  return true;
}
static i32 ff_model_play(EcsWorld *w, AssetSystem *a, FfModelInstance *m, CString token, b32 loop, b32 restart) {
  return m->count && token;
}
static void ff_model_set_transform(EcsWorld *w, FfModelInstance *m, Transform tr) {}
static void bind(FfModelInstance *model, v3 at, f32 half);
static b32 probe_mesh_missing;
static Transform probe_drop_transform;
static f32 ff_equipment_gold_radius(i32 amount) { return .2f; }
static f32 ff_equipment_ground_radius(u32 item) { return .3f; }
static b32 ff_equipment_ground_spawn(EcsWorld *w, AssetSystem *a, u32 item, Transform tr, FfModelInstance *m) {
  probe_drop_transform = tr;
  if (probe_mesh_missing) return false;
  bind(m, tr.position, ff_equipment_ground_radius(item));
  return true;
}
static b32 ff_equipment_gold_spawn(EcsWorld *w, AssetSystem *a, u32 amount, Transform tr, FfModelInstance *m) {
  probe_drop_transform = tr;
  if (probe_mesh_missing) return false;
  bind(m, tr.position, ff_equipment_gold_radius(amount));
  return true;
}
static const FfMotionDef *ff_model_motion_def(u32 type, u32 id, CString token) {
  static const FfMotionMark marks[] = {{9, 9}};
  static const FfMotionDef clip = {.duration = .7f, .hit_time = .3f, .rate = .5f, .frames = 22, .marks = marks,
                                   .mark_count = 1};
  return token ? &clip : NULL;
}
static enum { FLAT, UNAVAILABLE, SLOPE } probe_terrain;
static b32 flyff_world_height(f32 x, f32 z, f32 *h) {
  if (probe_terrain == UNAVAILABLE) return false;
  *h = probe_terrain == SLOPE ? x * .5f + z : 0;
  return true;
}
static b32 flyff_ground_step(v3 *p, v3 d, f32 n) {
  f32 len = v3_length(v3_sub(d, *p));
  if (!len || n <= 0) return false;
  *p = v3_add(*p, v3_scale(v3_sub(d, *p), m_minf(1, n/len)));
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

typedef struct {
  b32 visible, culled;
  aabb world_bounds;
  Transform transform;
} RendererModelInstance;
typedef struct { u8 view_mask; Transform transform; aabb world_bounds; } RendererSubMeshInstance;
static RendererSubMeshInstance *renderer_submesh_instance(RendererState *r, int handle) { return NULL; }
static u8 renderer_main_view_mask(RendererState *r) { return 1; }
static RendererModelInstance probe_instances[64];
static RendererModelInstance *renderer_model_instance(RendererState *r, int handle) { return &probe_instances[handle]; }
static b32 renderer_model_instance_culled(const RendererModelInstance *mi) { return mi->culled; }
#include "play_interact.h"

static FfDrawRef probe_draws[64];
static aabb probe_boxes[64];
static u32 probe_entities = 1;

// lets the swing run out its client frames without its blow, then moves the clock on
static void finish(FfPlay *p, f32 later) {
  p->pending_slot = -1;
  while (p->swing.active) ff_play_swing(p);
  p->time += later;
}

static void bind(FfModelInstance *model, v3 at, f32 half) {
  u32 entity = probe_entities++;
  probe_draws[entity] = (FfDrawRef){entity};
  probe_components[entity] = (EcsModelInstance){entity};
  probe_instances[entity] = (RendererModelInstance){
      .visible = true,
      .transform = {.position=at,.rotation=quat_identity(),.scale=V3_ONE},
      .world_bounds = {(v3){at.x-half, at.y-half, at.z-half}, (v3){at.x+half, at.y+half, at.z+half}}};
  model->count = 1;
  model->draws = &probe_draws[entity];
  probe_boxes[entity] = (aabb){(v3){-half,-half,-half},(v3){half,half,half}};
  model->pick_box = &probe_boxes[entity];
}

static v3 sched_slide(void *c, v3 knee, v3 probe) { return probe; }
static b32 sched_height(void *c, f32 x, f32 z, f32 *y) { *y = 0; return true; }
static u32 sched_attribute(void *c, f32 x, f32 z) { return FF_ATTR_NONE; }
static b32 sched_land_slide(void *c, f32 x, f32 z, v3 *out) { return false; }

typedef struct { b32 swinging; f32 frame; i32 move, mob_hp, seq; v3 pos; } Step;
typedef struct { f32 at, seek; b32 loop; CString token; } Sample;
enum { SCHED_STEPS = 100, SCHED_SAMPLES = 128 };
// the W press lands at 0.83 s, on none of the 16, 80 and 160 ms render boundaries
#define SCHED_PRESS .83f

static void arena(FfPlay *p, AssetSystem *assets, FfMotion *m, FfMotionWorld *w, FfInteraction *in) {
  ff_play_init(p, assets);
  spawn_all(p);
  for (u32 i=0;i<p->count;i++) p->mobs[i].pos =(v3){400,0,400};
  FfPlayMob *mob = p->mobs+1;
  mob->pos = (v3){0, 0, -5};
  mob->hp = 1000000;
  bind(&mob->model, mob->pos, .8f);
  *m = ff_motion_start((v3){0, 0, -3.5f}, M_PI);
  *w = (FfMotionWorld){.slide = sched_slide, .height = sched_height, .attribute = sched_attribute,
                       .land_slide = sched_land_slide};
  *in = (FfInteraction){0};
  p->position = m->pos;
  p->target = 1;
  ff_interact_click(in, p, (FfPick){.mob = p->target});
  assert(in->mode == FF_INTERACT_AUTO);
}

// the host loop at one render rate: input is read at each draw, then the world runs in whole 16 ms steps and the
// draw samples the avatar's animation layer; auto-attack on a mob in reach until W, which cancels it as the host does
static u32 schedule(f32 frame_dt, Step *trace, Sample *samples, u32 *nsamples, u32 *pressed) {
  AssetSystem assets = {0};
  FfPlay p;
  FfMotion m;
  FfMotionWorld w;
  FfInteraction in;
  arena(&p, &assets, &m, &w, &in);
  f32 clock = 0;
  u32 steps = 0, draw = 0;
  *nsamples = 0;
  *pressed = SCHED_STEPS;
  while (steps < SCHED_STEPS) {
    f32 at = (f32)++draw * frame_dt;
    b32 w_down = at >= SCHED_PRESS;
    if (w_down && *pressed == SCHED_STEPS) {
      *pressed = steps;
      ff_interact_move_key(&in);
    }
    FfMotionInput input = {.ahead = w_down};
    for (u32 n = ff_motion_ticks(&clock, frame_dt); n && steps < SCHED_STEPS; --n, ++steps) {
      ff_play_step(&p, &in, &m, input, false, .1f, &w, NULL, &assets);
      trace[steps] = (Step){p.swing.active, p.swing.frame, m.move, p.mobs[1].hp, p.motion_seq, m.pos};
    }
    Sample *s = &samples[(*nsamples)++];
    s->at = at;
    s->token = ff_play_pose(&p, &m, false, &s->loop, &s->seek);
  }
  ff_play_destroy(&p, NULL, &assets);
  return steps;
}

static void schedules(void) {
  static Step fine[SCHED_STEPS], coarse[SCHED_STEPS], uneven[SCHED_STEPS];
  static Sample fs[SCHED_SAMPLES], cs[SCHED_SAMPLES], us[SCHED_SAMPLES];
  u32 fn, cn, un, fp, cp, up;
  assert(schedule(.016f, fine, fs, &fn, &fp) == SCHED_STEPS);
  assert(schedule(.16f, coarse, cs, &cn, &cp) == SCHED_STEPS);
  assert(schedule(.08f, uneven, us, &un, &up) == SCHED_STEPS);
  // each rate sees the press at its first draw after 0.83 s and acts on it from the first step of that draw
  assert(fp == 51 && up == 50 && cp == 50);
  // before any press every step matches, fractional swing frames included
  for (u32 i = 0; i < cp; ++i) {
    assert(!memcmp(&fine[i], &coarse[i], sizeof fine[i]));
    assert(!memcmp(&fine[i], &uneven[i], sizeof fine[i]));
  }
  // and so do the draws that land on the same instant: token, loop and the swing's seek on the sim clock
  u32 shared = 0;
  for (u32 i = 0; i < cn && cs[i].at < SCHED_PRESS; ++i)
    for (u32 j = 0; j < fn; ++j) {
      if (m_absf(fs[j].at - cs[i].at) > 1e-4f) continue;
      assert(!strcmp(fs[j].token, cs[i].token) && fs[j].loop == cs[i].loop && fs[j].seek == cs[i].seek);
      ++shared;
    }
  assert(shared == 5);
  b32 fractional = false;
  for (u32 i = 0; i < fn; ++i) fractional |= fs[i].seek > 0 && fs[i].seek * 30 != m_floorf(fs[i].seek * 30);
  assert(fractional);
  // auto-attack at level 1 never chains: the step a swing lets go stands idle while the general attack commands
  // the next ATK1, which starts on arrival in the following step's world update (Mover.cpp:3792-3795)
  i32 restarts = 0;
  assert(!fine[0].swinging && fine[1].swinging && fine[1].seq == 1);
  for (u32 i = 1; i + 1 < fp; ++i) {
    if (fine[i].seq != fine[i-1].seq) assert(!fine[i-1].swinging && fine[i].swinging);
    if (fine[i-1].swinging && !fine[i].swinging) {
      assert(fine[i+1].swinging && fine[i+1].seq == fine[i].seq + 1);
      ++restarts;
    }
  }
  assert(restarts >= 1);
  // after its press each rate's held W is refused while the swing locks the mover and takes effect on the step it
  // releases, and no further swing starts
  const Step *runs[3] = {fine, coarse, uneven};
  u32 presses[3] = {fp, cp, up};
  for (u32 k = 0; k < 3; ++k) {
    const Step *t = runs[k];
    u32 release = presses[k];
    while (t[release].swinging) {
      assert(t[release].move == FF_MOVE_STAND);
      ++release;
    }
    assert(release < SCHED_STEPS - 1 && t[release].move == FF_MOVE_FORWARD);
    assert(t[release].pos.z == t[release-1].pos.z && t[release+1].pos.z < t[release].pos.z);
    for (u32 i = release; i < SCHED_STEPS; ++i) assert(!t[i].swinging && t[i].seq == t[release].seq);
  }
}

// auto-attack at a level through the playable step at one render rate; a skill shortcut pressed and let go at the
// first draw at or after press_at (zero_draw: the first such draw that runs no step) commands or reserves as the host
// does, and as the host's local stand-in a request is accepted before the next step
typedef struct { i32 start; CString token; i32 slot; } Swing;
static u32 combat(i32 level, f32 frame_dt, f32 press_at, b32 zero_draw, Swing *out, u32 cap, u32 *press_step) {
  AssetSystem assets = {0};
  FfPlay p;
  FfMotion m;
  FfMotionWorld w;
  FfInteraction in;
  arena(&p, &assets, &m, &w, &in);
  p.level = level;
  p.fp = p.max_fp = 1000;
  p.clean_hit = true;
  f32 clock = 0;
  u32 steps = 0, draw = 0, n = 0;
  u32 seq = p.motion_seq;
  b32 pressed = press_at < 0;
  while (steps < 400) {
    f32 at = (f32)++draw * frame_dt;
    f32 ahead = clock;
    u32 ticks = ff_motion_ticks(&ahead, frame_dt);
    if (!pressed && at >= press_at && (!zero_draw || !ticks)) {
      pressed = true;
      *press_step = steps;
      b32 swinging = p.swing.active;
      assert(ff_play_use(&p, 1));
      // the shortcut alone starts nothing: a swing in progress reserves the skill, otherwise it becomes the command
      assert(p.motion_seq == seq && (swinging ? p.next_action == 1 && p.cmd < 0 : p.next_action < 0 && p.cmd == 1));
      p.skill_timer_stop = true;
    }
    ticks = ff_motion_ticks(&clock, frame_dt);
    for (; ticks && steps < 400; --ticks, ++steps) {
      ff_play_accept(&p);
      ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
      if (p.motion_seq != seq && n < cap) out[n++] = (Swing){(i32)steps, p.player_motion, p.pending_slot};
      seq = p.motion_seq;
    }
  }
  ff_play_destroy(&p, NULL, &assets);
  return n;
}

static void attacks(void) {
  static const char *chain[4] = {"fixture-swing", "fixture-swing2", "fixture-swing3", "fixture-swing4"};
  // each gate and the level just under it
  static const i32 levels[6] = {1, 2, 7, 8, 11, 12};
  Swing s[32];
  u32 unused;
  i32 length = 0;
  for (u32 k = 0; k < 6; ++k) {
    u32 n = combat(levels[k], .016f, -1, false, s, 32, &unused);
    // combo gates at levels 2, 8 and 12 (ActionMoverState.cpp:802-839): an eligible ATKn+1 starts on the step ATKn
    // ends; after the last eligible one a fresh ATK1 waits a step for the command and its arrival
    u32 links = 1 + (levels[k] >= 2) + (levels[k] >= 8) + (levels[k] >= 12);
    assert(n > links + 1 && s[0].start == 1);
    for (u32 i = 0; i < n; ++i) {
      assert(!strcmp(s[i].token, chain[i % links]) && s[i].slot == 0);
      if (!i) continue;
      i32 gap = s[i].start - s[i-1].start;
      if (!length) length = gap - 1;
      assert(gap == (i % links ? length : length + 1));
    }
  }
  // a skill pressed during ATK1 at level 8 is reserved, so ATK1 does not chain into ATK2: the skill is commanded on
  // the release step, requested on arrival the step after, and starts once accepted before the next, whether draws
  // run no step, one, or ten
  const f32 rates[3] = {.005f, .016f, .16f};
  for (u32 k = 0; k < 3; ++k) {
    u32 press = 0;
    u32 n = combat(8, rates[k], .3f, k == 0, s, 32, &press);
    assert(n >= 3 && press > 1 && (i32)press < s[1].start);
    assert(!strcmp(s[0].token, "fixture-swing") && s[0].start == 1);
    assert(!strcmp(s[1].token, "fixture-skill") && s[1].slot == 1 && s[1].start == 1 + length + 2);
    assert(!strcmp(s[2].token, "fixture-swing"));
  }
  // pressed with no swing playing, the skill is the command, requested on the first step's arrival and started once
  // accepted
  u32 press = 0;
  u32 n = combat(8, .016f, 0, false, s, 32, &press);
  assert(n >= 1 && press == 0 && !strcmp(s[0].token, "fixture-skill") && s[0].start == 1);
}

// an attack keeps the target it was accepted on: selecting another mob and the struck mob, as the server moves it, turning
// for home and moving sideways between the start and the marker change neither the facing, which SetAngle(GetDegree) set once on
// acceptance, nor the contact (ActionMoverState.cpp:1080-1088, ActionMoverMsg.cpp:618-628, 645-648, 682-687,
// MoverMove.cpp:352-355, ActionMoverDmg.cpp:54-60)
static void target(void) {
  AssetSystem assets = {0};
  FfPlay p;
  FfMotion m;
  FfMotionWorld w;
  FfInteraction in;
  arena(&p, &assets, &m, &w, &in);
  FfPlayMob *struck = p.mobs+1, *other = p.mobs+2;
  other->pos = (v3){6, 0, -3.5f};
  bind(&other->model, other->pos, .8f);
  u32 step = 0;
  while (!p.swing.active && step < 10) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets), ++step;
  assert(p.swing.active && p.pending_target == 1);
  f32 accepted = m.angle;
  assert(accepted == ff_motion_angle(p.facing) && !p.face);
  p.target = 2;
  struck->state = FF_MOB_RETURN;
  while (p.swing.fired < 0 && step < 100) {
    assert(struck->state == FF_MOB_RETURN);
    struck->pos.x -= .2f;
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    ++step;
    assert(m.angle == accepted);
  }
  v3 to = v3_sub(struck->pos, m.pos);
  assert(fabsf(m_atan2f(to.x, to.z) * (180.0f / (float)M_PI) - accepted) > 1);
  assert(p.swing.fired >= 0 && p.swing.pause == 5);
  // the contact lands on the accepted mob, which the strike turns to chase before any damage roll, and not on the
  // selected one (ff_play_strike; ActionMoverDmg.cpp:54-60)
  assert(struck->state == FF_MOB_CHASE && other->state != FF_MOB_CHASE && other->hp == other->spec->hp);
  ff_play_destroy(&p, NULL, &assets);
  // the target steps aside during ATK1: the chained ATK2 aims at it again on its own step, then holds that heading
  // (ActionMoverMsg.cpp:645-648, 682-687; ActionMoverState.cpp:827-831)
  arena(&p, &assets, &m, &w, &in);
  struck = p.mobs+1;
  p.level = 2;
  step = 0;
  while (!p.swing.active && step < 10) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets), ++step;
  assert(p.swing.active && p.motion_seq == 1);
  accepted = m.angle;
  struck->pos = (v3){2.5f, 0, -4.5f};
  bind(&struck->model, struck->pos, .8f);
  while (p.motion_seq == 1 && step < 200) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    ++step;
    if (p.motion_seq == 1) assert(m.angle == accepted);
  }
  assert(p.motion_seq == 2 && p.combo == 1 && p.swing.active);
  to = v3_sub(struck->pos, m.pos);
  f32 aimed = m_atan2f(to.x, to.z) * (180.0f / (float)M_PI);
  if (aimed < 0) aimed += 360;
  assert(fabsf(m.angle - aimed) < 1 && fabsf(m.angle - accepted) > 20);
  f32 chained = m.angle;
  while (p.swing.active && p.motion_seq == 2) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(m.angle == chained);
  }
  ff_play_destroy(&p, NULL, &assets);
}

// the dispatcher after the world (WndWorld.cpp:7736-7740, 8500-8538; WndWorldControlPlayer.cpp:383-402): a W press
// only turns auto-attack off, so a command already in reach still starts in the next world update before the held W
// clears it; Space has no press branch and auto-attack skips ControlPlayer, so it neither cancels nor clears; and a
// reserved skill is dispatched instead of ControlPlayer, so the held W does nothing that step
static void dispatch(void) {
  AssetSystem assets = {0};
  FfPlay p;
  FfMotion m;
  FfMotionWorld w;
  FfInteraction in;
  for (u32 key = 0; key < 2; ++key) {
    arena(&p, &assets, &m, &w, &in);
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.cmd == 0 && !p.swing.active);
    if (key == 0) ff_interact_move_key(&in);
    ff_play_step(&p, &in, &m, (FfMotionInput){.ahead = key == 0, .jump = key == 1}, false, .1f, &w, NULL, &assets);
    assert(p.swing.active && p.motion_seq == 1 && p.cmd < 0);
    assert(in.mode == (key == 0 ? FF_INTERACT_IDLE : FF_INTERACT_AUTO));
    ff_play_destroy(&p, NULL, &assets);
  }
  arena(&p, &assets, &m, &w, &in);
  p.level = 8;
  p.fp = p.max_fp = 1000;
  p.clean_hit = true;
  u32 step = 0;
  while (!p.swing.active && step < 10) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets), ++step;
  assert(p.swing.active && ff_play_use(&p, 1) && p.next_action == 1);
  ff_interact_move_key(&in);
  while (p.next_action >= 0 && step < 200) {
    ff_play_step(&p, &in, &m, (FfMotionInput){.ahead = 1}, false, .1f, &w, NULL, &assets), ++step;
    assert(m.move == FF_MOVE_STAND);
  }
  assert(p.next_action < 0 && p.cmd == 1 && !p.swing.active);
  ff_play_step(&p, &in, &m, (FfMotionInput){.ahead = 1}, false, .1f, &w, NULL, &assets);
  assert(p.cmd < 0);
  ff_play_destroy(&p, NULL, &assets);
  // Escape one step before an in-reach ATK1 arrives, and while walking to a target out of reach: no attack starts
  // and the pursuit ends (WndManager.cpp:3323-3360; Mover.h:1004-1011; MoverMove.cpp:352-355)
  for (u32 far = 0; far < 2; ++far) {
    arena(&p, &assets, &m, &w, &in);
    if (far) p.mobs[1].pos = (v3){0, 0, -15};
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(far ? p.cmd == 0 && m.has_dest : p.swing.active);
    if (!far) {
      while (p.swing.active) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
      assert(p.cmd == 0);
    }
    ff_play_escape(&p, &in, &m);
    v3 at = m.pos;
    u32 seq = p.motion_seq;
    for (u32 i = 0; i < 5; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.target < 0 && p.cmd < 0 && !p.swing.active && p.motion_seq == seq && in.mode == FF_INTERACT_IDLE);
    // ClearDest leaves a running mover's FMOVE to the next ControlGround's STAND, so it runs at most one step on
    assert(!m.has_dest && m.move == FF_MOVE_STAND && v3_length(v3_sub(m.pos, at)) <= .1f + 1e-5f);
    ff_play_destroy(&p, NULL, &assets);
  }
  // an X tap while L is held on a ground destination with no target falls in steps that skip ControlPlayer, so neither
  // the mode nor the destination changes; a later tap with L up toggles walk and clears the destination
  // (WndWorld.cpp:8515-8537; WndWorldControlPlayer.cpp:523-553)
  arena(&p, &assets, &m, &w, &in);
  ff_play_escape(&p, &in, &m);
  ff_play_ground_click(&p, &in, &m, (FfMotionInput){0}, (v3){0, 0, 20});
  ff_play_step(&p, &in, &m, (FfMotionInput){.walk = true}, true, .1f, &w, NULL, &assets);
  for (u32 i = 0; i < 3; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){0}, true, .1f, &w, NULL, &assets);
  assert(!m.walk && m.has_dest && m.move == FF_MOVE_FORWARD);
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(!m.walk && m.has_dest);
  ff_play_step(&p, &in, &m, (FfMotionInput){.walk = true}, false, .1f, &w, NULL, &assets);
  assert(m.walk && !m.has_dest);
  ff_play_step(&p, &in, &m, (FfMotionInput){.walk = true}, false, .1f, &w, NULL, &assets);
  assert(m.walk);
  ff_play_destroy(&p, NULL, &assets);
  // auto-attack on mob 1 and a click on mob 2: focus stays, mob 2 is next; Escape drops only the next target; queued
  // again, the kill of mob 1 moves the focus to mob 2 with auto-attack off (WndWorld.cpp:6389-6419, 6911-6915;
  // WndManager.cpp:3328-3334; DPClient.cpp:1937-1948)
  arena(&p, &assets, &m, &w, &in);
  p.mobs[2].pos = (v3){4, 0, -6};
  bind(&p.mobs[2].model, p.mobs[2].pos, .8f);
  ff_interact_click(&in, &p, (FfPick){.mob = 2});
  assert(in.mode == FF_INTERACT_AUTO && p.target == 1 && in.has_next && in.next == 2);
  ff_play_escape(&p, &in, &m);
  assert(in.mode == FF_INTERACT_AUTO && p.target == 1 && !in.has_next);
  ff_interact_click(&in, &p, (FfPick){.mob = 2});
  p.mobs[1].hp = 1;
  for (u32 i = 0; i < 600 && p.target == 1; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(p.mobs[1].hp <= 0 && p.target == 2 && in.mode == FF_INTERACT_IDLE && !in.has_next);
  ff_play_destroy(&p, NULL, &assets);
  // a click on the selected target in mid-jump turns auto-attack on, but UseFocusObj refuses a jumping mover, so the
  // first ATK1 is commanded after landing (WndWorld.cpp:6197-6205, 6248-6256)
  arena(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  ff_play_step(&p, &in, &m, (FfMotionInput){.jump = true}, false, .1f, &w, NULL, &assets);
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(m.jump != FF_JUMP_NONE);
  ff_interact_click(&in, &p, (FfPick){.mob = p.target});
  assert(in.mode == FF_INTERACT_AUTO);
  u32 airborne = 0;
  while (m.jump != FF_JUMP_NONE && airborne < 200) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets), ++airborne;
    assert(m.jump == FF_JUMP_NONE || (p.cmd < 0 && !p.swing.active));
  }
  for (u32 i = 0; i < 60 && !p.swing.active; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(airborne > 40 && p.swing.active && m.pos.y == 0);
  ff_play_step(&p, &in, &m, (FfMotionInput){.ahead = 1}, false, .1f, &w, NULL, &assets);
  assert(p.cmd < 0);
  ff_play_destroy(&p, NULL, &assets);
}

// a ground click is delivered with its mouse message, so the first world update after it already advances the
// mover; a held W or S drops it (WndWorld.cpp:6989-6992, 7112; WndWorldControlPlayer.cpp:151-155, 299-338)
static void click(void) {
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  spawn_all(&p);
  for (u32 i = 0; i < p.count; i++) p.mobs[i].pos = (v3){400, 0, 400};
  FfMotionWorld w = {.slide = sched_slide, .height = sched_height, .attribute = sched_attribute,
                     .land_slide = sched_land_slide};
  FfInteraction in = {0};
  FfMotion m = ff_motion_start((v3){0, 0, 50}, 0);
  p.position = m.pos;
  ff_play_ground_click(&p, &in, &m, (FfMotionInput){0}, (v3){0, 0, 55});
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, true, .1f, &w, NULL, &assets);
  assert(m.pos.x == 0 && m.pos.z == 50 + .1f && m.has_dest && m.move == FF_MOVE_FORWARD);
  // a jump and its landing on ordinary ground cost no HP: the landing callback debits nothing (MoverActEvent.cpp:2101-2109)
  m = ff_motion_start((v3){0, 0, 50}, 0);
  i32 hp = p.hp;
  ff_play_step(&p, &in, &m, (FfMotionInput){.jump = true}, false, .1f, &w, NULL, &assets);
  b32 landed = false;
  for (u32 i = 0; i < 200 && !landed; ++i) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    landed = m.jump == FF_JUMP_LAND;
  }
  for (u32 i = 0; i < 20; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(landed && m.jump == FF_JUMP_NONE && p.hp == hp && !p.player_motion);
  // from rest with W down at the message and L held after it: the button is dropped, FORWARD goes out with the
  // message, and the held W runs on through the steps while L stays physically down (WndWorldControlPlayer.cpp:151-155,
  // 383-402, 422-431)
  m = ff_motion_start((v3){0, 0, 50}, 0);
  in = (FfInteraction){0};
  ff_play_ground_click(&p, &in, &m, (FfMotionInput){.ahead = 1}, (v3){0, 0, 55});
  assert(!m.has_dest && m.move == FF_MOVE_FORWARD && in.dropped);
  for (u32 i = 0; i < 10; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){.ahead = 1}, true, .1f, &w, NULL, &assets);
  assert(m.pos.z > 50 + .95f && m.move == FF_MOVE_FORWARD && in.dropped);
  // W let go with L still physically down: the logically released button leaves ControlPlayer to stop the mover
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, true, .1f, &w, NULL, &assets);
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, true, .1f, &w, NULL, &assets);
  assert(m.move == FF_MOVE_STAND && in.dropped);
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(!in.dropped);
  // Space already down at the message: the jump goes out before the next world update and clears the point
  // (WndWorldControlPlayer.cpp:468-498, 548-553)
  m = ff_motion_start((v3){0, 0, 50}, 0);
  ff_play_ground_click(&p, &in, &m, (FfMotionInput){.jump = true}, (v3){0, 0, 55});
  assert(!m.has_dest && m.jump == FF_JUMP_TAKEOFF && !in.dropped);
  // an outstanding skill request returns ControlPlayer before the click (WndWorldControlPlayer.cpp:76)
  m = ff_motion_start((v3){0, 0, 50}, 0);
  p.request_slot = 1;
  ff_play_ground_click(&p, &in, &m, (FfMotionInput){0}, (v3){0, 0, 55});
  assert(!m.has_dest && m.move == FF_MOVE_STAND);
  p.request_slot = -1;
  ff_play_destroy(&p, NULL, &assets);
}

typedef struct { b32 on; v3 from, to; } Wall;
static b32 wall_between(void *context, v3 from, v3 to) {
  Wall *wall = context;
  wall->from = from;
  wall->to = to;
  return wall->on;
}

static void skilled(FfPlay *p, AssetSystem *assets, FfMotion *m, FfMotionWorld *w, FfInteraction *in) {
  arena(p, assets, m, w, in);
  p->level = 8;
  p->fp = p->max_fp = 1000;
  p->clean_hit = true;
}

// a skill shortcut is a request, not a swing (MoverMsg.cpp:47-70, 172-182, 411-419; MoverMove.cpp:80-99, 168-182,
// 400-446; DPClient.cpp:3843-3860; WndManager.cpp:6809-6846; ActionMoverState.cpp:818-831)
static void skills(void) {
  AssetSystem assets = {0};
  FfPlay p;
  FfMotion m;
  FfMotionWorld w;
  FfInteraction in;
  // refused in the air
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  ff_play_step(&p, &in, &m, (FfMotionInput){.jump = true}, false, .1f, &w, NULL, &assets);
  for (u32 i = 0; i < 4 && m.jump == FF_JUMP_NONE; ++i)
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(m.jump != FF_JUMP_NONE && p.jumping);
  assert(!ff_play_use(&p, 1) && p.cmd < 0 && p.next_action < 0);
  ff_play_destroy(&p, NULL, &assets);
  // out of reach, the first world update after the shortcut already walks toward the target
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  p.mobs[1].pos = (v3){0, 0, -15};
  f32 z = m.pos.z;
  assert(ff_play_use(&p, 1) && p.cmd == 1);
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(m.pos.z < z && m.has_dest && p.cmd == 1);
  ff_play_destroy(&p, NULL, &assets);
  // with no FP the shortcut still walks to the target out of reach and sends its request there; acceptance denies it
  // with no swing, animation or spend (MoverMsg.cpp:172-206; MoverSkill.cpp:707-746)
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  p.skill_timer_stop = true;
  p.fp = 0;
  p.mobs[1].pos = (v3){0, 0, -15};
  z = m.pos.z;
  assert(ff_play_use(&p, 1) && p.cmd == 1);
  for (u32 i = 0; i < 200 && p.cmd == 1; ++i) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(m.pos.z < z - 5 && p.request_slot == 1);
  f32 mp = p.mp;
  assert(!ff_play_accept(&p) && !p.swing.active && p.motion_seq == 0 && p.fp == 0 && p.mp == mp && p.request_slot < 0);
  assert(p.cooldowns[0] <= p.time);
  ff_play_destroy(&p, NULL, &assets);
  // with FP to spare, missing MP alone and a running cooldown alone each still request and are denied on acceptance
  for (u32 lack = 0; lack < 2; ++lack) {
    skilled(&p, &assets, &m, &w, &in);
    ff_interact_move_key(&in);
    p.skill_timer_stop = true;
    p.mp = lack ? p.mp : 0;
    if (lack) p.cooldowns[0] = p.time + 10;
    f32 fp = p.fp, cooling = p.cooldowns[0];
    assert(ff_play_use(&p, 1));
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.request_slot == 1);
    assert(!ff_play_accept(&p) && !p.swing.active && p.motion_seq == 0 && p.fp == fp && p.cooldowns[0] == cooling);
    ff_play_destroy(&p, NULL, &assets);
  }
  // in reach: a wall on the line between the actors 0.5 m up spends the shortcut, which does not come back when the
  // wall goes; a new shortcut sends one request and nothing swings until it is accepted
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  Wall wall = {.on = true};
  p.line_blocked = wall_between;
  p.cue_context = &wall;
  p.skill_timer_stop = true;
  assert(ff_play_use(&p, 1) && p.cmd == 1);
  v3 feet = m.pos, mob = p.mobs[1].pos;
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(!p.swing.active && p.request_slot < 0 && p.cmd < 0);
  assert(wall.from.x == feet.x && wall.from.y == feet.y + .5f && wall.from.z == feet.z);
  assert(wall.to.x == mob.x && wall.to.y == mob.y + .5f && wall.to.z == mob.z);
  wall.on = false;
  for (u32 i = 0; i < 6; ++i) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(!p.swing.active && p.request_slot < 0 && p.cmd < 0);
  }
  assert(ff_play_use(&p, 1) && p.cmd == 1);
  for (u32 i = 0; i < 6; ++i) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(!p.swing.active && p.request_slot == 1 && p.cmd < 0 && m.move == FF_MOVE_STAND && p.motion_seq == 0);
  }
  assert(ff_play_accept(&p) && p.swing.active && p.pending_slot == 1 && p.request_slot < 0 && p.motion_seq == 1);
  ff_play_destroy(&p, NULL, &assets);
  // while the request is outstanding held Space and W send nothing and auto-attack issues no ATK1; the accepted skill
  // takes the mover before the next process, so neither the request step nor the first accepted step moves or jumps
  for (u32 key = 0; key < 2; ++key) {
    skilled(&p, &assets, &m, &w, &in);
    p.skill_timer_stop = true;
    assert(ff_play_use(&p, 1) && p.cmd == 1);
    FfMotionInput held = {.ahead = key == 0, .jump = key == 1};
    v3 start = m.pos;
    ff_play_step(&p, &in, &m, held, false, .1f, &w, NULL, &assets);
    assert(p.request_slot == 1 && p.cmd < 0 && in.mode == FF_INTERACT_AUTO);
    ff_play_step(&p, &in, &m, held, false, .1f, &w, NULL, &assets);
    assert(p.request_slot == 1 && p.cmd < 0 && !p.swing.active && m.jump == FF_JUMP_NONE && m.move == FF_MOVE_STAND);
    assert(ff_play_accept(&p) && p.swing.active);
    ff_play_step(&p, &in, &m, held, false, .1f, &w, NULL, &assets);
    assert(p.swing.active && m.jump == FF_JUMP_NONE && m.pos.x == start.x && m.pos.y == start.y && m.pos.z == start.z);
    ff_play_destroy(&p, NULL, &assets);
  }
  // a rejected skill spends the command but keeps its destination object (MoverMove.cpp:80-99, 250-262, 400-425): after
  // the wall or the running skill timer, a target moved 56.5 m off is followed with nothing sent again
  for (u32 timer = 0; timer < 2; ++timer) {
    skilled(&p, &assets, &m, &w, &in);
    ff_interact_move_key(&in);
    Wall block = {.on = !timer};
    p.line_blocked = wall_between;
    p.cue_context = &block;
    p.skill_timer_stop = !timer;
    assert(ff_play_use(&p, 1));
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.cmd < 0 && p.request_slot < 0 && m.pos.z == -3.5f);
    p.mobs[1].pos = (v3){0, 0, -60};
    for (u32 i = 0; i < 5; ++i) {
      ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
      assert(p.cmd < 0 && p.request_slot < 0 && !p.swing.active);
    }
    assert(m.pos.z < -3.5f - .35f && m.has_dest && m.dest.z < -59 && m.move == FF_MOVE_FORWARD);
    ff_play_destroy(&p, NULL, &assets);
  }
  // an approach already running when the wall rejects it: that step runs its move state on, and the next one, in reach
  // with no command, clears the destination and stops
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  wall = (Wall){.on = true};
  p.line_blocked = wall_between;
  p.cue_context = &wall;
  p.skill_timer_stop = true;
  p.mobs[1].pos = (v3){0, 0, -15};
  assert(ff_play_use(&p, 1));
  v3 from = m.pos;
  for (u32 i = 0; i < 300 && p.cmd == 1; ++i) {
    from = m.pos;
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  }
  assert(p.cmd < 0 && p.request_slot < 0 && m.has_dest && m.move == FF_MOVE_FORWARD &&
         v3_length(v3_sub(m.pos, from)) > .099f);
  from = m.pos;
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(!m.has_dest && m.move == FF_MOVE_STAND && m.pos.x == from.x && m.pos.z == from.z && p.request_slot < 0);
  ff_play_destroy(&p, NULL, &assets);
  // with a key still held the 1 s skill timer from the mover's creation skips the skill and spends the shortcut; once
  // the timer has run, only a new shortcut requests
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_move_key(&in);
  assert(ff_play_use(&p, 1));
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(p.cmd < 0 && p.request_slot < 0);
  while (p.time < 1.1f) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.request_slot < 0);
  }
  assert(ff_play_use(&p, 1));
  f32 sent = p.time;
  for (u32 i = 0; i < 100 && p.cmd == 1; ++i) {
    sent = p.time;
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  }
  assert(p.request_slot == 1 && p.cmd < 0 && p.skill_timer_at == sent + 1);
  ff_play_destroy(&p, NULL, &assets);
  // with auto-attack off, an accepted skill turns it on, so an ATK1 follows the skill with no button held
  // (DPClient.cpp:3861-3888; HwOption.cpp:246-247)
  skilled(&p, &assets, &m, &w, &in);
  ff_interact_cancel(&in);
  p.skill_timer_stop = true;
  assert(ff_play_use(&p, 1));
  ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(p.request_slot == 1 && in.mode == FF_INTERACT_IDLE);
  assert(ff_interact_accept(&in, &p) && p.swing.active && p.pending_slot == 1 && in.mode == FF_INTERACT_AUTO);
  for (u32 i = 0; i < 300 && !(p.swing.active && p.pending_slot == 0); ++i)
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(p.swing.active && p.pending_slot == 0);
  ff_play_destroy(&p, NULL, &assets);
  // an attack in progress reserves a known skill before focus is checked, and the reservation vetoes the chain
  skilled(&p, &assets, &m, &w, &in);
  p.skill_timer_stop = true;
  while (!p.swing.active) ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  p.target = -1;
  assert(ff_play_use(&p, 1) && p.next_action == 1);
  p.target = 1;
  for (u32 i = 0; i < 200 && !(p.swing.active && p.pending_slot == 1); ++i) {
    ff_play_accept(&p);
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.combo == 0);
  }
  assert(p.swing.active && p.pending_slot == 1);
  ff_play_destroy(&p, NULL, &assets);
}

// the same command stream (a first W press, Space while running, release, Space while following a ground click's
// message before step 120) through the public motion step and the playable step: every step's mover state matches
static FfMotionInput stream(u32 step) {
  return (FfMotionInput){.ahead = step >= 2 && step < 100, .jump = step == 10 || step == 160};
}

static void consumers(void) {
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  spawn_all(&p);
  for (u32 i=0;i<p.count;i++) p.mobs[i].pos =(v3){400,0,400};
  FfMotionWorld w = {.slide = sched_slide, .height = sched_height, .attribute = sched_attribute,
                     .land_slide = sched_land_slide};
  FfMotion a = ff_motion_start((v3){0}, 0), b = a;
  FfInteraction in = {0};
  b32 started = false, stopped = false, clicked = false;
  for (u32 step = 0; step < 260; ++step) {
    if (step == 120) {
      ff_motion_click(&a, (FfMotionInput){0}, (v3){3, 0, 8});
      ff_play_ground_click(&p, &in, &b, (FfMotionInput){0}, (v3){3, 0, 8});
    }
    ff_motion_step(&a, stream(step), .1f, &w);
    ff_play_step(&p, &in, &b, stream(step), false, .1f, &w, NULL, &assets);
    assert(!memcmp(&a.pos, &b.pos, sizeof a.pos) && a.jump == b.jump && a.move == b.move && a.has_dest == b.has_dest &&
           a.angle == b.angle);
    // the press and the stop are read after the world process, so each acts on the next step
    if (step == 2) assert(a.move == FF_MOVE_FORWARD && a.pos.z == 0);
    if (step == 3) started = a.pos.z > 0;
    if (step == 100) stopped = a.move == FF_MOVE_STAND && a.jump == FF_JUMP_NONE;
    if (step == 120) clicked = a.has_dest && a.dest.z == 8;
  }
  assert(started && stopped && clicked);
  ff_play_destroy(&p, NULL, &assets);
}

static void remote_drop(u32 item) {
  AssetSystem assets = {0};
  FfPlay p = {.hp=1, .remote=true, .allocator=&assets.allocator};
  v3 server = {8, 11, 3}, terrain = server, dir = {0,0,-1};
  p.position = server;
  probe_terrain = UNAVAILABLE;
  probe_mesh_missing = true;
  assert(!flyff_world_height(server.x,server.z,&terrain.y));
  FfPlayCoin *c = ff_play_place_coin(&p,71,item,50,server,180);
  ff_play_coins(&p,NULL,&assets);
  assert(!c->model.count && v3_distancesq(c->pos,server) == 0 && v3_distancesq(probe_drop_transform.position,server) == 0);
  assert(ff_play_coin_in_range(&p,c));

  probe_terrain = SLOPE;
  probe_mesh_missing = false;
  assert(flyff_world_height(server.x,server.z,&terrain.y) && terrain.y == 7);
  ff_play_coins(&p,NULL,&assets);
  assert(c->model.count && v3_distancesq(c->pos,server) == 0 && v3_distancesq(probe_drop_transform.position,server) == 0);
  assert(!ff_interact_pick(&p,NULL,NULL,v3_add(terrain,(v3){0,0,4}),dir,4).coin);
  assert(!ff_interact_ground_item(&p,terrain));
  v3 beside = v3_add(server,(v3){.6f,0,0}), origin = v3_add(beside,(v3){0,0,4});
  assert(!ff_interact_pick(&p,NULL,NULL,origin,dir,4).coin);
  assert(ff_interact_ground_item(&p,beside) == c->serial);
  FfPick hit = ff_interact_pick(&p,NULL,NULL,v3_add(server,(v3){0,0,4}),dir,10);
  assert(hit.coin == c->serial);
  FfInteraction in = {0};
  ff_interact_click(&in,&p,hit);
  v3 dest;
  f32 limit = 1 + .8f * (ff_player_spec.radius + (item ? .3f : .2f));
  p.position.y = server.y - limit - .01f;
  assert(!ff_play_pickup(&p) && ff_interact_step(&in,&p,false,&dest));
  assert(v3_distancesq(dest,server) == 0 && !p.picked_count);
  p.position.y = server.y - limit + .01f;
  assert(!ff_interact_step(&in,&p,false,&dest) && p.picked_count == 1 && p.picked[0] == c->serial && c->asked);
  ff_interact_click(&in,&p,hit);
  assert(!ff_interact_step(&in,&p,false,&dest) && !ff_play_pickup(&p) && p.picked_count == 1);
  ff_play_destroy(&p,NULL,&assets);
}

// network play: the server's queued Action Slot command (FF_PLAY_FOLLOW) is OBJACT_USESKILL, which auto-attack never
// replaces with a basic attack, out of reach or arrived (WndWorld.cpp:8513); the pose holds 4 steps at each melee skill
// hit the server's swing passes, then catches up with it; a force death flies off the killer's facing, either way along
// z, and its corpse stays drawn until it lies down where it lands
static void presentation(void) {
  AssetSystem assets = {0};
  FfPlay p;
  FfMotion m;
  FfMotionWorld w;
  FfInteraction in;
  arena(&p, &assets, &m, &w, &in);
  p.remote = true, p.bar_running = true;
  p.mobs[1].pos = (v3){0, 0, -15};
  p.cmd = FF_PLAY_FOLLOW, p.cmd_target = 1, p.cmd_serial = p.mobs[1].serial, p.dest_slot = 1;
  for (u32 step = 0; step < 20; ++step) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.cmd == FF_PLAY_FOLLOW && p.dest_slot == 1 && p.request_slot < 0 && m.has_dest && in.mode == FF_INTERACT_AUTO);
  }
  // arrived in both reaches while the server's approach=1 snapshot stands: the local arrival spends the follow, and
  // still no basic command or request takes its place
  p.mobs[1].pos = v3_add(m.pos, (v3){0, 0, -1.5f});
  for (u32 step = 0; step < 4; ++step) {
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
    assert(p.cmd != 0 && p.request_slot < 0 && in.mode == FF_INTERACT_AUTO);
  }
  // once the bar is over the same auto-attack asks for a basic attack
  p.bar_running = false;
  for (u32 step = 0; step < 2 && p.request_slot < 0; ++step)
    ff_play_step(&p, &in, &m, (FfMotionInput){0}, false, .1f, &w, NULL, &assets);
  assert(p.request_slot == 0 && p.request_target == 1);
  // a skill swing the server runs at 0.5 frames a step passes a hit: the pose stands 4 steps, then runs at 1 a step
  // until it meets the server's frame and stays on it
  p.swing = (FfSwing){.active = true, .skill = true, .frame = 4, .step = .5f};
  p.shown_frame = 4, p.swing_hold = 4;
  for (u32 step = 0; step < 4; ++step) {
    p.swing.frame += .5f;
    ff_play_present_swing(&p);
    assert(p.shown_frame == 4);
  }
  for (u32 step = 0; step < 4; ++step) {
    p.swing.frame += .5f;
    ff_play_present_swing(&p);
  }
  assert(p.shown_frame == 8 && p.swing.frame == 8 && !p.swing_hold);
  for (u32 step = 0; step < 2; ++step) {
    p.swing.frame += .5f;
    ff_play_present_swing(&p);
    assert(p.shown_frame == p.swing.frame);
  }
  // a basic swing's hold is the server's own: the pose is its frame
  p.swing.skill = false;
  ff_play_present_swing(&p);
  assert(p.shown_frame == p.swing.frame);
  // the killer faces its target with ff_motion_degree: one at +z throws the corpse on along +z, one at -z along -z
  FfPlayMob *mob = p.mobs + 1;
  ff_play_mob_death(&p, mob, true, ff_motion_degree((v3){0}, (v3){0, 0, 5}));
  assert(m_absf(mob->fly_v.z - .1434f) < 1e-3f && m_absf(mob->fly_v.x) < 1e-3f);
  ff_play_mob_death(&p, mob, true, ff_motion_degree((v3){0}, (v3){0, 0, -5}));
  assert(m_absf(mob->fly_v.z + .1434f) < 1e-3f && m_absf(mob->fly_v.x) < 1e-3f);
  ff_play_mob_death(&p, mob, false, 90);
  assert(!mob->flung && !strcmp(mob->motion, "MTI_DIE1"));
  // a force death facing 90 degrees through the display tick, whose 0.7 s fly clip ends half way up: up at 0.2048 and
  // along +x at 0.1434 a step, drawn all the way, down onto the flat ground in MTI_DMGDIE some 82 steps and 11.7 m on,
  // where it lies until the server frees its slot
  mob->state = FF_MOB_CORPSE;
  ff_play_mob_death(&p, mob, true, 90);
  assert(mob->flung && !strcmp(mob->motion, "MTI_DMGFLY") && mob->model.count);
  assert(m_absf(mob->fly_v.y - .2048f) < 1e-3f && m_absf(mob->fly_v.x - .1434f) < 1e-3f && m_absf(mob->fly_v.z) < 1e-6f);
  u32 steps = 0;
  f32 top = 0;
  while (mob->flung && steps < 400) {
    ff_play_tick(&p, NULL, &assets, mob->pos, FF_STEP_SECONDS), top = m_maxf(top, mob->fly.y), ++steps;
    assert(mob->state == FF_MOB_CORPSE && mob->model.count);
  }
  assert(!mob->flung && !strcmp(mob->motion, "MTI_DMGDIE") && mob->fly.y == 0 && mob->model.count);
  assert(steps > 75 && steps < 90 && top > 3.8f && top < 4.4f && m_absf(mob->fly.x - .1434f * steps) < 1e-2f);
  for (u32 step = 0; step < 50; ++step) ff_play_tick(&p, NULL, &assets, mob->pos, FF_STEP_SECONDS);
  assert(mob->state == FF_MOB_CORPSE && mob->model.count && !strcmp(mob->motion, "MTI_DMGDIE"));
  ff_play_mob_lost(mob);
  ff_play_tick(&p, NULL, &assets, mob->pos, FF_STEP_SECONDS);
  assert(mob->state == FF_MOB_EMPTY && !mob->model.count);
  ff_play_destroy(&p, NULL, &assets);
}

// the avatar's pose in network play over many draws: death from the server's HP, held whatever the feed did, and the
// struck reaction on its own clock beside a swing (ActionMoverMsg.cpp:964-966, ActionMoverState.cpp:531-533)
static void death_pose(void) {
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  p.remote = true;
  FfMotion m = ff_motion_start((v3){0}, 0);
  b32 loop;
  f32 seek;
  CString stand = ff_play_pose(&p, &m, false, &loop, &seek);
  assert(strcmp(stand, "MTI_DIE1") && seek < 0);
  // a struck reaction plays its whole clip, not one pass, and then the stance returns
  ff_play_player_hurt(&p, "MTI_DMG1");
  for (i32 i = 0; i < 40; ++i, p.time += .016f)
    assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), "MTI_DMG1") && seek < 0 && !loop);
  p.time += .1f;
  assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), stand));
  // a swing the server's stride holds outranks the reaction
  ff_play_player_hurt(&p, "MTI_DMG1");
  p.swing.active = true, p.swing.frame = p.shown_frame = 6, p.player_motion = "fixture-swing";
  assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), "fixture-swing") && seek == .2f);
  p.swing.active = false, p.player_motion = NULL;
  // a delayed snapshot: the client first sees the avatar with 0 HP and no death in its feed; it lies at MTI_DIE1's last
  // frame from the first draw and for every draw after
  p.hp = 0, p.reaction = NULL;
  for (i32 i = 0; i < 600; ++i, p.time += .016f) {
    assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), "MTI_DIE1") && !loop && seek == .7f);
    m.move = i & 1 ? FF_MOVE_FORWARD : FF_MOVE_STAND;
  }
  // the fall seen through the feed plays from its start, and is still the pose long after the feed pass
  p.fell = true;
  ff_play_player_hurt(&p, "MTI_DMG1");
  for (i32 i = 0; i < 600; ++i, p.time += .016f)
    assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), "MTI_DIE1") && seek < 0 && !loop);
  // only the server's revival ends it
  ff_play_revived(&p);
  assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), "MTI_DIE1"));
  p.hp = 46;
  m.move = FF_MOVE_STAND;
  assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), stand) && !p.fell && seek < 0);
  // solo play keeps its own reaction clock in player_motion
  p.remote = false, p.hp = 0, p.player_motion = "MTI_DIE1";
  assert(!strcmp(ff_play_pose(&p, &m, false, &loop, &seek), "MTI_DIE1") && seek < 0);
  ff_play_destroy(&p, NULL, &assets);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "presentation")) {
    presentation();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "death")) {
    death_pose();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "drop")) {
    remote_drop(0);
    remote_drop(17);
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "consumers")) {
    consumers();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "click")) {
    click();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "skills")) {
    skills();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "dispatch")) {
    dispatch();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "target")) {
    target();
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "attacks")) {
    attacks();
    return 0;
  }
  if (argc > 1) {
    schedules();
    return 0;
  }
  UNUSED(argv);
  AssetSystem assets = {0};
  FfPlay p;
  ff_play_init(&p, &assets);
  spawn_all(&p);
  FfPlayMob *near = p.mobs+1, *far = p.mobs+2;
  near->pos = (v3){0, 1, -5};
  far->pos = (v3){0, 1, -10};
  for (u32 i=0;i<p.count;i++) if (p.mobs+i!=near && p.mobs+i!=far) p.mobs[i].pos =(v3){400,0,400};
  bind(&near->model, near->pos, .8f);
  bind(&far->model, far->pos, .8f);
  p.position = (v3){0};

  v3 ray = (v3){0, 0, -1};
  assert(ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100).mob == (i32)(near-p.mobs));
  probe_instances[near->model.draws[0].entity].culled = true;
  assert(ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100).mob == (i32)(far-p.mobs));
  probe_instances[near->model.draws[0].entity].culled = false;

  FfPlayCoin coin = {.serial = 900, .amount = 7, .expires = 100};
  coin.pos = (v3){0, 1, -3};
  bind(&coin.model, coin.pos, .2f);
  p.coins = &coin;
  FfPick hit = ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100);
  assert(hit.mob < 0 && hit.coin == 900);
  coin.pos = (v3){0, 1, -20};
  bind(&coin.model, coin.pos, .2f);
  assert(ff_interact_pick(&p, NULL, NULL, (v3){0, 1, 0}, ray, 100).mob == (i32)(near-p.mobs));
  p.coins = NULL;

  FfInteraction in = {0};
  v3 destination;
  p.position = (v3){0, 0, -4};
  p.target = -1;
  assert(!ff_interact_step(&in, &p, true, &destination) && !p.swing.active);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && p.target == (i32)(near-p.mobs));
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE);
  assert(p.target == (i32)(near-p.mobs) && !p.swing.active);

  p.target = -1;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && !p.swing.active);
  assert(!ff_interact_step(&in, &p, true, &destination) && !p.swing.active);
  p.time = in.hold_at + .01f;
  // the held click commands the attack (SetDestObj + SetCmd); it starts when a world update finds the target in reach
  assert(!ff_interact_step(&in, &p, true, &destination));
  assert(p.cmd == 0 && p.cmd_target == (i32)(near-p.mobs) && !p.swing.active && in.mode == FF_INTERACT_PRESSED);
  assert(ff_play_arrive(&p, p.position) && p.cmd < 0 && p.pending_slot == 0 && p.swing.active);
  // an attack in progress refuses the next command
  assert(!ff_interact_step(&in, &p, true, &destination) && p.cmd < 0);
  finish(&p, .01f);
  // a released button ends a held attack; only a second click makes it automatic
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE && p.cmd < 0);

  p.target = -1;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  p.target = (i32)(near-p.mobs);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_AUTO);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.cmd == 0);
  assert(ff_play_arrive(&p, p.position) && p.pending_slot == 0);
  finish(&p, .01f);

  // out of reach the command waits, and arrives once the target is in reach
  near->pos = (v3){0, 1, -40};
  bind(&near->model, near->pos, .8f);
  finish(&p, 1);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.cmd == 0 && in.mode == FF_INTERACT_AUTO);
  assert(!ff_play_arrive(&p, p.position) && p.cmd == 0 && !p.swing.active);
  near->pos = (v3){0, 1, -5};
  bind(&near->model, near->pos, .8f);
  assert(ff_play_arrive(&p, p.position) && p.cmd < 0 && p.pending_slot == 0);
  // a command on a target that vanished is dropped on arrival
  finish(&p, .01f);
  assert(!ff_interact_step(&in, &p, false, &destination) && p.cmd == 0);
  ++near->serial;
  assert(ff_play_arrive(&p, p.position) && p.cmd < 0 && !p.swing.active);
  --near->serial;

  far->pos = (v3){0, 1, -10};
  // with auto-attack on another monster is queued as the next target and the focus stays (WndWorld.cpp:6911-6915)
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(far-p.mobs)});
  assert(in.mode == FF_INTERACT_AUTO && p.target == (i32)(near-p.mobs) && in.has_next && in.next == (i32)(far-p.mobs));
  ff_interact_cancel(&in);
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(far-p.mobs)});
  assert(in.mode == FF_INTERACT_PRESSED && p.target == (i32)(far-p.mobs));
  far->serial = 77;
  p.time = in.hold_at + 1;
  assert(!ff_interact_step(&in, &p, true, &destination) && in.mode == FF_INTERACT_IDLE);

  FfPlayCoin drop = {.serial = 5, .amount = 12, .expires = p.time + 50, .pos = (v3){0, 0, -30}};
  bind(&drop.model, drop.pos, .2f);
  p.coins = &drop;
  p.picked_count = 0;
  finish(&p, .01f);
  ff_interact_click(&in, &p, (FfPick){.coin = 5});
  assert(in.mode == FF_INTERACT_LOOT && p.target == -1);
  assert(ff_interact_step(&in, &p, false, &destination) && destination.z == -30 && p.picked_count == 0);
  finish(&p, 0);
  p.position = drop.pos;
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE);
  assert(p.picked_count == 1 && p.picked[0] == 5 && drop.amount == 0);

  FfPlayCoin gone = {.serial = 6, .amount = 4, .expires = p.time - 1, .pos = (v3){0, 0, -2}};
  bind(&gone.model, gone.pos, .2f);
  p.coins = &gone;
  ff_interact_click(&in, &p, (FfPick){.coin = 6});
  assert(in.mode == FF_INTERACT_LOOT);
  assert(!ff_interact_step(&in, &p, false, &destination) && in.mode == FF_INTERACT_IDLE && p.picked_count == 1);

  ff_interact_click(&in, &p, (FfPick){.mob = 0});
  ff_interact_click(&in, &p, (FfPick){.mob = -1});
  assert(in.mode == FF_INTERACT_IDLE);
  p.hp = 0;
  ff_interact_click(&in, &p, (FfPick){.mob = (i32)(near-p.mobs)});
  assert(in.mode == FF_INTERACT_IDLE && p.target != (i32)(near-p.mobs));
  ff_play_revive(&p);
  assert(p.hp > 0);

  p.coins = NULL;
  assert(ff_play_place_coin(&p, 7, 0, 3, (v3){0, 0, -1}, p.time + 180));
  FfPlayCoin *key = p.coins;
  assert(key && key->serial == 7 && key->amount == 3);
  bind(&key->model, key->pos, .2f);
  p.position = key->pos;
  finish(&p, 0);
  assert(ff_play_pickup(&p) && p.picked_count == 2 && p.picked[1] == 7 && key->amount == 0);
  i64 earned = p.earned_xp;
  ff_play_gain(&p, 1);
  assert(p.earned_xp == earned + 1);
  p.stat_points = 1;
  assert(ff_play_allocate(&p, 1));
  ff_play_tick(&p, NULL, &assets, p.position, 0);
  ff_play_destroy(&p, NULL, &assets);
  return 0;
}
