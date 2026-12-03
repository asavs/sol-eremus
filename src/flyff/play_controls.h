#ifndef FLYFF_PLAY_CONTROLS_H
#define FLYFF_PLAY_CONTROLS_H

static void ff_game_cue(void *context, u32 actor, i32 cue, CString motion, u32 attacker) {
  FlyffRuntime *s = context;
  if (cue == FF_CUE_LEVEL) {
    ff_media_level(&s->media);
    log_info("Flaris: level %; % stat points", fmt_i32(s->play.level), fmt_i32(s->play.stat_points));
    return;
  }
  if (motion && cue == FF_CUE_ATTACK && actor == ff_player_spec.id) {
    ff_media_combat_timed(&s->media, actor, motion, s->play.motion_speed, 0);
  } else if (motion) ff_media_combat(&s->media, actor, motion);
  if (cue == FF_CUE_HIT) {
    if (attacker == ff_player_spec.id) ff_media_impact(&s->media, s->play.weapon_id);
    else ff_media_mob_impact(&s->media, attacker);
  }
}

// IntersectObjLine(NULL, start, end, FALSE, FALSE) between the actors before a skill request (MoverMove.cpp:83-87):
// the first touching face of a static object's collision mesh; retail walks only unculled objects, nearest first
static b32 ff_play_line_blocked(void *context, v3 from, v3 to) {
  f32 t;
  return ff_collision_line(from, to, &t);
}

static void ff_play_start_session(FlyffRuntime *s, b32 assist) {
  s->play = (FfPlay){0};
  s->hud = (FfPlayHud){0};
  s->queued = (FfMotionInput){0};
  s->interact = (FfInteraction){0};
  s->player_seq = 0;
  ff_play_init(&s->play, s->assets);
  ff_play_preset(&s->play, assist);
  s->play.on_cue = ff_game_cue;
  s->play.cue_context = s;
  s->play.line_blocked = ff_play_line_blocked;
  s->focus = ff_play_start;
  flyff_world_height(s->focus.x, s->focus.z, &s->focus.y);
  s->play.position = s->focus;
  s->motion = ff_motion_start(s->focus, s->heading);
  s->cam = ff_camera_start();
  ff_camera_lock(&s->cam, s->motion.angle);
  ff_camera_frame(&s->cam, s->motion.angle, 15);
  s->eye = ff_camera_view(&s->cam, s->focus, &ff_motion_world);
  ff_applets_attach(&s->applets, &s->hud);
  ff_applets_start(&s->applets);
  ff_npcs_init(&s->town);
  if (!ff_coll_ready) ff_collision_init();
  ff_tutorial_start(&s->tutorial, 1, 0, assist ? 2 : 0, 0);
  log_info("Flaris: % session; % native respawn groups", fmt_cstr(assist ? "Assist training" : "Vagrant"),
           fmt_u32(FF_SPAWN_SPEC_COUNT));
}

static f32 ff_play_ray_bounds(v3 origin, v3 dir, aabb bounds, f32 limit) {
  f32 near = 0, far = limit;
  for (u32 axis = 0; axis < 3; axis++) {
    f32 p = V3_IDX(origin,axis), d = V3_IDX(dir,axis);
    f32 lo = V3_IDX(bounds.min,axis), hi = V3_IDX(bounds.max,axis);
    if (d == 0) {
      if (p < lo || p > hi) return -1;
    } else {
      f32 a = (lo-p)/d, b = (hi-p)/d;
      near = m_maxf(near, m_minf(a,b));
      far = m_minf(far, m_maxf(a,b));
      if (far < near) return -1;
    }
  }
  return near;
}

static i32 ff_play_pick_mob(FlyffRuntime *s, v3 origin, v3 dir, f32 limit) {
  i32 target = -1;
  for (u32 i = 0; i < s->play.count; ++i) {
    FfPlayMob *m = s->play.mobs+i;
    if (!ff_play_targetable(m)) continue;
    for (u32 j=0; j<m->model.count; j++) {
      const EcsModelInstance *draw = ecs_component_get(s->ecs,m->model.draws[j].entity,EcsModelInstance);
      const RendererModelInstance *instance = draw ? renderer_model_instance(s->renderer,draw->instance) : NULL;
      if (!instance || !instance->visible || renderer_model_instance_culled(instance)) continue;
      f32 t = ff_play_ray_bounds(origin,dir,instance->world_bounds,limit);
      if (t >= 0 && t < limit) { target = (i32)i; limit = t; }
    }
  }
  return target;
}

static i32 ff_play_next_target(FlyffRuntime *s) {
  FfPlay *p = &s->play;
  i32 first = -1, next = -1, previous = p->target;
  f32 nearest = FLT_MAX, after = FLT_MAX;
  f32 start = previous >= 0 && (u32)previous < p->count && ff_play_targetable(p->mobs+previous)
      ? v3_distancesq(s->focus,p->mobs[previous].pos) : -1;
  for (u32 i = 0; i < p->count; i++) {
    if (!ff_play_targetable(p->mobs+i)) continue;
    f32 d = v3_distancesq(s->focus,p->mobs[i].pos);
    if (d < nearest) { nearest = d; first = (i32)i; }
    if ((d > start || (d == start && (i32)i > previous)) && d < after) { after = d; next = (i32)i; }
  }
  return next >= 0 ? next : first;
}

static void ff_play_controls(FlyffRuntime *s, AppMemory *memory, b32 tutorial_over) {
  InputSystem *in = &s->input;
  FfPlay *p = &s->play;
  for (u32 i=0; i<KEY_MAX; i++) {
    if (in->buttons[i].pressed_this_frame) { ff_media_audio_gesture(&s->media); break; }
  }
  // OnKeyDown runs m_SkillTimer's pacing and OnKeyUp stops it; the frame's last key message decides
  // (WndWorld.cpp:7734, 7756)
  for (u32 i = 0; i < memory->input_events.len; ++i) {
    const AppInputEvent *e = &memory->input_events.events[i];
    if (e->type != INPUT_EVENT_KEYDOWN && e->type != INPUT_EVENT_KEYUP) continue;
    if (e->key.type == MOUSE_LEFT || e->key.type == MOUSE_RIGHT || e->key.type == MOUSE_MIDDLE ||
        e->key.type == MOUSE_4 || e->key.type == MOUSE_5) continue;
    p->skill_timer_stop = e->type == INPUT_EVENT_KEYUP;
  }
  if (in->buttons[KEY_F10].pressed_this_frame) s->hud.confirm_reset = !s->hud.confirm_reset;
  if (in->buttons[KEY_ESCAPE].pressed_this_frame) {
    s->hud.confirm_reset = false;
    ff_play_escape(p, &s->interact, &s->motion);
  }
  if (in->buttons[KEY_ENTER].pressed_this_frame) {
    if (s->hud.confirm_reset) {
      b32 assist = !p->assist;
      ff_equipment_release(s->ecs,s->assets,&s->equipped);
      ff_play_destroy(p,s->ecs,s->assets);
      ff_play_start_session(s,assist);
    } else if (p->hp <= 0) {
      ff_play_revive(p);
      s->focus = ff_play_revival;
      flyff_world_height(s->focus.x,s->focus.z,&s->focus.y);
      s->queued = (FfMotionInput){0};
      s->motion = ff_motion_start(s->focus, s->heading);
    }
  }
  if (in->buttons[KEY_TAB].pressed_this_frame && p->hp > 0) {
    p->target = ff_play_next_target(s);
    ff_interact_cancel(&s->interact);
    s->queued.clear = true;
    if (p->target >= 0)
      log_info("Flaris: targeting % (level %)", fmt_cstr(p->mobs[p->target].name),fmt_i32(p->mobs[p->target].level));
  }
  if ((in->buttons[MOUSE_RIGHT].is_pressed && (in->mouse_delta.x || in->mouse_delta.y)) ||
      in->buttons[KEY_LEFT].is_pressed || in->buttons[KEY_RIGHT].is_pressed)
    ff_tutorial_event(&s->tutorial, 1, 0, NULL);
  if (in->scroll_delta.y || in->buttons[KEY_PAGE_UP].is_pressed || in->buttons[KEY_PAGE_DOWN].is_pressed)
    ff_tutorial_event(&s->tutorial, 2, 0, NULL);
  if (in->buttons[KEY_SPACE].pressed_this_frame) ff_tutorial_event(&s->tutorial, 3, 32, NULL);
  if (in->buttons[KEY_W].is_pressed || in->buttons[KEY_S].is_pressed)
    ff_tutorial_event(&s->tutorial, 6, 0, NULL);
  if (in->buttons[MOUSE_LEFT].pressed_this_frame && !tutorial_over && !s->hud.confirm_reset && p->hp > 0 &&
      !ff_play_hud_over(in,memory->canvas_width,memory->canvas_height,s->hud.hidden)) {
    ff_play_hud_interrupt(&s->hud);
    p->cmd = p->cmd_target = p->next_action = -1;
    v3 origin, dir, hit;
    // ControlPlayer during this message reads each key as the messages before it left it
    const AppInputEvents *events = &memory->input_events;
    u32 at = ff_key_down_message(events, MOUSE_LEFT);
    FfMotionInput keys = ff_motion_keys(ff_key_at(&s->keys, events, KEY_W, at), ff_key_at(&s->keys, events, KEY_S, at),
                                        ff_key_at(&s->keys, events, KEY_A, at), ff_key_at(&s->keys, events, KEY_D, at),
                                        ff_key_at(&s->keys, events, KEY_X, at),
                                        ff_key_at(&s->keys, events, KEY_SPACE, at));
    origin = s->camera.pos;
    dir = ff_camera_pick_ray(origin, ff_camera_target(s->focus), (f32)memory->canvas_width,
                             (f32)memory->canvas_height, in->mouse_pos.x, in->mouse_pos.y);
    // the retail far plane, not the render camera's longer draw distance (World3D.cpp:106)
    b32 ground = flyff_ground_click(origin,dir,FF_CAMERA_FAR,&hit);
    f32 limit = ground ? v3_length(v3_sub(hit,origin)) : s->camera.far_plane;
    FfPick pick = ff_interact_pick(p,s->ecs,s->renderer,origin,dir,limit);
    // a Penya pile is a few centimetres tall, so a click on the ground beside it also takes it
    for (FfPlayCoin *c=p->coins; ground && pick.mob < 0 && !pick.coin && c; c=c->next)
      if (ff_play_coin_live(p,c) && ff_play_xz(hit,c->pos) < .8f*.8f) pick.coin = c->serial;
    f32 npc_limit = limit;
    i32 npc = pick.mob < 0 && !pick.coin ? ff_npc_pick(&s->field,s->ecs,s->renderer,origin,dir,&npc_limit) : -1;
    if (npc >= 0) {
      ff_interact_cancel(&s->interact);
      FfAppletRect bound = ff_npc_screen_bounds(s->ecs,s->renderer,ff_npc_instance(&s->field,&ff_npcs[npc]),&s->camera,
                                                (f32)memory->canvas_width,(f32)memory->canvas_height);
      // in range ShowMoverMenu calls ClearDest; out of range SetDestObj walks to the NPC
      b32 walk_to = !ff_npc_click(&s->town,&s->applets,s->ui,npc,s->focus,!p->assist,bound);
      if (walk_to) ff_play_ground_click(p,&s->interact,&s->motion,keys,ff_npcs[npc].position);
      s->queued.clear = !walk_to;
      if (walk_to) {
        log_info("Flaris: npc click -> walk to %", fmt_cstr(ff_npcs[npc].key));
      }
      goto clicked;
    }
    ff_interact_click(&s->interact,p,pick);
    b32 walk_to = s->interact.mode == FF_INTERACT_IDLE && ground;
    if (walk_to) {
      ff_play_ground_click(p,&s->interact,&s->motion,keys,hit);
      s->queued.clear = false;
    }
    if (s->interact.mode == FF_INTERACT_LOOT) {
      log_info("Flaris: coin click -> collect");
    } else if (s->interact.mode == FF_INTERACT_AUTO) {
      log_info("Flaris: monster click -> auto attack %", fmt_cstr(p->mobs[s->interact.mob].name));
    } else if (s->interact.mode == FF_INTERACT_PRESSED) {
      log_info("Flaris: monster click -> % (level %) at % m", fmt_cstr(p->mobs[s->interact.mob].name),
               fmt_i32(p->mobs[s->interact.mob].level),
               fmt_i32((i32)v3_length(v3_sub(p->mobs[s->interact.mob].pos,s->focus))));
    } else if (walk_to) {
      ff_tutorial_event(&s->tutorial, 5, 0, NULL);
      log_info("Flaris: land click -> walk to %,%", fmt_i32((i32)hit.x), fmt_i32((i32)hit.z));
      f32 hx0 = hit.y, hx1 = hit.y, hz0 = hit.y, hz1 = hit.y;
      flyff_world_height(hit.x - 0.5f, hit.z, &hx0);
      flyff_world_height(hit.x + 0.5f, hit.z, &hx1);
      flyff_world_height(hit.x, hit.z - 0.5f, &hz0);
      flyff_world_height(hit.x, hit.z + 0.5f, &hz1);
      ff_effects_move_mark(&s->effects, s->ecs, s->renderer, hit, v3_normalize((v3){hx0 - hx1, 1, hz0 - hz1}));
    } else {
      log_info("Flaris: click missed terrain");
    }
  }
clicked:
  // a move key's press only turns auto-attack off; held move keys and Space clear the command in the step's
  // ControlPlayer (WndWorld.cpp:7736-7740; WndWorldControlPlayer.cpp:383-402)
  if (in->buttons[KEY_W].pressed_this_frame || in->buttons[KEY_S].pressed_this_frame ||
      in->buttons[KEY_A].pressed_this_frame || in->buttons[KEY_D].pressed_this_frame)
    ff_interact_move_key(&s->interact);
  // the steps after this frame's messages read each key as its last message left it
  b32 w = s->keys.down[KEY_W], back = s->keys.down[KEY_S];
  b32 left = s->keys.down[KEY_A], right = s->keys.down[KEY_D];
  // A is LTURN (+4 degrees a frame) and D is RTURN; there is no strafe without __Y_INTERFACE_VER3
  // X is read as a level by ControlGround itself, so a tap between two passes is never seen
  FfMotionInput input = ff_motion_keys(w, back, left, right, s->keys.down[KEY_X] && !s->hud.confirm_reset,
                                       s->keys.down[KEY_SPACE]);
  b32 was_walk = s->motion.walk;
  if (in->buttons[KEY_SPACE].pressed_this_frame) s->motion.jump_latch = true;
  s->motion.pos = s->focus;
  FfCameraKeys cam_keys = {s->keys.down[KEY_LEFT], s->keys.down[KEY_RIGHT],
                           s->keys.down[KEY_UP], s->keys.down[KEY_DOWN],
                           s->keys.down[KEY_PAGE_UP], s->keys.down[KEY_PAGE_DOWN]};
  i32 was_jump = s->motion.jump;
  u32 before_kills = p->kills;
  input.locked = s->hud.confirm_reset;
  // shortcuts only command or reserve here; whatever they start starts inside a step
  if (!s->hud.confirm_reset) {
    ff_play_hud_input(&s->hud,p,in,memory->canvas_width,memory->canvas_height);
    if (s->hud.approach) {
      s->hud.approach = false;
      ff_interact_click(&s->interact,p,(FfPick){.mob=p->target});
    }
  }
  b32 wasd = w || back || left || right, dragging = s->keys.down[MOUSE_RIGHT];
  for (u32 ticks = ff_motion_ticks(&s->motion_clock, memory->dt); ticks; --ticks) {
    ff_camera_recentre(&s->cam, s->motion.angle, dragging, wasd);
    input.clear = s->queued.clear;
    s->queued.clear = false;
    // no server in this build: a skill request is accepted before the next step, the earliest OnUseSkill could land
    ff_interact_accept(&s->interact, p);
    ff_play_hud_step(&s->hud, p);
    if (ff_play_step(p, &s->interact, &s->motion, input, s->keys.down[MOUSE_LEFT], ff_player_spec.speed,
                     &ff_motion_world, s->ecs, s->assets))
      log_info("Flaris: entered a HATTR_DIE cell");
    s->eye = ff_camera_update(&s->cam, s->motion.angle, s->motion.pos, cam_keys, &ff_motion_world);
    // MTI_JUMP4 plays once at 0.5 frames a step and ends on the step its frame passes the last key (Model.cpp:13-55)
    if (s->motion.jump == FF_JUMP_LAND) {
      const FfMotionDef *land = ff_model_motion_def(ff_player_type, ff_player_spec.id, "MTI_JUMP4");
      s->landing = land ? (i32)(m_roundf(land->duration * 30) / 0.5f) + 1 : 0;
    } else if (s->landing > 0) {
      --s->landing;
    }
  }
  s->focus = s->motion.pos;
  if (was_jump == FF_JUMP_NONE && s->motion.jump != FF_JUMP_NONE) log_info("Flaris: jump");
  if (was_walk != s->motion.walk) log_info("Flaris: %", fmt_cstr(s->motion.walk ? "walk" : "run"));
  s->heading = ff_motion_heading(&s->motion);
  s->navigating = s->motion.has_dest;
  flyff_world_update(s->ecs,s->assets,&s->field,s->focus);
  report_first_window(s);
  if (before_kills != p->kills)
    log_info("Flaris: kills %, earned XP %, player HP %/%",fmt_u32(p->kills),fmt_i64(p->earned_xp),
             fmt_i32(p->hp),fmt_i32(p->max_hp));
  if (!s->hud.confirm_reset) {
    for (i32 i=0; i<4; i++) {
      if ((in->buttons[KEY_LEFT_SHIFT].is_pressed || in->buttons[KEY_RIGHT_SHIFT].is_pressed) &&
          in->buttons[KEY_1+i].pressed_this_frame) ff_play_allocate(p,i);
    }
  }
  if (!s->player_live)
    s->player_live = ff_model_spawn_player(s->ecs,s->assets,actor_transform(s),&s->player);
  if (s->player_live) {
    b32 loop;
    f32 seek;
    CString token = ff_play_pose(p, &s->motion, s->landing > 0, &loop, &seek);
    ff_model_set_transform(s->ecs,&s->player,actor_transform(s));
    i32 playing = ff_model_play(s->ecs,s->assets,&s->player,token,loop,s->player_seq != p->motion_seq);
    s->player_seq = p->motion_seq;
    if (playing == 1 && seek >= 0) {
      ff_model_speed(s->ecs,&s->player,0);
      ff_model_seek(s->ecs,&s->player,seek);
    } else if (playing == 1) {
      ff_model_speed(s->ecs,&s->player,p->player_motion ? p->motion_speed : 1);
    }
    ff_model_report_pose(s->ecs,s->assets,&s->player);
    ff_equipment_update(s->ecs,s->assets,&s->equipped,&s->player,p->weapon_id);
  }
  ff_media_location(&s->media,s->focus);
}
#endif
