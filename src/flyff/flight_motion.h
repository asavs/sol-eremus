#ifndef FLYFF_FLIGHT_MOTION_H
#define FLYFF_FLIGHT_MOTION_H

// CActionMover in OBJSTAF_FLY: one shared step for the server and the owner's prediction. It reads the ride's
// propItem row and commands, never a client pose. Each 16 ms movement step is the client's frame: one ProcessAction,
// then ProcessCollision over that action's delta and SetPos (Mover.cpp:3819, 3884, 3902; ActionMover.cpp:172-202,
// 301-318). The world server's four actions to a collision (__X15) are its 15 Hz batching, not the mover's rule

#define FF_FLIGHT_MAX_Y 200.0f    // CWorld::m_fMaxHeight (World.cpp:90)
#define FF_FLIGHT_MIN_Y 85.0f     // CWorld::m_fMinHeight (World.cpp:91)
#define FF_FLIGHT_FRICTION 0.011f // FRIC_AIR (ActionMoverState2.cpp:17)
#define FF_FLIGHT_CLOUD 1         // WTYPE_CLOUD (landscape.h:41)

// FfFlight.flight_look: OBJSTA_LOOKUP raises the nose, OBJSTA_LOOKDOWN lowers it (ActionMoverState2.cpp:514-521)
enum { FF_FLIGHT_LOOK_NONE, FF_FLIGHT_LOOK_UP, FF_FLIGHT_LOOK_DOWN };
// FfFlight.flight_move: no move state (ClearState, or a STAND message turned away by a turn or swing), OBJSTA_STAND,
// OBJSTA_FMOVE (ActionMoverMsg2.cpp:37-52, 74-83)
enum { FF_FLIGHT_MOVE_NONE, FF_FLIGHT_MOVE_STAND, FF_FLIGHT_MOVE_FORWARD };

// CWorld::GetFullHeight (WorldIntersect.cpp:12-59): the static object whose model box (IsTouchOBB_Line, native frame)
// the 2000 m drop meets nearest is the only mesh tested (FindTouchTriLine under WORLDSERVER's __CPU_UTILDOWN_060502);
// otherwise the bilinear land height
static f32 ff_flight_height(v3 from, u32 side) {
  if (!ff_coll_ready) ff_collision_init();
  const v3 drop = {0, -2000.0f, 0};
  i32 nearest = -1;
  f32 best = 2;
  FfCollLinks links = {.at = from, .server = (side & FF_COLL_SERVER_MOVES) != 0};
  u32 i;
  while (ff_coll_next(&links, &i)) {
    const Transform *tr = &ff_coll_instances[i].transform;
    const FfCollModel *model = ff_coll_models + ff_coll_instances[i].model;
    quat inv = quat_conjugate(tr->rotation);
    v3 a = quat_rotate(inv, v3_sub(from, tr->position)), d = quat_rotate(inv, drop);
    a = (v3){a.x / tr->scale.x, a.y / tr->scale.y, -a.z / tr->scale.z};
    d = (v3){d.x / tr->scale.x, d.y / tr->scale.y, -d.z / tr->scale.z};
    v3 lo = {model->bound_lo.x, model->bound_lo.y, -model->bound_hi.z};
    v3 hi = {model->bound_hi.x, model->bound_hi.y, -model->bound_lo.z};
    f32 t;
    if (ff_coll_aabb_line(lo, hi, a, v3_add(a, d), &t) && t < best) nearest = (i32)i, best = t;
  }
  f32 t, land = 0;
  if (nearest >= 0 && ff_coll_mesh_line((u32)nearest, from, v3_add(from, drop), &t, NULL)) return from.y + t * drop.y;
  flyff_world_land_height(from.x, from.z, &land);
  return land;
}

// CWorld::ProcessCollisionReflection (WorldIntersect.cpp:629-674): the first static object in link order whose box and
// mesh the segment meets reflects the whole vector off that face, again from the same start, at most four times
static b32 ff_flight_reflect(v3 start, v3 *dir, u32 side) {
  if (!ff_coll_ready) ff_collision_init();
  for (u32 n = 0; n < 4; ++n) {
    FfCollLinks links = {.at = start, .server = (side & FF_COLL_SERVER_MOVES) != 0};
    v3 to = v3_add(start, *dir), normal = {0};
    b32 hit = false;
    u32 i;
    while (!hit && ff_coll_next(&links, &i)) {
      f32 t;
      hit = ff_coll_box_meets(i, start, to, side) && ff_coll_mesh_line(i, start, to, &t, &normal);
      if (!hit) continue;
      const Transform *tr = &ff_coll_instances[i].transform;
      normal = v3_normalize(quat_rotate(tr->rotation, (v3){normal.x * tr->scale.x, normal.y * tr->scale.y,
                                                           normal.z * tr->scale.z}));
      *dir = v3_sub(*dir, v3_scale(normal, 2 * v3_dot(*dir, normal)));
    }
    if (!hit) return n != 0;
  }
  return true;
}

// ProcessFlyMove without turbo (ActionMoverState2.cpp:343-437): thrust along the heading and pitch, doubled with a
// 0.985 brake against a heading 50.7 degrees or more off the drift, added only under 0.3 a step; FRIC_AIR every step,
// and a stopped ride under 0.0002 comes to rest
static v3 ff_flight_velocity(v3 delta, f32 yaw, f32 pitch, f32 power) {
  if (power > 0) {
    f32 x = pitch * (M_PI / 180.0f), along = m_cosf(x) * power;
    v3 acc = {m_sinf(yaw) * along, -m_sinf(x) * power, m_cosf(yaw) * along};
    if (v3_dot(delta, delta) > 0.01f && v3_dot(v3_normalize(delta), v3_normalize(acc)) < 0.633319f) {
      acc = v3_scale(acc, 2.0f);
      delta = v3_scale(delta, 0.985f);
    }
    if (v3_dot(delta, delta) < 0.3f * 0.3f) delta = v3_add(delta, acc);
  }
  delta = v3_scale(delta, 1.0f - FF_FLIGHT_FRICTION);
  return power == 0 && v3_dot(delta, delta) < 0.0002f * 0.0002f ? (v3){0} : delta;
}

// ProcessCollisionFly's height clamp (ActionMoverCollision.cpp:106-125): the ceiling first, then the cloud floor where
// a cloud patch has no solid height under it, else the GetFullHeight sample
static f32 ff_flight_bound(f32 y, f32 height, b32 cloud) {
  if (y > FF_FLIGHT_MAX_Y) return FF_FLIGHT_MAX_Y;
  if (cloud && height == 0.0f) return m_maxf(y, FF_FLIGHT_MIN_Y);
  return m_maxf(y, height);
}

// ProcessCollisionFly (ActionMoverCollision.cpp:21-125) over the action's delta: the client reflects it whole (the
// quarter is #ifdef __WORLDSERVER, :38-40), stretched to at least 0.65, and keeps 0.7 of the reflection as the new
// velocity; then Y, X (NOMOVE takes it back) and Z (NOMOVE takes Z back, NOFLY the whole step) inside the world clip.
// Returns Z's terrain attribute
static u32 ff_flight_collide(FfBody *body, FfFlight *f, u32 side) {
  v3 delta = f->flight_delta, pos = body->pos, start = {pos.x, pos.y + 0.5f, pos.z};
  v3 probe = delta;
  f32 length = v3_length(probe);
  if (length > 0.001f) {
    f32 stretch = length < 0.65f ? 0.65f / length : 1.0f;
    probe = v3_scale(probe, stretch);
    if (ff_flight_reflect(start, &probe, side)) f->flight_delta = delta = v3_scale(probe, 0.7f / stretch);
  }
  pos.y += delta.y;
  pos.x = flyff_world_clip(0, pos.x + delta.x);
  if (flyff_world_attribute(pos.x, pos.z) == FF_ATTR_NOMOVE) pos.x -= delta.x;
  pos.z = flyff_world_clip(2, pos.z + delta.z);
  u32 attr = flyff_world_attribute(pos.x, pos.z);
  if (attr == FF_ATTR_NOMOVE) pos.z -= delta.z;
  else if (attr == FF_ATTR_NOFLY) pos = v3_sub(pos, delta);
  f32 height = ff_flight_height((v3){pos.x, pos.y + 1.0f, pos.z}, side);
  pos.y = ff_flight_bound(pos.y, height, flyff_world_cloud(pos.x, pos.z));
  body->pos = pos;
  return attr;
}

// a ride put on or taken off (OBJMSG_MODE_FLY / OBJMSG_MODE_GROUND, ActionMoverMsg.cpp:1044-1102,
// ActionMoverMsg2.cpp:271-302): ClearState stops the walk, turn, jump and destination, propulsion stops, the nose
// levels (SetAngleX(0)) and a dismounted mover falls from where it was
static void ff_flight_mount(FfBody *body, FfStride *s, FfFlight *f, u32 ride) {
  s->move = FF_MOVE_STAND, s->jump = FF_JUMP_NONE, s->turn = 0, s->ground = 0, s->vy = 0;
  s->flags &= ~(FF_STRIDE_DEST | FF_STRIDE_DEST_X | FF_STRIDE_DEST_Z | FF_STRIDE_LATCH);
  f->flight_item = ride;
  f->flight_on = f->flight_thrust = f->flight_look = f->flight_attr = 0;
  f->flight_move = FF_FLIGHT_MOVE_NONE;
  f->flight_delta = (v3){0};
  body->flight_pitch = 0;
}

// what one tick's input commands, as CWndWorld::ControlFlying sends it (WndWorldControlPlayer.cpp:672-732, 838-918):
// the pass begins with FORWARD or STAND from the propulsion it holds, each Space press toggles ACC_START/ACC_STOP
// (a start also sends FORWARD), a mouse move turns yaw by -dx/2 and pitch by dy/4 (held at 45 in its direction),
// W looks down only above GetFullHeight (otherwise the look held continues), S looks up, A over D turns.
// In flight STAND drops FMOVE but stops there while a swing or the last pass's turn holds (ActionMoverMsg2.cpp:37-52);
// ProcessState2 sets m_fAccPower only from a move state, so thrust carries on until STAND lands
// (ActionMoverState2.cpp:468-478; ActionMover.cpp:241-244)
static void ff_flight_command(FfBody *body, FfStride *s, FfFlight *f, u32 keys, u32 presses, i32 dx, i32 dy, u32 side) {
  if (f->flight_on || presses) f->flight_move = FF_FLIGHT_MOVE_FORWARD;
  else {
    if (f->flight_move == FF_FLIGHT_MOVE_FORWARD) f->flight_move = FF_FLIGHT_MOVE_NONE;
    if (!(s->flags & FF_STRIDE_SWING) && !s->turn) f->flight_move = FF_FLIGHT_MOVE_STAND;
  }
  if (f->flight_move != FF_FLIGHT_MOVE_NONE) f->flight_thrust = f->flight_move == FF_FLIGHT_MOVE_FORWARD;
  f->flight_on ^= presses & 1u;
  dx = MIN(MAX(dx, -360), 360), dy = MIN(MAX(dy, -360), 360);
  if (dx) s->angle = ff_motion_angle(s->angle - (f32)dx / 2.0f);
  f32 add = (f32)dy / 4.0f, pitch = body->flight_pitch + add;
  if (add > 0 && pitch > 45.0f) pitch = 45.0f;
  else if (add < 0 && pitch < -45.0f) pitch = -45.0f;
  body->flight_pitch = pitch;
  if (keys & FF_KEY_AHEAD) {
    if (ff_flight_height(body->pos, side) < body->pos.y) f->flight_look = FF_FLIGHT_LOOK_DOWN;
  } else f->flight_look = keys & FF_KEY_BACK ? FF_FLIGHT_LOOK_UP : FF_FLIGHT_LOOK_NONE;
  s->turn = keys & FF_KEY_LEFT ? 1 : keys & FF_KEY_RIGHT ? -1 : 0;
}

// one ProcessAction in flight: ProcessState2's FMOVE/STAND power (fFlightSpeed * 0.75), turn (fFlightLRAngle sent as
// a whole hundredth, 2.5 times without propulsion) and look (fFlightTBAngle inside +-45) before ProcessFlyMove
// (ActionMoverState2.cpp:464-521; ActionMoverMsg2.cpp:85-103; WndWorldControlPlayer.cpp:826-835, 862-878)
static void ff_flight_step(FfBody *body, FfStride *s, FfFlight *f, const FfItemProp *ride, u32 side) {
  if (s->turn) {
    f32 turn = (f32)(i32)(ride->flight_lr_angle * 100.0f) / 100.0f * (f->flight_on ? 1.0f : 2.5f);
    s->angle = ff_motion_angle(s->angle + turn * (f32)s->turn);
  }
  if (f->flight_look == FF_FLIGHT_LOOK_UP && body->flight_pitch > -45.0f) body->flight_pitch -= ride->flight_tb_angle;
  else if (f->flight_look == FF_FLIGHT_LOOK_DOWN && body->flight_pitch < 45.0f) body->flight_pitch += ride->flight_tb_angle;
  body->yaw = s->angle * (M_PI / 180.0f);
  f->flight_delta = ff_flight_velocity(f->flight_delta, body->yaw, body->flight_pitch,
                                       f->flight_thrust ? ride->flight_speed * 0.75f : 0.0f);
  if (f->flight_thrust || v3_dot(f->flight_delta, f->flight_delta) != 0) f->flight_attr = ff_flight_collide(body, f, side);
}

#endif
