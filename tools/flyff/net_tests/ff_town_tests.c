// Flaris on the real server and client worlds in one process: the town's requests, one character from a fresh
// Vagrant to a Long Sword and a Small Aibatt, and the refusals that must change nothing
#include "tests/test_framework.h"
#include "hz_engine.h"
#include "ecs/ecs.h"
#include "ecs/ecs_netcode/ecs_netcode.h"
#include "lib/allocator_tlsf.h"
#include "lib/hzmath.h"
#include "lib/random.h"
#include "lib/string.h"
#include "lib/thread_context.h"
#include "flyff/private/ready.h"
#include "flyff/town.h"

#define FT_MAX 2
#define FT_PACKETS 8192
#define FT_STEP (ff_player_spec.speed * 0.95f / 60.0f) // metres a client moves an input tick, under the run speed

typedef struct FtPacket {
  u64 at;
  u32 len, client;
  b32 to_server;
  u8 *data;
} FtPacket;

// one client: where it stands, where it walks, and the requests waiting for a tick
typedef struct FtClient {
  EcsWorld *w;
  NetcodeClient *cl;
  u32 conn, client_id;
  EcsEntity conn_entity;
  b32 up, joining;
  v3 pos, goal;
  FfTownAsks asks;
  NetTick input_tick;
} FtClient;

typedef struct FtSim {
  TLSFAllocator *tlsf;
  Allocator a;
  ArenaAllocator *arena;
  EcsWorld *sw;
  NetcodeServer *srv;
  FtClient c[FT_MAX];
  PCG32_State rng;
  FtPacket *packets;
  u32 packet_count;
  u8 *buf;
  u64 now, next_server, next_client, server_ticks;
  u32 latency_us, jitter_us, loss_ppm;
  NetTick tick;
} FtSim;

hz_internal void ft_client_schedule(void *user, EcsWorld *w) {
  UNUSED(user);
  ff_town_schedule(w, false);
}

hz_internal void ft_client_open(FtSim *s, u32 k, u32 client_id) {
  FtClient *c = &s->c[k];
  c->w = ecs_world_create();
  c->cl = netcode_client_create(&(NetcodeClientDesc){.world = c->w, .registry = &app_netcode_registry, .max_ghosts = 256, .alloc = &s->a});
  c->conn = netcode_server_connection_add(s->srv);
  c->client_id = client_id;
  u8 *hello = ALLOC_ARRAY(&s->a, u8, 256);
  u32 n = netcode_client_write_rpcs(c->cl, hello, 256);
  test_check_true(n && netcode_server_receive(s->srv, c->conn, hello, n) == NETCODE_RECV_OK);
  ALLOC_FREE(&s->a, hello);
  c->conn_entity = ecs_entity_create(s->sw);
  ecs_component_set(s->sw, c->conn_entity, NetConnection, {.id = c->conn, .client_id = client_id});
  ecs_component_set(s->sw, c->conn_entity, NetConnectionJoined, {0});
  c->joining = c->up = true;
  c->pos = c->goal = (v3){0};
  c->asks = (FfTownAsks){0};
  c->input_tick = 0;
}

hz_internal FtSim *ft_create(void) {
  TLSFAllocator *tlsf = tlsf_allocator_create(MB(256), MB(8));
  Allocator a = make_tlsf_allocator(tlsf);
  FtSim *s = ALLOC(&a, FtSim);
  s->tlsf = tlsf;
  s->a = a;
  s->arena = arena_create(MB(64), MB(4));
  Allocator al = make_arena_allocator(s->arena);
  s->rng = pcg32_new(42, 11);
  s->sw = ecs_world_create();
  ff_town_server_init(s->sw, &al);
  s->srv = netcode_server_create(&(NetcodeServerDesc){.world = s->sw, .registry = &app_netcode_registry, .max_ghosts = 256,
                                                     .max_connections = FT_MAX * 2, .alloc = &s->a, .max_relevant = 64,
                                                     .play_space = FF_TOWN_SPACE});
  ecs_resource_get_mut(s->sw, FfTownSide)->srv = s->srv;
  s->packets = ALLOC_ARRAY(&s->a, FtPacket, FT_PACKETS);
  s->buf = ALLOC_ARRAY(&s->a, u8, 65536);
  s->now = 1000000;
  s->next_server = s->now;
  s->next_client = s->now + 3000;
  s->latency_us = 30000;
  s->jitter_us = 2000;
  return s;
}

hz_internal void ft_client_close(FtSim *s, u32 k) {
  FtClient *c = &s->c[k];
  if (!c->up) return;
  netcode_client_destroy(c->cl);
  ecs_world_destroy(c->w);
  c->up = false;
}

hz_internal void ft_destroy(FtSim *s) {
  for (u32 k = 0; k < FT_MAX; k++) ft_client_close(s, k);
  netcode_server_destroy(s->srv);
  ecs_world_destroy(s->sw);
  arena_destroy(s->arena);
  tlsf_allocator_destroy(s->tlsf);
}

hz_internal void ft_send(FtSim *s, u32 client, b32 to_server, const u8 *data, u32 len, b32 reliable) {
  if (!len || (!reliable && pcg32_next(&s->rng) % 1000000 < s->loss_ppm)) return;
  assert_msg(s->packet_count < FT_PACKETS, "ft_send: line full");
  FtPacket *p = &s->packets[s->packet_count++];
  *p = (FtPacket){.at = s->now + s->latency_us + (reliable ? 0u : pcg32_next(&s->rng) % s->jitter_us), .len = len,
                  .client = client, .to_server = to_server, .data = ALLOC_ARRAY_NO_ZERO(&s->a, u8, len)};
  mem_cpy(p->data, data, len);
}

hz_internal void ft_deliver(FtSim *s, u64 t) {
  for (;;) {
    u32 best = UINT32_MAX;
    for (u32 i = 0; i < s->packet_count; i++)
      if (s->packets[i].at <= t && (best == UINT32_MAX || s->packets[i].at < s->packets[best].at)) best = i;
    if (best == UINT32_MAX) return;
    FtPacket p = s->packets[best];
    s->packets[best] = s->packets[--s->packet_count];
    FtClient *c = &s->c[p.client];
    if (c->up && p.to_server) netcode_server_receive(s->srv, c->conn, p.data, p.len);
    else if (c->up) netcode_client_receive(c->cl, p.data, p.len, p.at);
    ALLOC_FREE(&s->a, p.data);
  }
}

// a client's own avatar on its world: the ghost with owner 1
hz_internal EcsEntity ft_own(FtSim *s, u32 k) {
  ecs_query_foreach(ecs_query(s->c[k].w, EcsIn(NetGhost), EcsWith(FfInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].owner == 1u && g[i].id) return it.entities[i];
  }
  return 0;
}

// the server's avatar of client k
hz_internal EcsEntity ft_avatar(FtSim *s, u32 k) {
  ecs_query_foreach(ecs_query(s->sw, EcsIn(NetGhost), EcsWith(FfInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].owner == s->c[k].conn + 1u) return it.entities[i];
  }
  return 0;
}

hz_internal void ft_server_frame(FtSim *s) {
  NetTick first = net_tick_add(s->tick, 1);
  if (is_main_thread()) {
    netcode_server_schedule_inputs(s->srv, first);
    ff_town_schedule(s->sw, true);
  }
  lane_sync();
  ecs_flush_ex(s->sw, &(EcsFlushDesc){.delta_time = 1.0f / 60.0f, .steps = 1, .apply_commands_per_step = true});
  lane_sync();
  netcode_server_gather(s->srv, first);
  if (is_main_thread()) {
    s->tick = first;
    for (u32 k = 0; k < FT_MAX; k++) {
      FtClient *c = &s->c[k];
      if (!c->up) continue;
      if (c->joining) {
        ecs_component_remove(s->sw, c->conn_entity, NetConnectionJoined);
        c->joining = false;
      }
      for (u32 r = 0; r < 64u; r++) {
        u32 m = netcode_server_write_rpcs(s->srv, c->conn, s->buf, 65536u);
        if (!m) break;
        ft_send(s, k, false, s->buf, m, true);
      }
      ft_send(s, k, false, s->buf, netcode_server_write_snapshot(s->srv, c->conn, s->buf, 1200), false);
    }
  }
  lane_sync();
}

// the client's input tick: one step toward its goal and the oldest waiting request, as ff_town_client sends them
hz_internal void ft_client_frame(FtSim *s, u32 k) {
  FtClient *c = &s->c[k];
  netcode_client_update(c->cl, 1.0f / 60.0f, s->now);
  lane_sync();
  ecs_flush_ex(c->w, &(EcsFlushDesc){.delta_time = 1.0f / 60.0f, .steps = 1});
  lane_sync();
  if (is_main_thread()) {
    netcode_client_set_rtt(c->cl, (f32)(2 * s->latency_us + s->jitter_us) / 1000.0f, (f32)s->jitter_us / 2000.0f);
    EcsEntity own = ft_own(s, k);
    NetTick tick = netcode_client_input_tick(c->cl);
    if (own && tick && tick != c->input_tick) {
      c->input_tick = tick;
      FfInput *in = ecs_component_get_mut(c->w, own, FfInput);
      if (c->pos.x == 0 && c->pos.z == 0) c->pos = c->goal = ecs_component_get(c->w, own, FfBody)->pos;
      v3 to = v3_sub(c->goal, c->pos);
      f32 d = v3_length(to);
      c->pos = d <= FT_STEP ? c->goal : v3_add(c->pos, v3_scale(to, FT_STEP / d));
      in->pos = c->pos;
      ff_town_ask_send(&c->asks, in);
    }
    ft_send(s, k, true, s->buf, netcode_client_write_commands(c->cl, s->buf, 1200), false);
    for (u32 r = 0; r < 8u; r++) {
      u32 m = netcode_client_write_rpcs(c->cl, s->buf, 65536u);
      if (!m) break;
      ft_send(s, k, true, s->buf, m, true);
    }
  }
  lane_sync();
  netcode_client_predict(c->cl, ft_client_schedule, s, 1.0f / 60.0f, 1.0f / 60.0f);
  lane_sync();
}

// every lane: this many server ticks, with every connected client's frames between them
hz_internal void ft_run(FtSim *s, u32 ticks) {
  local_shared u32 ev;
  local_shared u64 until;
  if (is_main_thread()) until = s->now + (u64)ticks * 1000000u / 60u;
  lane_sync();
  for (;;) {
    if (is_main_thread()) {
      u64 t = s->next_server < s->next_client ? s->next_server : s->next_client;
      ev = t >= until ? 0u : s->next_server <= s->next_client ? 1u : 2u;
      if (ev) {
        ft_deliver(s, t);
        s->now = t;
        if (ev == 1u) s->next_server = 1000000 + ++s->server_ticks * 1000000 / 60;
        else s->next_client += 16667;
      }
    }
    lane_sync();
    if (!ev) break;
    if (ev == 1u) ft_server_frame(s);
    else
      for (u32 k = 0; k < FT_MAX; k++)
        if (s->c[k].up) ft_client_frame(s, k);
    lane_sync();
  }
}

// every lane: client k walks to a point and stands there until the server agrees
hz_internal void ft_walk(FtSim *s, u32 k, v3 at) {
  if (is_main_thread()) s->c[k].goal = at;
  lane_sync();
  f32 metres = v3_length(v3_sub(at, s->c[k].pos.x ? s->c[k].pos : ff_play_start));
  ft_run(s, (u32)(metres / FT_STEP) + 60u);
}

// every lane: one request from client k, given time to reach the server and come back
hz_internal void ft_ask(FtSim *s, u32 k, u32 op, u32 a, u32 b, u32 c, u32 d) {
  if (is_main_thread()) ff_town_ask(&s->c[k].asks, op, a, b, c, d);
  lane_sync();
  ft_run(s, 30);
}

hz_internal i32 ft_npc(CString key) {
  for (i32 i = 0; i < FF_NPC_COUNT; ++i)
    if (cstr_equal(ff_npcs[i].key, key)) return i;
  return -1;
}

// where a client asks an NPC: a step and a half in front of it
hz_internal v3 ft_at_npc(i32 npc) { return v3_add(ff_npcs[npc].position, (v3){1.5f, 0.0f, 0.0f}); }

hz_internal i32 ft_stock(CString npc, CString item) {
  u32 id = ff_item_id(item);
  for (u32 i = 0; i < ARRAY_SIZE(ff_shop_items); ++i)
    if (ff_shop_items[i].item == id && cstr_equal(ff_shop_items[i].npc, npc)) return (i32)i;
  return -1;
}

hz_internal i32 ft_giver(u32 quest) {
  for (u32 i = 0; i < FF_NPC_COUNT; ++i)
    if (ff_town_quest_offered(i, quest)) return (i32)i;
  return -1;
}

hz_internal i32 ft_bag_count(const FfPurse *p, u32 item) {
  i32 n = 0;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i) n += p->item[i] == item ? p->count[i] : 0;
  return n;
}

hz_internal i32 ft_bag_slot(const FfPurse *p, u32 item) {
  for (u32 i = 0; i < FF_TOWN_BAG; ++i)
    if (p->item[i] == item) return (i32)i;
  return -1;
}

hz_internal i32 ft_bag_free(const FfPurse *p) {
  i32 n = 0;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i) n += !p->item[i];
  return n;
}

hz_internal u32 ft_last_refusal(const FfFeed *f) {
  for (u32 n = f->seq; n > 0 && f->seq - n < FF_TOWN_FEED; --n) {
    u32 at = (n - 1) % FF_TOWN_FEED;
    if (f->kind[at] == FF_FEED_REFUSED) return f->a[at];
  }
  return 0;
}

hz_internal b32 ft_quest_done(const FfQuestLog *l, u32 quest) {
  for (u32 i = 0; i < l->done_count; ++i)
    if (l->done[i] == quest) return true;
  return false;
}

#define FT_SERVER(s, k, T) ecs_component_get((s)->sw, ft_avatar((s), (k)), T)
#define FT_CLIENT(s, k, T) ecs_component_get((s)->c[k].w, ft_own((s), (k)), T)

// a fresh Vagrant asks for a Long Sword from across town, then at Luda with no Penya: both refused, nothing changes
void test_ff_town_refusals(void) {
  local_shared FtSim *s;
  local_shared FfPurse before;
  local_shared i32 luda, sword;
  if (is_main_thread()) {
    s = ft_create();
    ft_client_open(s, 0, 2001u);
    luda = ft_npc("MaFl_Luda");
    sword = ft_stock("MaFl_Luda", "II_WEA_SWO_LONG");
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(luda >= 0 && sword >= 0 && ft_avatar(s, 0) && ft_own(s, 0));
    before = *FT_SERVER(s, 0, FfPurse);
    test_check_true(before.penya == 0 && ft_bag_count(&before, ff_item_id("II_GEN_FOO_INS_LOLLIPOP")) == 3);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)sword, 0, 1);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
  }
  lane_sync();
  // a quest asked for from across town, and one ended that never began: no quest state anywhere
  local_shared u32 first;
  local_shared i32 giver;
  if (is_main_thread()) first = ff_quest_id("QUEST_TUTORIAL01"), giver = ft_giver(first);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)giver, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(giver >= 0 && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(FT_SERVER(s, 0, FfQuestLog)->count == 0 && FT_CLIENT(s, 0, FfQuestLog)->count == 0);
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(giver));
  ft_ask(s, 0, FF_REQ_QUEST_END, (u32)giver, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_QUEST_CONDITION);
    test_check_true(FT_SERVER(s, 0, FfQuestLog)->count == 0 && FT_SERVER(s, 0, FfQuestLog)->done_count == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(luda));
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)sword, 0, 1);
  if (is_main_thread()) {
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[luda].position) < FF_TOWN_MENU_RANGE_SQ);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_LACKMONEY);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfPurse), &before, sizeof before) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// one character, start to finish: S300-S302 from Lui to Luda, the Penya they pay, the Long Sword bought and worn, a
// Small Aibatt killed, the bag filled until a purchase is refused, and all of it back after a reconnect
void test_ff_town_vagrant(void) {
  local_shared FtSim *s;
  local_shared u32 quests[3], sword, boots;
  local_shared i32 luda, stock_sword, stock_boots;
  local_shared FfPurse kept;
  local_shared FfCharacter grown;
  local_shared i64 xp;
  if (is_main_thread()) {
    s = ft_create();
    ft_client_open(s, 0, 3001u);
    quests[0] = ff_quest_id("QUEST_TUTORIAL01");
    quests[1] = ff_quest_id("QUEST_TUTORIAL02");
    quests[2] = ff_quest_id("QUEST_TUTORIAL03");
    luda = ft_npc("MaFl_Luda");
    sword = ff_item_id("II_WEA_SWO_LONG");
    boots = ff_item_id("II_ARM_M_VAG_BOOTS01");
    stock_sword = ft_stock("MaFl_Luda", "II_WEA_SWO_LONG");
    stock_boots = ft_stock("MaFl_Luda", "II_ARM_M_VAG_BOOTS01");
  }
  lane_sync();
  ft_run(s, 60);
  static const i32 paid[3] = {100, 600, 1600};
  for (u32 q = 0; q < 3; ++q) {
    local_shared i32 giver, ender;
    if (is_main_thread()) {
      giver = ft_giver(quests[q]);
      ender = ft_npc(ff_quest_prop(quests[q])->end_character);
      test_check_true(giver >= 0 && ender >= 0);
    }
    lane_sync();
    ft_walk(s, 0, ft_at_npc(giver));
    ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)giver, quests[q], 0, 0);
    ft_walk(s, 0, ft_at_npc(ender));
    ft_ask(s, 0, FF_REQ_QUEST_END, (u32)ender, quests[q], 0, 0);
    if (is_main_thread()) {
      const FfQuestLog *log = FT_SERVER(s, 0, FfQuestLog);
      i32 penya = FT_SERVER(s, 0, FfPurse)->penya;
      test_check_true(ft_quest_done(log, quests[q]) && log->count == 0);
      test_check_true(penya == paid[q] && FT_CLIENT(s, 0, FfPurse)->penya == penya);
    }
    lane_sync();
  }
  // level 2's points spent through the server: one STR, the first job skill, and a refused overspend
  local_shared FfCharacter c0;
  if (is_main_thread()) c0 = *FT_SERVER(s, 0, FfCharacter);
  lane_sync();
  ft_ask(s, 0, FF_REQ_STATS, 1, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_STATS, 0, 0, 0, 1000);
  ft_ask(s, 0, FF_REQ_SKILLS, 1, 0, 0, 0);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(c0.level == 2 && c0.str == 15 && c0.stat_points > 0 && c0.skill_points >= ff_job_skills[0].points);
    test_check_true(c->str == 16 && c->intl == 15 && c->stat_points == c0.stat_points - 1);
    test_check_true(c->skill[0] == 1 && c->skill_points == c0.skill_points - ff_job_skills[0].points);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfCharacter), c, sizeof *c) == 0);
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(luda));
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)stock_sword, 0, 1);
  local_shared i32 slot;
  if (is_main_thread()) {
    const FfPurse *p = FT_SERVER(s, 0, FfPurse);
    test_check_true(p->penya == 1600 - 190 && ft_bag_count(p, sword) == 1);
    slot = ft_bag_slot(p, sword);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_USE, (u32)slot, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == sword);
    test_check_true(FT_CLIENT(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == sword);
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), ff_item_id("II_WEA_SWO_WOODEN")) == 1);
    slot = ft_bag_slot(FT_SERVER(s, 0, FfPurse), ff_item_id("II_GEN_FOO_INS_LOLLIPOP"));
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_USE, (u32)slot, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), ff_item_id("II_GEN_FOO_INS_LOLLIPOP")) == 2);
    test_check_true(ft_bag_count(FT_CLIENT(s, 0, FfPurse), ff_item_id("II_GEN_FOO_INS_LOLLIPOP")) == 2);
    xp = FT_SERVER(s, 0, FfCharacter)->xp + FT_SERVER(s, 0, FfCharacter)->level * 1000000ll;
  }
  lane_sync();
  ft_walk(s, 0, (v3){ff_spawn_specs[0].x, ff_spawn_specs[0].y, ff_spawn_specs[0].z});
  ft_ask(s, 0, FF_REQ_KILL, ff_mob_specs[0].id, 0, 0, 0);
  local_shared u32 drop;
  local_shared v3 drop_at;
  local_shared i32 drop_amount;
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(cstr_equal(ff_mob_specs[0].name, "Small Aibatt"));
    test_check_true(c->xp + c->level * 1000000ll > xp);
    const FfDrops *d = FT_SERVER(s, 0, FfDrops);
    drop = 0;
    for (u32 i = 0; i < FF_TOWN_DROPS; ++i)
      if (d->serial[i]) drop = d->serial[i], drop_at = (v3){d->x[i], d->y[i], d->z[i]}, drop_amount = d->amount[i];
  }
  lane_sync();
  // a second kill half a second later still counts: DoDie has no rate limit
  local_shared i64 xp1;
  if (is_main_thread()) xp1 = FT_SERVER(s, 0, FfCharacter)->xp + FT_SERVER(s, 0, FfCharacter)->level * 1000000ll;
  lane_sync();
  ft_ask(s, 0, FF_REQ_KILL, ff_mob_specs[0].id, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfCharacter)->xp + FT_SERVER(s, 0, FfCharacter)->level * 1000000ll > xp1);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) != FF_TID_TOOFAST);
  }
  lane_sync();
  if (drop) {
    ft_walk(s, 0, drop_at);
    ft_ask(s, 0, FF_REQ_PICKUP, drop, 0, 0, 0);
    if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 1410 + drop_amount);
    lane_sync();
  }
  ft_walk(s, 0, ft_at_npc(luda));
  local_shared i32 free_slots;
  if (is_main_thread()) free_slots = ft_bag_free(FT_SERVER(s, 0, FfPurse));
  lane_sync();
  for (i32 i = 0; i < free_slots; ++i) ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)stock_boots, 0, 1);
  if (is_main_thread()) {
    const FfPurse *p = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_bag_free(p) == 0 && ft_bag_count(p, boots) == free_slots);
    kept = *p;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)stock_boots, 0, 1);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_LACKSPACE);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &kept, sizeof kept) == 0);
    grown = *FT_SERVER(s, 0, FfCharacter);
    // the connection leaves: its avatar goes, the roster keeps the character
    netcode_server_connection_remove(s->srv, s->c[0].conn);
    ecs_entity_destroy(s->sw, ft_avatar(s, 0));
    ecs_entity_destroy(s->sw, s->c[0].conn_entity);
    ft_client_close(s, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) ft_client_open(s, 0, 3001u);
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &kept, sizeof kept) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfPurse), &kept, sizeof kept) == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfCharacter), &grown, sizeof grown) == 0);
    test_check_true(FT_CLIENT(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == sword);
    test_check_true(ft_quest_done(FT_CLIENT(s, 0, FfQuestLog), quests[2]));
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[luda].position) < FF_TOWN_MENU_RANGE_SQ);
    ft_destroy(s);
  }
  lane_sync();
}
