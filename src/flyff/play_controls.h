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

static v3 ff_motion_slide(void *context, v3 knee, v3 probe) {
  UNUSED(context);
  return ff_collision_slide(knee, probe);
}

static b32 ff_motion_height(void *context, f32 x, f32 z, f32 *y) {
  UNUSED(context);
  return flyff_world_height(x, z, y);
}

static u32 ff_motion_attribute(void *context, f32 x, f32 z) {
  UNUSED(context);
  return flyff_world_attribute(x, z);
}

static b32 ff_motion_land_slide(void *context, f32 x, f32 z, v3 *out) {
  UNUSED(context);
  return flyff_world_land_slide(x, z, out);
}

static b32 ff_motion_line(void *context, v3 from, v3 to, f32 *t) {
  UNUSED(context);
  return ff_collision_line(from, to, t);
}

static const FfMotionWorld ff_motion_world = {.slide = ff_motion_slide, .height = ff_motion_height,
                                              .attribute = ff_motion_attribute,
                                              .land_slide = ff_motion_land_slide, .line = ff_motion_line};

static void ff_play_start_session(FlyffRuntime *s, b32 assist) {
  s->play = (FfPlay){0};
  s->hud = (FfPlayHud){0};
  s->navigating = false;
  s->interact = (FfInteraction){0};
  s->player_seq = 0;
  ff_play_init(&s->play, s->assets);
  ff_play_preset(&s->play, assist);
  s->play.on_cue = ff_game_cue;
  s->play.cue_context = s;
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
  if (in->buttons[KEY_F10].pressed_this_frame) s->hud.confirm_reset = !s->hud.confirm_reset;
  if (in->buttons[KEY_ESCAPE].pressed_this_frame) {
    ff_interact_cancel(&s->interact);
    s->hud.confirm_reset = s->navigating = false;
    p->target = -1;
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
      s->navigating = false;
      s->motion = ff_motion_start(s->focus, s->heading);
    }
  }
  if (in->buttons[KEY_TAB].pressed_this_frame && p->hp > 0) {
    p->target = ff_play_next_target(s);
    ff_interact_cancel(&s->interact);
    s->navigating = false;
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
    v3 origin, dir, hit;
    origin = s->camera.pos;
    dir = ff_camera_pick_ray(origin, ff_camera_target(s->focus), (f32)memory->canvas_width,
                             (f32)memory->canvas_height, in->mouse_pos.x, in->mouse_pos.y);
    b32 ground = flyff_world_pick(origin,dir,s->camera.far_plane,&hit);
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
      s->navigating = !ff_npc_click(&s->town,&s->applets,s->ui,npc,s->focus,!p->assist,bound);
      if (s->navigating) {
        s->destination = ff_npcs[npc].position;
        log_info("Flaris: npc click -> walk to %", fmt_cstr(ff_npcs[npc].key));
      }
      goto clicked;
    }
    ff_interact_click(&s->interact,p,pick);
    s->navigating = s->interact.mode == FF_INTERACT_IDLE && ground;
    if (s->navigating) s->destination = hit;
    if (s->interact.mode == FF_INTERACT_LOOT) {
      log_info("Flaris: coin click -> collect");
    } else if (s->interact.mode == FF_INTERACT_AUTO) {
      log_info("Flaris: monster click -> auto attack %", fmt_cstr(p->mobs[s->interact.mob].name));
    } else if (s->interact.mode == FF_INTERACT_PRESSED) {
      log_info("Flaris: monster click -> % (level %) at % m", fmt_cstr(p->mobs[s->interact.mob].name),
               fmt_i32(p->mobs[s->interact.mob].level),
               fmt_i32((i32)v3_length(v3_sub(p->mobs[s->interact.mob].pos,s->focus))));
    } else if (s->navigating) {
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
  if (in->buttons[KEY_W].pressed_this_frame || in->buttons[KEY_S].pressed_this_frame ||
      in->buttons[KEY_A].pressed_this_frame || in->buttons[KEY_D].pressed_this_frame) {
    ff_interact_cancel(&s->interact);
    ff_play_hud_interrupt(&s->hud);
  }
  // OBJMSG_MODE_WALK/RUN succeeding also clears the destination (WndWorldControlPlayer.cpp:526-553)
  if (in->buttons[KEY_X].pressed_this_frame && !s->hud.confirm_reset) {
    s->walk_mode = !s->walk_mode;
    s->navigating = false;
    log_info("Flaris: %", fmt_cstr(s->walk_mode ? "walk" : "run"));
  }
  b32 walk = s->walk_mode || in->buttons[KEY_LEFT_SHIFT].is_pressed || in->buttons[KEY_RIGHT_SHIFT].is_pressed;
  // A is LTURN (+4 degrees a frame) and D is RTURN; there is no strafe without __Y_INTERFACE_VER3
  FfMotionInput input = {
      .ahead = (i32)in->buttons[KEY_W].is_pressed - (i32)in->buttons[KEY_S].is_pressed,
      .turn = (i32)in->buttons[KEY_A].is_pressed - (i32)in->buttons[KEY_D].is_pressed,
      .walk = walk, .jump = in->buttons[KEY_SPACE].is_pressed};
  if (in->buttons[KEY_SPACE].pressed_this_frame) s->motion.jump_latch = true;
  if (s->navigating && (!s->motion.has_dest || s->motion.dest.x != s->destination.x ||
                        s->motion.dest.z != s->destination.z))
    ff_motion_set_dest(&s->motion, s->destination);
  if (!s->navigating) s->motion.has_dest = false;
  s->motion.pos = s->focus;
  i32 cam_right = (i32)in->buttons[KEY_RIGHT].is_pressed - (i32)in->buttons[KEY_LEFT].is_pressed;
  i32 cam_up = (i32)in->buttons[KEY_UP].is_pressed - (i32)in->buttons[KEY_DOWN].is_pressed;
  i32 was_jump = s->motion.jump;
  u32 before_kills = p->kills;
  input.locked = s->hud.confirm_reset;
  b32 wasd = in->buttons[KEY_W].is_pressed || in->buttons[KEY_S].is_pressed || in->buttons[KEY_A].is_pressed ||
             in->buttons[KEY_D].is_pressed;
  for (u32 ticks = ff_motion_ticks(&s->motion_clock, memory->dt); ticks; --ticks) {
    ff_camera_recentre(&s->cam, s->motion.angle, in->buttons[MOUSE_RIGHT].is_pressed, wasd);
    if (ff_play_step(p, &s->interact, &s->motion, input, in->buttons[MOUSE_LEFT].is_pressed, ff_player_spec.speed,
                     &ff_motion_world, s->ecs, s->assets))
      log_info("Flaris: entered a HATTR_DIE cell");
    ff_camera_keys(&s->cam, cam_right, cam_up, in->buttons[KEY_PAGE_UP].is_pressed,
                   in->buttons[KEY_PAGE_DOWN].is_pressed);
    ff_camera_frame(&s->cam, s->motion.angle, 4);
    s->eye = ff_camera_view(&s->cam, s->motion.pos, &ff_motion_world);
  }
  s->focus = s->motion.pos;
  if (was_jump == FF_JUMP_NONE && s->motion.jump != FF_JUMP_NONE) log_info("Flaris: jump");
  s->heading = ff_motion_heading(&s->motion);
  s->navigating = s->motion.has_dest;
  if (s->navigating) s->destination = s->motion.dest;
  b32 moving = s->motion.move != FF_MOVE_STAND;
  flyff_world_update(s->ecs,s->assets,&s->field,s->focus);
  report_first_window(s);
  if (before_kills != p->kills)
    log_info("Flaris: kills %, earned XP %, player HP %/%",fmt_u32(p->kills),fmt_i64(p->earned_xp),
             fmt_i32(p->hp),fmt_i32(p->max_hp));
  if (!s->hud.confirm_reset) {
    ff_play_hud_input(&s->hud,p,in,memory->canvas_width,memory->canvas_height);
    if (s->hud.approach) {
      s->hud.approach = false;
      ff_interact_click(&s->interact,p,(FfPick){.mob=p->target});
    }
    for (i32 i=0; i<4; i++) {
      if (walk && in->buttons[KEY_1+i].pressed_this_frame) ff_play_allocate(p,i);
    }
  }
  if (!s->player_live)
    s->player_live = ff_model_spawn_player(s->ecs,s->assets,actor_transform(s),&s->player);
  if (s->player_live) {
    CString token = p->player_motion ? p->player_motion
        : s->motion.jump == FF_JUMP_RISE || s->motion.jump == FF_JUMP_TAKEOFF ? "MTI_JUMP2"
        : s->motion.jump == FF_JUMP_FALL ? "MTI_JUMP3"
        : s->motion.move == FF_MOVE_BACK ? "MTI_BACK"
        : (moving ? (walk ? "MTI_WALK" : "MTI_RUN") : "MTI_STAND");
    ff_model_set_transform(s->ecs,&s->player,actor_transform(s));
    i32 playing = ff_model_play(s->ecs,s->assets,&s->player,token,!p->player_motion,
                                s->player_seq != p->motion_seq);
    s->player_seq = p->motion_seq;
    // a swing's pose is the simulated frame clock, hit-stop included (Model.cpp:13-31), not render time
    if (playing == 1 && p->swing.active && p->player_motion) {
      ff_model_speed(s->ecs,&s->player,0);
      ff_model_seek(s->ecs,&s->player,p->swing.frame / 30.0f);
    } else if (playing == 1) {
      ff_model_speed(s->ecs,&s->player,p->player_motion ? p->motion_speed : 1);
    }
    ff_model_report_pose(s->ecs,s->assets,&s->player);
    ff_equipment_update(s->ecs,s->assets,&s->equipped,&s->player,p->weapon_id);
  }
  ff_media_location(&s->media,s->focus);
}
#endif
