#ifndef FLYFF_PLAY_CONTROLS_H
#define FLYFF_PLAY_CONTROLS_H

// the character the quest rules read and change (CUser on the world server)
static i32 ff_qh_level(void *c) { return ((FlyffRuntime *)c)->play.level; }
static i32 ff_qh_job(void *c) { return ((FlyffRuntime *)c)->play.job; }
static i32 ff_qh_sex(void *c) { return ((FlyffRuntime *)c)->play.sex; }
static i64 ff_qh_gold(void *c) { return ff_items_penya(&((FlyffRuntime *)c)->items.items); }
static i32 ff_qh_exp_percent(void *c) {
  FfPlay *p = &((FlyffRuntime *)c)->play;
  // GetExpPercent (MoverParam.cpp L484-490): hundredths of a percent
  return p->next_xp ? (i32)(p->xp * 10000 / p->next_xp) : 0;
}
static i32 ff_qh_item_count(void *c, u32 item) { return ff_items_quest_count(&((FlyffRuntime *)c)->items.items, item); }
static i32 ff_qh_skill_level(void *c, u32 skill) {
  const FfSkills *sk = &((FlyffRuntime *)c)->build.skills;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i)
    if (ff_job_skills[i].id == skill) return sk->level[i];
  return 0;
}
static i32 ff_qh_empty_slots(void *c) {
  const FfItemContainer *bag = &((FlyffRuntime *)c)->items.items.bag;
  i32 n = 0;
  for (u32 i = 0; i < bag->size; ++i) n += !bag->slots[i].item;
  return n;
}
static b32 ff_qh_create_item(void *c, u32 item, i32 count) { return ff_items_create(&((FlyffRuntime *)c)->items.items, item, count); }
static void ff_qh_remove_item(void *c, u32 item, i32 count) { ff_items_quest_remove(&((FlyffRuntime *)c)->items.items, item, count); }
static b32 ff_qh_add_gold(void *c, i32 amount) { return ff_items_add_penya(&((FlyffRuntime *)c)->items.items, amount); }
static void ff_qh_add_exp(void *c, i64 amount) { ((FlyffRuntime *)c)->quest_exp += amount; }
static void ff_qh_add_skill_points(void *c, i32 amount) { ((FlyffRuntime *)c)->play.skill_points += amount; }
static u32 ff_qh_random(void *c, u32 bound) {
  FlyffRuntime *s = c;
  s->quest_rng = s->quest_rng * 1664525u + 1013904223u;
  return bound ? (s->quest_rng >> 8) % bound : 0;
}
static i32 ff_qh_tutorial(void *c) { return ((FlyffRuntime *)c)->tutorial.completed; }
static void ff_qh_event(void *c, CString kind, u32 quest, i32 a, i32 b) {
  (void)c;
  const FfQuestProp *p = ff_quest_prop(quest);
  log_info("Flaris: quest % % (%) % %", fmt_cstr(kind), fmt_u32(quest), fmt_cstr(p ? p->symbol : ""), fmt_i32(a), fmt_i32(b));
}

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

// the sim's swing reached its hit frame: the server decides whether and how hard it lands
static void ff_town_strike(void *context, i32 mob, u32 serial, i32 slot) {
  ff_town_ask(&((FlyffRuntime *)context)->asks, FF_REQ_ATTACK, (u32)mob, serial, (u32)slot, 0);
}

// the server's mobs over the sim's: spawn, position, HP, the hits that landed and the death, animated as they change
static void ff_town_mobs_client(FlyffRuntime *s) {
  FfPlay *p = &s->play;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  b32 *seen = ALLOC_ARRAY(&ta.allocator, b32, p->count);
  ecs_query_foreach(ecs_query(s->ecs, EcsIn(FfMob)), it) {
    const FfMob *mobs = ecs_iter_get_component(&it, FfMob, 0);
    for (i32 k = 0; k < it.count; k++) {
      const FfMob *m = &mobs[k];
      if (m->slot >= p->count || m->state == FF_TOWN_MOB_EMPTY) continue;
      seen[m->slot] = true;
      FfPlayMob *pm = &p->mobs[m->slot];
      v3 pos = m->pos;
      flyff_world_height(pos.x, pos.z, &pos.y);
      if (pm->serial != m->serial || pm->state == FF_MOB_EMPTY) {
        pm->serial = m->serial;
        pm->state = m->state == FF_TOWN_MOB_CORPSE ? FF_MOB_CORPSE : FF_MOB_IDLE;
        pm->pos = pm->home = pm->destination = pm->damage_anchor = pos;
        pm->hp = m->hp, pm->max_hp = m->max_hp, pm->impacts_seen = m->hits;
        pm->motion = NULL, pm->restart = true, pm->moving = pm->pending = pm->swinging = false;
        continue;
      }
      pm->pos = pos;
      pm->hp = m->hp;
      if (m->hits != pm->impacts_seen && m->state == FF_TOWN_MOB_ALIVE) {
        ff_play_mob_motion(p, pm, "MTI_DMG1");
        ff_play_emit(p, pm->spec->id, FF_CUE_HIT, pm->motion, ff_player_spec.id);
      }
      pm->impacts_seen = m->hits;
      if (m->state == FF_TOWN_MOB_CORPSE && pm->state != FF_MOB_CORPSE) {
        pm->state = FF_MOB_CORPSE;
        ff_play_mob_motion(p, pm, "MTI_DIE1");
        ff_play_emit(p, pm->spec->id, FF_CUE_DIE, pm->motion, ff_player_spec.id);
        if (p->target == (i32)m->slot) p->target = -1;
      }
    }
  }
  for (u32 i = 0; i < p->count; ++i)
    if (!seen[i] && p->mobs[i].state != FF_MOB_CORPSE) p->mobs[i].state = FF_MOB_EMPTY;
  tctx_temp_allocator_end(ta);
}

// the server's answer to a request it turned down, as the v15 client shows it
static void ff_town_refused(FlyffRuntime *s, u32 tid, i32 op) {
  log_info("Flaris: server refused request % (reason %)", fmt_i32(op), fmt_u32(tid));
  CString text = tid == FF_TID_LACKMONEY       ? "You do not have enough Penya."
                 : tid == FF_TID_LACKSPACE     ? "There is no room in your inventory."
                 : tid == FF_TID_QUEST_NOSPACE ? ff_quest_text.no_space
                 : tid == FF_TID_BANK_PIN      ? "The bank password does not match."
                 : tid == FF_TID_PRIORITY      ? "Another player has priority on this item."
                                               : NULL;
  if (text) ff_hud_message(&s->hud, &s->play, text);
}

// the server's character over the client's combat state: level, job, sex, experience, stats, points and job skills
static void ff_town_character(FlyffRuntime *s, const FfCharacter *c, const FfProgress *g) {
  FfPlay *p = &s->play;
  p->level = c->level;
  p->job = c->job, p->sex = c->sex, p->assist = c->job == FF_JOB_ASSIST;
  p->xp = g->xp;
  p->next_xp = p->level < ff_play_cap(p) ? ff_level_specs[p->level + 1].xp : 0;
  i32 *const stat[FF_STAT_COUNT] = {&p->strength, &p->stamina, &p->dexterity, &p->intelligence};
  const i32 base[FF_STAT_COUNT] = {g->str, g->sta, g->dex, g->intl};
  for (i32 k = 0; k < FF_STAT_COUNT; ++k) *stat[k] = base[k] + s->items.bonus[k];
  p->stat_points = g->stat_points;
  p->skill_points = g->skill_points;
  p->hp = c->hp, p->mp = g->mp, p->fp = g->fp;
  FfSkills *sk = &s->build.skills;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    sk->level[i] = g->skill[i];
    if (ff_job_skills[i].id == ff_skill_specs[0].id) p->clean_hit = sk->level[i] > 0;
  }
  if (!sk->warning) ff_skills_open(sk, p);
  ff_play_pools(p, false);
}

// main lane: this machine's guest key from its store (IndexedDB in a browser). A missing one is made from the OS's
// random source and used only once the store says it is kept; 0 until then, and for good when either fails
static u64 ff_town_guest(FlyffRuntime *s) {
  if (s->guest_ready || s->guest_failed) return s->guest_ready ? s->guest : 0;
  if (!s->guest_op) s->guest_op = os_store_read("flaris-guest");
  if (!s->guest_op) {
    s->guest_failed = true;
    return 0;
  }
  OsStoreState state = os_store_check(s->guest_op);
  if (state == OS_STORE_PENDING) return 0;
  b32 writing = s->guest != 0;
  const u8 *value = NULL;
  if (!writing && state == OS_STORE_DONE && os_store_value(s->guest_op, &value) == sizeof s->guest) {
    mem_cpy(&s->guest, value, sizeof s->guest);
    s->guest_ready = s->guest != 0;
  }
  if (writing) s->guest_ready = state == OS_STORE_DONE;
  os_store_release(s->guest_op);
  s->guest_op = NULL;
  if (!writing && state == OS_STORE_MISSING && os_random_bytes(&s->guest, sizeof s->guest) && s->guest) {
    s->guest_op = os_store_write("flaris-guest", (const u8 *)&s->guest, sizeof s->guest);
    if (s->guest_op) return 0;
  }
  s->guest_failed = !s->guest_ready;
  if (s->guest_failed) log_error("Flaris: this machine's guest key could not be read or kept; the town cannot keep a character");
  return s->guest_ready ? s->guest : 0;
}

// a connection the server has not given a character yet: it names the guest key, or shows why it cannot play
static void ff_town_waiting(FlyffRuntime *s, EcsEntity own, const FfSession *session) {
  FfInput *in = ecs_component_get_mut(s->ecs, own, FfInput);
  if (!in) return;
  if (session->state == FF_SESSION_REFUSED || s->guest_failed) {
    if (s->seen.session_shown) return;
    s->seen.session_shown = true;
    u32 why = session->state == FF_SESSION_REFUSED ? session->refused : FF_TID_KEY;
    ff_hud_message(&s->hud, &s->play, why == FF_TID_BUSY   ? "This character is already playing."
                                      : why == FF_TID_FULL ? "The town has no room for a new character."
                                                           : "This machine's guest key could not be read or kept.");
    return;
  }
  u64 guest = ff_town_guest(s);
  if (guest && !s->seen.guest_sent) {
    // the guest key goes before anything the player asks for
    s->asks.count = s->asks.first = 0, s->asks.sent = false;
    ff_town_ask(&s->asks, FF_REQ_GUEST, (u32)guest, (u32)(guest >> 32), 0, 0);
    s->seen.guest_sent = true;
  }
  ff_town_ask_send(&s->asks, in, 0);
}

// main lane, before the netcode samples input: the owned avatar's input, then what the server says it holds
static void ff_town_client(FlyffRuntime *s) {
  if (!s->net) return;
  for (u32 i = 0; i < s->play.picked_count; ++i) ff_town_ask(&s->asks, FF_REQ_PICKUP, s->play.picked[i], 0, 0, 0);
  s->play.picked_count = 0;
  EcsEntity own = 0, waiting = 0;
  ecs_query_foreach(ecs_query(s->ecs, EcsIn(NetGhost), EcsWith(FfInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 k = 0; k < it.count; k++)
      if (g[k].owner == 1 && g[k].id) {
        if (ecs_component_get(s->ecs, it.entities[k], FfSession)) waiting = it.entities[k];
        else own = it.entities[k];
      }
  }
  if (!own && waiting) ff_town_waiting(s, waiting, ecs_component_get(s->ecs, waiting, FfSession));
  if (!own) return;
  FfInput *in = ecs_component_get_mut(s->ecs, own, FfInput);
  const FfBody *body = ecs_component_get(s->ecs, own, FfBody);
  const FfPurse *purse = ecs_component_get(s->ecs, own, FfPurse);
  const FfBank *bank = ecs_component_get(s->ecs, own, FfBank);
  const FfGear *gear = ecs_component_get(s->ecs, own, FfGear);
  const FfCharacter *character = ecs_component_get(s->ecs, own, FfCharacter);
  const FfProgress *progress = ecs_component_get(s->ecs, own, FfProgress);
  const FfQuestLog *log = ecs_component_get(s->ecs, own, FfQuestLog);
  const FfFeed *feed = ecs_component_get(s->ecs, own, FfFeed);
  if (!in || !body || !purse || !bank || !gear || !character || !progress || !log || !feed) return;
  if (!s->seen.joined) {
    // a returning character stands where it left
    s->seen.joined = true;
    s->focus = s->play.position = body->pos;
    s->seen.feed_seq = feed->seq;
  }
  NetTick tick = netcode_client_input_tick(netcode_client(s->net));
  // the server's place wins when the two have drifted further than its movement bound lets them
  if (v3_distancesq(body->pos, s->play.position) > 4 * FF_TOWN_MOVE_BUDGET * FF_TOWN_MOVE_BUDGET)
    s->focus = s->play.position = body->pos;
  if (tick && tick != s->seen.input_tick) {
    s->seen.input_tick = tick;
    in->pos = s->play.position;
    in->yaw = s->heading;
    ff_town_ask_send(&s->asks, in, feed->ack);
  }
  // the coins on the ground are the server's: each Penya slot where and until when it says; new ones appear once the
  // ground under them is loaded, taken or expired ones go. Quest items on the ground are not drawn yet
  f32 fraction = 0;
  s->play.server_time = (f32)netcode_client_server_tick(netcode_client(s->net), &fraction) / 60.0f;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  u32 *placed = ALLOC_ARRAY(&ta.allocator, u32, FF_TOWN_GROUND), placed_count = 0;
  ecs_query_foreach(ecs_query(s->ecs, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count && placed_count < FF_TOWN_GROUND; i++) {
      if (!g[i].serial || g[i].item) continue;
      b32 known = false;
      for (u32 k = 0; k < FF_TOWN_GROUND && !known; ++k) known = s->seen.drops[k] == g[i].serial;
      if (known || ff_play_place_coin(&s->play, g[i].serial, g[i].amount, g[i].pos, g[i].expires))
        placed[placed_count++] = g[i].serial;
    }
  }
  for (FfPlayCoin *c = s->play.coins; c; c = c->next) {
    b32 live = false;
    for (u32 k = 0; k < placed_count && !live; ++k) live = placed[k] == c->serial;
    if (!live) c->amount = 0;
  }
  for (u32 i = 0; i < FF_TOWN_GROUND; ++i) s->seen.drops[i] = i < placed_count ? placed[i] : 0;
  tctx_temp_allocator_end(ta);
  ff_town_mobs_client(s);
  // a returning character's guide resumes after the chapter the server kept, which the quest precheck reads
  if (progress->tutorial > s->tutorial.completed)
    ff_tutorial_start(&s->tutorial, character->level, progress->tutorial, s->tutorial.mode, s->tutorial.family);
  if (s->tutorial.completed > MAX(s->seen.tutorial, progress->tutorial)) {
    s->seen.tutorial = s->tutorial.completed;
    ff_town_ask(&s->asks, FF_REQ_TUTORIAL, (u32)s->tutorial.completed, 0, 0, 0);
  }
  b32 refused = false;
  u32 refused_op = 0;
  for (u32 n = MAX(s->seen.feed_seq, feed->seq > FF_TOWN_FEED ? feed->seq - FF_TOWN_FEED : 0); n < feed->seq; ++n) {
    u32 at = n % FF_TOWN_FEED;
    if (feed->kind[at] == FF_FEED_ITEM) ff_item_ui_logged(&s->items, feed->b[at] > 0 ? "item_add" : "item_remove", feed->a[at], feed->b[at] > 0 ? feed->b[at] : -feed->b[at]);
    if (feed->kind[at] == FF_FEED_PENYA) ff_item_ui_logged(&s->items, "penya", 0, feed->b[at]);
    if (feed->kind[at] == FF_FEED_LEVEL) ff_play_emit(&s->play, ff_player_spec.id, FF_CUE_LEVEL, NULL, 0);
    if (feed->kind[at] == FF_FEED_USED) ff_item_ui_used(&s->items, feed->a[at]);
    if (feed->kind[at] == FF_FEED_REVIVED) {
      s->focus = s->play.position = body->pos;
      s->navigating = false;
      ff_play_revived(&s->play);
    }
    if (feed->kind[at] == FF_FEED_REFUSED) {
      refused = true, refused_op = (u32)feed->b[at], ff_town_refused(s, feed->a[at], feed->b[at]);
      for (FfPlayCoin *c = s->play.coins; c; c = c->next) c->asked = false;
    }
    if (feed->kind[at] == FF_FEED_QUEST)
      log_info("Flaris: server quest % state %", fmt_u32(feed->a[at]), fmt_i32(feed->b[at]));
  }
  s->seen.feed_seq = feed->seq;
  // the client shows only what the server holds; a refusal reloads all of it
  if (refused || memcmp(&s->seen.purse, purse, sizeof *purse) || memcmp(&s->seen.bank, bank, sizeof *bank) ||
      memcmp(&s->seen.gear, gear, sizeof *gear)) {
    s->seen.purse = *purse, s->seen.bank = *bank, s->seen.gear = *gear;
    ff_town_items_load(&s->items.items, purse, bank, gear);
    ff_item_ui_stats(&s->items, &s->play);
  }
  ff_item_ui_bank(&s->items, &s->applets, bank->open, bank->locked);
  if (refused || memcmp(&s->seen.quests, log, sizeof *log)) {
    s->seen.quests = *log;
    ff_town_quests_load(&s->quests, log, s->quests.host);
  }
  ff_npc_quest_answer(&s->town, &s->applets, refused_op);
  if (refused || memcmp(&s->seen.character, character, sizeof *character) || memcmp(&s->seen.progress, progress, sizeof *progress)) {
    s->seen.character = *character, s->seen.progress = *progress;
    ff_town_character(s, character, progress);
  }
}

static void ff_play_start_session(FlyffRuntime *s, b32 assist) {
  s->play = (FfPlay){0};
  s->hud = (FfPlayHud){0};
  s->navigating = false;
  s->interact = (FfInteraction){0};
  s->player_seq = 0;
  ff_play_init(&s->play, s->assets);
  ff_play_preset(&s->play, assist);
  s->play.job = assist ? FF_JOB_ASSIST : FF_JOB_VAGRANT, s->play.sex = FF_SEX_MALE;
  s->play.on_cue = ff_game_cue;
  s->play.cue_context = s;
  s->play.remote = s->net != NULL;
  s->play.on_strike = s->net ? ff_town_strike : NULL;
  s->focus = ff_play_start;
  flyff_world_height(s->focus.x, s->focus.z, &s->focus.y);
  s->play.position = s->focus;
  ff_applets_attach(&s->applets, &s->hud);
  ff_applets_start(&s->applets);
  ff_npcs_init(&s->town);
  s->asks = (FfTownAsks){0};
  s->seen = (FfTownSeen){0};
  ff_item_ui_start(&s->items, &s->asks);
  s->town.asks = &s->asks;
  s->build = (FfBuild){.asks = &s->asks};
  ff_quests_init(&s->quests, (FfQuestHost){s, ff_qh_level, ff_qh_job, ff_qh_sex, ff_qh_gold, ff_qh_exp_percent, ff_qh_item_count,
                                           ff_qh_skill_level, ff_qh_empty_slots, ff_qh_create_item, ff_qh_remove_item,
                                           ff_qh_add_gold, ff_qh_add_exp, ff_qh_add_skill_points, ff_qh_random, ff_qh_event,
                                           ff_qh_tutorial});
  s->town.quests = &s->quests;
  s->quest_exp = 0;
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
  f32 dt = m_minf(memory->dt, .1f);
  for (u32 i=0; i<KEY_MAX; i++) {
    if (in->buttons[i].pressed_this_frame) { ff_media_audio_gesture(&s->media); break; }
  }
  // the training class switch is local play only: the server owns a network character's job
  if (in->buttons[KEY_F10].pressed_this_frame && !s->net) s->hud.confirm_reset = !s->hud.confirm_reset;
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
    } else if (p->hp <= 0 && s->net) {
      ff_town_ask(&s->asks, FF_REQ_REVIVE, 0, 0, 0, 0);
    } else if (p->hp <= 0) {
      ff_play_revive(p);
      s->focus = ff_play_revival;
      flyff_world_height(s->focus.x,s->focus.z,&s->focus.y);
      s->navigating = false;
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
    camera_mouse_to_ray(&s->camera,in->mouse_pos.x,in->mouse_pos.y,memory->canvas_width,memory->canvas_height,
                        &origin,&dir);
    dir = v3_normalize(dir);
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
  if (in->buttons[KEY_SPACE].pressed_this_frame && !s->airborne && !s->hud.confirm_reset &&
      p->hp > 0 && !ff_play_movement_locked(p)) {
    s->airborne = true;
    s->jump_vel = 6.2f;
    s->jump_y = 0.02f;
    s->navigating = false;
    log_info("Flaris: jump");
  }

  if (in->buttons[KEY_W].pressed_this_frame || in->buttons[KEY_S].pressed_this_frame ||
      in->buttons[KEY_A].pressed_this_frame || in->buttons[KEY_D].pressed_this_frame) {
    ff_interact_cancel(&s->interact);
    ff_play_hud_interrupt(&s->hud);
  }
  v3 walk_to;
  if (ff_interact_step(&s->interact,p,in->buttons[MOUSE_LEFT].is_pressed,&walk_to)) {
    s->navigating = true;
    s->destination = walk_to;
  }
  f32 ahead = (f32)((i32)in->buttons[KEY_W].is_pressed - (i32)in->buttons[KEY_S].is_pressed);
  f32 turn = (f32)((i32)in->buttons[KEY_D].is_pressed - (i32)in->buttons[KEY_A].is_pressed);
  if (in->buttons[KEY_X].pressed_this_frame && !s->hud.confirm_reset) {
    s->walk_mode = !s->walk_mode;
    log_info("Flaris: %", fmt_cstr(s->walk_mode ? "walk" : "run"));
  }
  if (turn && !s->hud.confirm_reset && !ff_play_movement_locked(p)) s->yaw += turn * 2.6f * dt;
  b32 walk = s->walk_mode || in->buttons[KEY_LEFT_SHIFT].is_pressed || in->buttons[KEY_RIGHT_SHIFT].is_pressed;
  b32 moving = false;
  if (!ff_play_movement_locked(p) && !s->hud.confirm_reset) {
    v3 target = s->focus;
    f32 step = ff_player_spec.speed * (walk ? .25f : 1) * dt * (s->airborne ? .8f : 1);
    if (ahead) {
      v3 direction = {m_sinf(s->yaw)*(ahead > 0 ? 1 : -1), 0, m_cosf(s->yaw)*(ahead > 0 ? 1 : -1)};
      target = v3_add(s->focus,v3_scale(direction,step));
      s->navigating = false;
    } else if (s->navigating) target = s->destination;
    v3 old = s->focus;
    // advance in 60 Hz frames so the native collision probe (8x or 30x one frame's step) keeps its length
    f32 frame = ff_player_spec.speed * (walk ? .25f : 1) * (s->airborne ? .8f : 1) / 60.f;
    for (f32 left = step; left > 1e-4f && (ahead || s->navigating);) {
      v3 to = v3_sub(target, s->focus);
      to.y = 0;
      f32 distance = v3_length(to);
      if (distance < 1e-4f) break;
      f32 sub = m_minf(m_minf(left, frame), distance);
      v3 slid = ff_collision_ground_step(s->focus, v3_scale(to, sub / distance), walk);
      f32 length = v3_length(slid);
      if (length < 1e-5f || !flyff_ground_step(&s->focus, v3_add(s->focus, slid), length)) break;
      moving = true;
      left -= sub;
      if (ahead) target = v3_add(s->focus, v3_scale(v3_scale(to, 1 / distance), left));
    }
    if (moving) s->heading = m_atan2f(s->focus.x-old.x,s->focus.z-old.z);
    else s->navigating = false;
  }
  if (s->airborne) {
    s->jump_vel -= 20.f * dt;
    s->jump_y += s->jump_vel * dt;
    if (s->jump_y <= 0) {
      s->jump_y = 0;
      s->jump_vel = 0;
      s->airborne = false;
    }
  }
  flyff_world_update(s->ecs,s->assets,&s->field,s->focus);
  report_first_window(s);
  u32 before_kills = p->kills;
  ff_play_tick(p,s->ecs,s->assets,s->focus,dt);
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
      if (!walk || !in->buttons[KEY_1+i].pressed_this_frame) continue;
      if (s->net && p->hp > 0 && p->stat_points > 0)
        ff_town_ask(&s->asks, FF_REQ_STATS, i == 0, i == 1, i == 2, i == 3);
      else if (!s->net) ff_play_allocate(p,i);
    }
  }
  if (p->target >= 0 && p->hp > 0 && p->player_motion && ff_play_movement_locked(p) &&
      (u32)p->target < p->count) {
    v3 delta = v3_sub(p->mobs[p->target].pos,s->focus);
    s->heading = m_atan2f(delta.x,delta.z);
  }
  if (!s->player_live)
    s->player_live = ff_model_spawn_player(s->ecs,s->assets,actor_transform(s),&s->player);
  if (s->player_live) {
    CString token = p->player_motion ? p->player_motion
        : s->airborne ? (s->jump_vel > 0 ? "MTI_JUMP2" : "MTI_JUMP3")
        : (moving ? (walk ? "MTI_WALK" : "MTI_RUN") : "MTI_STAND");
    ff_model_set_transform(s->ecs,&s->player,actor_transform(s));
    i32 playing = ff_model_play(s->ecs,s->assets,&s->player,token,!p->player_motion,
                                s->player_seq != p->motion_seq);
    s->player_seq = p->motion_seq;
    if (playing == 1) ff_model_speed(s->ecs,&s->player,p->player_motion ? p->motion_speed : 1);
    ff_model_report_pose(s->ecs,s->assets,&s->player);
    ff_equipment_update(s->ecs,s->assets,&s->equipped,&s->player,p->weapon_id);
  }
  ff_media_location(&s->media,s->focus);
}
#endif
