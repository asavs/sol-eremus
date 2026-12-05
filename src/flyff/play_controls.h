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
// g_Party as the server last sent it (FfParty), away members counted
static i32 ff_qh_party(void *c, b32 *leader) {
  const FfParty *v = &((FlyffRuntime *)c)->seen.said.party;
  if (!v->id) return 0;
  *leader = v->member[0] == v->me;
  return (i32)v->size;
}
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

#include "town_play.h"
#include "town_hud.h"

// the server's mobs over the sim's: spawn, position, HP, the hits that landed, the death and both corpse phases, animated
// as they change; a slot empties only when the server's ghost does or leaves relevance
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
      FfPlayMobSaid said = {.pos = m->pos, .heading = m->yaw, .hp = m->hp, .max_hp = m->max_hp, .serial = m->serial,
                            .hits = m->hits, .swing_seq = m->swing_seq, .swing_method = m->swing_method,
                            .strike_seq = m->strike_seq, .strike_ring = FF_MOB_STRIKES, .moving = m->moving,
                            .strike_damage = m->strike_damage,
                            .death_force = m->death_force, .death_angle = m->death_angle};
      flyff_world_height(said.pos.x, said.pos.z, &said.pos.y);
      said.phase = m->state == FF_TOWN_MOB_CORPSE      ? FF_MOB_CORPSE
                   : m->state == FF_TOWN_MOB_DISAPPEAR ? FF_MOB_DISAPPEAR
                   : m->act == FF_TOWN_ACT_RAGE        ? FF_MOB_CHASE
                   : m->act == FF_TOWN_ACT_RETURN      ? FF_MOB_RETURN
                                                       : FF_MOB_IDLE;
      ff_play_mob_said(p, &p->mobs[m->slot], &said);
    }
  }
  for (u32 i = 0; i < p->count; ++i)
    if (!seen[i] && p->mobs[i].state != FF_MOB_EMPTY) ff_play_mob_lost(&p->mobs[i]);
  tctx_temp_allocator_end(ta);
}

// what the v15 client shows for a FF_TID_*, NULL when it shows nothing
static CString ff_town_tid_text(u32 tid) {
  return tid == FF_TID_LACKMONEY       ? "You do not have enough Penya."
                 : tid == FF_TID_LACKSPACE     ? "There is no room in your inventory."
                 : tid == FF_TID_QUEST_NOSPACE ? ff_quest_text.no_space
                 : tid == FF_TID_SLOTFULL      ? "Your inventory is full."
                 : tid == FF_TID_PRIORITY      ? "Another player has priority on this item."
                 : tid == FF_TID_HAND          ? "This weapon cannot attack yet."
                 : tid == FF_TID_REQFP         ? (CString)ff_skill_reqfp_text
                 : tid == FF_TID_BLOCKTARGETING ? (CString)ff_skill_block_text
                 : tid == FF_TID_RESKILLPOINT  ? (CString)ff_skill_points_text
                 : tid == FF_TID_BLINK_LIMIT   ? (CString)ff_blink_limit_text
                 // DoUseSkill's AddText of a raw string, never looked up in textClient (MoverSkill.cpp:638-646)
                 : tid == FF_TID_SKILLLEVEL1   ? "SkillLevel1 "
                 : tid == FF_TID_SKILLLEVEL2   ? "SkillLevel2 "
                 : tid == FF_TID_NOTELEWEAPON  ? (CString)ff_skill_noteleweapon_text
                 : tid == FF_TID_DONOTUSEBUFF  ? (CString)ff_skill_donotusebuff_text
                 : tid == FF_TID_LIMITHP       ? (CString)ff_limit_hp_text
                 : tid == FF_TID_LIMITMP       ? (CString)ff_limit_mp_text
                 : tid == FF_TID_LIMITFP       ? (CString)ff_limit_fp_text
                 : tid == FF_TID_WRONGITEM     ? (CString)ff_skill_wrongitem_text
                 : tid == FF_TID_FLIGHT_NOUSE  ? (CString)ff_flight_nouse_text
                 : tid == FF_TID_USINGNOTLEVEL ? (CString)ff_using_not_level_text
                                               : ff_party_refused_text(tid);
}

// the server's answer to a request it turned down, as the v15 client shows it
static void ff_town_refused(FlyffRuntime *s, u32 tid, i32 op) {
  log_info("Flaris: server refused request % (reason %)", fmt_i32(op), fmt_u32(tid));
  CString text = ff_town_tid_text(tid);
  if (text) ff_hud_message(&s->hud, &s->play, text);
}

// the server's character over the client's combat state, then its job skills
static void ff_town_character(FlyffRuntime *s, const FfCharacter *c, const FfProgress *g, const FfBuffs *buffs) {
  FfPlay *p = &s->play;
  ff_town_play_character(p, s->items.bonus, c, g, buffs);
  FfSkills *sk = &s->build.skills;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    sk->level[i] = g->skill[i];
    if (ff_job_skills[i].id == ff_skill_specs[0].id) p->clean_hit = sk->level[i] > 0;
    i32 slot = ff_town_slot_of_job(i + 1);
    if (slot) p->slot_rank[slot] = sk->level[i];
  }
  if (!sk->warning) ff_skills_open(sk, p);
}

// what the buff window shows: the server's rows at its tick in network play, the solo list otherwise
static FfTownBuffView ff_town_buffs_shown(FlyffRuntime *s) {
  if (!s->client) return ff_build_buff_view(&s->build.buffs);
  f32 fraction;
  return ff_town_buff_view(&s->seen.said.buffs, netcode_client_server_tick(s->client, &fraction));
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

// the owned avatar's mover as the netcode predicts it, with a destination not yet taken already set
static b32 ff_town_predicted(FlyffRuntime *s, FfMotion *m) {
  const FfBody *b = s->seen.own ? ecs_component_get(s->ecs, s->seen.own, FfBody) : NULL;
  const FfStride *t = s->seen.own ? ecs_component_get(s->ecs, s->seen.own, FfStride) : NULL;
  if (!b || !t) return false;
  *m = ff_town_motion(b, t);
  if (s->seen.click != t->click) ff_motion_set_dest(m, s->seen.dest);
  return true;
}

// main lane, before the netcode samples input: the owned avatar's input, then what the server says it holds
static void ff_town_client(FlyffRuntime *s) {
  if (!s->client) return;
  for (u32 i = 0; i < s->play.picked_count; ++i) {
    u32 request = ff_town_ask(&s->asks, FF_REQ_PICKUP, s->play.picked[i], 0, 0, 0);
    for (FfPlayCoin *c = s->play.coins; c; c = c->next)
      if (c->serial == s->play.picked[i]) c->request = request, c->asked = request != 0;
  }
  s->play.picked_count = 0;
  // a request the full queue declined is not waiting for any answer: the player is told and may ask again
  if (s->asks.declined) ff_hud_message(&s->hud, &s->play, "Too many requests are waiting. Try again."), s->asks.declined = false;
  // the cast shows only while the owned avatar's newest snapshot says it runs
  s->hud.cast = 0, s->play.casting = false;
  EcsEntity own = 0, waiting = 0;
  ecs_query_foreach(ecs_query(s->ecs, EcsIn(NetGhost), EcsWith(FfInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 k = 0; k < it.count; k++)
      if (g[k].owner == 1 && g[k].id) {
        if (ecs_component_get(s->ecs, it.entities[k], FfSession)) waiting = it.entities[k];
        else own = it.entities[k];
      }
  }
  FfSession session;
  if (!own && ff_town_read_session(s->ecs, waiting, s->client, &session)) ff_town_waiting(s, waiting, &session);
  if (s->seen.own != own) s->seen.joined = false;
  s->seen.own = own;
  if (!own) return;
  FfInput *in = ecs_component_get_mut(s->ecs, own, FfInput);
  const FfBody *body = ecs_component_get(s->ecs, own, FfBody);
  const NetGhost *ghost = ecs_component_get(s->ecs, own, NetGhost);
  if (!in || !body || !ghost) return;
  // what the server holds of the avatar comes from its newest snapshot, which the predicted entity takes only when a
  // rollback restores it
  if (!ff_town_read_avatar(s->client, ghost->id, &s->seen)) return;
  const FfPurse *purse = &s->seen.said.purse;
  const FfBank *bank = &s->seen.said.bank;
  const FfGear *gear = &s->seen.said.gear;
  const FfCharacter *character = &s->seen.said.character;
  const FfProgress *progress = &s->seen.said.progress;
  const FfQuestLog *log = &s->seen.said.quests;
  const FfFeed *feed = &s->seen.said.feed;
  if (!s->seen.joined) {
    // a returning character stands where it left, facing the way it faced, the camera behind it
    s->seen.joined = true;
    s->seen.walk_count = s->seen.said.stride.walk_count;
    s->seen.flight_count = s->seen.said.flight.flight_count;
    s->seen.flight_mouse_x = s->seen.said.flight.flight_mouse_x;
    s->seen.flight_mouse_y = s->seen.said.flight.flight_mouse_y;
    s->seen.walk_key = s->seen.walk_poll = false;
    s->focus = s->play.position = body->pos;
    s->seen.feed_seq = feed->seq;
    s->seen.swings_seen = s->seen.said.stride.swings;
    s->seen.own = own;
    if (ff_town_predicted(s, &s->motion)) {
      s->heading = ff_motion_heading(&s->motion);
      ff_camera_lock(&s->cam, s->motion.angle);
      ff_camera_frame(&s->cam, s->motion.angle, 15);
    }
  }
  ff_party_nearby(&s->party, s->ecs, own);
  ff_town_client_bar(&s->seen, &s->asks, &s->hud, &s->play);
  ff_town_client_cast(&s->asks, &s->hud, s->party.selected, s->seen.said.gear.item[FF_PARTS_RIDE] != 0);
  ff_town_client_combat(&s->seen, &s->asks, &s->play, &s->interact);
  if (ff_town_client_bank(&s->seen, &s->asks, body->pos, s->items.bank_closing)) ff_item_ui_moved(&s->items, &s->applets);
  s->items.bank_closing = false;
  ff_town_client_input(&s->seen, &s->asks, in, netcode_client_input_tick(s->client));
  f32 fraction = 0;
  s->play.server_tick = (u32)netcode_client_server_tick(s->client, &fraction);
  s->play.server_time = (f32)s->play.server_tick / 60.0f;
  // the server's item cast as its gauge fills: the time since it began over dwSkillReadyType (MoverRender.cpp:1997-2003)
  const FfCast *cast = &s->seen.said.cast;
  const FfItemProp *casting = cast->slot ? ff_item_prop(cast->item) : NULL;
  s->hud.cast = casting && casting->ready_ms
                    ? m_clampf(1.0f - ((f32)cast->end / 60.0f - s->play.server_time) * 1000.0f / (f32)casting->ready_ms, .01f, 1)
                    : 0;
  ff_town_client_ground(s->ecs, &s->play, feed);
  ff_town_mobs_client(s);
  // a returning character's guide resumes after the chapter the server kept, which the quest precheck reads
  if (progress->tutorial > s->tutorial.completed)
    ff_tutorial_start(&s->tutorial, character->level, progress->tutorial, s->tutorial.mode, s->tutorial.family);
  if (s->tutorial.completed > MAX(s->seen.tutorial, progress->tutorial)) {
    if (ff_town_ask(&s->asks, FF_REQ_TUTORIAL, (u32)s->tutorial.completed, 0, 0, 0)) s->seen.tutorial = s->tutorial.completed;
  }
  b32 refused = false;
  for (u32 n = MAX(s->seen.feed_seq, feed->seq > FF_TOWN_FEED ? feed->seq - FF_TOWN_FEED : 0); n < feed->seq; ++n) {
    u32 at = n % FF_TOWN_FEED;
    if (feed->kind[at] == FF_FEED_ITEM) ff_item_ui_logged(&s->items, feed->b[at] > 0 ? "item_add" : "item_remove", feed->a[at], feed->b[at] > 0 ? feed->b[at] : -feed->b[at]);
    if (feed->kind[at] == FF_FEED_PENYA) ff_item_ui_logged(&s->items, "penya", 0, feed->b[at]);
    if (feed->kind[at] == FF_FEED_LEVEL) ff_play_emit(&s->play, ff_player_spec.id, FF_CUE_LEVEL, NULL, 0);
    if (feed->kind[at] == FF_FEED_USED) ff_item_ui_used(&s->items, feed->a[at]);
    if (feed->kind[at] == FF_FEED_REVIVED) {
      s->focus = s->play.position = body->pos;
      s->motion = ff_motion_start(body->pos, s->heading);
      ff_play_revived(&s->play);
    }
    // a mob's strike: the damage motion unless a swing plays, or the death; a miss shows nothing (AddDamage AF_MISS)
    if (feed->kind[at] == FF_FEED_STRUCK && feed->b[at] > 0) {
      u32 slot = feed->a[at] & 0xffffu;
      u32 mover = slot < s->play.count && s->play.mobs[slot].spec ? s->play.mobs[slot].spec->id : 0;
      if (!s->play.swing.active) ff_play_player_hurt(&s->play, "MTI_DMG1");
      ff_play_emit(&s->play, ff_player_spec.id, FF_CUE_HIT, !s->play.swing.active ? s->play.reaction : NULL, mover);
    }
    if (feed->kind[at] == FF_FEED_DEATH) {
      u32 slot = feed->a[at];
      u32 mover = slot < s->play.count && s->play.mobs[slot].spec ? s->play.mobs[slot].spec->id : 0;
      // the pose itself follows the server's HP (ff_play_pose); this only plays the fall from its start, with the cue
      s->play.pending_slot = s->play.target = -1;
      s->play.fell = true, s->play.reaction = NULL;
      ++s->play.motion_seq;
      ff_play_emit(&s->play, ff_player_spec.id, FF_CUE_DIE, "MTI_DIE1", mover);
    }
    if (feed->kind[at] == FF_FEED_REFUSED) {
      refused = true;
      ff_town_refused(s, feed->a[at], feed->b[at]);
    }
    if (feed->kind[at] == FF_FEED_NOTICE && ff_town_tid_text(feed->a[at]))
      ff_hud_message(&s->hud, &s->play, ff_town_tid_text(feed->a[at]));
    ff_item_ui_bank_said(&s->items, &s->applets, feed->kind[at], feed->a[at], feed->b[at], feed->req[at]);
    ff_party_said(&s->party, &s->hud, &s->play, feed->kind[at], feed->a[at], feed->b[at]);
    if (feed->kind[at] == FF_FEED_QUEST)
      log_info("Flaris: server quest % state %", fmt_u32(feed->a[at]), fmt_i32(feed->b[at]));
    if (feed->kind[at] == FF_FEED_BUFF) log_info("Flaris: npc buff % level % landed", fmt_u32(feed->a[at]), fmt_i32(feed->b[at]));
    if (feed->kind[at] == FF_FEED_BUFF_LEVEL || feed->kind[at] == FF_FEED_BUFF_FAILED)
      ff_hud_buff_said(&s->hud, &s->play, feed->kind[at], feed->a[at], feed->b[at]);
  }
  s->seen.feed_seq = feed->seq;
  // the client shows only what the server holds; a refusal reloads all of it
  if (refused || memcmp(&s->seen.purse, purse, sizeof *purse) || memcmp(&s->seen.bank, bank, sizeof *bank) ||
      memcmp(&s->seen.gear, gear, sizeof *gear)) {
    s->seen.purse = *purse, s->seen.bank = *bank, s->seen.gear = *gear;
    ff_town_items_load(&s->items.items, purse, bank, gear);
    ff_town_play_gear(&s->play, s->items.bonus, &s->items.items);
  }
  ff_item_ui_bank(&s->items, &s->applets, s->seen.bank_leave ? 0 : bank->open, bank->locked);
  ff_item_ui_settle(&s->items);
  if (refused || memcmp(&s->seen.quests, log, sizeof *log)) {
    s->seen.quests = *log;
    ff_town_quests_load(&s->quests, log, s->quests.host);
  }
  ff_npc_quest_answer(&s->town, &s->applets, feed);
  if (refused || memcmp(&s->seen.character, character, sizeof *character) || memcmp(&s->seen.progress, progress, sizeof *progress) ||
      memcmp(&s->seen.buffs, &s->seen.said.buffs, sizeof s->seen.buffs)) {
    s->seen.character = *character, s->seen.progress = *progress, s->seen.buffs = s->seen.said.buffs;
    ff_town_character(s, character, progress, &s->seen.buffs);
  }
}

// IntersectObjLine(NULL, start, end, FALSE, FALSE) between the actors before a skill request (MoverMove.cpp:83-87):
// the first touching face of a static object's collision mesh; retail walks only unculled objects, nearest first
static b32 ff_play_line_blocked(void *context, v3 from, v3 to) {
  f32 t;
  return ff_collision_line(from, to, FF_COLL_CLIENT, &t);
}

static void ff_play_start_session(FlyffRuntime *s, b32 assist) {
  s->play = (FfPlay){0};
  s->hud = (FfPlayHud){.said = ff_town_buff_said};
  s->queued = (FfMotionInput){0};
  s->interact = (FfInteraction){0};
  s->player_seq = 0;
  ff_play_init(&s->play, s->assets);
  ff_play_preset(&s->play, assist);
  s->play.sex = FF_SEX_MALE;
  s->play.on_cue = ff_game_cue;
  s->play.cue_context = s;
  s->play.remote = s->client != NULL;
  s->play.line_blocked = ff_play_line_blocked;
  s->play.pose_at = ff_model_seek;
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
  s->asks = (FfTownAsks){0};
  s->seen = (FfTownSeen){0};
  ff_item_ui_start(&s->items, &s->asks);
  ff_party_ui_start(&s->party, &s->allocator, s->client != NULL);
  s->town.asks = &s->asks;
  s->build = (FfBuild){.asks = &s->asks};
  ff_quests_init(&s->quests, (FfQuestHost){s, ff_qh_level, ff_qh_job, ff_qh_sex, ff_qh_gold, ff_qh_exp_percent, ff_qh_item_count,
                                           ff_qh_skill_level, ff_qh_empty_slots, ff_qh_create_item, ff_qh_remove_item,
                                           ff_qh_add_gold, ff_qh_add_exp, ff_qh_add_skill_points, ff_qh_random, ff_qh_event,
                                           ff_qh_tutorial, ff_qh_party});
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

static b32 ff_world_riding(const FlyffRuntime *s) {
  return s->seen.joined && s->seen.said.gear.item[FF_PARTS_RIDE] != 0;
}

static i32 ff_play_next_target(FlyffRuntime *s) {
  FfPlay *p = &s->play;
  i32 first = -1, next = -1, previous = p->target;
  f32 nearest = FLT_MAX, after = FLT_MAX;
  f32 start = previous >= 0 && (u32)previous < p->count && ff_play_targetable(p->mobs+previous)
      ? v3_distancesq(s->focus,p->mobs[previous].pos) : -1;
  for (u32 i = 0; i < p->count; i++) {
    if (!ff_play_targetable(p->mobs+i)) continue;
    if (ff_world_riding(s) && !ff_combat_air_target(true, p->mobs[i].spec)) continue;
    f32 d = v3_distancesq(s->focus,p->mobs[i].pos);
    if (d < nearest) { nearest = d; first = (i32)i; }
    if ((d > start || (d == start && (i32)i > previous)) && d < after) { after = d; next = (i32)i; }
  }
  return next >= 0 ? next : first;
}

typedef struct {
  FlyffRuntime *s;
  AppMemory *memory;
  b32 over_ui;
} FfWorldFrame;

static b32 ff_world_route(void *ctx, const AppInputEvent *e) {
  FfWorldFrame *f = ctx;
  FlyffRuntime *s = f->s;
  ff_keys_capture(&s->keys,ff_ui_key_owner(s));
  b32 owned = ff_ui_key_message(s,e,(f32)f->memory->canvas_width,(f32)f->memory->canvas_height,!f->over_ui);
  ff_keys_capture(&s->keys,ff_ui_key_owner(s));
  if (e->type == INPUT_EVENT_KEYDOWN && ff_pointer_key(e->key.type) &&
      (f->over_ui || ff_play_hud_over(&s->input,f->memory->canvas_width,f->memory->canvas_height,s->hud.hidden)))
    return false;
  return owned;
}

static void ff_world_press(void *ctx, u32 key) {
  FfWorldFrame *f = ctx;
  FlyffRuntime *s = f->s;
  FfPlay *p = &s->play;
  InputSystem *in = &s->input;
  AppMemory *memory = f->memory;
  b32 riding = ff_world_riding(s);
  if (riding && key == KEY_SPACE && p->hp > 0) {
    ++s->seen.flight_count;
    return;
  }
  // the training class switch is local play only: the server owns a network character's job
  if (key == KEY_F10 && !s->client) s->hud.confirm_reset = !s->hud.confirm_reset;
  if (key == KEY_ESCAPE) {
    s->hud.confirm_reset = false;
    ff_play_escape(p, &s->interact, &s->motion);
  }
  if (key == KEY_ENTER) {
    if (s->hud.confirm_reset) {
      b32 assist = !p->assist;
      ff_equipment_release(s->ecs,s->assets,&s->equipped);
      ff_play_destroy(p,s->ecs,s->assets);
      ff_play_start_session(s,assist);
    } else if (p->hp <= 0 && !s->client) {
      ff_play_revive(p);
      s->focus = ff_play_revival;
      flyff_world_height(s->focus.x,s->focus.z,&s->focus.y);
      s->queued = (FfMotionInput){0};
      s->motion = ff_motion_start(s->focus, s->heading);
    }
  }
  if (key == KEY_TAB && p->hp > 0) {
    p->target = ff_play_next_target(s);
    ff_interact_cancel(&s->interact);
    s->queued.clear = true;
    if (p->target >= 0)
      log_info("Flaris: targeting % (level %)", fmt_cstr(p->mobs[p->target].name),fmt_i32(p->mobs[p->target].level));
  }
  if (key != MOUSE_LEFT || s->hud.confirm_reset || p->hp <= 0) return;
  ff_play_hud_interrupt(&s->hud);
  FfMotionInput keys = ff_world_motion_keys(&s->keys,false);
  v3 origin = s->camera.pos;
  v3 dir = ff_camera_pick_ray(origin, ff_camera_target(s->focus), (f32)memory->canvas_width,
                           (f32)memory->canvas_height, in->mouse_pos.x, in->mouse_pos.y);
  // the retail far plane, not the render camera's longer draw distance (World3D.cpp:106)
  FfPickScene scene = {s->ecs,s->assets,s->renderer,&s->camera};
  if (riding) {
    FfPick pick = ff_interact_pick(p,s->ecs,s->renderer,origin,dir,FF_CAMERA_FAR);
    if (!s->keys.down[MOUSE_RIGHT] && (u32)pick.mob < p->count && ff_combat_air_target(true,p->mobs[pick.mob].spec))
      p->target = pick.mob;
    return;
  }
  FfClickResult click = ff_dispatch_click(p,&s->interact,&s->motion,keys,&s->field,&scene,origin,dir,FF_CAMERA_FAR);
  if (click.kind == FF_CLICK_NPC) {
    i32 npc = click.npc;
    FfAppletRect bound = ff_npc_screen_bounds(s->ecs,s->renderer,ff_npc_instance(&s->field,&ff_npcs[npc]),&s->camera,
                                              (f32)memory->canvas_width,(f32)memory->canvas_height);
    // in range ShowMoverMenu calls ClearDest; out of range SetDestObj walks to the NPC
    b32 walk_to = !ff_npc_click(&s->town,&s->applets,s->ui,npc,s->focus,ff_play_base_job(p),bound);
    if (walk_to) ff_play_ground_click(p,&s->interact,&s->motion,keys,ff_npcs[npc].position);
    s->queued.clear = !walk_to;
    if (walk_to) {
      log_info("Flaris: npc click -> walk to %", fmt_cstr(ff_npcs[npc].key));
    }
    return;
  }
  b32 walk_to = click.kind == FF_CLICK_WALK;
  if (walk_to) s->queued.clear = false;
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
    log_info("Flaris: land click -> walk to %,%", fmt_i32((i32)click.point.x), fmt_i32((i32)click.point.z));
    ff_effects_move_mark(&s->effects, s->ecs, s->renderer, click.point, click.normal);
  } else {
    log_info("Flaris: click missed terrain");
  }
}

void ff_world_frame_inputs(FlyffRuntime *s, AppMemory *memory, b32 over_ui) {
  FfWorldFrame frame = {s,memory,over_ui};
  AppInputEvents messages = memory->input_events;
  for (u32 n=0; n<messages.len; ++n) {
    AppInputEvent *e = &messages.events[n];
    if (e->type == INPUT_EVENT_TOUCH_START && s->input.mouse_touch_bridged &&
        e->touch.id == s->input.mouse_touch_id && s->input.buttons[MOUSE_LEFT].pressed_this_frame) {
      s->world_touch = true;
      s->world_touch_id = e->touch.id;
      *e = (AppInputEvent){.type=INPUT_EVENT_KEYDOWN,.key.type=MOUSE_LEFT};
    } else if (e->type == INPUT_EVENT_TOUCH_END && s->world_touch && e->touch.id == s->world_touch_id) {
      s->world_touch = false;
      *e = (AppInputEvent){.type=INPUT_EVENT_KEYUP,.key.type=MOUSE_LEFT};
    }
  }
  if (s->world_touch && (!s->input.mouse_touch_bridged || messages.focus_lost)) {
    s->world_touch = false;
    s->keys.down[MOUSE_LEFT] = false;
  }
  ff_keys_capture(&s->keys,ff_ui_key_owner(s));
  if (messages.focus_lost) s->hud.down = s->hud.drag = 0;
  ff_ui_pointer_begin(&s->items,messages.focus_lost);
  ff_play_world_messages(&s->keys,&s->play,&s->interact,&messages,&frame,ff_world_route,ff_world_press);
  ff_ui_applet_shortcuts(s);
  ff_keys_capture(&s->keys,ff_ui_key_owner(s));
  ff_taskbar_poll(&s->items,&s->hud,&s->play,s->keys.down);
  ff_keys_project(&s->keys,&s->input);
  if (ff_world_riding(s)) {
    if (ff_camera_dragged(&s->input,&s->keys)) {
      s->seen.flight_mouse_x += (u32)(i32)s->input.mouse_delta.x;
      s->seen.flight_mouse_y += (u32)(i32)s->input.mouse_delta.y;
    }
    if (s->keys.mmb_held_during) ff_camera_drag(&s->cam,s->input.mouse_delta.x,s->input.mouse_delta.y);
    ff_camera_wheel_messages(&s->cam,&memory->input_events);
  } else ff_camera_messages(&s->cam,&s->input,&memory->input_events,&s->keys);
}

static void ff_play_controls(FlyffRuntime *s, AppMemory *memory, b32 tutorial_over) {
  InputSystem *in = &s->input;
  FfPlay *p = &s->play;
  // network play: the frame's clicks and steps start from the mover the netcode predicts, and what they set becomes
  // the input
  FfMotion predicted;
  b32 net_motion = s->client && s->seen.joined && ff_town_predicted(s, &predicted);
  b32 riding = ff_world_riding(s);
  if (net_motion) {
    s->motion = predicted;
    u32 pending = s->seen.walk_count - predicted.walk_count;
    s->motion.walk ^= pending & 1u;
    if (pending && !(s->seen.keys & FF_KEY_DEST)) s->motion.has_dest = false;
    s->motion.walk_count = s->seen.walk_count;
    s->motion.walk_key = s->seen.walk_key;
    s->focus = predicted.pos;
  }
  for (u32 i=0; i<KEY_MAX; i++) {
    if (in->buttons[i].pressed_this_frame) { ff_media_audio_gesture(&s->media); break; }
  }
  AppButton hud_left = in->buttons[MOUSE_LEFT], hud_right = in->buttons[MOUSE_RIGHT];
  ff_world_frame_inputs(s,memory,tutorial_over);
  if (ff_camera_dragged(in,&s->keys) ||
      in->buttons[KEY_LEFT].is_pressed || in->buttons[KEY_RIGHT].is_pressed)
    ff_tutorial_event(&s->tutorial, 1, 0, NULL);
  if (in->scroll_delta.y || in->buttons[KEY_PAGE_UP].is_pressed || in->buttons[KEY_PAGE_DOWN].is_pressed)
    ff_tutorial_event(&s->tutorial, 2, 0, NULL);
  if (in->buttons[KEY_SPACE].pressed_this_frame) ff_tutorial_event(&s->tutorial, 3, 32, NULL);
  if (in->buttons[KEY_W].is_pressed || in->buttons[KEY_S].is_pressed)
    ff_tutorial_event(&s->tutorial, 6, 0, NULL);
  // the steps after this frame's messages read each key as its last message left it
  b32 w = s->keys.down[KEY_W], back = s->keys.down[KEY_S];
  b32 left = s->keys.down[KEY_A], right = s->keys.down[KEY_D];
  // A is LTURN (+4 degrees a frame) and D is RTURN; there is no strafe without __Y_INTERFACE_VER3
  // X is read as a level by ControlGround itself, so a tap between two passes is never seen
  FfMotionInput input = ff_world_motion_keys(&s->keys,s->hud.confirm_reset);
  if (net_motion) {
    s->seen.jump = !riding && (s->seen.jump || in->buttons[KEY_SPACE].pressed_this_frame);
    s->seen.clear = s->seen.clear || s->queued.clear;
  }
  b32 was_walk = s->motion.walk;
  if (!riding && in->buttons[KEY_SPACE].pressed_this_frame) s->motion.jump_latch = true;
  s->motion.pos = s->focus;
  FfCameraKeys cam_keys = {s->keys.down[KEY_LEFT], s->keys.down[KEY_RIGHT],
                           s->keys.down[KEY_UP], s->keys.down[KEY_DOWN],
                           s->keys.down[KEY_PAGE_UP], s->keys.down[KEY_PAGE_DOWN]};
  i32 was_jump = s->motion.jump;
  u32 before_kills = p->kills;
  input.locked = s->hud.confirm_reset;
  // shortcuts only command or reserve here; whatever they start starts inside a step
  if (!s->hud.confirm_reset) {
    i32 top = ff_applet_top(&s->applets,in->mouse_pos.x,in->mouse_pos.y);
    if (!tutorial_over && ff_ui_key_owner(s) != FF_KEY_MODAL &&
        (!ff_applets_over(&s->applets,in,memory->canvas_width,memory->canvas_height) ||
         (top >= 0 && ff_applet_windows[top].owned))) {
      in->buttons[MOUSE_LEFT] = hud_left;
      in->buttons[MOUSE_RIGHT] = hud_right;
      ff_ui_remaining_pointer(&s->items,in,&memory->input_events);
    }
    ff_play_hud_input(&s->hud,p,in,memory->canvas_width,memory->canvas_height);
    if (s->hud.approach) {
      s->hud.approach = false;
      ff_interact_click(&s->interact,p,(FfPick){.mob=p->target});
    }
    // the revival window's Lodestar button: PACKETTYPE_REVIVAL_TO_LODESTAR (WndField.cpp:12268-12270)
    if (s->hud.revive) {
      s->hud.revive = false;
      if (s->client && p->hp <= 0) ff_town_ask(&s->asks, FF_REQ_REVIVE, 0, 0, 0, 0);
    }
  }
  b32 wasd = w || back || left || right, dragging = s->keys.down[riding ? MOUSE_MIDDLE : MOUSE_RIGHT];
  u32 walks_before_poll = s->motion.walk_count;
  for (u32 ticks = ff_motion_ticks(&s->motion_clock, memory->dt); ticks; --ticks) {
    ff_camera_recentre(&s->cam, s->motion.angle, dragging, wasd);
    input.clear = s->queued.clear;
    s->queued.clear = false;
    // with no server a skill request is accepted before the next step, the earliest OnUseSkill could land; with one,
    // when the server starts its swing (ff_town_client)
    if (!s->client) ff_interact_accept(&s->interact, p);
    ff_play_hud_step(&s->hud, p);
    if (riding) {
      ff_interact_cancel(&s->interact);
      p->chain = false;
      p->cmd = p->cmd_target = p->next_action = -1;
      if (p->request_slot < 0 && p->hp > 0 && (s->keys.down[MOUSE_LEFT] || s->keys.down[KEY_INSERT]) &&
          (u32)p->target < p->count && ff_play_targetable(p->mobs+p->target) &&
          ff_combat_air_target(true,p->mobs[p->target].spec) && !ff_play_movement_locked(p) &&
          ff_play_reaches(p,0,p->target,s->motion.pos)) {
        p->request_slot = 0;
        p->request_target = p->target;
        p->request_serial = p->mobs[p->target].serial;
      }
      ff_play_tick(p,s->ecs,s->assets,s->motion.pos,FF_STEP_SECONDS);
    } else if (ff_play_step(p, &s->interact, &s->motion, input, s->keys.down[MOUSE_LEFT], ff_player_spec.speed,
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
  if (net_motion) {
    // the destination the steps set is a new click unless the prediction already follows it
    if (s->motion.has_dest && (!predicted.has_dest || s->motion.dest.x != predicted.dest.x ||
                               s->motion.dest.z != predicted.dest.z || s->motion.dest.y != predicted.dest.y)) {
      ++s->seen.click;
      s->seen.dest = s->motion.dest;
    }
    s->seen.walk_key = s->motion.walk_key;
    if (p->hp > 0 && s->seen.walk_count != s->motion.walk_count) {
      s->seen.walk_poll = walks_before_poll != s->motion.walk_count;
      s->seen.walk_count = s->motion.walk_count;
    }
    s->seen.keys = (w ? FF_KEY_AHEAD : 0) | (back ? FF_KEY_BACK : 0) | (left ? FF_KEY_LEFT : 0) |
                   (right ? FF_KEY_RIGHT : 0) | (!riding && input.jump ? FF_KEY_JUMP : 0) |
                   (s->hud.confirm_reset ? FF_KEY_LOCKED : 0) | (p->chain && p->next_action < 0 ? FF_KEY_CHAIN : 0) |
                   (s->motion.has_dest ? FF_KEY_DEST : 0);
    s->motion = predicted;
  }
  s->focus = s->motion.pos;
  if (was_jump == FF_JUMP_NONE && s->motion.jump != FF_JUMP_NONE) log_info("Flaris: jump");
  if (was_walk != s->motion.walk) log_info("Flaris: %", fmt_cstr(s->motion.walk ? "walk" : "run"));
  s->heading = ff_motion_heading(&s->motion);
  s->navigating = s->motion.has_dest;
  if (before_kills != p->kills)
    log_info("Flaris: kills %, earned XP %, player HP %/%",fmt_u32(p->kills),fmt_i64(p->earned_xp),
             fmt_i32(p->hp),fmt_i32(p->max_hp));
  if (!s->hud.confirm_reset) {
    b32 shift = in->buttons[KEY_LEFT_SHIFT].is_pressed || in->buttons[KEY_RIGHT_SHIFT].is_pressed;
    for (i32 i=0; i<4; i++) {
      if (!shift || !in->buttons[KEY_1+i].pressed_this_frame) continue;
      if (s->client && p->hp > 0 && p->stat_points > 0)
        ff_town_ask(&s->asks, FF_REQ_STATS, i == 0, i == 1, i == 2, i == 3);
      else if (!s->client) ff_play_allocate(p,i);
    }
  }
}

static void ff_play_present(FlyffRuntime *s) {
  FfPlay *p = &s->play;
  flyff_world_update(s->ecs,s->assets,&s->field,s->focus);
  report_first_window(s);
  if (!s->player_live)
    s->player_live = ff_model_spawn_player(s->ecs,s->assets,actor_transform(s),&s->player);
  if (s->player_live) {
    b32 loop;
    f32 seek;
    CString token = ff_play_pose(p, &s->motion, s->landing > 0, &loop, &seek);
    Transform tr = actor_transform(s);
    // the server's PARTS_RIDE seats the rider; the predicted avatar carries its pitch, propulsion and turn
    const FfRideDef *ride = ff_ride_def(s->client ? s->seen.said.gear.item[FF_PARTS_RIDE] : 0);
    b32 mounted = ride && p->hp > 0;
    if (ride) {
      const FfBody *body = s->seen.own ? ecs_component_get(s->ecs,s->seen.own,FfBody) : NULL;
      const FfFlight *flight = s->seen.own ? ecs_component_get(s->ecs,s->seen.own,FfFlight) : NULL;
      tr.rotation = ff_ride_rotation(s->heading, body ? body->flight_pitch : 0);
      if (mounted) token = ff_ride_pose(ride, flight && flight->flight_on, s->motion.turn), loop = true, seek = -1;
    }
    ff_model_set_transform(s->ecs,&s->player,tr);
    i32 playing = ff_model_play(s->ecs,s->assets,&s->player,token,loop,!mounted && s->player_seq != p->motion_seq);
    s->player_seq = p->motion_seq;
    if (playing == 1 && seek >= 0) {
      ff_model_speed(s->ecs,&s->player,0);
      ff_model_seek(s->ecs,&s->player,seek);
    } else if (playing == 1) {
      ff_model_speed(s->ecs,&s->player,p->player_motion && !mounted ? p->motion_speed : 1);
    }
    ff_model_report_pose(s->ecs,s->assets,&s->player);
    ff_equipment_update(s->ecs,s->assets,&s->equipped,&s->player,p->weapon_id);
    ff_ride_update(s->ecs,s->assets,&s->ride,&s->player,ride ? ride->item : 0);
  }
  ff_media_location(&s->media,s->focus);
}
#endif
