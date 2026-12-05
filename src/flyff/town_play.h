#pragma once

// CMover::SetDestParamEquip / ResetDestParamEquip (MoverEquip.cpp:2135, :2216) for the stats the sim reads,
// SumEquipDefenseAbility (MoverParam.cpp:1919) over armor, and the right hand's row, from the gear the server holds;
// bonus is what the last call added to the stats
static void ff_town_play_gear(FfPlay *p, i32 bonus[4], const FfItems *items) {
  FfItemsBonus b = ff_items_bonus(items);
  i32 *stats[4] = {&p->strength, &p->stamina, &p->dexterity, &p->intelligence};
  for (i32 k = 0; k < 4; ++k) *stats[k] += b.stat[k] - bonus[k], bonus[k] = b.stat[k];
  p->adj_def = b.adj_def;
  p->armor_min = b.armor_min, p->armor_max = b.armor_max;
  p->weapon_id = items->equip[FF_PARTS_RWEAPON].item;
  ff_play_weapon(p, b.weapon_min, b.weapon_max, ff_town_hand(&b));
  p->defense = ff_play_defense(p);
  ff_play_pools(p, false);
}

// the server's character over a network client's play state: level, job, experience, stats with the bag's bonus,
// points, and what its buffs add to the maxima, the attack and the defense; the pools are the server's as they are
static void ff_town_play_character(FfPlay *p, const i32 bonus[4], const FfCharacter *c, const FfProgress *g, const FfBuffs *buffs) {
  p->level = c->level;
  p->job = p->fighter.job = c->job, p->sex = c->sex, p->assist = false;
  p->xp = g->xp;
  p->next_xp = p->level < ff_play_cap(p) ? ff_level_specs[p->level + 1].xp : 0;
  i32 *const stat[4] = {&p->strength, &p->stamina, &p->dexterity, &p->intelligence};
  const i32 base[4] = {g->str, g->sta, g->dex, g->intl};
  for (i32 k = 0; k < 4; ++k) *stat[k] = base[k] + bonus[k];
  p->stat_points = g->stat_points;
  p->skill_points = g->skill_points;
  FfFighter f = {0};
  ff_town_buff_params(&f, buffs);
  p->adj_str = f.adj_str, p->adj_sta = f.adj_sta, p->adj_dex = f.adj_dex, p->adj_int = f.adj_int;
  p->adj_hp_max = f.adj_hp_max, p->adj_mp_max = f.adj_mp_max, p->adj_fp_max = f.adj_fp_max;
  p->fighter.adj_speed = f.adj_speed, p->fighter.adj_attack_speed = f.adj_attack_speed;
  p->fighter.adj_block_melee = f.adj_block_melee, p->fighter.adj_hitrate = f.adj_hitrate;
  ff_play_attack_range(p);
  p->defense = ff_play_defense(p);
  ff_play_pools(p, false);
  p->hp = c->hp, p->mp = g->mp, p->fp = g->fp, p->max_hp = c->max_hp;
}

static void ff_town_client_ground(EcsWorld *w, FfPlay *p, const FfFeed *feed) {
  for (FfPlayCoin *c = p->coins; c; c = c->next) {
    if (c->request && c->request == feed->ack && feed->refused) c->asked = false, c->request = 0;
    c->seen = false;
  }
  ecs_query_foreach(ecs_query(w, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count; i++) {
      if (!g[i].serial) continue;
      FfPlayCoin *c = p->coins;
      while (c && c->serial != g[i].serial) c = c->next;
      if (!c) {
        c = ff_play_place_coin(p, g[i].serial, g[i].item, g[i].amount, g[i].pos, 0);
        c->drop_tick = g[i].drop_tick, c->ticks = FF_TOWN_DROP_TICKS;
      }
      c->seen = true;
    }
  }
  for (FfPlayCoin *c = p->coins; c; c = c->next)
    if (!c->seen) c->amount = 0;
}

static b32 ff_town_read_session(EcsWorld *w, EcsEntity e, NetcodeClient *cl, FfSession *out) {
  const NetGhost *ghost = e ? ecs_component_get(w, e, NetGhost) : NULL;
  NetTick at;
  return ghost && netcode_client_snapshot_component(cl, ghost->id, &FfSession_net_desc, out, &at);
}

static b32 ff_town_read_avatar(NetcodeClient *cl, u32 id, FfTownSeen *view) {
  NetTick at;
  return netcode_client_snapshot_component(cl, id, &FfPurse_net_desc, &view->said.purse, &at) &&
         netcode_client_snapshot_component(cl, id, &FfCast_net_desc, &view->said.cast, &at) &&
         netcode_client_snapshot_component(cl, id, &FfBank_net_desc, &view->said.bank, &at) &&
         netcode_client_snapshot_component(cl, id, &FfGear_net_desc, &view->said.gear, &at) &&
         netcode_client_snapshot_component(cl, id, &FfCharacter_net_desc, &view->said.character, &at) &&
         netcode_client_snapshot_component(cl, id, &FfProgress_net_desc, &view->said.progress, &at) &&
         netcode_client_snapshot_component(cl, id, &FfQuestLog_net_desc, &view->said.quests, &at) &&
         netcode_client_snapshot_component(cl, id, &FfFeed_net_desc, &view->said.feed, &at) &&
         netcode_client_snapshot_component(cl, id, &FfStride_net_desc, &view->said.stride, &at) &&
         netcode_client_snapshot_component(cl, id, &FfFlight_net_desc, &view->said.flight, &at) &&
         netcode_client_snapshot_component(cl, id, &FfBuffs_net_desc, &view->said.buffs, &at) &&
         netcode_client_snapshot_component(cl, id, &FfSkillBar_net_desc, &view->said.skill_bar, &at) &&
         netcode_client_snapshot_component(cl, id, &FfParty_net_desc, &view->said.party, &at);
}

static void ff_town_client_input(FfTownSeen *view, FfTownAsks *asks, FfInput *in, NetTick tick) {
  if (!tick || tick == view->input_tick) return;
  view->input_tick = tick;
  in->keys = view->keys | (view->jump ? FF_KEY_JUMP : 0) | (view->clear ? FF_KEY_CLEAR : 0) |
             (view->walk_poll ? FF_KEY_WALK_POLL : 0);
  in->dest = view->dest;
  in->click = view->click;
  in->walk_count = view->walk_count;
  in->flight_count = view->flight_count;
  in->flight_mouse_x = view->flight_mouse_x;
  in->flight_mouse_y = view->flight_mouse_y;
  view->jump = view->clear = view->walk_poll = false;
  ff_town_ask_send(asks, in, view->said.feed.ack);
}

// CWndWorld::Process (WndWorld.cpp:8052, 8313-8323): an avatar that moves closes the bank, as does the bank window
// closing (leave: CWndBank::OnDestroy, WndBank.cpp:22), so a session open or still being asked for gets one
// SendCloseBankWnd, queued behind the open and retried until the queue takes it; the bank stays closing until the
// server acks it, and no new open can queue ahead of it. The server's 32 m check stays the backstop. Returns whether
// the avatar moved
static b32 ff_town_client_bank(FfTownSeen *view, FfTownAsks *asks, v3 pos, b32 leave) {
  v3 step = v3_sub(pos, view->bank_at);
  b32 moved = v3_dot(step, step) > 1e-6f;
  view->bank_at = pos;
  if ((moved || leave) && (view->said.bank.open || ff_town_asking(asks, FF_REQ_BANK_OPEN))) view->bank_leave = true;
  asks->bank_closing = false;
  if (view->bank_leave && !view->bank_close) view->bank_close = ff_town_ask(asks, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  else if (view->bank_leave && !ff_town_asked(asks, view->bank_close)) view->bank_leave = false, view->bank_close = 0;
  asks->bank_closing = view->bank_leave;
  return moved;
}

// a shortcut's job skill as FF_REQ_ATTACK names it: its index + 1, 0 for the basic swing or a skill no job holds
static u32 ff_town_job_of_slot(i32 slot) {
  for (u32 j = 0; slot > 0 && slot <= FF_SKILL_SPEC_COUNT && j < FF_JOB_SKILL_COUNT; ++j)
    if (ff_job_skills[j].id == ff_skill_specs[slot - 1].id) return j + 1;
  return 0;
}

// the shortcut that holds a job skill (its index + 1), 0 for none
static i32 ff_town_slot_of_job(i32 job) {
  for (i32 slot = 1; job > 0 && job <= FF_JOB_SKILL_COUNT && slot <= FF_SKILL_SPEC_COUNT; ++slot)
    if (ff_skill_specs[slot - 1].id == ff_job_skills[job - 1].id) return slot;
  return 0;
}

static void ff_town_client_combat(FfTownSeen *view, FfTownAsks *asks, FfPlay *p, FfInteraction *i) {
  const FfFeed *feed = &view->said.feed;
  const FfStride *t = &view->said.stride;
  if (view->attack_request && feed->ack == view->attack_request) {
    if (feed->accepted_attack == view->attack_request && p->request_slot > 0 && p->target == p->request_target &&
        (u32)p->target < p->count && p->mobs[p->target].serial == p->request_serial && i->mode != FF_INTERACT_AUTO) {
      i->mode = FF_INTERACT_AUTO;
      i->mob = p->target;
      i->mob_serial = p->request_serial;
    }
    view->attack_request = 0;
    p->request_slot = -1;
  }
  if (p->cast_cancel) {
    ff_town_ask(asks, FF_REQ_CAST_CANCEL, 0, 0, 0, 0);
    p->cast_cancel = false;
  }
  if (p->request_slot >= 0 && !view->attack_request) {
    u32 job = ff_town_job_of_slot(p->request_slot), queue = p->request_slot > 0 && p->queue_slot == p->request_slot;
    if (!p->request_slot || job)
      view->attack_request = ff_town_ask(asks, FF_REQ_ATTACK, (u32)p->request_target, p->request_serial, job, queue);
    if (!view->attack_request) p->request_slot = -1;
    p->queue_slot = 0;
  }
  b32 fresh = t->swings != view->swings_seen;
  u32 count = MIN(t->swings - view->swings_seen, (u32)FF_TOWN_SWINGS);
  for (u32 n = t->swings - count; n != t->swings; ++n) {
    u32 at = n % FF_TOWN_SWINGS;
    u32 clip_id = t->started_clip[at];
    if (!clip_id || clip_id > ARRAY_SIZE(ff_motion_defs)) continue;
    const FfMotionDef *clip = &ff_motion_defs[clip_id - 1];
    p->motion_speed = t->started_speed[at];
    ++p->motion_seq;
    ff_play_emit(p, ff_player_spec.id, FF_CUE_ATTACK, clip->token, ff_player_spec.id);
  }
  view->swings_seen = t->swings;
  p->swing = ff_town_swing_of(t);
  // each melee skill hit the server's swing passed holds the client's pose 4 steps (ff_play_present_swing); the
  // contact count is the avatar's, so a fresh swing owns only the hits the server counted for it
  u32 contacts = t->contacts - view->contacts_seen;
  if (fresh) p->shown_frame = p->swing.frame, p->swing_hold = 0, contacts = MIN(contacts, t->hits);
  if (p->swing.skill) p->swing_hold += 4 * (i32)contacts;
  view->contacts_seen = t->contacts;
  p->player_motion = p->swing.active ? ff_motion_defs[t->clip - 1].token : NULL;
  p->pending_slot = p->swing.active ? (p->swing.skill ? ff_town_slot_of_job(t->skill) : 0) : -1;
  p->pending_target = (i32)t->target;
  p->pending_serial = t->serial;
  p->combo = t->combo;
  p->jumping = t->jump != FF_JUMP_NONE;
}
