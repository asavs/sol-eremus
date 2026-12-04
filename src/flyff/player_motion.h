#ifndef FLYFF_PLAYER_MOTION_H
#define FLYFF_PLAYER_MOTION_H

#include "lib/hzmath.h"

// The active mover's CActionMover step on the v15 client, metres and degrees per step. With frame skip on (the
// default, Neuz.cpp:1795-1798) every main-loop pass runs one FrameMove and SetFST then spends the integer
// 1000 / FRAME_PER_SEC = 16 ms of the backlog (d3dapp.cpp:1650, 1685; timer.cpp:516-523), so a step is 16 ms.
// Our z is the native z negated, so the native angle is our yaw with forward (sin, cos).

#define FF_STEP_MS 16.0f
#define FF_STEP_SECONDS (FF_STEP_MS / 1000.0f)

enum { FF_MOVE_STAND, FF_MOVE_FORWARD, FF_MOVE_BACK };
enum { FF_JUMP_NONE, FF_JUMP_TAKEOFF, FF_JUMP_RISE, FF_JUMP_FALL, FF_JUMP_LAND };
enum { FF_ATTR_NONE, FF_ATTR_NOWALK, FF_ATTR_NOFLY, FF_ATTR_NOMOVE, FF_ATTR_DIE };

typedef struct {
  v3 pos, dest;
  f32 angle, vy;
  i32 move, jump, turn;
  // ground is m_bGround: 0 in the air, 1 standing, 2 landed on a slope steep enough to slide
  i32 ground;
  // blocked and died are this step's outputs, cleared each step; blocked: this step's ProcessCollisionGround had a wall change its step (fResult) or took an axis back
  // (bCollision), ActionMoverCollision.cpp:195-267
  b32 walk, has_dest, dest_x, dest_z, died, jump_latch, locked, blocked;
  // the walk key as the last ControlGround pass read it (s_bWalk2, WndWorldControlPlayer.cpp:526-544)
  b32 walk_key;
} FfMotion;

// One ControlGround pass: ahead and turn already resolved W-over-S and A-over-D, walk the walk key's level and clear a
// ClearDest from outside the movement keys (Escape, a menu). A ground click is not an input of the periodic pass: it is
// its own pass during the mouse message, ff_motion_click
typedef struct {
  i32 ahead, turn;
  b32 walk, jump, locked, clear;
} FfMotionInput;

typedef struct {
  void *context;
  v3 (*slide)(void *context, v3 knee, v3 probe);
  b32 (*height)(void *context, f32 x, f32 z, f32 *y);
  // CWorld::GetLandHeight's bilinear terrain, which only the camera samples (height when null)
  b32 (*land)(void *context, f32 x, f32 z, f32 *y);
  u32 (*attribute)(void *context, f32 x, f32 z);
  b32 (*land_slide)(void *context, f32 x, f32 z, v3 *out);
  // CWorld::IntersectObjLine2: the nearest static-object hit along from..to as a fraction of it
  b32 (*line)(void *context, v3 from, v3 to, f32 *t);
  // the static-object half of ProcessUnderCollision: the highest object face 1.5 m below from and its slide point
  // (zero for none)
  b32 (*under)(void *context, v3 from, f32 *top, v3 *slide);
  // GetOverHeightForPlayer's object: the hit along the 1 m from from straight up as a fraction of it
  b32 (*over)(void *context, v3 from, f32 *t);
  // ClipX / ClipZ: one axis (0 x, 2 z) kept inside the world; none when null
  f32 (*clip)(void *context, u32 axis, f32 value);
} FfMotionWorld;

// Elapsed time carries in whole 16 ms steps; clock holds the backlog in milliseconds. UpdateTime clamps it at
// 1000 ms and IsDrawTiming drops it once it gets there (timer.cpp:489-514); MAX_SKIP_FRAME 4 (timer.h:134) is
// defined but never used.
static u32 ff_motion_ticks(f32 *clock, f32 dt) {
  *clock += m_maxf(dt, 0) * 1000.0f;
  if (*clock >= 1000.0f) {
    *clock = 0;
    return 1;
  }
  u32 ticks = (u32)(*clock / FF_STEP_MS);
  *clock -= (f32)ticks * FF_STEP_MS;
  return ticks;
}

// CObj::SetAngle keeps 65536 steps of a turn (Obj.cpp:664)
static f32 ff_motion_angle(f32 degrees) {
  return (f32)((360.0 / 65536) * ((i32)(degrees * (65536 / 360.0)) & 65535));
}

static f32 ff_motion_heading(const FfMotion *m) {
  return m->angle * (M_PI / 180.0f);
}

// GetDegree(to, from) (Obj.h:287-303): the normalized offset's dot with the zero heading, acos in degrees, mirrored
// when the offset points to -x; a zero offset normalizes to zero and gives 90
static f32 ff_motion_degree(v3 from, v3 to) {
  f32 dx = to.x - from.x, dz = to.z - from.z;
  f32 len = m_sqrtf(dx * dx + dz * dz);
  f32 degrees = m_acosf(len > 0 ? dz / len : 0) * (180.0f / M_PI);
  return len > 0 && dx / len < 0 ? 360.0f - degrees : degrees;
}

static FfMotion ff_motion_start(v3 pos, f32 heading) {
  return (FfMotion){.pos = pos, .angle = ff_motion_angle(heading * (180.0f / M_PI)), .ground = 1};
}

// CMover::SetDestPos records which side of the destination the mover starts on (MoverMsg.cpp:98-101), compared in
// the native z, which is ours negated, so equality falls on the same side as the source
static void ff_motion_set_dest(FfMotion *m, v3 dest) {
  m->dest = dest;
  m->dest_x = m->pos.x - dest.x > 0;
  m->dest_z = dest.z - m->pos.z > 0;
  m->has_dest = true;
}

// CMover::ProcessMove under __BS_FIX_ARRIVEPOS_ALGO (MoverMove.cpp:360-389, 445-446): arrive once either axis has
// crossed and the destination lies behind the facing; otherwise TURNMOVE aims at whole degrees and runs forward
static void ff_motion_follow(FfMotion *m) {
  f32 dx = m->pos.x - m->dest.x, dz = m->pos.z - m->dest.z;
  f32 heading = ff_motion_heading(m);
  if (((dx > 0) != m->dest_x || (m->dest.z - m->pos.z > 0) != m->dest_z) &&
      dx * m_sinf(heading) + dz * m_cosf(heading) > 0) {
    m->has_dest = false;
    m->move = FF_MOVE_STAND;
    return;
  }
  // TURNMOVE takes GetDegree in whole degrees; a click on the spot gives 90 and runs a step first
  f32 degrees = ff_motion_degree(m->pos, m->dest);
  // OBJMSG_TURNMOVE is void while already running forward at the same whole degree (ActionMoverMsg.cpp:253-254)
  if (m->move == FF_MOVE_FORWARD && (i32)m->angle == (i32)degrees) return;
  m->angle = ff_motion_angle((f32)(i32)degrees);
  m->turn = 0;
  if (m->jump == FF_JUMP_NONE) m->move = FF_MOVE_FORWARD;
}

// ControlPlayer's messages for one step; they change the mover's state, which the next ff_motion_process acts on
// (CWndWorld::Process runs the world before ControlPlayer, WndWorld.cpp:8500, 8530-8557)
static void ff_motion_command(FfMotion *m, FfMotionInput in) {
  // mid-jump move, turn and jump messages are refused, so the move held at takeoff continues
  // (ActionMoverMsg.cpp:356, 404, 420, 437, 499; ControlGround sends no STAND while jumping, WndWorldControlPlayer.cpp:455)
  b32 jumping = m->jump != FF_JUMP_NONE;
  // a Space press held only between two client frames still sends OBJMSG_JUMP on the next one
  b32 jump = in.jump || m->jump_latch;
  m->jump_latch = false;
  // the walk key toggles OBJMSG_MODE_WALK/RUN on its down edge as this pass sees it, and the accepted message clears
  // the destination (WndWorldControlPlayer.cpp:526-553; ActionMoverMsg.cpp:1032-1043)
  if (in.walk && !m->walk_key) {
    m->walk = !m->walk;
    m->has_dest = false;
  }
  m->walk_key = in.walk;
  if (in.clear) m->has_dest = false;
  m->locked = in.locked;
  if (in.locked) {
    if (!jumping) m->move = FF_MOVE_STAND;
    m->turn = 0;
    return;
  }
  // only a message that returns 1 calls ClearDest (WndWorldControlPlayer.cpp:419-498, 548-553): FORWARD and
  // BACKWARD are refused mid-jump and redundant in the state they would set (ActionMoverMsg.cpp:355-416); with no
  // move key STAND goes only to a mover with no destination on the ground, and stops it without returning 1
  // (l.108-128); turns are refused mid-jump and redundant while held, STOP_TURN returns 1 only when it stops a
  // turn (l.419-456)
  b32 accepted = false;
  i32 move = in.ahead > 0 ? FF_MOVE_FORWARD : in.ahead < 0 ? FF_MOVE_BACK : FF_MOVE_STAND;
  if (in.ahead && !jumping && m->move != move) {
    m->move = move;
    accepted = true;
  } else if (!in.ahead && !m->has_dest && !jumping) {
    m->move = FF_MOVE_STAND;
  }
  if (in.turn ? !jumping && m->turn != in.turn : m->turn != 0) {
    m->turn = in.turn;
    accepted = true;
  }
  // OBJMSG_JUMP stops the turn and sets SJUMP1 but leaves the move state, so a run carries through the jump
  // (l.498-519)
  if (jump && !jumping) {
    m->jump = FF_JUMP_TAKEOFF;
    m->turn = 0;
    accepted = true;
  }
  if (accepted) m->has_dest = false;
}

// the avatar's CMover::Process for one 16 ms step: ProcessMove toward a destination, then CActionMover's state and
// collision; speed is propMover fSpeed in metres per step
static void ff_motion_process(FfMotion *m, f32 speed, const FfMotionWorld *w) {
  if (m->has_dest && !m->locked) ff_motion_follow(m);
  // FMOVE runs fSpeed and walks fSpeed/4; BMOVE backs at fSpeed/5 (ActionMoverState.cpp:194-257)
  f32 theta = ff_motion_heading(m);
  f32 step = m->move == FF_MOVE_FORWARD ? (m->walk ? speed / 4 : speed) : m->move == FF_MOVE_BACK ? -speed / 5 : 0;
  v3 delta = {m_sinf(theta) * step, 0, m_cosf(theta) * step};
  // LTURN/RTURN add 4 degrees a frame (ActionMoverState.cpp:349-356)
  if (m->turn) m->angle = ff_motion_angle(m->angle + 4.0f * (f32)m->turn);
  // SJUMP1..4 (ActionMoverState.cpp:370-426)
  switch (m->jump) {
  case FF_JUMP_TAKEOFF: m->jump = FF_JUMP_RISE; m->vy = 0.2f; break;
  case FF_JUMP_RISE: if (m->vy <= 0) m->jump = FF_JUMP_FALL; break;
  case FF_JUMP_FALL: if (m->ground) m->jump = FF_JUMP_LAND; break;
  case FF_JUMP_LAND: m->jump = FF_JUMP_NONE; break;
  }
  // gravity is off only while standing still on the ground and caps at 0.5 m a frame (ActionMover.cpp:277-298)
  b32 moved = delta.x != 0 || delta.z != 0;
  if (m->vy != 0 || moved) m->ground = 0;
  if (m->ground != 1) m->vy = m_maxf(m->vy - 0.005f, -0.5f);

  // ProcessCollisionGround (ActionMoverCollision.cpp:135-268): the knee-height probe is the step times COLL_TEST_DIR
  // 6.5, then each axis is added and taken back on a NOWALK or NOMOVE cell
  m->blocked = m->died = false;
  if (moved) {
    v3 test = v3_scale(delta, 6.5f);
    v3 probe = w->slide(w->context, (v3){m->pos.x, m->pos.y + 0.4f, m->pos.z}, test);
    m->blocked = probe.x != test.x || probe.z != test.z;
    delta = (v3){probe.x / 6.5f, 0, probe.z / 6.5f};
    m->pos.x += delta.x;
    if (w->clip) m->pos.x = w->clip(w->context, 0, m->pos.x);
    u32 attr = w->attribute(w->context, m->pos.x, m->pos.z);
    if (attr == FF_ATTR_NOWALK || attr == FF_ATTR_NOMOVE) {
      m->pos.x -= delta.x;
      m->blocked = true;
    }
    m->pos.z += delta.z;
    if (w->clip) m->pos.z = w->clip(w->context, 2, m->pos.z);
    attr = w->attribute(w->context, m->pos.x, m->pos.z);
    if (attr == FF_ATTR_NOWALK || attr == FF_ATTR_NOMOVE) {
      m->pos.z -= delta.z;
      m->blocked = true;
    } else if (attr == FF_ATTR_DIE) m->died = true;
  }
  // going down, a jump lands below the ground; otherwise the feet snap within 0.25 m, or the drop turns into SJUMP3
  // once it falls faster than 0.1 m a frame (ActionMoverCollision.cpp:280-360). Landing on terrain steeper than the
  // slide limit puts the feet at ProcessUnderCollision's slide point instead (l.331-338, WorldIntersect.cpp:1332-1379)
  // ProcessUnderCollision from 1 m above the feet: a static object above the terrain is the support, a slide never
  // ends below the terrain (WorldIntersect.cpp:1233-1385). A slide point off the prepared terrain is refused.
  if (m->vy < 0) {
    f32 h = m->pos.y, top;
    w->height(w->context, m->pos.x, m->pos.z, &h);
    f32 terrain = h;
    v3 slid = m->pos, object_slide;
    // a slide point at height zero is ProcessUnderCollision's no-slide value, for the terrain as for objects
    // (WorldIntersect.cpp:1356-1366, 1376-1379)
    b32 slide = w->land_slide && w->land_slide(w->context, m->pos.x, m->pos.z, &slid) && slid.y != 0;
    if (w->under && w->under(w->context, (v3){m->pos.x, m->pos.y + 1, m->pos.z}, &top, &object_slide) && top >= h) {
      h = top;
      slide = object_slide.y != 0;
      slid = object_slide;
      if (slide && slid.y < terrain) slid.y = terrain;
    }
    f32 support;
    if (slide && !w->height(w->context, slid.x, slid.z, &support)) slide = false;
    m->pos.y += m->vy;
    b32 land = false;
    if (m->jump == FF_JUMP_FALL) land = m->pos.y < h;
    else if (m->pos.y - 0.25f <= h) land = true;
    else if (m->vy < -0.1f) m->jump = FF_JUMP_FALL;
    if (land) {
      if (slide) m->pos = slid;
      else m->pos.y = h;
      m->ground = slide ? 2 : 1;
      m->vy = 0;
    }
  } else if (m->vy > 0) {
    // GetOverHeightForPlayer: the first static object 1 m above the head; a head that reaches it is held 1.5 m under it
    // and the rise stops at -0.01 (ActionMoverCollision.cpp:364-384, WorldIntersect.cpp:356-405)
    v3 head = {m->pos.x, m->pos.y + 1.5f, m->pos.z};
    f32 t, ceiling = 65535.0f;
    if (w->over && w->over(w->context, head, &t)) ceiling = head.y + t;
    m->pos.y += m->vy;
    if (m->pos.y + 1.5f > ceiling) {
      m->pos.y = ceiling - 1.5f;
      m->vy = -0.01f;
    }
  }
}

// The avatar's clip for its mover state. OBJMSG_JUMP plays MTI_JUMP1 once, SJUMP1-2 hold MTI_JUMP2, SJUMP3 MTI_JUMP3,
// and landing plays MTI_JUMP4 once; BMOVE is MTI_BACK and FMOVE WALK or RUN at once, but STAND swaps in MTI_STAND
// only after a one-play clip ends, so landing is true while a landing on the spot still plays MTI_JUMP4
// (ActionMoverState.cpp:41-75, 194-262, 370-409; ActionMoverMsg.cpp:516-519). loop is ANILOOP_LOOP.
static const char *ff_motion_clip(const FfMotion *m, b32 landing, b32 *loop) {
  *loop = false;
  switch (m->jump) {
  case FF_JUMP_TAKEOFF: return "MTI_JUMP1";
  case FF_JUMP_RISE: return "MTI_JUMP2";
  case FF_JUMP_FALL: return "MTI_JUMP3";
  case FF_JUMP_LAND: return "MTI_JUMP4";
  }
  if (m->move == FF_MOVE_STAND && landing) return "MTI_JUMP4";
  *loop = true;
  if (m->move == FF_MOVE_BACK) return "MTI_BACK";
  if (m->move == FF_MOVE_FORWARD) return m->walk ? "MTI_WALK" : "MTI_RUN";
  return "MTI_STAND";
}

// One client step in CWndWorld::Process order: the mover's world process, then ControlGround's commands, which the
// next step's process acts on (WndWorld.cpp:8500, 8530-8557). The playable step (ff_play_step) runs the same two
// phases with the swing and the monsters between them.
// ControlGround run during a left-button message, between world updates, with keys at their levels as of that message
// (WndBase.cpp:1324-1331; WndWorld.cpp:6989-6992, 7112): a held W or S drops the button and the click
// (__BS_ADJUST_SYNC, WndWorldControlPlayer.cpp:151-155); otherwise the click sets the destination before the move
// messages (l.299-334), so a W press or a Space already down still sends its message, which clears it (l.548-553).
// Returns false when the button was dropped.
static b32 ff_motion_click(FfMotion *m, FfMotionInput keys, v3 at) {
  b32 kept = !keys.ahead;
  if (kept) ff_motion_set_dest(m, at);
  ff_motion_command(m, keys);
  return kept;
}

static void ff_motion_step(FfMotion *m, FfMotionInput in, f32 speed, const FfMotionWorld *w) {
  ff_motion_process(m, speed, w);
  ff_motion_command(m, in);
}

#ifndef FF_MOTION_MARK
#define FF_MOTION_MARK
// a hit marker: the motion key that carries MA_HIT and that key's float frame m_fFrame (Bone.h:162-168)
typedef struct FfMotionMark {
  i32 key;
  f32 frame;
} FfMotionMark;
#endif

// The swing's CModel frame clock: m_fFrameOld and m_fFrameCurrent, the last key m_nFrameMax - 1, the per-step advance
// m_fPerSlerp times m_fAniSpeed, m_nPause and m_bEndFrame (Model.h:125-134, Model.cpp:13-55), and the clip's hit
// markers; fired is the key whose marker last called contact
typedef struct {
  b32 active, end, skill, hold;
  f32 old, frame, last, step;
  i32 pause, fired;
  const FfMotionMark *marks;
  u32 mark_count;
} FfSwing;

enum { FF_SWING_IDLE, FF_SWING_RUNNING, FF_SWING_RELEASED };

// CModel::SetMotion keeps the clip's rate to three decimals (ModelObject.cpp:579-582) and InitAnimate starts the old
// frame at -1 (Model.h:125-134)
static f32 ff_swing_rate(f32 rate, f32 speed) { return (f32)(i32)(rate * 1000.0f) / 1000.0f * speed; }

static FfSwing ff_swing_start(const FfMotionMark *marks, u32 mark_count, i32 frames, f32 rate, f32 speed, b32 skill) {
  return (FfSwing){.active = true, .skill = skill, .old = -1, .fired = -1, .last = (f32)(frames - 1),
                   .step = ff_swing_rate(rate, speed), .marks = marks, .mark_count = mark_count};
}

// CModel::FrameMove: no advance while paused; a one-play clip stops on its last key with the end flag set
static void ff_swing_advance(FfSwing *w) {
  if (w->pause) return;
  w->old = w->frame;
  w->frame += w->step;
  if (w->frame > w->last) {
    w->end = true;
    w->frame = w->last;
  }
}

// IsAttrHit: only the key under the current frame is read, and its marker hits when the last advance crossed it
// (Bone.h:162-168). Contact holds a basic swing 5 steps (MoverActEvent.cpp:1693-1696, both sides) and a skill 4 only
// where hold is set, the client's presentation (ActionMoverState.cpp:656-658 is __CLIENT); a key calls contact once.
static void ff_swing_hit(FfSwing *w, b32 (*contact)(void *context), void *context) {
  i32 key = (i32)w->frame;
  for (u32 i = 0; i < w->mark_count; ++i) {
    const FfMotionMark *k = &w->marks[i];
    if (k->key != key || key == w->fired || !(w->old < k->frame && k->frame <= w->frame)) continue;
    w->fired = key;
    b32 touched = contact(context);
    w->pause = w->skill ? (w->hold ? 4 : 0) : touched ? 5 : 0;
    return;
  }
}

// One step of the swing before FrameMove (Mover.cpp:3819, 3862): a melee skill lets go once the frame reaches 65% of
// the frame count, before its marker check (ProcessStateMeleeSkill, l.614-619); a basic swing lets go on the end
// flag the last advance left (l.809-814), and its caller checks that advance's marker afterwards unless it chains
// (l.953-954, 1080-1088). Either returns FF_SWING_RELEASED without advancing, so a chained swing can be started and
// advanced in the same step; otherwise the hit-stop counts down or the marker is checked, then the frame advances.
static i32 ff_swing_step(FfSwing *w, b32 (*contact)(void *context), void *context) {
  if (!w->active) return FF_SWING_IDLE;
  if (w->skill ? w->frame >= (w->last + 1) * 0.65f : w->end) {
    w->active = false;
    return FF_SWING_RELEASED;
  }
  if (w->pause > 0) --w->pause;
  else ff_swing_hit(w, contact, context);
  ff_swing_advance(w);
  return FF_SWING_RUNNING;
}

// CBackCamera in degrees: zoom 6 and m_fRoty -12 at start (Camera.cpp:116-121); locked is m_bLock, and crashed,
// recovering and length are m_bOld, m_bStart and m_fLength2 of the obstruction pull-in (Camera.cpp:393-425)
typedef struct {
  f32 zoom, rotx, roty;
  v3 offset;
  b32 locked, crashed, recovering;
  f32 length;
} FfCamera;

// the view frustum: CWorld::Projection's pi/4 vertical field and planes 0.5-0.01 to 512 (World3D.cpp:50-64, 84-88, 106)
#define FF_CAMERA_FOV 45.0f
#define FF_CAMERA_NEAR 0.49f
#define FF_CAMERA_FAR 512.0f

static FfCamera ff_camera_start(void) {
  return (FfCamera){.zoom = 6, .roty = -12};
}

// CBackCamera::Lock: a ground login locks the camera and turns it behind the mover (WndManager.cpp:3679-3683,
// Camera.cpp:91-103)
static void ff_camera_lock(FfCamera *c, f32 angle) {
  c->locked = true;
  c->rotx = -angle;
}

// CWndWorld::Process with the default CameraLock option: a held W, S, A or D without the right button puts the
// camera back behind the mover (WndWorld.cpp:8003-8009, HwOption.cpp:246)
static void ff_camera_recentre(FfCamera *c, f32 angle, b32 right_button, b32 wasd) {
  if (!right_button && wasd) c->rotx = -angle;
}

static f32 ff_camera_distance(const FfCamera *c) {
  return 4 + 2 * c->zoom;
}

// m_fCurRoty = m_fRoty + 4 * m_fZoom, at most 80 (Camera.cpp:250, 336-337)
static f32 ff_camera_pitch(const FfCamera *c) {
  return m_minf(c->roty + 4 * c->zoom, 80);
}

static void ff_camera_clamp_roty(FfCamera *c) {
  c->roty = m_maxf(m_minf(c->roty, 80 - 4 * c->zoom), -80);
}

static f32 ff_camera_wrap(f32 degrees) {
  return degrees > 360 ? degrees - 360 : degrees < 0 ? degrees + 360 : degrees;
}

// OnMouseWheel: 0.5 a notch within -1.5..7 under the default zoom limit (WndWorld.cpp:7346-7387, HwOption.cpp:262)
static void ff_camera_wheel(FfCamera *c, f32 notches) {
  if (notches < 0) c->zoom = m_maxf(c->zoom + 0.5f * notches, -1.5f);
  else if (notches > 0) c->zoom = m_minf(c->zoom + 0.5f * notches, 7);
}

// right drag at the default mouse speed, 0.2 degrees a pixel (WndWorld.cpp:7549-7584, HwOption.cpp:243)
static void ff_camera_drag(FfCamera *c, f32 dx, f32 dy) {
  c->rotx = ff_camera_wrap(c->rotx + dx * 0.2f);
  c->roty += dy * 0.2f;
  ff_camera_clamp_roty(c);
}

typedef struct {
  b32 left, right, up, down, page_up, page_down;
} FfCameraKeys;

// held keys each frame, one after another, each clamped on its own: arrows turn 4 and tilt 2 degrees, PageUp zooms in
// 0.6 down to no less than 0 and PageDown out 0.6 up to no more than 7, each bound only in its own direction, so
// PageDown after the wheel's -1.5 gives -0.9 (WndWorld.cpp:8690-8796); opposing tilts at a pitch limit do not cancel
static void ff_camera_keys(FfCamera *c, FfCameraKeys k) {
  if (k.left) c->rotx = ff_camera_wrap(c->rotx - 4.0f);
  if (k.right) c->rotx = ff_camera_wrap(c->rotx + 4.0f);
  if (k.up) {
    c->roty += 2.0f;
    ff_camera_clamp_roty(c);
  }
  if (k.down) {
    c->roty -= 2.0f;
    ff_camera_clamp_roty(c);
  }
  if (k.page_up) c->zoom = m_maxf(c->zoom - 0.6f, 0);
  if (k.page_down) c->zoom = m_minf(c->zoom + 0.6f, 7);
}

// an unlocked camera swings with the mover's angle less m_fCurRotx; a locked one ignores the mover's angle, so a
// click turn alone does not swing it (Camera.cpp:243-250, 351)
static f32 ff_camera_yaw(const FfCamera *c, f32 angle) {
  return ((c->locked ? 0 : angle) - c->rotx) * (M_PI / 180.0f);
}

// one world step: the offset eases 1/factor of the way to its goal (Camera.cpp:366-377), starting from the zero
// offset the camera is built with (Camera.cpp:13). The login update uses the default factor 15 (Camera.h:78,
// WndManager.cpp:3692), every ground step after it 4 (World.cpp:926-934).
static void ff_camera_frame(FfCamera *c, f32 angle, f32 factor) {
  f32 yaw = ff_camera_yaw(c, angle), pitch = ff_camera_pitch(c) * (M_PI / 180.0f), d = ff_camera_distance(c);
  v3 goal = {-m_sinf(yaw) * m_cosf(pitch) * d, m_sinf(pitch) * d, -m_cosf(yaw) * m_cosf(pitch) * d};
  c->offset = v3_add(c->offset, v3_scale(v3_sub(goal, c->offset), 1.0f / factor));
}

// the orbit centre is 0.9 m above the feet and the view aims 0.4 m higher (Camera.cpp:200, 381, 388)
static v3 ff_camera_eye(const FfCamera *c, v3 feet) {
  return v3_add(feet, v3_add((v3){0, 0.9f, 0}, c->offset));
}

static v3 ff_camera_target(v3 feet) {
  return v3_add(feet, (v3){0, 1.3f, 0});
}

// CWorld::CheckBound from the look-at point toward the eye: terrain in 0.1 m steps from 1 m out, a hit below the
// bilinear land height + 0.6, and the nearest static object's collision mesh on the segment; whichever is nearer wins
// (World3D.cpp:1658-1776; FindTouchTriLine defaults to the collision mesh, Object3D.h:360). Not ported: skipping
// translucent models, dynamic OT_CTRL objects after a static miss, the water surface + 0.3 and the terrain fallback
// outside the world (WorldIntersect.cpp:853-855, 891, 922-945; World3D.cpp:1671-1687, 1710-1721).
static b32 ff_camera_bound(const FfMotionWorld *w, v3 eye, v3 look, v3 *out, f32 *length) {
  v3 d = v3_sub(eye, look);
  f32 full = v3_length(d);
  *out = eye;
  *length = full;
  if (full <= 0) return false;
  v3 step = v3_scale(d, 0.1f / full), p = v3_add(look, v3_scale(step, 10));
  b32 land = false;
  b32 (*sample)(void *context, f32 x, f32 z, f32 *y) = w->land ? w->land : w->height;
  for (i32 i = 0; i < (i32)(full * 10); ++i) {
    p = v3_add(p, step);
    f32 h;
    if (sample(w->context, p.x, p.z, &h) && p.y < h + 0.6f) {
      land = true;
      break;
    }
  }
  f32 t = 1;
  b32 object = w->line && w->line(w->context, look, eye, &t);
  if (!land && !object) return false;
  v3 hit = p;
  if (object) {
    v3 o = v3_add(look, v3_scale(d, t));
    if (!land || v3_length(v3_sub(p, look)) >= v3_length(v3_sub(o, look))) hit = o;
  }
  *out = hit;
  *length = v3_length(v3_sub(hit, look));
  return true;
}

// the eye after obstruction: a blocked eye sits on the hit, and once clear it backs out 0.37 m a step
// (__CAM_FAST_RECOVER) along the look-at-to-eye line until it passes the clear distance (Camera.cpp:384-425)
static v3 ff_camera_view(FfCamera *c, v3 feet, const FfMotionWorld *w) {
  v3 eye = ff_camera_eye(c, feet), look = ff_camera_target(feet), out;
  f32 length;
  b32 crash = ff_camera_bound(w, eye, look, &out, &length);
  if (crash) c->length = length;
  if (c->crashed && !crash) c->recovering = true;
  if (c->recovering) {
    c->length += 0.37f;
    if (c->length > length) c->recovering = false;
    out = v3_add(look, v3_scale(v3_normalize(v3_sub(eye, look)), c->length));
  }
  c->crashed = crash;
  return out;
}

// The camera's part of one step after the world: the world's camera process eases the offset and pulls the eye in at
// obstructions (World.cpp:926-934), and only then do the arrow and page keys turn, tilt and zoom it, which the next
// step shows (WndWorld.cpp:8500, 8690-8796). Returns this step's eye.
static v3 ff_camera_update(FfCamera *c, f32 angle, v3 feet, FfCameraKeys keys, const FfMotionWorld *w) {
  ff_camera_frame(c, angle, 4);
  v3 eye = ff_camera_view(c, feet, w);
  ff_camera_keys(c, keys);
  return eye;
}

// ControlGround's move keys as held levels: W before S and A before D, else-if (WndWorldControlPlayer.cpp:140-155,
// 419-498); walk is the X toggle
static FfMotionInput ff_motion_keys(b32 w, b32 s, b32 a, b32 d, b32 walk, b32 jump) {
  return (FfMotionInput){.ahead = w ? 1 : s ? -1 : 0, .turn = a ? 1 : d ? -1 : 0, .walk = walk, .jump = jump};
}

// GetPickRay: the cursor through the projection's 1/_11 and 1/_22 tangents, turned into the view's basis with world
// up (vutil.cpp:591-608, World3D.cpp:106); returns the unit direction from the eye
static v3 ff_camera_pick_ray(v3 eye, v3 look, f32 width, f32 height, f32 x, f32 y) {
  f32 tan_half = m_tanf(FF_CAMERA_FOV * 0.5f * (M_PI / 180.0f));
  v3 forward = v3_normalize(v3_sub(look, eye));
  v3 right = v3_normalize(v3_cross(forward, (v3){0, 1, 0}));
  v3 up = v3_cross(right, forward);
  f32 sx = (2 * x / width - 1) * tan_half * (width / height), sy = -(2 * y / height - 1) * tan_half;
  return v3_normalize(v3_add(forward, v3_add(v3_scale(right, sx), v3_scale(up, sy))));
}

#endif
