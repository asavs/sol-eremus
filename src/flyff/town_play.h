#pragma once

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
      if (!c) c = ff_play_place_coin(p, g[i].serial, g[i].item, g[i].amount, g[i].pos, g[i].expires);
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
         netcode_client_snapshot_component(cl, id, &FfBank_net_desc, &view->said.bank, &at) &&
         netcode_client_snapshot_component(cl, id, &FfGear_net_desc, &view->said.gear, &at) &&
         netcode_client_snapshot_component(cl, id, &FfCharacter_net_desc, &view->said.character, &at) &&
         netcode_client_snapshot_component(cl, id, &FfProgress_net_desc, &view->said.progress, &at) &&
         netcode_client_snapshot_component(cl, id, &FfQuestLog_net_desc, &view->said.quests, &at) &&
         netcode_client_snapshot_component(cl, id, &FfFeed_net_desc, &view->said.feed, &at) &&
         netcode_client_snapshot_component(cl, id, &FfStride_net_desc, &view->said.stride, &at) &&
         netcode_client_snapshot_component(cl, id, &FfBuffs_net_desc, &view->said.buffs, &at);
}

static void ff_town_client_input(FfTownSeen *view, FfTownAsks *asks, FfInput *in, NetTick tick) {
  if (!tick || tick == view->input_tick) return;
  view->input_tick = tick;
  in->keys = view->keys | (view->jump ? FF_KEY_JUMP : 0) | (view->clear ? FF_KEY_CLEAR : 0);
  in->dest = view->dest;
  in->click = view->click;
  view->jump = view->clear = false;
  ff_town_ask_send(asks, in, view->said.feed.ack);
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
  if (p->request_slot >= 0 && !view->attack_request) {
    view->attack_request = ff_town_ask(asks, FF_REQ_ATTACK, (u32)p->request_target, p->request_serial, (u32)p->request_slot, 0);
    if (!view->attack_request) p->request_slot = -1;
  }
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
  p->player_motion = p->swing.active ? ff_motion_defs[t->clip - 1].token : NULL;
  p->pending_slot = p->swing.active ? (p->swing.skill ? 1 : 0) : -1;
  p->pending_target = (i32)t->target;
  p->pending_serial = t->serial;
  p->combo = t->combo;
  p->jumping = t->jump != FF_JUMP_NONE;
}
