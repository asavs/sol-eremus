#ifndef FLYFF_PLAY_INTERACT_H
#define FLYFF_PLAY_INTERACT_H

typedef struct {
  i32 mob;
  u64 coin;
  f32 origin_sq;
} FfPick;

enum { FF_INTERACT_IDLE, FF_INTERACT_PRESSED, FF_INTERACT_AUTO, FF_INTERACT_LOOT };
// next is m_pNextTargetObj, a monster clicked while auto-attack was on (WndWorld.cpp:6911-6915); dropped is the
// left button ControlGround let go of logically while it stays physically down (WndWorldControlPlayer.cpp:151-155)
typedef struct {
  u32 mode, mob_serial, next_serial;
  i32 mob, next;
  b32 has_next, dropped;
  u64 coin;
  f32 hold_at;
} FfInteraction;

static f32 ff_interact_box(aabb box, v3 origin, v3 dir, f32 limit) {
  f32 near = 0, far = limit;
  for (u32 axis=0; axis<3; axis++) {
    f32 p = V3_IDX(origin,axis), d = V3_IDX(dir,axis);
    f32 lo = V3_IDX(box.min,axis), hi = V3_IDX(box.max,axis);
    if (d == 0) {
      if (p < lo || p > hi) { far = -1; break; }
    } else {
      f32 a = (lo-p)/d, b = (hi-p)/d;
      near = m_maxf(near,m_minf(a,b));
      far = m_minf(far,m_maxf(a,b));
      if (far < near) break;
    }
  }
  return far >= near && near < limit ? near : limit;
}

typedef struct { Transform transform; aabb bounds; } FfPickInstance;

static b32 ff_draw_pick_instance(EcsWorld *ecs, RendererState *renderer, EcsEntity entity, FfPickInstance *out) {
  const EcsModelInstance *model = ecs_component_get(ecs,entity,EcsModelInstance);
  if (model) {
    const RendererModelInstance *r = renderer_model_instance(renderer,model->instance);
    if (!r || !r->visible || renderer_model_instance_culled(r)) return false;
    *out = (FfPickInstance){r->transform,r->world_bounds};
    return true;
  }
  const EcsSubMeshInstance *sub = ecs_component_get(ecs,entity,EcsSubMeshInstance);
  const RendererSubMeshInstance *r = sub ? renderer_submesh_instance(renderer,sub->instance) : NULL;
  const EcsVisibility *v = ecs_component_get(ecs,entity,EcsVisibility);
  if (!r || (v && !v->visible) || !(r->view_mask & renderer_main_view_mask(renderer))) return false;
  *out = (FfPickInstance){r->transform,r->world_bounds};
  return true;
}

// Model.cpp:104–142 tests top, native front, bottom, back, left and right; the first
// hit's parameter on the unnormalized view ray, not the nearest face, gates the pick.
static b32 ff_pick_oriented_box(const aabb *box, Transform tr, v3 origin, v3 ray, f32 limit) {
  if (!box || !tr.scale.x || !tr.scale.y || !tr.scale.z) return false;
  m4 world = m4_from_transform(tr);
  if (ff_interact_box(aabb_transform(*box,world),origin,ray,limit) >= limit) return false;
  m4 inv = m4_inv(world);
  v3 p = m4_mulv3(inv,origin,1), d = m4_mulv3(inv,ray,0);
  static const u8 axes[] = {1,2,1,2,0,0}, high[] = {1,1,0,0,0,1};
  for (u32 i=0; i<ARRAY_SIZE(axes); ++i) {
    u32 axis = axes[i], b = (axis+1)%3, c = (axis+2)%3;
    if (!V3_IDX(d,axis) || V3_IDX(box->min,b) >= V3_IDX(box->max,b) ||
        V3_IDX(box->min,c) >= V3_IDX(box->max,c)) continue;
    f32 v = high[i] ? V3_IDX(box->max,axis) : V3_IDX(box->min,axis);
    f32 t = (v - V3_IDX(p,axis))/V3_IDX(d,axis);
    v3 point = ray_at(p,d,t);
    if (t >= 0 && V3_IDX(point,b) >= V3_IDX(box->min,b) && V3_IDX(point,b) <= V3_IDX(box->max,b) &&
                  V3_IDX(point,c) >= V3_IDX(box->min,c) && V3_IDX(point,c) <= V3_IDX(box->max,c))
      return t < limit;
  }
  return false;
}

static b32 ff_interact_model(EcsWorld *ecs, RendererState *renderer, const FfModelInstance *model,
                             v3 origin, v3 ray, f32 limit) {
  if (!model->pick_box) return false;
  for (u32 j=0; j<model->count; j++) {
    FfPickInstance instance;
    if (ff_draw_pick_instance(ecs,renderer,model->draws[j].entity,&instance))
      return ff_pick_oriented_box(model->pick_box,instance.transform,origin,ray,limit);
  }
  return false;
}

static b32 ff_highlight_model(EcsWorld *ecs, RendererState *renderer, const FfModelInstance *model,
                              v3 position, v3 origin, v3 ray, f32 limit, f32 *nearest) {
  f32 d = v3_distancesq(position,origin);
  if (d >= *nearest || !ff_interact_model(ecs,renderer,model,origin,ray,limit)) return false;
  *nearest = d;
  return true;
}

static FfPick ff_interact_pick(FfPlay *p, EcsWorld *ecs, RendererState *renderer, v3 origin, v3 ray, f32 limit) {
  FfPick result = {.mob=-1,.origin_sq=FLT_MAX};
  for (u32 i=0; i<p->count; i++) {
    FfPlayMob *m = p->mobs+i;
    if (!ff_play_targetable(m)) continue;
    if (ff_highlight_model(ecs,renderer,&m->model,m->pos,origin,ray,limit,&result.origin_sq)) result.mob = (i32)i;
  }
  for (FfPlayCoin *c=p->coins; c; c=c->next) {
    if (!ff_play_coin_live(p,c)) continue;
    if (ff_highlight_model(ecs,renderer,&c->model,c->pos,origin,ray,limit,&result.origin_sq)) {
      result.mob = -1;
      result.coin = c->serial;
    }
  }
  return result;
}

static u64 ff_interact_ground_item(FfPlay *p, v3 point) {
  for (FfPlayCoin *c=p->coins; c; c=c->next) {
    f32 d = p->remote ? v3_distancesq(point,c->pos) : ff_play_xz(point,c->pos);
    if (ff_play_coin_live(p,c) && d < .8f*.8f) return c->serial;
  }
  return 0;
}

static void ff_interact_cancel(FfInteraction *i) {
  *i = (FfInteraction){.dropped = i->dropped};
}

// CWndWorld::OnKeyDown: a W, A, S or D press turns auto-attack off and nothing more; the command, a reserved skill and
// Space are left to ControlGround's held keys (WndWorld.cpp:7736-7740)
static void ff_interact_move_key(FfInteraction *i) {
  if (i->mode == FF_INTERACT_AUTO) i->mode = FF_INTERACT_IDLE;
}

// Escape with a target in focus, during its key message: SetObjFocus(NULL), ClearDest of both the object and the point
// destination, and auto-attack off (WndManager.cpp:3323-3360; Mover.h:1004-1011), so the next process has nothing to
// arrive at (MoverMove.cpp:352-355); an accepted swing plays on. With a next target queued, Escape drops only that
// (WndManager.cpp:3328-3334)
static void ff_play_escape(FfPlay *p, FfInteraction *i, FfMotion *m) {
  if (i->has_next) {
    i->has_next = false;
    return;
  }
  if (p->target < 0) return;
  p->target = p->cmd = p->cmd_target = -1;
  ff_interact_cancel(i);
  m->has_dest = false;
}

// WndWorld.cpp:6989-7001,7112; WndWorldControlPlayer.cpp:76,151-155,313-334,383-402,548-553.
static void ff_play_click_controls(FfPlay *p, FfInteraction *i, FfMotion *m, FfMotionInput keys, const v3 *free_move) {
  if (p->request_slot >= 0) return;
  if (!m->has_dest && (u32)p->cmd_target < p->count) {
    const FfPlayMob *object = &p->mobs[p->cmd_target];
    if (object->serial == p->cmd_serial && ff_play_targetable(object)) ff_motion_set_dest(m, object->pos);
  }
  if (keys.ahead || keys.turn || keys.jump) {
    ff_interact_move_key(i);
    p->cmd = -1;
  }
  keys.locked = keys.locked || ff_play_movement_locked(p);
  if (free_move) i->dropped = !ff_motion_click(m, keys, *free_move);
  else {
    i->dropped = keys.ahead != 0;
    ff_motion_command(m, keys);
  }
  if (!m->has_dest || (free_move && !i->dropped)) p->cmd_target = -1;
  if (i->dropped && i->mode == FF_INTERACT_LOOT) i->mode = FF_INTERACT_IDLE;
}

static void ff_play_ground_click(FfPlay *p, FfInteraction *i, FfMotion *m, FfMotionInput keys, v3 at) {
  ff_play_click_controls(p, i, m, keys, &at);
}

static void ff_interact_click(FfInteraction *i, FfPlay *p, FfPick hit) {
  i->dropped = false;
  // with auto-attack on, another monster becomes the next target and the focus stays (WndWorld.cpp:6378-6383, 6911-6915)
  if (i->mode == FF_INTERACT_AUTO && p->hp > 0 && !hit.coin && hit.mob >= 0 && hit.mob != p->target &&
      (u32)hit.mob < p->count && ff_play_targetable(&p->mobs[hit.mob])) {
    i->has_next = true;
    i->next = hit.mob;
    i->next_serial = p->mobs[hit.mob].serial;
    return;
  }
  ff_interact_cancel(i);
  if (p->hp <= 0) return;
  if (hit.coin) {
    i->mode = FF_INTERACT_LOOT;
    i->coin = hit.coin;
    p->target = -1;
    return;
  }
  if (hit.mob < 0 || (u32)hit.mob >= p->count || !ff_play_targetable(&p->mobs[hit.mob])) return;
  i->mode = p->target == hit.mob ? FF_INTERACT_AUTO : FF_INTERACT_PRESSED;
  i->mob = p->target = hit.mob;
  i->mob_serial = p->mobs[hit.mob].serial;
  i->hold_at = p->time + .5f;
}

static void ff_play_resolved_click(FfPlay *p, FfInteraction *i, FfMotion *m, FfMotionInput keys,
                                   FfPick hit, const v3 *free_move) {
  p->cmd = p->next_action = -1;
  ff_interact_click(i, p, hit);
  ff_play_click_controls(p, i, m, keys, free_move);
}

static b32 ff_interact_step(FfInteraction *i, FfPlay *p, b32 held, v3 *destination) {
  if (p->hp <= 0) ff_interact_cancel(i);
  if (i->mode == FF_INTERACT_IDLE) return false;
  if (i->mode == FF_INTERACT_LOOT) {
    for (FfPlayCoin *c=p->coins; c; c=c->next) {
      if (c->serial != i->coin || !ff_play_coin_live(p,c)) continue;
      if (ff_play_movement_locked(p)) return false;
      if (ff_play_coin_in_range(p,c)) {
        ff_play_take_coin(p,c);
        break;
      }
      *destination = c->pos;
      return true;
    }
    ff_interact_cancel(i);
    return false;
  }
  if (i->mob != p->target || (u32)i->mob >= p->count || !ff_play_targetable(&p->mobs[i->mob]) ||
      p->mobs[i->mob].serial != i->mob_serial) {
    ff_interact_cancel(i);
    return false;
  }
  if (i->mode == FF_INTERACT_PRESSED) {
    if (!held) { ff_interact_cancel(i); return false; }
    if (p->time < i->hold_at) return false;
  }
  // UseFocusObj refuses a jumping mover, then CMD_SetMeleeAttack an attack in progress (WndWorld.cpp:6197-6205,
  // 6248-6256, 8518-8526; MoverMsg.cpp:427-445)
  // and never over a skill command, the server's queued one included, arrived or not (GetCmd() != OBJACT_USESKILL,
  // WndWorld.cpp:8513)
  if (!p->jumping && !ff_play_movement_locked(p) && p->cmd == -1 && !p->bar_running) {
    // IsAttackAble's cancel of a running cast is all the attack does: no approach follows (Mover.cpp:6480-6489)
    b32 cancels = p->casting;
    ff_play_command(p,0);
    if (cancels) ff_interact_cancel(i), i->dropped = true;
  }
  return false;
}

// the local stand-in for OnUseSkill as the world window takes it: an accepted skill with a sword or knuckles, neither
// of them a self buff, turns auto-attack on under the default option (DPClient.cpp:3861-3888; HwOption.cpp:246-247;
// propSkill.txt:3, 51). Returns true if the skill started.
static b32 ff_interact_accept(FfInteraction *i, FfPlay *p) {
  if (!ff_play_accept(p)) return false;
  if (p->target >= 0 && i->mode != FF_INTERACT_AUTO) {
    i->mode = FF_INTERACT_AUTO;
    i->mob = p->target;
    i->mob_serial = p->mobs[p->target].serial;
  }
  return true;
}

// The avatar's animation layer at a render sample: the clip token, looping or not, and for a swing its frame on the
// simulated clock, hit-stop included (Model.cpp:13-31); seek is negative when the clip plays on its own clock.
// Remote, the server's HP decides death: MTI_DIE1 as long as it is 0, played from its start when this client saw the
// fall, else held at its last frame as ANILOOP_CONT leaves it (ActionMoverMsg.cpp:964-966, ActionMoverState.cpp:531-533);
// a swing outranks the struck reaction, which plays out its own clip
static CString ff_play_pose(const FfPlay *p, const FfMotion *m, b32 landing, b32 *loop, f32 *seek) {
  *loop = false;
  *seek = -1;
  if (p->remote && p->hp <= 0) {
    const FfMotionDef *die = ff_model_motion_def(ff_player_type, ff_player_spec.id, "MTI_DIE1");
    if (!p->fell && die) *seek = die->duration;
    return "MTI_DIE1";
  }
  if (p->swing.active && p->player_motion) *seek = (p->remote ? p->shown_frame : p->swing.frame) / 30.0f;
  if (p->remote && !p->swing.active && p->reaction && p->time < p->reaction_end) return p->reaction;
  return p->player_motion ? p->player_motion : (CString)ff_motion_clip(m, landing, loop);
}

// One 16 ms client step in CWndWorld::Process order: the world first (the avatar's CMover::Process, arrival at a
// commanded target before any movement, then the swing, its combo and the monsters), then one of three alternatives
// (WndWorld.cpp:8500-8557): a reserved skill; else, with the left button held or auto-attack on and no skill command,
// the general attack once auto-attack is on or the held press has timed out on a target, ControlPlayer when there is no
// target, and nothing while a press waits; else ControlPlayer, whose held W, S, A, D or Space turns auto-attack off and
// clears the command (WndWorldControlPlayer.cpp:383-402). Its messages act on the next step's process. held is the left
// button. Returns true when the avatar walked onto a DIE cell this step; DoDie belongs to the world server, so dying
// here is the local stand-in for its packet.
// an accepted attack takes the mover before its next process: ATKn sends STOP_TURN and STAND, an accepted melee skill
// clears the move state (ActionMoverMsg.cpp:640-648, 748-754), and both face the target and lock movement
static void ff_play_face(FfPlay *p, FfMotion *m) {
  if (!p->face) return;
  p->face = false;
  m->angle = ff_motion_angle(p->facing);
  m->turn = 0;
  m->locked = true;
  if (m->jump == FF_JUMP_NONE) m->move = FF_MOVE_STAND;
}

static b32 ff_play_step(FfPlay *p, FfInteraction *i, FfMotion *m, FfMotionInput in, b32 held, f32 speed,
                        const FfMotionWorld *w, EcsWorld *ecs, AssetSystem *assets) {
  if (!held) i->dropped = false;
  held = held && !i->dropped;
  i32 arrival = ff_play_arrive(p, m->pos);
  if (arrival == FF_ARRIVE_STOP) {
    m->has_dest = false;
    if (m->jump == FF_JUMP_NONE) m->move = FF_MOVE_STAND;
  } else if (p->cmd_target >= 0) {
    // SetDestObj: the process reads the object where it is now before it advances (MoverMove.cpp:400-446); once the
    // command is spent, a ClearDest from the messages (an accepted move key) has dropped the object as well
    v3 to = p->mobs[p->cmd_target].pos;
    if (arrival == FF_ARRIVE_NONE && p->cmd == -1 && !m->has_dest) p->cmd_target = -1;
    else if (!m->has_dest || m->dest.x != to.x || m->dest.z != to.z) ff_motion_set_dest(m, to);
  }
  ff_play_face(p, m);
  // ProcessMoveArrival returned before any TURNMOVE: the move state runs as it was, the destination kept
  b32 follow = m->has_dest;
  if (arrival == FF_ARRIVE_HOLD) m->has_dest = false;
  if (!p->remote) ff_motion_process(m, speed, w);
  if (arrival == FF_ARRIVE_HOLD) m->has_dest = follow;
  if (!p->remote) p->jumping = m->jump != FF_JUMP_NONE;
  p->chain = held || i->mode == FF_INTERACT_AUTO;
  i32 focus = p->target;
  ff_play_tick(p, ecs, assets, m->pos, FF_STEP_SECONDS);
  // the player's kill of the focus moves it to a queued next target and turns auto-attack off
  // (DPClient.cpp:1937-1948; WndWorld.cpp:6389-6419)
  if (focus >= 0 && p->target < 0 && p->hp > 0 && i->has_next) {
    if ((u32)i->next < p->count && p->mobs[i->next].serial == i->next_serial && ff_play_targetable(&p->mobs[i->next]))
      p->target = i->next;
    ff_interact_cancel(i);
  }
  ff_play_face(p, m);
  b32 died = !p->remote && m->died && p->hp > 0;
  m->died = false;
  if (died) {
    p->hp = 0;
    p->pending_slot = p->target = p->cmd = p->cmd_target = p->next_action = p->request_slot = -1;
    ff_play_player_reaction(p, "MTI_DIE1");
  }
  v3 to;
  b32 walk_to = false, control = false;
  if (p->next_action >= 0) {
    ff_play_use(p, p->next_action);
  } else if (p->request_slot >= 0) {
    // REQ_USESKILL outstanding: the general attack is guarded and ControlPlayer returns at once, so nothing is sent,
    // a jump included (WndWorld.cpp:8515-8536; WndWorldControlPlayer.cpp:76; ActionMoverMsg.cpp:509-518)
  } else if ((held || i->mode == FF_INTERACT_AUTO) && i->mode != FF_INTERACT_LOOT && p->cmd <= 0 && p->cmd != FF_PLAY_FOLLOW) {
    if (i->mode == FF_INTERACT_AUTO || (i->mode == FF_INTERACT_PRESSED && p->time >= i->hold_at)) {
      ff_interact_step(i, p, held, &to);
      control = i->mode == FF_INTERACT_IDLE;
    }
  } else {
    walk_to = ff_interact_step(i, p, held, &to);
    control = true;
    if (in.ahead || in.turn || in.jump) {
      ff_interact_move_key(i);
      if (i->mode == FF_INTERACT_LOOT) i->mode = FF_INTERACT_IDLE;
      p->cmd = -1;
      walk_to = false;
    }
  }
  if (walk_to && (!m->has_dest || m->dest.x != to.x || m->dest.z != to.z)) ff_motion_set_dest(m, to);
  in.locked = in.locked || ff_play_movement_locked(p);
  if (control) {
    b32 had_dest = m->has_dest;
    ff_motion_command(m, in);
    if (had_dest && !m->has_dest) p->cmd_target = -1;
  } else {
    m->locked = in.locked;
    if (in.clear) m->has_dest = false;
  }
  if (!p->remote) p->jumping = m->jump != FF_JUMP_NONE;
  return died;
}
#endif
