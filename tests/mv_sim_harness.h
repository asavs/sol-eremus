// An in-process Hearthvale: the real server world and up to MT_MAX client worlds, joined by a scripted line (latency, jitter, loss, duplicates)
#ifndef H_MV_SIM_HARNESS
#define H_MV_SIM_HARNESS

#include "tests/test_framework.h"
#include "hz_engine.h"
#include "ecs/ecs.h"
#include "ecs/ecs.gen.h"
#include "ecs/ecs_netcode/ecs_netcode.h"
#include "assets/assets.h"
#include "ecs/ecs_assets/ecs_assets.h"
#include "ecs/ecs_physics/ecs_physics.h"
#include "ecs/renderer/ecs_renderer.h"
#include "ecs/renderer/ecs_renderer.gen.h"
#include "scene/scene.h"
#include "ecs/transform/ecs_transform.h"
#include "ecs/transform/ecs_transform.gen.h"
#include "ecs/terrain/ecs_terrain.h"
#include "gameplay/character/character.h"
#include "gameplay/multiplayer/multiplayer.h"
#include "lib/allocator_tlsf.h"
#include "lib/hzmath.h"
#include "lib/radix_sort.h"
#include "lib/random.h"
#include "lib/string.h"
#include "lib/thread_context.h"
#include "procgen/pg_geo.h"
#include "village_mmo/mv_net_types.h"
#include "village_mmo/mv_net_types.gen.h"
#include "village_mmo/mv_data.h"
#include "village_mmo/mv_buildings.h"
#include "generated/netcode_app.gen.h"

#include "../src/village_mmo/mv_terrain.c"
#include "../src/village_mmo/mv_families.c"
#include "../src/village_mmo/mv_rules.c"
#include "../src/village_mmo/mv_sim.c"
#include "../src/village_mmo/mv_crowd.c"
#include "../src/village_mmo/mv_mobs.c"
#include "../src/village_mmo/mv_npcs.c"
#include "../src/village_mmo/mv_trade.c"
#include "../src/village_mmo/mv_combat.c"
#include "../src/village_mmo/mv_chat.c"
#include "../src/village_mmo/mv_schedule.c"
#include "../src/village_mmo/mv_look.c"
#include "../src/village_mmo/mv_assets.c"

typedef struct MvCrowdDraw MvCrowdDraw;
#include "../src/village_mmo/mv_crowd_draw.c"
#include "../src/village_mmo/mv_crowd_track.c"

#define MV_FIGHT_CAP 2048
#define MT_MAX 8
#define MT_FLYFF 4u
#define MT_PACKETS 16384
#define MT_FIELD_GHOSTS 4096 // mode 3's ghost ids
#define MT_FIELD_MSGS 8
#define MT_HISTORY 256 // ticks of every mob's path kept for the comparison with a client's

typedef struct MtPacket {
  u64 at;
  u32 len, client;
  b32 to_server;
  u8 *data;
} MtPacket;

struct MtSim;
typedef void (*MtDriveFn)(struct MtSim *s, u32 client, void *user);

// what a test asks the next input of a client to carry; the one-shots are cleared once sent
typedef struct MtInput {
  EcsEntity target; // a client-world entity
  b32 trade_set;
  u32 trade_op, trade_arg;
  b32 emote_set;
  u32 emote_id;
  b32 ability_set, attack_set; // one-shot presses
  b32 interact_set, practice_set;
  b32 allocate_set, job_change_set, action_slot_set;
  u32 stat_index;
  u32 ability_slot;
  b32 move_set; // held until cleared: walk with this input and facing
  v2 move;
  f32 yaw;
} MtInput;

// what a client's chat log holds: the lines the server sent it
typedef struct MtLog {
  u32 shown[8]; // lines logged, by MV_CHAT_*
  MvName whisper_from[16]; // each whisperer's name, in the order shown
  u32 whispers;
} MtLog;

typedef struct MtSim {
  TLSFAllocator *tlsf;
  Allocator a;
  ArenaAllocator *arena;
  MvTerrain *terrain;
  EcsWorld *sw, *cw[MT_MAX];
  NetcodeServer *srv;
  NetcodeClient *cl[MT_MAX];
  u32 conn[MT_MAX];
  b32 up[MT_MAX];
  EcsEntity conn_entity[MT_MAX];
  b32 joining[MT_MAX];
  EcsEntity *mob_s, *npc_s, *mob_c[MT_MAX], *npc_c[MT_MAX];
  u32 latency_us, jitter_us, loss_ppm, dup_ppm, snap_cap;
  PCG32_State rng;
  MtPacket *packets;
  u32 packet_count;
  u8 *buf;
  u64 now, next_server, next_client, server_ticks;
  NetTick tick;
  u64 snap_bytes, snaps;
  u64 reliable_at[2][MT_MAX]; // the newest reliable message's arrival, toward the client [0] and the server [1]
  MtInput in[MT_MAX];
  MtDriveFn drive; // main lane, before each client's input of a frame
  void *drive_user;
  MtLog log[MT_MAX];
  MvMobPath *history; // [MT_HISTORY][MV_SPAWN_COUNT], when recording
  b32 field;          // mode 3: the game's tiles and field tiers, and the field messages sent beside the snapshots
  u8 *field_buf;
  u32 field_lens[8];
  u64 rx_bytes[MT_MAX]; // bytes sent toward each client
  b32 record;
} MtSim;

// mode 0: everything relevant at once; 3: the game's tiled, fielded replication and view radius
hz_internal void mt_world_init(MtSim *s, EcsWorld *w, b32 server, u32 mode) {
  ecs_resource_set(w, MvSide, {.client = !server, .flyff = mode == MT_FLYFF, .terrain = s->terrain, .awake_all = true, .view_m = mode == 3u ? 0.0f : 2000.0f});
  if (server) {
    ecs_resource_set(w, MvPlayers, {0});
    ecs_resource_set(w, MultiplayerNet, {0}); // no netcode identities here: multiplayer names everyone "Player n"
    ecs_resource_set(w, MvCrowd, {0});
    ecs_resource_set(w, MvCallers, {0});
    ecs_resource_set_zero(w, MvChat);
    ecs_resource_set(w, MvFight, {.hits = ALLOC_ARRAY(&s->a, MvHit, MV_FIGHT_CAP), .cap = MV_FIGHT_CAP,
                                 .field = mode == MT_FLYFF ? ALLOC(&s->a, MvFfField) : NULL});
  }
  ecs_resource_set(w, MvFurniture, {0}); // the harness builds only the terrain's collider
  ecs_physics_init(w);
  mv_terrain_collider(w, s->terrain);
  CharacterTuning tuning = mv_tuning();
  character_net_init(w, &tuning);
  character_water_set(w, mv_water_at, s->terrain);
  if (server)
    mv_crowd_nav_init(w, s->terrain, &s->a, mv_crowd_agent());
}

hz_internal void mt_client_schedule(void *user, EcsWorld *w) {
  UNUSED(user);
  mv_schedule_tick(w, false);
}

// a client's hello, then the server's join gives it an avatar
hz_internal void mt_connect(MtSim *s, u32 k) {
  s->conn[k] = netcode_server_connection_add(s->srv);
  u8 *hello = ALLOC_ARRAY(&s->a, u8, 256);
  u32 n = netcode_client_write_rpcs(s->cl[k], hello, 256);
  test_check_true(n && netcode_server_receive(s->srv, s->conn[k], hello, n) == NETCODE_RECV_OK);
  ALLOC_FREE(&s->a, hello);
  s->conn_entity[k] = ecs_entity_create(s->sw);
  ecs_component_set(s->sw, s->conn_entity[k], NetConnection, {.id = s->conn[k], .client_id = 1000u + k});
  ecs_component_set(s->sw, s->conn_entity[k], NetConnectionJoined, {0});
  s->joining[k] = true;
  s->up[k] = true;
}

hz_internal MtSim *mt_create(u32 clients, u32 mode, u64 seed) {
  TLSFAllocator *tlsf = tlsf_allocator_create(MB(512), MB(8));
  Allocator a = make_tlsf_allocator(tlsf);
  MtSim *s = ALLOC(&a, MtSim);
  s->tlsf = tlsf;
  s->a = a;
  s->arena = arena_create(MB(128), MB(8));
  Allocator al = make_arena_allocator(s->arena);
  s->terrain = mv_terrain_create(&al);
  s->rng = pcg32_new(seed, 11);
  s->field = mode == 3u;
  s->sw = ecs_world_create();
  mt_world_init(s, s->sw, true, mode);
  NetcodeServerDesc sd = {.world = s->sw, .registry = &app_netcode_registry, .max_ghosts = 2048, .max_connections = MT_MAX, .alloc = &s->a,
                          .max_relevant = 1024, .sphere = {5000.0f, 6000.0f, 1.0f, 1.0f, 1.0f},
                          .play_space = {{-MV_PLAY_HALF, -40.0f, -MV_PLAY_HALF}, {MV_PLAY_HALF, 80.0f, MV_PLAY_HALF}}};
  if (s->field)
    sd = (NetcodeServerDesc){.world = s->sw, .registry = &app_netcode_registry, .max_ghosts = MT_FIELD_GHOSTS, .max_connections = MT_MAX, .alloc = &s->a,
                             .tile_size = MV_TILE_M, .field = {.on = true},
                             .play_space = {{-MV_PLAY_HALF, -40.0f, -MV_PLAY_HALF}, {MV_PLAY_HALF, 80.0f, MV_PLAY_HALF}}};
  s->srv = netcode_server_create(&sd);
  ecs_resource_get_mut(s->sw, MvSide)->srv = s->srv;
  s->mob_s = ALLOC_ARRAY(&s->a, EcsEntity, MV_SPAWN_COUNT);
  mv_mobs_spawn(s->sw, s->terrain, true, s->mob_s);
  netcode_server_scene_add(s->srv, MV_SCENE_MOBS, s->mob_s, MV_SPAWN_COUNT);
  s->npc_s = ALLOC_ARRAY(&s->a, EcsEntity, MV_NPC_COUNT);
  mv_npcs_spawn(s->sw, s->terrain, true, s->npc_s);
  netcode_server_scene_add(s->srv, MV_SCENE_NPCS, s->npc_s, MV_NPC_COUNT);
  for (u32 k = 0; k < clients; k++) {
    s->cw[k] = ecs_world_create();
    mt_world_init(s, s->cw[k], false, mode);
    s->cl[k] = netcode_client_create(&(NetcodeClientDesc){.world = s->cw[k], .registry = &app_netcode_registry, .max_ghosts = s->field ? MT_FIELD_GHOSTS : 2048, .alloc = &s->a});
    s->mob_c[k] = ALLOC_ARRAY(&s->a, EcsEntity, MV_SPAWN_COUNT);
    mv_mobs_spawn(s->cw[k], s->terrain, false, s->mob_c[k]);
    netcode_client_scene_add(s->cl[k], MV_SCENE_MOBS, s->mob_c[k], MV_SPAWN_COUNT);
    s->npc_c[k] = ALLOC_ARRAY(&s->a, EcsEntity, MV_NPC_COUNT);
    mv_npcs_spawn(s->cw[k], s->terrain, false, s->npc_c[k]);
    netcode_client_scene_add(s->cl[k], MV_SCENE_NPCS, s->npc_c[k], MV_NPC_COUNT);
  }
  for (u32 k = 0; k < MT_MAX; k++)
    s->in[k].yaw = 0.5f * M_PI;
  s->packets = ALLOC_ARRAY(&s->a, MtPacket, MT_PACKETS);
  s->snap_cap = 1200;
  s->buf = ALLOC_ARRAY(&s->a, u8, 65536);
  s->history = ALLOC_ARRAY(&s->a, MvMobPath, (u64)MT_HISTORY * MV_SPAWN_COUNT);
  s->now = 1000000;
  s->next_server = s->now;
  s->next_client = s->now + 3000;
  s->latency_us = 30000;
  s->jitter_us = 2000;
  return s;
}

hz_internal void mt_destroy(MtSim *s) {
  for (u32 k = 0; k < MT_MAX; k++)
    if (s->cl[k]) {
      netcode_client_destroy(s->cl[k]);
      ecs_world_destroy(s->cw[k]);
    }
  netcode_server_destroy(s->srv);
  ecs_world_destroy(s->sw);
  arena_destroy(s->arena);
  tlsf_allocator_destroy(s->tlsf);
}

hz_internal void mt_send(MtSim *s, u32 client, b32 to_server, const u8 *data, u32 len, u64 extra) {
  if (!len)
    return;
  if (pcg32_next(&s->rng) % 1000000 < s->loss_ppm)
    return;
  assert_msg(s->packet_count < MT_PACKETS, "mt_send: line full");
  MtPacket *p = &s->packets[s->packet_count++];
  *p = (MtPacket){.at = s->now + extra + s->latency_us + (s->jitter_us ? pcg32_next(&s->rng) % s->jitter_us : 0u), .len = len, .client = client,
                  .to_server = to_server, .data = ALLOC_ARRAY_NO_ZERO(&s->a, u8, len)};
  mem_cpy(p->data, data, len);
  if (!to_server)
    s->rx_bytes[client] += len;
  if (extra == 0u && pcg32_next(&s->rng) % 1000000 < s->dup_ppm)
    mt_send(s, client, to_server, data, len, 4000u + pcg32_next(&s->rng) % 30000u);
}

// a message on the reliable channel: never lost or duplicated, and never ahead of the one before it
hz_internal void mt_send_reliable(MtSim *s, u32 client, b32 to_server, const u8 *data, u32 len) {
  assert_msg(s->packet_count < MT_PACKETS, "mt_send_reliable: line full");
  u64 *last = &s->reliable_at[to_server ? 1 : 0][client];
  u64 at = s->now + s->latency_us + (s->jitter_us ? pcg32_next(&s->rng) % s->jitter_us : 0u);
  at = at <= *last ? *last + 1u : at;
  *last = at;
  MtPacket *p = &s->packets[s->packet_count++];
  *p = (MtPacket){.at = at, .len = len, .client = client, .to_server = to_server, .data = ALLOC_ARRAY_NO_ZERO(&s->a, u8, len)};
  mem_cpy(p->data, data, len);
  if (!to_server)
    s->rx_bytes[client] += len;
}

hz_internal void mt_deliver(MtSim *s, u64 t) {
  for (;;) {
    u32 best = UINT32_MAX;
    for (u32 i = 0; i < s->packet_count; i++)
      if (s->packets[i].at <= t && (best == UINT32_MAX || s->packets[i].at < s->packets[best].at))
        best = i;
    if (best == UINT32_MAX)
      return;
    MtPacket p = s->packets[best];
    s->packets[best] = s->packets[--s->packet_count];
    if (p.to_server)
      netcode_server_receive(s->srv, s->conn[p.client], p.data, p.len);
    else
      netcode_client_receive(s->cl[p.client], p.data, p.len, p.at);
    ALLOC_FREE(&s->a, p.data);
  }
}

// a client's own avatar: the ghost with owner 1
hz_internal EcsEntity mt_own(MtSim *s, u32 k) {
  ecs_query_foreach(ecs_query(s->cw[k], EcsIn(NetGhost), EcsWith(MvInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].owner == 1u)
        return it.entities[i];
  }
  return 0;
}

// the server's avatar of client k
hz_internal EcsEntity mt_server_avatar(MtSim *s, u32 k) {
  ecs_query_foreach(ecs_query(s->sw, EcsIn(NetGhost), EcsWith(MvInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].owner == s->conn[k] + 1u)
        return it.entities[i];
  }
  return 0;
}

// every lane: the main lane schedules and sends, all lanes run the flush and the gather
hz_internal void mt_server_frame(MtSim *s) {
  NetTick first = net_tick_add(s->tick, 1);
  if (is_main_thread()) {
    netcode_server_schedule_inputs(s->srv, first);
    mv_schedule_tick(s->sw, true);
  }
  lane_sync();
  ecs_flush_ex(s->sw, &(EcsFlushDesc){.delta_time = 1.0f / 60.0f, .steps = 1, .apply_commands_per_step = true});
  lane_sync();
  netcode_server_gather(s->srv, first);
  if (is_main_thread()) {
    s->tick = first;
    for (u32 k = 0; k < MT_MAX; k++)
      if (s->joining[k]) {
        ecs_component_remove(s->sw, s->conn_entity[k], NetConnectionJoined);
        s->joining[k] = false;
      }
    if (s->record)
      for (u32 m = 0; m < MV_SPAWN_COUNT; m++)
        s->history[(u64)(first % MT_HISTORY) * MV_SPAWN_COUNT + m] = *ecs_component_get(s->sw, s->mob_s[m], MvMobPath);
    for (u32 k = 0; k < MT_MAX; k++) {
      if (!s->up[k])
        continue;
      for (u32 r = 0; r < 64u; r++) {
        u32 m = netcode_server_write_rpcs(s->srv, s->conn[k], s->buf, 65536u);
        if (!m)
          break;
        mt_send_reliable(s, k, false, s->buf, m);
      }
      u32 n = netcode_server_write_snapshot(s->srv, s->conn[k], s->buf, s->snap_cap);
      s->snap_bytes += n;
      s->snaps += n != 0u;
      mt_send(s, k, false, s->buf, n, 0);
      if (s->field) {
        if (!s->field_buf)
          s->field_buf = ALLOC_ARRAY(&s->a, u8, (u64)MT_FIELD_MSGS * s->snap_cap);
        u32 msgs = netcode_server_write_field(s->srv, s->conn[k], s->field_buf, s->snap_cap, MT_FIELD_MSGS, MT_FIELD_MSGS * s->snap_cap, s->field_lens);
        for (u32 m = 0; m < msgs; m++)
          mt_send(s, k, false, s->field_buf + (u64)m * s->snap_cap, s->field_lens[m], 0);
      }
    }
  }
  lane_sync();
}

// the lines the server sent this client this frame, logged as the game logs them
hz_internal void mt_collect(MtSim *s, u32 k) {
  MtLog *lg = &s->log[k];
  ecs_query_foreach(ecs_query(s->cw[k], EcsIn(MvChatHeard), EcsWith(NetRpcReceived)), it) {
    const MvChatHeard *lines = ecs_iter_get_component(&it, MvChatHeard, 0);
    for (i32 i = 0; i < it.count; i++) {
      lg->shown[lines[i].kind & 7u]++;
      if (lines[i].kind != MV_CHAT_WHISPER)
        continue;
      if (lg->whispers < 16u)
        mem_cpy(lg->whisper_from[lg->whispers].text, lines[i].name, sizeof(lines[i].name));
      lg->whispers++;
    }
  }
}

// main lane, between frames: a GM command run on the server world as the game's mv_gm runs it
hz_internal void mt_gm(MtSim *s, u32 k, u32 verb, u32 value, f32 x, f32 z) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  String reply;
  MvGmCommand c = {.verb = verb, .value = value, .x = x, .z = z};
  test_check_true(mv_gm_run(s->sw, mt_server_avatar(s, k), &c, s->terrain, &ta.allocator, &reply));
  tctx_temp_allocator_end(ta);
}

// main lane: a chat line from client k, sent as the game sends it
hz_internal void mt_chat(MtSim *s, u32 k, u32 kind, String text) {
  MvChatSend m = {.kind = kind, .len = MIN(text.len, MV_LINE_WORDS * 4u - 1u)};
  mem_cpy(m.text, text.value, m.len);
  netcode_client_rpc(s->cl[k], &MvChatSend_net_desc, &m);
}

// every lane: the main lane takes the frame's input and sends, all lanes predict
hz_internal void mt_client_frame(MtSim *s, u32 k, f32 dt) {
  NetcodeClient *cl = s->cl[k];
  netcode_client_update(cl, dt, s->now);
  if (is_main_thread())
    ecs_schedule(s->cw[k], mv_body_pose);
  lane_sync();
  ecs_flush_ex(s->cw[k], &(EcsFlushDesc){.delta_time = dt, .steps = 1});
  lane_sync();
  if (is_main_thread()) {
    netcode_client_set_rtt(cl, (f32)(2 * s->latency_us + s->jitter_us) / 1000.0f, (f32)s->jitter_us / 2000.0f);
    EcsEntity own = mt_own(s, k);
    if (own && netcode_client_input_tick(cl)) {
      if (s->drive)
        s->drive(s, k, s->drive_user);
      MtInput *in = &s->in[k];
      MvInput *mi = ecs_component_get_mut(s->cw[k], own, MvInput);
      mi->target = in->target;
      if (in->trade_set) {
        mi->trade_op = in->trade_op;
        mi->trade_arg = in->trade_arg;
        net_input_event_set(&mi->trade);
      }
      if (in->ability_set) {
        mi->ability_slot = in->ability_slot;
        net_input_event_set(&mi->ability);
      }
      if (in->attack_set)
        net_input_event_set(&mi->attack);
      if (in->interact_set)
        net_input_event_set(&mi->interact);
      if (in->practice_set)
        net_input_event_set(&mi->practice);
      if (in->allocate_set) {
        mi->stat_index = in->stat_index;
        net_input_event_set(&mi->allocate);
      }
      if (in->job_change_set)
        net_input_event_set(&mi->job_change);
      if (in->action_slot_set)
        net_input_event_set(&mi->action_slot);
      mi->move = in->move_set ? in->move : (v2){0.0f, 0.0f};
      mi->yaw = in->yaw;
      if (in->emote_set) {
        mi->emote_id = in->emote_id;
        net_input_event_set(&mi->emote);
      }
      in->trade_set = in->emote_set = in->ability_set = in->attack_set = false;
      in->interact_set = in->practice_set = false;
      in->allocate_set = in->job_change_set = in->action_slot_set = false;
    }
    u32 n = netcode_client_write_commands(cl, s->buf, 1200);
    mt_send(s, k, true, s->buf, n, 0);
    for (u32 r = 0; r < 8u; r++) {
      u32 m = netcode_client_write_rpcs(cl, s->buf, 65536u);
      if (!m)
        break;
      mt_send_reliable(s, k, true, s->buf, m);
    }
  }
  lane_sync();
  netcode_client_predict(cl, mt_client_schedule, s, 1.0f / 60.0f, dt);
  lane_sync();
  if (is_main_thread())
    mt_collect(s, k);
}

// advances the world by `ticks` server ticks, with every connected client's frames between them; `each` runs on the main lane once per server tick
typedef void (*MtEachFn)(MtSim *s, void *user);

// every lane
hz_internal void mt_run_ex(MtSim *s, u32 ticks, MtEachFn each, void *user) {
  local_shared u32 ev;
  local_shared u64 until;
  if (is_main_thread())
    until = s->now + (u64)ticks * 1000000u / 60u;
  lane_sync();
  for (;;) {
    if (is_main_thread()) {
      u64 t = s->next_server < s->next_client ? s->next_server : s->next_client;
      ev = t >= until ? 0u : s->next_server <= s->next_client ? 1u : 2u;
      if (ev) {
        mt_deliver(s, t);
        s->now = t;
        if (ev == 1u) {
          s->server_ticks++;
          s->next_server = 1000000 + s->server_ticks * 1000000 / 60;
        } else {
          s->next_client += 16667;
        }
      }
    }
    lane_sync();
    if (!ev)
      break;
    if (ev == 1u) {
      mt_server_frame(s);
      if (each && is_main_thread())
        each(s, user);
    } else {
      for (u32 k = 0; k < MT_MAX; k++)
        if (s->up[k])
          mt_client_frame(s, k, 1.0f / 60.0f);
    }
    lane_sync();
  }
}

hz_internal void mt_run(MtSim *s, u32 ticks) { mt_run_ex(s, ticks, NULL, NULL); }

#endif
