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
#if FF_PLAYABLE
#include "flyff/models.h"
#include "flyff/world.h"
#include "flyff/navigation.h"
#include "flyff/play_sim.h"
#include "flyff/play_interact.h"
#include "flyff/surface_pick.h"
#include "flyff/click_dispatch.h"
#include "flyff/town_play.h"
#include "flyff/play_ride.h"
#include "flyff/media.h"
#include "flyff/play_hud.h"
#include "flyff/play_input.h"
#include "flyff/town_hud.h"
#include "ff_world_message_tests.inc"
#endif

// An authored render primitive in each drawn model, including its world transform and cull state.
typedef struct { RendererModelInstance drawn; SubMeshDesc part; } FtPickMesh;
static void ft_pick_draw(const void *ctx, const FfDraw *draw, v3 origin, v3 dir, FfSurfaceHit *best) {
  const FtPickMesh *mesh = (const FtPickMesh*)ctx + draw->entity;
  if (!mesh->drawn.visible || renderer_model_instance_culled(&mesh->drawn) ||
      ff_interact_box(mesh->drawn.world_bounds,origin,dir,best->distance) >= best->distance) return;
  SubMeshDesc part = mesh->part;
  ff_pick_primitive(&part,m4_from_transform(mesh->drawn.transform),NULL,origin,dir,best);
}

void test_ff_ground_pick(void) {
  const v3 down = {0,-1,0};
  v3 origin = flyff_world_spawn();
  origin.x = m_floorf(origin.x/ff_world_mpu)*ff_world_mpu;
  origin.z = m_floorf(origin.z/ff_world_mpu)*ff_world_mpu;
  f32 land;
  test_check_true(flyff_world_height(origin.x,origin.z,&land));
  origin.y = land + 20;
  FfSurfaceHit ground, hit;
  v3 p[] = {{-1,0,1},{1,0,1},{0,1,-1}, {-1,-1,1},{1,-1,1},{0,0,-1}};
  u16 indices[] = {3,4,5,0,1,2};
  FtPickMesh meshes[3] = {0};
  FlyffPlacement places[3] = {0};
  FfModelInstance objects[3] = {0};
  FfDraw draws[3] = {0};
  FlyffTile tile = *flyff_world_land((i32)(origin.x/ff_world_mpu),(i32)(-origin.z/ff_world_mpu));
  tile.placements = places;
  tile.count = 3;
  FlyffWorldState field = {.slots={{.tile=&tile,.objects=objects,.spawned=3}}};
  test_check_true(flyff_ground_click(&field,1,origin,down,FF_CAMERA_FAR,&ground));
  aabb bounds = {.min={-3,-8,-3},.max={3,0,3}};
  for (u32 i=0; i<3; ++i) {
    draws[i].entity = i;
    objects[i] = (FfModelInstance){.draws=draws+i,.count=1};
    places[i].top_pick = true;
    places[i].pick_box = &bounds;
    places[i].transform = (Transform){.position=ray_at(origin,down,(f32)(3-i)),.scale=V3_ONE,.rotation=quat_identity()};
    meshes[i].drawn.transform = (Transform){.position=ray_at(origin,down,(f32)(3+i)), .rotation=quat_identity(), .scale={2,2,3}};
    meshes[i].drawn.world_bounds = (aabb){v3_sub(origin,(v3){4,10,4}),v3_add(origin,(v3){4,0,4})};
    meshes[i].drawn.visible = true;
    meshes[i].drawn.lods.len = 1;
    meshes[i].part = (SubMeshDesc){.indices=indices,.index_count=6,.positions=p,.vertex_count=6,.index_format=GPU_INDEX_FORMAT_U16};
  }
  // Ascending object-origin distance, but nearest face within that model. Its tilted normal survives nonuniform scale.
  test_check_true(ff_pick_surfaces(&field,1,meshes,ft_pick_draw,origin,down,FF_CAMERA_FAR,&hit));
  test_check_true(m_absf(hit.distance-4) < .002f && v3_dot(hit.normal,v3_normalize((v3){0,3,1})) > .999f);
  places[2].top_pick = false;
  meshes[1].drawn.current_lod = 1;
  test_check_true(ff_pick_surfaces(&field,1,meshes,ft_pick_draw,origin,down,FF_CAMERA_FAR,&hit) && m_absf(hit.distance-2) < .002f);
  meshes[0].drawn.transform.position.x += 10;
  test_check_true(ff_pick_surfaces(&field,1,meshes,ft_pick_draw,origin,down,FF_CAMERA_FAR,&hit) && hit.distance == ground.distance);
  // Horizontal plate, through the camera X/Z; identical distance gives terrain its own normal.
  meshes[0].drawn.transform.position = ray_at(origin,down,ground.distance);
  meshes[0].drawn.transform.scale = V3_ONE;
  meshes[0].drawn.world_bounds.min.y = land-5;
  p[2].y = 0;
  test_check_true(ff_pick_surfaces(&field,1,meshes,ft_pick_draw,origin,down,FF_CAMERA_FAR,&hit));
  test_check_true(hit.distance == ground.distance && v3_distancesq(hit.normal,ground.normal) < .000001f);
  meshes[0].drawn.transform.position = ray_at(origin,down,9);
  places[0].transform.position = meshes[0].drawn.transform.position;
  test_check_true(ff_pick_surfaces(&field,0,meshes,ft_pick_draw,origin,down,10,&hit) && m_absf(hit.distance-9) < .002f);
  test_check_true(v3_distancesq(hit.normal,ground.normal) < .000001f);
  meshes[0].drawn.transform.position = ray_at(origin,down,10);
  places[0].transform.position = meshes[0].drawn.transform.position;
  test_check_true(!ff_pick_surfaces(&field,0,meshes,ft_pick_draw,origin,down,10,&hit));
  meshes[0].drawn.transform.position = ray_at(origin,down,8);
  places[0].transform.position = meshes[0].drawn.transform.position;
  meshes[0].drawn.visible = false;
  test_check_true(!ff_pick_surfaces(&field,0,meshes,ft_pick_draw,origin,down,10,&hit));

  v3 oblique = {1,-1,0};
  meshes[0].drawn.visible = true;
  places[0].transform.position = ray_at(origin,oblique,12);
  meshes[0].drawn.transform.position = places[0].transform.position;
  bounds = (aabb){.min={-6,-2,-3},.max={6,4,3}};
  meshes[0].drawn.world_bounds = (aabb){v3_add(places[0].transform.position,bounds.min),
                                         v3_add(places[0].transform.position,bounds.max)};
  test_check_true(ff_pick_surfaces(&field,0,meshes,ft_pick_draw,origin,oblique,10,&hit));
  test_check_true(m_absf(hit.distance-12*m_sqrtf(2)) < .001f);
  test_check_true(!ff_pick_surfaces(&field,0,meshes,ft_pick_draw,origin,oblique,8,&hit));

  // Native bilinear click height is .75, while the movement cell triangle is at 1. The deck wins between them.
  static const f32 saddle[129*129] = {[11*129+11]=4};
  tile.height = saddle;
  origin = (v3){(tile.x*128+10)*4+1,8,-((tile.z*128+10)*4+3)};
  test_check_true(flyff_ground_click(&field,1,origin,down,FF_CAMERA_FAR,&ground));
  test_check_true(m_absf(ground.distance-7.25f) < .001f);
  meshes[0].drawn.transform.position = places[0].transform.position = (v3){origin.x,.875f,origin.z};
  meshes[0].drawn.world_bounds = (aabb){v3_add(places[0].transform.position,bounds.min),
                                         v3_add(places[0].transform.position,bounds.max)};
  test_check_true(ff_pick_surfaces(&field,1,meshes,ft_pick_draw,origin,down,FF_CAMERA_FAR,&hit));
  test_check_true(m_absf(hit.distance-7.125f) < .001f);
}

void test_ff_ground_nowalk_oracle(void) {
  // Oracle §22: repeat W from (7254,112.125,3046), facing native yaw zero, through 4 s.
  FfMotionWorld server = ff_motion_server_world();
  for (u32 role=0; role<2; ++role) {
    FfMotion m = ff_motion_start((v3){7254,112.125f,-3046},0);
    const FfMotionWorld *world = role ? &server : &ff_motion_world;
    for (u32 i=0; i<252; ++i) ff_motion_step(&m,(FfMotionInput){.ahead=1},ff_player_spec.speed,world);
    test_check_true(m.blocked && m.pos.x == 7254 && m_absf(m.pos.z + 3036.090f) < .01f);
    test_check_true(flyff_world_attribute(m.pos.x,m.pos.z) == FF_ATTR_NONE);
    test_check_true(flyff_world_attribute(m.pos.x,m.pos.z + .2f) == FF_ATTR_NOWALK);
  }
}

void test_ff_ground_pick_pose(void) {
  v3 vertices[] = {{-1,0,1},{1,0,1},{0,0,-1}};
  u32 tri[] = {0,1,2};
  u16 joints[12] = {0};
  v4 weights[] = {{1,0,0,0},{1,0,0,0},{1,0,0,0}};
  m3x4 bone = m3x4_from_m4(m4_translate((v3){0,1,0}));
  EcsSkinnedModel skin = {.bone_matrices=&bone,.joint_count=1};
  SubMeshDesc mesh = {.indices=tri,.index_count=3,.positions=vertices,.vertex_count=3,.index_format=GPU_INDEX_FORMAT_U32,
                      .joint_indices=joints,.joint_weights=weights};
  m4 world = m4_trs((v3){7,4,10},quat_identity(),(v3){1,3,2});
  FfSurfaceHit hit = {.distance=20};
  ff_pick_primitive(&mesh,world,&skin,(v3){7,15,10},(v3){0,-1,0},&hit);
  test_check_true(m_absf(hit.distance-8) < .00001f && hit.normal.y > .99999f);
  hit.distance = 20;
  ff_pick_primitive(&mesh,world,NULL,(v3){7,0,10},V3_UP,&hit);
  test_check_true(hit.distance == 20);
  // a 2-link vertex follows its first, physique joint alone (Object3D.cpp:2380-2390)
  v3 blended[] = {{-1,0,1},{1,0,1},{0,0,-1}};
  u16 links[12] = {0,1,0,0, 0,1,0,0, 0,1,0,0};
  v4 halves[] = {{.5f,.5f,0,0},{.5f,.5f,0,0},{.5f,.5f,0,0}};
  m3x4 bones[] = {m3x4_from_m4(m4_translate((v3){0,1,0})),m3x4_from_m4(m4_translate((v3){0,3,0}))};
  EcsSkinnedModel two = {.bone_matrices=bones,.joint_count=2};
  SubMeshDesc wharf = {.indices=tri,.index_count=3,.positions=blended,.vertex_count=3,.index_format=GPU_INDEX_FORMAT_U32,
                       .joint_indices=links,.joint_weights=halves};
  hit.distance = 20;
  ff_pick_primitive(&wharf,world,&two,(v3){7,15,10},(v3){0,-1,0},&hit);
  test_check_true(m_absf(hit.distance-8) < .00001f);
}

#include "ff_cooked_pick_test.inc"
#include "ff_interaction_message_tests.inc"

#define FT_MAX 10
#define FT_PACKETS 8192
#define FT_STEP (ff_player_spec.speed * 25.0f / 24.0f) // metres the server runs an avatar a tick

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
  FlyffRuntime *player;
  AppMemory *frame;
  u32 conn, client_id;
  EcsEntity conn_entity;
  b32 up, joining;
  v3 goal;       // where it walks: a click on it, counted
  u32 click;
  b32 going;
  v3 *route;     // the clicks of a walk around the town's walls
  u32 keys;      // FF_KEY_* it holds
  FfTownAsks asks;
  FfTownSeen view;
  NetTick input_tick;
  u64 guest;      // the guest key this client's profile keeps
  b32 guest_sent;
  u32 feed_seq;   // the feed entries this client has read
  b32 modified;   // a modified client: it never sends the bank's close on a move (ff_town_client_bank)
  u32 closes;     // the bank closes ff_town_client_bank has queued
  u32 repress;    // input ticks left on which it presses its waiting request again under the same sequence
  b32 leave_bank; // its bank window closed this frame (FfItemUi.bank_closing)
  u32 open_req;   // the BANK_OPEN its PIN form waits on, 0 for none
  u32 reopen;     // a replacement PIN form for banker reopen - 1 presses OK every frame until its OPEN queues (open_req)
  u32 shown;      // frames the stock client showed the session while open_req (or, with none, nothing) asked for it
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
  b32 drop_snapshots, drop_inputs;
  void (*observe_prediction)(EcsWorld *w);
  NetTick tick;
} FtSim;

hz_internal void ft_client_schedule(void *user, EcsWorld *w) {
  FtSim *s = user;
  ff_town_schedule(w, false);
  if (s->observe_prediction) s->observe_prediction(w);
}

// a client of a profile (its guest key) on a ticket (its client id)
hz_internal void ft_client_open(FtSim *s, u32 k, u32 client_id, u64 guest) {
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
  c->goal = (v3){0}, c->click = 0, c->going = false;
  c->asks = (FfTownAsks){0};
  c->view = (FfTownSeen){0};
  c->input_tick = 0;
  c->guest = guest, c->guest_sent = false, c->feed_seq = 0;
}

// a server on the spawn rows given, copied into the sim, or on the town's own when rows is NULL
hz_internal FtSim *ft_create_rows(CString roster, const FfSpawnSpec *rows, u32 row_count) {
  TLSFAllocator *tlsf = tlsf_allocator_create(MB(256), MB(8));
  Allocator a = make_tlsf_allocator(tlsf);
  FtSim *s = ALLOC(&a, FtSim);
  s->tlsf = tlsf;
  s->a = a;
  s->arena = arena_create(MB(64), MB(4));
  s->rng = pcg32_new(42, 11);
  s->sw = ecs_world_create();
  if (rows) {
    FfSpawnSpec *copy = ALLOC_ARRAY(&s->a, FfSpawnSpec, row_count);
    for (u32 k = 0; k < row_count; ++k) copy[k] = rows[k];
    test_check_true(ff_town_server_init_rows(s->sw, &s->a, roster, copy, row_count));
  } else {
    test_check_true(ff_town_server_init(s->sw, &s->a, roster));
  }
  // setup: the spawn stream, which the OS seeds, at a known word, so every run spawns and drives the same mobs
  ecs_resource_get_mut(s->sw, FfTownMobs)->rng = 0x6d6f6273ull;
  // setup: the item rows' point pools and stream, which the OS seeds, from a known word; and the rows lay nothing but in
  // the tests about them, so another test's ground holds its own drops only
  FfTownItems *items = ecs_resource_get_mut(s->sw, FfTownItems);
  items->rng = 0x6974656dull;
  for (u32 k = 0; k < items->row_count; ++k)
    items->loaded[k] = ff_town_item_points(&items->rows[k], &items->rng, items->point + 2 * FF_TOWN_RESPOINTS * k);
  items->row_count = 0;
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

hz_internal FtSim *ft_create(CString roster) { return ft_create_rows(roster, NULL, 0); }

hz_internal void ft_client_close(FtSim *s, u32 k) {
  FtClient *c = &s->c[k];
  if (!c->up) return;
  netcode_client_destroy(c->cl);
  ecs_world_destroy(c->w);
  c->up = false;
}

hz_internal void ft_destroy(FtSim *s) {
  for (u32 k = 0; k < FT_MAX; k++) ft_client_close(s, k);
  ff_town_server_shutdown(s->sw);
  netcode_server_destroy(s->srv);
  ecs_world_destroy(s->sw);
  arena_destroy(s->arena);
  tlsf_allocator_destroy(s->tlsf);
}

hz_internal void ft_send(FtSim *s, u32 client, b32 to_server, const u8 *data, u32 len, b32 reliable) {
  if (!len || (!reliable && ((to_server ? s->drop_inputs : s->drop_snapshots) || pcg32_next(&s->rng) % 1000000 < s->loss_ppm))) return;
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

// a client's own ghost on its world, owner 1: its avatar, or with session its waiting session
hz_internal EcsEntity ft_owned(EcsWorld *w, u32 owner, b32 session) {
  ecs_query_foreach(ecs_query(w, EcsIn(NetGhost), EcsWith(FfInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].owner == owner && (owner > 1 || g[i].id) && !ecs_component_get(w, it.entities[i], FfSession) == !session)
        return it.entities[i];
  }
  return 0;
}

hz_internal EcsEntity ft_own(FtSim *s, u32 k) { return ft_owned(s->c[k].w, 1u, false); }

// the server's avatar of client k
hz_internal EcsEntity ft_avatar(FtSim *s, u32 k) { return ft_owned(s->sw, s->c[k].conn + 1u, false); }

// main lane, setup: avatar k takes every hit a test aims at it; a landed hit clamps HP to the maximum (SetPointParam,
// MoverParam.cpp:899-908), so both are raised
hz_internal void ft_hardy(FtSim *s, u32 k) {
  FfCharacter *c = ecs_component_get_mut(s->sw, ft_avatar(s, k), FfCharacter);
  c->hp = c->max_hp = 100000;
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
    ff_town_server_frame(s->sw);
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

// the client's input tick: its destination and the oldest waiting request, as ff_town_client sends them
hz_internal void ft_client_frame(FtSim *s, u32 k) {
  FtClient *c = &s->c[k];
  netcode_client_update(c->cl, 1.0f / 60.0f, s->now);
  lane_sync();
  ecs_flush_ex(c->w, &(EcsFlushDesc){.delta_time = 1.0f / 60.0f, .steps = 1});
  lane_sync();
  if (is_main_thread()) {
    netcode_client_set_rtt(c->cl, (f32)(2 * s->latency_us + s->jitter_us) / 1000.0f, (f32)s->jitter_us / 2000.0f);
    EcsEntity own = ft_own(s, k), waiting = ft_owned(c->w, 1u, true);
    NetTick tick = netcode_client_input_tick(c->cl);
    if (!own && waiting && c->guest && !c->guest_sent) {
      // as ff_town_waiting: the guest key goes first
      c->guest_sent = true;
      ff_town_ask(&c->asks, FF_REQ_GUEST, (u32)c->guest, (u32)(c->guest >> 32), 0, 0);
    }
    if (!own && waiting && tick && tick != c->input_tick) {
      c->input_tick = tick;
      ff_town_ask_send(&c->asks, ecs_component_get_mut(c->w, waiting, FfInput), 0);
    }
    if (c->player) {
      ff_play_frame(c->player,c->frame);
      c->frame->input_events.len = 0;
    } else if (own && ff_town_read_avatar(c->cl, ecs_component_get(c->w, own, NetGhost)->id, &c->view)) {
      FfInput *in = ecs_component_get_mut(c->w, own, FfInput);
      const FfFeed *feed = &c->view.said.feed;
      // as ff_town_client: a revival stands the character where the server put it
      for (; c->feed_seq < feed->seq; ++c->feed_seq)
        if (feed->kind[c->feed_seq % FF_TOWN_FEED] == FF_FEED_REVIVED) c->going = false;
      c->view.keys = c->keys | (c->going ? FF_KEY_DEST : 0);
      c->view.dest = c->goal, c->view.click = c->click;
      v3 pos = ecs_component_get(c->w, own, FfBody)->pos;
      if (c->modified) c->view.bank_at = pos;
      u32 close = c->view.bank_close;
      if (!c->modified) ff_town_client_bank(&c->view, &c->asks, pos, c->leave_bank);
      c->leave_bank = false;
      c->closes += !close && c->view.bank_close;
      NetTick written = c->view.input_tick;
      b32 sent = c->asks.sent;
      ff_town_client_input(&c->view, &c->asks, in, tick);
      // as the window dispatch after it: the frame an ack frees a slot is the first the replacement can take one
      if (c->reopen && c->asks.count < ARRAY_SIZE(c->asks.op)) {
        c->open_req = ff_town_ask(&c->asks, FF_REQ_BANK_OPEN, c->reopen - 1, 0, 0, 0);
        if (c->open_req) c->reopen = 0;
      }
      // as ff_town_client: the session ff_item_ui_bank is handed
      if (!c->view.bank_leave && c->view.said.bank.open && (!c->open_req || ff_town_asked(&c->asks, c->open_req)))
        ++c->shown;
      if (c->repress && sent && c->view.input_tick != written) net_input_event_set(&in->action), --c->repress;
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

#define FT_CELL 1.5f // metres between the route grid's points
#define FT_MARGIN 80.0f // metres the grid reaches past the trip
#define FT_ROUTE 64  // clicks a walk takes at most
#define FT_EXPAND 6000 // grid points a search opens before it settles for the nearest one

// where a mover stands: the terrain, or an object's top up to 1.5 m above it
hz_internal b32 ft_stand(v3 p, f32 *y) {
  v3 slide = {0};
  if (!flyff_world_height(p.x, p.z, y)) return false;
  ff_collision_support((v3){p.x, *y + 1.5f, p.z}, FF_COLL_SERVER, y, &slide);
  return true;
}

// a mover 1.4 m wide (or its centre line, not wide) walks straight from a to b: every half metre the knee-height probe
// ProcessCollisionGround slides along walls with (player_motion.h) passes untouched, the cell is walkable and the
// ground or an object stays under its feet without a step of more than 0.3 m
hz_internal b32 ft_clear(v3 a, v3 b, b32 wide) {
  f32 dx = b.x - a.x, dz = b.z - a.z, len = m_sqrtf(dx * dx + dz * dz), last = 0;
  if (len < 0.001f) return true;
  f32 ux = dx / len, uz = dz / len;
  v3 test = {ux * 0.65f, 0, uz * 0.65f};
  for (f32 d = 0;; d = MIN(d + 0.5f, len)) {
    for (i32 k = wide ? -1 : 0; k <= (wide ? 1 : 0); ++k) {
      f32 x = a.x + ux * d - uz * 0.7f * (f32)k, z = a.z + uz * d + ux * 0.7f * (f32)k, y;
      if (!ft_stand((v3){x, 0, z}, &y) || flyff_world_attribute(x, z) % FF_ATTR_NOFLY) return false;
      if (k == 0 && d > 0 && m_absf(y - last) > 0.3f) return false;
      if (k == 0) last = y;
      v3 probe = ff_collision_slide((v3){x, y + 0.4f, z}, test, FF_COLL_SERVER);
      if (probe.x != test.x || probe.z != test.z) return false;
    }
    if (d >= len) return true;
  }
}

typedef struct { f32 origin; i32 count, from, to; } FtRouteAxis;

static FtRouteAxis ft_route_axis(f32 from, f32 to) {
  f32 origin = m_minf(from, to) - FT_MARGIN;
  return (FtRouteAxis){origin, (i32)((m_maxf(from, to) + FT_MARGIN - origin) / FT_CELL) + 1,
                       (i32)((from - origin) / FT_CELL + .5f), (i32)((to - origin) / FT_CELL + .5f)};
}

void test_ff_route_long_grid(void) {
  // Both axes span more than the old 200 cells, including each possible orientation of the two ends.
  for (u32 dir = 0; dir < 4; ++dir) {
    v3 from = {dir & 1 ? 540.25f : 12, 0, dir & 2 ? -483 : -20.5f};
    v3 to = {dir & 1 ? 12 : 540.25f, 0, dir & 2 ? -20.5f : -483};
    FtRouteAxis x = ft_route_axis(from.x, to.x), z = ft_route_axis(from.z, to.z);
    i32 start = z.from * x.count + x.from, goal = z.to * x.count + x.to;
    test_check_true(start >= 0 && start < x.count * z.count && goal >= 0 && goal < x.count * z.count);
    test_check_true(m_absf(x.origin + (start % x.count) * FT_CELL - from.x) <= .5f * FT_CELL);
    test_check_true(m_absf(z.origin + (start / x.count) * FT_CELL - from.z) <= .5f * FT_CELL);
    test_check_true(m_absf(x.origin + (goal % x.count) * FT_CELL - to.x) <= .5f * FT_CELL);
    test_check_true(m_absf(z.origin + (goal / x.count) * FT_CELL - to.z) <= .5f * FT_CELL);
  }
}

// v15 walks a click in a straight line, so a test client clicks its way around walls: A* (its estimate weighted 1.5
// for speed) over a grid around the trip
// whose steps ft_clear passes (out of the start and into the goal a line from or to the point itself will do), pulled straight between the points
// it can see; returns the clicks, the last one to, by way of the nearest point it reaches when to is walled in
hz_internal u32 ft_route(Allocator *a, v3 from, v3 to, v3 *out) {
  if (ft_clear(from, to, true)) return out[0] = to, 1u;
  FtRouteAxis x = ft_route_axis(from.x, to.x), z = ft_route_axis(from.z, to.z);
  f32 x0 = x.origin, z0 = z.origin;
  i32 nx = x.count, nz = z.count;
  i32 n = nx * nz, capacity = 8 * MIN(n, FT_EXPAND) + 1;
  f32 *g = ALLOC_ARRAY(a, f32, n);
  i32 *came = ALLOC_ARRAY(a, i32, n), *heap = ALLOC_ARRAY(a, i32, capacity);
  f32 *key = ALLOC_ARRAY(a, f32, capacity);
  u8 *closed = ALLOC_ARRAY(a, u8, n);
  for (i32 i = 0; i < n; ++i) g[i] = 1e30f, came[i] = -1, closed[i] = 0;
  i32 start = z.from * nx + x.from, goal = z.to * nx + x.to;
  i32 count = 0, best = start;
  f32 best_left = 1e30f;
  g[start] = 0;
  heap[count] = start, key[count++] = 0;
  for (i32 expanded = 0; count && expanded < FT_EXPAND; ++expanded) {
    i32 at = heap[0];
    heap[0] = heap[--count], key[0] = key[count];
    for (i32 i = 0;;) {
      i32 l = 2 * i + 1, r = l + 1, m = i;
      if (l < count && key[l] < key[m]) m = l;
      if (r < count && key[r] < key[m]) m = r;
      if (m == i) break;
      i32 th = heap[i]; heap[i] = heap[m], heap[m] = th;
      f32 tk = key[i]; key[i] = key[m], key[m] = tk;
      i = m;
    }
    if (closed[at]) {
      --expanded;
      continue;
    }
    closed[at] = 1;
    if (at == goal) break;
    i32 ax = at % nx, az = at / nx;
    v3 pa = {x0 + (f32)ax * FT_CELL, 0, z0 + (f32)az * FT_CELL};
    f32 left = v3_length(v3_sub((v3){to.x, 0, to.z}, pa));
    if (left < best_left) best_left = left, best = at;
    for (i32 d = 0; d < 9; ++d) {
      i32 bx = ax + d % 3 - 1, bz = az + d / 3 - 1, b = bz * nx + bx;
      if (d == 4 || bx < 0 || bz < 0 || bx >= nx || bz >= nz || closed[b] || count >= capacity) continue;
      v3 pb = {x0 + (f32)bx * FT_CELL, 0, z0 + (f32)bz * FT_CELL};
      f32 cost = g[at] + v3_length(v3_sub(pb, pa));
      if (cost >= g[b] || !ft_clear(at == start ? from : pa, b == goal ? to : pb, at != start && b != goal)) continue;
      g[b] = cost, came[b] = at;
      i32 i = count++;
      heap[i] = b, key[i] = cost + 1.5f * v3_length(v3_sub((v3){to.x, 0, to.z}, pb));
      for (; i > 0 && key[(i - 1) / 2] > key[i]; i = (i - 1) / 2) {
        i32 th = heap[i]; heap[i] = heap[(i - 1) / 2], heap[(i - 1) / 2] = th;
        f32 tk = key[i]; key[i] = key[(i - 1) / 2], key[(i - 1) / 2] = tk;
      }
    }
  }
  i32 *path = ALLOC_ARRAY(a, i32, n), length = 0;
  for (i32 at = closed[goal] ? goal : best; at >= 0; at = came[at]) path[length++] = at;
  u32 legs = 0;
  v3 here = from;
  for (i32 i = length - 1; i >= 0 && legs + 1 < FT_ROUTE;) {
    i32 j = 0;
    while (j < i && !ft_clear(here, (v3){x0 + (f32)(path[j] % nx) * FT_CELL, 0, z0 + (f32)(path[j] / nx) * FT_CELL}, true)) ++j;
    here = (v3){x0 + (f32)(path[j] % nx) * FT_CELL, to.y, z0 + (f32)(path[j] / nx) * FT_CELL};
    out[legs++] = here;
    i = j - 1;
  }
  out[legs++] = to;
  ALLOC_FREE(a, g), ALLOC_FREE(a, came), ALLOC_FREE(a, heap), ALLOC_FREE(a, key), ALLOC_FREE(a, closed), ALLOC_FREE(a, path);
  return legs;
}

// every lane: client k clicks its way to a point and stands there until the server agrees
hz_internal void ft_walk(FtSim *s, u32 k, v3 at) {
  local_shared u32 legs;
  local_shared f32 metres;
  FtClient *c = &s->c[k];
  if (is_main_thread()) {
    if (!c->route) c->route = ALLOC_ARRAY(&s->a, v3, FT_ROUTE);
    EcsEntity own = ft_own(s, k);
    legs = ft_route(&s->a, own ? ecs_component_get(c->w, own, FfBody)->pos : ff_play_start, at, c->route);
  }
  lane_sync();
  for (u32 i = 0; i < legs; ++i) {
    if (is_main_thread()) {
      EcsEntity own = ft_own(s, k);
      metres = v3_length(v3_sub(c->route[i], own ? ecs_component_get(c->w, own, FfBody)->pos : ff_play_start));
      c->goal = c->route[i], c->going = true, ++c->click;
    }
    lane_sync();
    ft_run(s, (u32)(metres / FT_STEP) + 20u);
  }
  ft_run(s, 40u);
}

// every lane: one request from client k, given time to reach the server and come back
hz_internal void ft_ask(FtSim *s, u32 k, u32 op, u32 a, u32 b, u32 c, u32 d) {
  if (is_main_thread()) ff_town_ask(&s->c[k].asks, op, a, b, c, d);
  lane_sync();
  ft_run(s, 30);
}

// every lane: FF_REQ_SKILLS asking these levels of the first four job skills, two to a word
hz_internal void ft_ask_skills(FtSim *s, u32 k, u32 l0, u32 l1, u32 l2, u32 l3) {
  ft_ask(s, k, FF_REQ_SKILLS, ff_skill_half(0, (i32)l0) | ff_skill_half(1, (i32)l1) << 16,
         ff_skill_half(2, (i32)l2) | ff_skill_half(3, (i32)l3) << 16, 0, 0);
}

// the NPC of that key nearest the start: a key a far town shares, as the Buff Pangs do, names the Flaris one
hz_internal i32 ft_npc(CString key) {
  i32 best = -1;
  for (i32 i = 0; i < FF_NPC_COUNT; ++i)
    if (cstr_equal(ff_npcs[i].key, key) &&
        (best < 0 || v3_distancesq(ff_npcs[i].position, ff_play_start) < v3_distancesq(ff_npcs[best].position, ff_play_start)))
      best = i;
  return best;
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

// main lane: the connection leaves as ecs_netcode ends one: the ghosts it owned go, NetConnectionLeft stands on its
// entity for a server tick (ff_town_leave runs on it), then the entity goes
hz_internal void ft_client_leave(FtSim *s, u32 k) {
  FtClient *c = &s->c[k];
  EcsEntity avatar = ft_avatar(s, k), session = ft_owned(s->sw, c->conn + 1u, true);
  if (avatar) ecs_entity_destroy(s->sw, avatar);
  if (session) ecs_entity_destroy(s->sw, session);
  netcode_server_connection_remove(s->srv, c->conn);
  ecs_component_set(s->sw, c->conn_entity, NetConnectionLeft, {0});
  ft_client_close(s, k);
}

// every lane: the leave's server tick, then the connection entity is gone
hz_internal void ft_leave(FtSim *s, u32 k) {
  if (is_main_thread()) ft_client_leave(s, k);
  lane_sync();
  ft_run(s, 2);
  if (is_main_thread()) ecs_entity_destroy(s->sw, s->c[k].conn_entity);
  lane_sync();
}

// a live mob of a spec on the server, nearest the point
hz_internal i32 ft_mob(FtSim *s, u32 spec, v3 near) {
  i32 best = -1;
  f32 dist = 0;
  ecs_query_foreach(ecs_query(s->sw, EcsIn(FfMob)), it) {
    const FfMob *m = ecs_iter_get_component(&it, FfMob, 0);
    for (i32 i = 0; i < it.count; i++) {
      f32 d = v3_distancesq(m[i].pos, near);
      if (m[i].spec == spec && m[i].state == FF_TOWN_MOB_ALIVE && (best < 0 || d < dist)) best = (i32)m[i].slot, dist = d;
    }
  }
  return best;
}

// main lane, setup: ft_mob, resting where it stands until something hurts it, as in a long wander pause
// (AIMonster.cpp:520-528), so a test can walk up to it
hz_internal i32 ft_mob_resting(FtSim *s, u32 spec, v3 near) {
  i32 best = ft_mob(s, spec, near);
  if (best >= 0) {
    FfMobBrain *b = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[best], FfMobBrain);
    b->has_dest = b->arrived = false, b->tm_move = INT64_MAX / 2;
  }
  return best;
}

hz_internal const FfMob *ft_mob_get(EcsWorld *w, u32 slot) {
  ecs_query_foreach(ecs_query(w, EcsIn(FfMob)), it) {
    const FfMob *m = ecs_iter_get_component(&it, FfMob, 0);
    for (i32 i = 0; i < it.count; i++)
      if (m[i].slot == slot) return &m[i];
  }
  return NULL;
}

hz_internal i32 fm_feed_sum(const FfFeed *f, u32 from, u32 kind) {
  i32 n = 0;
  for (u32 q = MAX(from, f->seq > FF_TOWN_FEED ? f->seq - FF_TOWN_FEED : 0); q < f->seq; ++q)
    n += f->kind[q % FF_TOWN_FEED] == kind ? f->b[q % FF_TOWN_FEED] : 0;
  return n;
}

hz_internal f64 ft_server_now(FtSim *s) { return (f64)net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0) / 60.0; }

// what lies on the ground in a world: the slot holding that serial, the first Penya an avatar owns, how many
hz_internal const FfGround *ft_ground(EcsWorld *w, u32 serial) {
  ecs_query_foreach(ecs_query(w, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count; i++)
      if (serial && g[i].serial == serial) return &g[i];
  }
  return NULL;
}

#define FT_LOOT_TICKS 420u // SEC(7) at 60 ticks a second (MoverActEvent.cpp:2234)

hz_internal const FfGround *ft_ground_owned(EcsWorld *w, EcsEntity owner) {
  ecs_query_foreach(ecs_query(w, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].serial && !g[i].item && g[i].owner == owner) return &g[i];
  }
  return NULL;
}

hz_internal u32 ft_ground_count(EcsWorld *w) {
  u32 n = 0;
  ecs_query_foreach(ecs_query(w, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count; i++) n += g[i].serial != 0;
  }
  return n;
}

hz_internal FfGround *ft_ground_mut(FtSim *s, u32 serial) {
  const FfTownGround *g = ecs_resource_get(s->sw, FfTownGround);
  for (u32 i = 0; i < g->entity.len; ++i) {
    FfGround *it = g->entity.items[i] ? ecs_component_get_mut(s->sw, g->entity.items[i], FfGround) : NULL;
    if (it && serial && it->serial == serial) return it;
  }
  return NULL;
}

// main lane: a drop made as ff_town_die and the quest host make one, outside any request
hz_internal u32 ft_drop(FtSim *s, FfGround g) {
  FfTownCtx x = {.world = s->sw, .ground = ecs_resource_get_mut(s->sw, FfTownGround), .now = (f32)ft_server_now(s),
                 .tick = net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0)};
  return ff_town_drop(&x, g, false);
}

void test_ff_town_row_schedule(void) {
  local_shared FtSim *s;
  local_shared u32 drop;
  if (is_main_thread()) {
    s = ft_create(NULL);
    s->jitter_us = 1;
    ft_client_open(s, 0, 6801u, 0x6801ull);
    ft_client_open(s, 1, 6802u, 0x6802ull);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
#ifdef HZ_DEVELOPMENT
    ecs_report_enable(s->sw, true);
#endif
    drop = ft_drop(s, (FfGround){.amount = 9, .pos = FT_SERVER(s, 0, FfBody)->pos});
    for (u32 k = 0; k < 2; ++k) {
      ff_town_ask(&s->c[k].asks, FF_REQ_TUTORIAL, 3 + k, 0, 0, 0);
      ff_town_ask(&s->c[k].asks, FF_REQ_PICKUP, drop, 0, 0, 0);
    }
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    u32 winners = 0, refusals = 0;
    for (u32 k = 0; k < 2; ++k) {
      const FfFeed *f = FT_SERVER(s, k, FfFeed);
      test_check_true(!s->c[k].asks.count && f->ack == s->c[k].asks.seq && s->c[k].view.said.feed.ack == f->ack);
      test_check_true(FT_SERVER(s, k, FfProgress)->tutorial == 3 + (i32)k && s->c[k].view.said.progress.tutorial == 3 + (i32)k);
      i32 penya = FT_SERVER(s, k, FfPurse)->penya;
      test_check_true(penya == s->c[k].view.said.purse.penya && (penya == 9 || penya == 0));
      winners += penya == 9;
      for (u32 j = 0; j < f->seq; ++j) {
        u32 at = j % FF_TOWN_FEED;
        refusals += f->kind[at] == FF_FEED_REFUSED && f->a[at] == FF_TID_INVALID && f->b[at] == FF_REQ_PICKUP;
      }
    }
    test_check_true(winners == 1 && refusals == 1 && !ft_ground(s->sw, drop));
#ifdef HZ_DEVELOPMENT
    ecs_report_close_window(s->sw);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    u32 n = 0, independent = 0, ordered = 0;
    EcsSystemReport *systems = ALLOC_ARRAY(&ta.allocator, EcsSystemReport, 64);
    EcsFlushReport r = ecs_report_get(s->sw, systems, 64, &n);
    for (u32 i = 0; i < n; ++i) {
      const EcsSystemReport *sys = &systems[i];
      if (sys->rows <= 0) continue;
      if (sys->mode == ECS_THREAD_MULTI)
        independent += cstr_equal((CString)sys->name, "ff_town_stride") || cstr_equal((CString)sys->name, "ff_town_requests") ||
                       cstr_equal((CString)sys->name, "ff_town_recover");
      if (sys->mode == ECS_THREAD_SINGLE)
        ordered += cstr_equal((CString)sys->name, "ff_town_pickups") || cstr_equal((CString)sys->name, "ff_town_resolve");
    }
    test_check_true(independent == 3 && ordered == 2);
    log_info("Flaris row schedule: % lanes, utilization %, % independent and % ordered stages checked",
             fmt_u32(r.lanes), fmt_f32(r.utilization), fmt_u32(independent), fmt_u32(ordered));
    tctx_temp_allocator_end(ta);
#endif
    ft_destroy(s);
  }
  lane_sync();
}

// main lane, setup: a quest in the character's log in that state
hz_internal void ft_give_quest(FtSim *s, u32 k, u32 quest, i8 state) {
  FfQuestLog *l = ecs_component_get_mut(s->sw, ft_avatar(s, k), FfQuestLog);
  l->id[l->count] = (u16)quest, l->state[l->count] = state, l->kills0[l->count] = l->kills1[l->count] = 0;
  ++l->count;
}

hz_internal const FfQuestLog *ft_log(FtSim *s, u32 k) { return FT_SERVER(s, k, FfQuestLog); }

hz_internal i32 ft_kills(const FfQuestLog *l, u32 quest) {
  for (u32 i = 0; i < l->count; ++i)
    if (l->id[i] == quest) return l->kills0[i] + l->kills1[i];
  return -1;
}

// every lane: client k swings at the mob until it falls
hz_internal void ft_kill(FtSim *s, u32 k, i32 mob, u32 serial) {
  for (u32 swing = 0; swing < 200; ++swing) {
    local_shared b32 alive;
    if (is_main_thread()) alive = ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_ALIVE;
    lane_sync();
    if (!alive) break;
    ft_ask(s, k, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
}

// main lane, setup: the mob's damage ledger as two enemies left it, in that order, and one hit point left
hz_internal void ft_ledger(FtSim *s, i32 mob, EcsEntity first, i32 first_hit, EcsEntity second, i32 second_hit) {
  EcsEntity e = ecs_resource_get(s->sw, FfTownMobs)->entity[mob];
  FfMob *m = ecs_component_get_mut(s->sw, e, FfMob);
  FfMobEnemies *l = ecs_component_get_mut(s->sw, e, FfMobEnemies);
  *l = (FfMobEnemies){.serial = m->serial, .total = first_hit + second_hit};
  l->enemy[0] = first, l->hit[0] = first_hit, l->enemy[1] = second, l->hit[1] = second_hit;
  m->hp = 1;
}

// main thread: TUTORIAL01-03's rows and the NPCs that give and take each; false when the profile lacks any
hz_internal b32 ft_tutorial_rows(u32 *quests, i32 *giver, i32 *ender) {
  quests[0] = ff_quest_id("QUEST_TUTORIAL01"), quests[1] = ff_quest_id("QUEST_TUTORIAL02"), quests[2] = ff_quest_id("QUEST_TUTORIAL03");
  b32 ok = true;
  for (u32 q = 0; q < 3; ++q) {
    const FfQuestProp *prop = ff_quest_prop(quests[q]);
    giver[q] = prop ? ft_giver(quests[q]) : -1;
    ender[q] = prop ? ft_npc(prop->end_character) : -1;
    ok = ok && giver[q] >= 0 && ender[q] >= 0;
  }
  return ok;
}

// every lane: the guide's chapter 16 reported, then TUTORIAL01-03 from Lui to Luda; checks each payout. A profile
// without their rows or NPCs fails here on every lane before anything is asked
hz_internal void ft_tutorial_quests(FtSim *s, u32 k) {
  local_shared u32 quests[3];
  local_shared i32 giver[3], ender[3];
  local_shared b32 ok;
  if (is_main_thread()) {
    ok = ft_tutorial_rows(quests, giver, ender);
    test_check_true(ok);
  }
  lane_sync();
  if (!ok) return;
  ft_ask(s, k, FF_REQ_TUTORIAL, 16, 0, 0, 0);
  static const i32 paid[3] = {100, 600, 1600};
  for (u32 q = 0; q < 3; ++q) {
    ft_walk(s, k, ft_at_npc(giver[q]));
    ft_ask(s, k, FF_REQ_QUEST_BEGIN, (u32)giver[q], quests[q], 0, 0);
    ft_walk(s, k, ft_at_npc(ender[q]));
    ft_ask(s, k, FF_REQ_QUEST_END, (u32)ender[q], quests[q], 0, 0);
    if (is_main_thread()) {
      const FfQuestLog *log = FT_SERVER(s, k, FfQuestLog);
      i32 penya = FT_SERVER(s, k, FfPurse)->penya;
      test_check_true(ft_quest_done(log, quests[q]) && log->count == 0);
      test_check_true(penya == paid[q] && FT_CLIENT(s, k, FfPurse)->penya == penya);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    // +4, +5 and +5 experience: exactly level 2's 14 (expTable.inc:5-7)
    test_check_true(FT_SERVER(s, k, FfCharacter)->level == 2 && FT_SERVER(s, k, FfProgress)->xp == 0);
  }
  lane_sync();
}

// every lane: client k walks to Luda and buys the Long Sword; checks the 190 Penya
hz_internal void ft_buy_sword(FtSim *s, u32 k) {
  local_shared i32 luda, stock;
  if (is_main_thread()) luda = ft_npc("MaFl_Luda"), stock = ft_stock("MaFl_Luda", "II_WEA_SWO_LONG");
  lane_sync();
  ft_walk(s, k, ft_at_npc(luda));
  ft_ask(s, k, FF_REQ_BUY, (u32)luda, (u32)stock, 0, 1);
  if (is_main_thread()) {
    const FfPurse *p = FT_SERVER(s, k, FfPurse);
    test_check_true(p->penya == 1600 - 190 && ft_bag_count(p, ff_item_id("II_WEA_SWO_LONG")) == 1);
  }
  lane_sync();
}

// a fresh Vagrant asks for a Long Sword from across town, then at Luda with no Penya: both refused, nothing changes
void test_ff_town_refusals(void) {
  local_shared FtSim *s;
  local_shared FfPurse before;
  local_shared i32 luda, sword;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 2001u, 0x9e3779b97f4a7c15ull * 2001u);
    luda = ft_npc("MaFl_Luda");
    sword = ft_stock("MaFl_Luda", "II_WEA_SWO_LONG");
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(luda >= 0 && sword >= 0 && ft_avatar(s, 0) && ft_own(s, 0));
    before = *FT_SERVER(s, 0, FfPurse);
    test_check_true(before.penya == 0 && ft_bag_count(&before, ff_item_id("II_GEN_FOO_INS_LOLLIPOP")) == 3);
    // BASE_VALUE_TBL: four 15s and full pools
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(c->level == 1 && g->str == 15 && g->sta == 15 && g->dex == 15 && g->intl == 15 && c->hp > 0);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)sword, 0, 1);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
  }
  lane_sync();
  // a quest asked for from across town, one before the guide reached chapter 16, and one ended that never began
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
  ft_ask(s, 0, FF_REQ_TUTORIAL, 15, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)giver, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_QUEST_CONDITION);
    test_check_true(FT_SERVER(s, 0, FfQuestLog)->count == 0);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_END, (u32)giver, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_QUEST_CONDITION);
    test_check_true(FT_SERVER(s, 0, FfQuestLog)->count == 0 && FT_SERVER(s, 0, FfQuestLog)->done_count == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_TUTORIAL, 16, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)giver, first, 0, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfQuestLog)->count == 1 && FT_CLIENT(s, 0, FfQuestLog)->count == 1);
  lane_sync();
  ft_walk(s, 0, ft_at_npc(luda));
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)sword, 0, 1);
  if (is_main_thread()) {
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[luda].position) < FF_TOWN_MENU_RANGE_SQ);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_LACKMONEY);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfPurse), &before, sizeof before) == 0);
    // xRandom(3000000000) is a 32-bit word modulo the bound: 600,000,000 of 2^32 words land under 300,000,000 (13.97%)
    u64 rng = 7;
    u32 low = 0, high = 0;
    for (u32 i = 0; i < 10000; ++i) {
      u32 r = ff_town_roll(&rng, 3000000000u);
      low += r < 300000000u, high += r > 16777215u;
    }
    test_check_true(low > 1250 && low < 1550 && high > 9900);
    ft_destroy(s);
  }
  lane_sync();
}

// the shop's read-only client preflight (WndField.cpp:1774-1801, ff_items_shop_preflight): a shop item dropped in the
// bag asks for what it costs only while GetGold() - GetCost() is at or above zero, and for room for one before it;
// neither opens anything or sends a request, and the server refuses the same buy when the client's purse is stale
void test_ff_town_shop_preflight(void) {
  local_shared FtSim *s;
  local_shared FfPurse before;
  local_shared i32 luda, sword;
  if (is_main_thread()) {
    const u32 long_sword = ff_item_id("II_WEA_SWO_LONG"), boots = ff_item_id("II_ARM_M_VAG_BOOTS01");
    const FfItemProp *p = ff_item_prop(long_sword);
    luda = ft_npc("MaFl_Luda"), sword = ft_stock("MaFl_Luda", "II_WEA_SWO_LONG");
    test_check_true(p && p->cost == 190 && p->pack_max == 1 && luda >= 0 && sword >= 0);
    FfItemContainer bag = {0};
    bag.size = FF_TOWN_BAG; // the mirrored bag: every slot free
    // one Penya short of the 190 is the retail message box, the price itself asks (shop.buy.longsword.189)
    test_check_true(ff_items_shop_preflight(189, &bag, p) == FF_SHOP_PREFLIGHT_PAY);
    test_check_true(ff_items_shop_preflight(0, &bag, p) == FF_SHOP_PREFLIGHT_PAY);
    test_check_true(ff_items_shop_preflight(190, &bag, p) == FF_SHOP_PREFLIGHT_ASK);
    test_check_true(ff_items_shop_preflight(1000, &bag, p) == FF_SHOP_PREFLIGHT_ASK);
    // a bag holding one per slot has no room for the one the drag asks about (shop.buy.longsword.fullbag)
    for (u32 i = 0; i < FF_TOWN_BAG; ++i) bag.slots[i] = (FfItemElem){.item = boots, .count = 1};
    test_check_true(ff_items_shop_preflight(1000, &bag, p) == FF_SHOP_PREFLIGHT_ROOM);
    test_check_true(ff_items_shop_preflight(189, &bag, p) == FF_SHOP_PREFLIGHT_PAY);
    bag.slots[FF_TOWN_BAG - 1] = (FfItemElem){0};
    test_check_true(ff_items_shop_preflight(1000, &bag, p) == FF_SHOP_PREFLIGHT_ASK);
  }
  lane_sync();
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5301u, 0x9e3779b97f4a7c15ull * 5301u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) test_check_true(luda >= 0 && sword >= 0);
  // ft_walk and ft_ask are taken by every lane: each holds its own syncs
  ft_walk(s, 0, ft_at_npc(luda));
  ft_run(s, 2);
  if (is_main_thread()) {
    // the client's copy of its purse holds Penya the server never gave it: the preflight would ask, the server refuses
    before = *FT_SERVER(s, 0, FfPurse);
    test_check_true(before.penya == 0 && ft_bag_count(&before, ff_item_id("II_WEA_SWO_LONG")) == 0);
    ecs_component_get_mut(s->c[0].w, ft_own(s, 0), FfPurse)->penya = 1000;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BUY, (u32)luda, (u32)sword, 0, 1);
  ft_run(s, 6);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_LACKMONEY);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
    test_check_true(FT_CLIENT(s, 0, FfPurse)->penya == 0 &&
                    ft_bag_count(FT_CLIENT(s, 0, FfPurse), ff_item_id("II_WEA_SWO_LONG")) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// one character, start to finish: the guide's chapter, S300-S302 from Lui to Luda, points spent on the server, the
// Long Sword bought and worn, a Small Aibatt fought down by server-resolved swings, its drop picked up, the bag
// filled until a purchase is refused, and all of it back after the connection leaves and joins again
void test_ff_town_vagrant(void) {
  local_shared FtSim *s;
  local_shared u32 sword, boots;
  local_shared i32 luda, stock_boots;
  local_shared FfPurse kept;
  local_shared FfCharacter grown;
  local_shared FfProgress grown_progress;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3001u, 0x9e3779b97f4a7c15ull * 3001u);
    luda = ft_npc("MaFl_Luda");
    sword = ff_item_id("II_WEA_SWO_LONG");
    boots = ff_item_id("II_ARM_M_VAG_BOOTS01");
    stock_boots = ft_stock("MaFl_Luda", "II_ARM_M_VAG_BOOTS01");
  }
  lane_sync();
  ft_run(s, 60);
  ft_tutorial_quests(s, 0);
  local_shared FfProgress c0;
  if (is_main_thread()) c0 = *FT_SERVER(s, 0, FfProgress);
  lane_sync();
  ft_ask(s, 0, FF_REQ_STATS, 1, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_STATS, 0, 0, 0, 1000);
  ft_ask_skills(s, 0, 1, 0, 0, 0);
  if (is_main_thread()) {
    const FfProgress *c = FT_SERVER(s, 0, FfProgress);
    test_check_true(c0.str == 15 && c0.stat_points > 0 && c0.skill_points >= ff_job_skills[0].points);
    test_check_true(c->str == 16 && c->intl == 15 && c->stat_points == c0.stat_points - 1);
    // Clean Hit's dwReqDisLV is 3 (CheckSkill, WndField.cpp:6622): refused at level 2 with TID_RESKILLPOINT_ERROR (spec 05
    // §9.3), nothing spent
    test_check_true(ff_job_skills[0].req_level == 3 && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RESKILLPOINT);
    test_check_true(c->skill[0] == 0 && c->skill_points == c0.skill_points);
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(memcmp(FT_CLIENT(s, 0, FfCharacter), FT_SERVER(s, 0, FfCharacter), sizeof(FfCharacter)) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfProgress), FT_SERVER(s, 0, FfProgress), sizeof(FfProgress)) == 0);
  }
  lane_sync();
  ft_buy_sword(s, 0);
  local_shared i32 slot;
  if (is_main_thread()) slot = ft_bag_slot(FT_SERVER(s, 0, FfPurse), sword);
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
  }
  lane_sync();
  // a Small Aibatt: swings from Luda are out of reach; at its side the server resolves each one until it dies
  local_shared i32 mob;
  local_shared u32 serial;
  local_shared v3 at;
  if (is_main_thread()) {
    test_check_true(cstr_equal(ff_mob_specs[0].name, "Small Aibatt"));
    mob = ft_mob_resting(s, 0, ff_npcs[luda].position);
    test_check_true(mob >= 0);
    const FfMob *m = ft_mob_get(s->sw, (u32)mob);
    serial = m->serial, at = m->pos;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(ft_mob_get(s->sw, (u32)mob)->hp == ft_mob_get(s->sw, (u32)mob)->max_hp);
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  // two swings an input tick apart: the second comes before the first one's clip is over
  if (is_main_thread()) {
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_TOOFAST);
  lane_sync();
  for (u32 swings = 0; swings < 80; ++swings) {
    local_shared b32 alive;
    if (is_main_thread()) alive = ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_ALIVE;
    lane_sync();
    if (!alive) break;
    ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  local_shared u32 drop;
  local_shared i32 drop_amount;
  if (is_main_thread()) {
    const FfMob *m = ft_mob_get(s->sw, (u32)mob);
    test_check_true(m->state == FF_TOWN_MOB_CORPSE && m->hp == 0 && m->hits > 0);
    const FfMob *seen = ft_mob_get(s->c[0].w, (u32)mob);
    test_check_true(seen && seen->state == FF_TOWN_MOB_CORPSE);
    // DoDie at level 2 on a level-1 mob: 2 experience times 0.7, truncated (Mover.cpp:5992-6025), and a sure drop of
    // 6, 7 or 8 Penya where it fell
    test_check_true(FT_SERVER(s, 0, FfCharacter)->level == 2 && FT_SERVER(s, 0, FfProgress)->xp == 1);
    const FfGround *d = ft_ground_owned(s->sw, ft_avatar(s, 0));
    test_check_true(d && !d->item && d->amount >= 6 && d->amount <= 8);
    test_check_true(m_absf(d->pos.x - m->pos.x) <= 1.0f && m_absf(d->pos.z - m->pos.z) <= 1.0f);
    drop = d->serial, drop_amount = d->amount;
    const FfGround *cd = ft_ground(s->c[0].w, drop);
    // the owner reaches each client as its own entity for that avatar
    test_check_true(cd && cd->amount == d->amount && cd->owner == ft_own(s, 0));
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  if (is_main_thread()) test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_TARGET);
  lane_sync();
  ft_ask(s, 0, FF_REQ_PICKUP, drop, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_PICKUP, drop, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 1410 + drop_amount);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
  }
  lane_sync();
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
    grown = *FT_SERVER(s, 0, FfCharacter), grown_progress = *FT_SERVER(s, 0, FfProgress);
  }
  lane_sync();
  ft_leave(s, 0);
  if (is_main_thread()) {
    test_check_true(!ft_avatar(s, 0));
    ft_client_open(s, 0, 3002u, 0x9e3779b97f4a7c15ull * 3001u);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &kept, sizeof kept) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfPurse), &kept, sizeof kept) == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfCharacter), &grown, sizeof grown) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfCharacter), &grown, sizeof grown) == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfProgress), &grown_progress, sizeof grown_progress) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfProgress), &grown_progress, sizeof grown_progress) == 0);
    test_check_true(FT_CLIENT(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == sword);
    test_check_true(ft_quest_done(FT_CLIENT(s, 0, FfQuestLog), ff_quest_id("QUEST_TUTORIAL03")));
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[luda].position) < FF_TOWN_MENU_RANGE_SQ);
    ft_destroy(s);
  }
  lane_sync();
}

// true when a ghost on another client has no such component, or only its zeroes
#define FT_HIDDEN(w, e, T) (!ecs_component_get((w), (e), T) || !memcmp(ecs_component_get((w), (e), T), &(T){0}, sizeof(T)))

// two players, the first through the tutorial quests and a stat point: the other sees its avatar, gear, level and hit
// points, never its purse, bank, quest log, feed or progression
void test_ff_town_privacy(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5001u, 0x9e3779b97f4a7c15ull * 5001u);
    ft_client_open(s, 1, 5002u, 0x9e3779b97f4a7c15ull * 5002u);
  }
  lane_sync();
  ft_run(s, 120);
  ft_tutorial_quests(s, 0);
  ft_ask(s, 0, FF_REQ_STATS, 0, 1, 0, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfProgress *own = FT_CLIENT(s, 0, FfProgress);
    test_check_true(own && own->tutorial == 16 && own->sta == 16 && own->skill_points > 0 && own->mp > 0);
    test_check_true(FT_CLIENT(s, 0, FfQuestLog)->done_count == 3 && FT_CLIENT(s, 0, FfPurse)->penya == 1600);
    u32 ghost = ecs_component_get(s->sw, ft_avatar(s, 0), NetGhost)->id;
    EcsEntity other = 0;
    ecs_query_foreach(ecs_query(s->c[1].w, EcsIn(NetGhost), EcsWith(FfBody)), it) {
      const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
      for (i32 i = 0; i < it.count; i++)
        if (g[i].id == ghost) other = it.entities[i];
    }
    test_check_true(other != 0);
    EcsWorld *w = s->c[1].w;
    test_check_true(ecs_component_get(w, other, FfGear) != NULL);
    const FfCharacter *seen = ecs_component_get(w, other, FfCharacter);
    test_check_true(seen && seen->level == 2 && seen->hp == FT_SERVER(s, 0, FfCharacter)->hp && seen->max_hp > 0);
    test_check_true(FT_HIDDEN(w, other, FfProgress) && FT_HIDDEN(w, other, FfPurse) && FT_HIDDEN(w, other, FfBank));
    test_check_true(FT_HIDDEN(w, other, FfQuestLog) && FT_HIDDEN(w, other, FfFeed));
    test_check_true(ecs_component_get(s->c[0].w, ft_own(s, 0), FfPurse)->item[0] != 0);
    ft_destroy(s);
  }
  lane_sync();
}

// the files a roster test starts without
hz_internal void ft_roster_clear(CString path) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  static const char *const suffix[] = {"", ".bak", ".bad"};
  for (u32 i = 0; i < ARRAY_SIZE(suffix); ++i) {
    CString p = str_to_cstr(str_format(&ta.allocator, "%%", fmt_cstr(path), fmt_cstr(suffix[i])), &ta.allocator);
    if (os_file_exists(p)) os_file_remove(p);
  }
  tctx_temp_allocator_end(ta);
}


// the dedicated server stops and starts again: one profile's character comes back under a different ticket, a
// second session of a live character is refused, a fresh profile on a reused ticket gets a new Vagrant, and a
// Lollipop's cooldown keeps the seconds it had left
void test_ff_town_restart(void) {
  local_shared FtSim *s;
  local_shared CString path;
  local_shared FfPurse kept;
  local_shared f64 cool_left;
  const u64 guest = 0x1234567890abcdefull, other = 0x0fedcba987654321ull;
  if (is_main_thread()) {
    path = "out/ff_town_roster_test.hzt";
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 6001u, guest);
  }
  lane_sync();
  ft_run(s, 60);
  ft_tutorial_quests(s, 0);
  ft_buy_sword(s, 0);
  if (is_main_thread()) {
    // a second server on the same roster file does not start
    EcsWorld *w = ecs_world_create();
    ArenaAllocator *arena = arena_create(MB(16), MB(1));
    Allocator al = make_arena_allocator(arena);
    test_check_true(!ff_town_server_init(w, &al, path));
    ecs_world_destroy(w);
    arena_destroy(arena);
    ft_client_open(s, 1, 6002u, guest);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfSession *busy = ecs_component_get(s->c[1].w, ft_owned(s->c[1].w, 1u, true), FfSession);
    test_check_true(busy && busy->state == FF_SESSION_REFUSED && busy->refused == FF_TID_BUSY && !ft_avatar(s, 1));
    FfSession shown;
    test_check_true(ff_town_read_session(s->c[1].w, ft_owned(s->c[1].w, 1u, true), s->c[1].cl, &shown));
    test_check_true(shown.state == FF_SESSION_REFUSED && shown.refused == FF_TID_BUSY);
  }
  lane_sync();
  ft_leave(s, 1);
  local_shared i32 lollipop;
  if (is_main_thread()) lollipop = ft_bag_slot(FT_SERVER(s, 0, FfPurse), ff_item_id("II_GEN_FOO_INS_LOLLIPOP"));
  lane_sync();
  ft_ask(s, 0, FF_REQ_USE, (u32)lollipop, 0, 0, 0);
  if (is_main_thread()) kept = *FT_SERVER(s, 0, FfPurse);
  lane_sync();
  ft_leave(s, 0);
  if (is_main_thread()) {
    // a Lollipop's 2.5 s cooldown (propItem: dwSkillReady 2500) still running as the server stops
    f64 longest = 0;
    for (u32 i = 0; i < 4; ++i) longest = MAX(longest, (f64)kept.cool_until[i]);
    cool_left = longest - ft_server_now(s);
    test_check_true(cool_left > 1.0);
    ft_destroy(s);
    s = ft_create(path);
    ft_client_open(s, 0, 7001u, guest);
    ft_client_open(s, 1, 6001u, other);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    const FfPurse *back = FT_SERVER(s, 0, FfPurse);
    test_check_true(back->penya == 1410 && ft_bag_count(back, ff_item_id("II_WEA_SWO_LONG")) == 1);
    test_check_true(memcmp(back->item, kept.item, sizeof kept.item) == 0 && memcmp(FT_CLIENT(s, 0, FfPurse), back, sizeof *back) == 0);
    f64 longest = 0;
    for (u32 i = 0; i < 4; ++i) longest = MAX(longest, (f64)back->cool_until[i]);
    // the seconds left come back as they were, less the second and a half since the join; not the old uptime's clock
    f64 left = longest - ft_server_now(s);
    test_check_true(left <= cool_left && left > cool_left - 2.0);
    test_check_true(ft_quest_done(FT_CLIENT(s, 0, FfQuestLog), ff_quest_id("QUEST_TUTORIAL03")));
    const FfPurse *fresh = FT_SERVER(s, 1, FfPurse);
    test_check_true(fresh && fresh->penya == 0 && ft_bag_count(fresh, ff_item_id("II_WEA_SWO_LONG")) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// a roster file damaged on disk is never written over: the server starts from its .bak and keeps the damaged file
// as .bad; with both damaged it does not start and both files stay as they were
void test_ff_town_roster_damage(void) {
  local_shared FtSim *s;
  local_shared CString path;
  const u64 guest = 0x2222333344445555ull;
  if (is_main_thread()) {
    path = "out/ff_town_roster_damage.hzt";
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 8001u, guest);
  }
  lane_sync();
  ft_run(s, 60);
  ft_ask(s, 0, FF_REQ_TUTORIAL, 16, 0, 0, 0);
  ft_leave(s, 0);
  if (is_main_thread()) {
    ft_destroy(s);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    PlatformFileData f = os_read_file(path, &ta.allocator);
    test_check_true(f.success && f.buffer_len > 64);
    String text = STR(f.buffer, f.buffer_len);
    test_check_true(str_starts_with(text, STR_FROM_CSTR("type FfRosterFile\nversion 8\n")) &&
                    str_contains(text, STR_FROM_CSTR("cooldown_remaining")) && !str_contains(text, STR_FROM_CSTR("connection")) &&
                    !str_contains(text, STR_FROM_CSTR("live ")) && !str_contains(text, STR_FROM_CSTR("open ")) &&
                    !str_contains(text, STR_FROM_CSTR("locked ")));
    FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_parse(&disk, "tests/fixtures/roster-v4-import.hzt") == FF_ROSTER_OK && disk.count == 1);
    const FfTownSave *import = &disk.saves[0];
    test_check_true(import->kind == FF_TOWN_KEY_PLAYER && import->player_len == 3 &&
                    import->player[0] == 241 && import->player[1] == 0 && import->player[2] == 165);
    test_check_true(import->rng == 0xf0123456789abcdfull && import->character.level == 2 && import->character.hp == 210 &&
                    import->body.pos.x == 1.25f && import->body.pos.z == -10.5f && import->body.yaw == 1.5f);
    test_check_true(import->purse.penya == 125 && import->purse.item[41] == 2800 && import->purse.count[41] == 3 &&
                    import->gear.hitpoint[10] == 999 && import->bank.item[125] == 23 && import->bank.penya[2] == 95);
    test_check_true(import->bank_pin == 3456 && !import->bank.open && !import->bank.locked && !import->live && !import->connection &&
                    import->relative && import->purse.cool_until[3] == 1.25f && import->purse.maintain_until[1] == 4.5f);
    test_check_true(import->progress.skill[1] == 2 && import->progress.tutorial == 7 && import->quests.count == 1 &&
                    import->quests.id[0] == 25 && import->quests.kills1[0] == 6 && import->quests.done_count == 2 &&
                    import->quests.done[1] == 456);
    test_check_true(ff_town_roster_read(&disk, &ta.allocator));
    i32 penya = disk.saves[0].purse.penya;
    disk.saves[0].purse.penya = penya + 1, disk.due = true;
    CString tmp = str_to_cstr(str_format(&ta.allocator, "%.%-%.hztmp", fmt_cstr(path), fmt_u32(os_process_id()),
                                         fmt_u64(os_thread_current_id())), &ta.allocator);
    test_check_true(os_create_dir(tmp));
    test_check_true(!ff_town_roster_write(&disk, 100) && disk.retry_at == 105 && disk.due);
    test_check_true(os_directory_remove(tmp));
    os_file_lock_release(&disk.lock);
    test_check_true(ff_town_roster_read(&disk, &ta.allocator) && disk.saves[0].purse.penya == penya);
    os_file_lock_release(&disk.lock);
    PlatformFileData preserved = os_read_file(path, &ta.allocator);
    test_check_true(preserved.success && preserved.buffer_len == f.buffer_len && !memcmp(preserved.buffer, f.buffer, f.buffer_len));
    // A valid backup must not silently downgrade a newer primary.
    u8 *version = f.buffer + STR_FROM_CSTR("type FfRosterFile\nversion ").len;
    *version = '9';
    test_check_true(os_write_file_atomic(path, f.buffer, f.buffer_len, 0) == OS_WRITE_OK);
    test_check_true(!ff_town_roster_read(&disk, &ta.allocator) && disk.broken && !ff_town_roster_write(&disk, 100));
    os_file_lock_release(&disk.lock);
    preserved = os_read_file(path, &ta.allocator);
    test_check_true(preserved.success && preserved.buffer_len == f.buffer_len && !memcmp(preserved.buffer, f.buffer, f.buffer_len));
    *version = '6';
    f.buffer[f.buffer_len / 2] ^= 0x5a;
    test_check_true(os_write_file_atomic(path, f.buffer, f.buffer_len, 0) == OS_WRITE_OK);
    s = ft_create(path);
    CString bad = str_to_cstr(str_format(&ta.allocator, "%.bad", fmt_cstr(path)), &ta.allocator);
    test_check_true(s != NULL && os_file_exists(bad));
    ft_client_open(s, 0, 8002u, guest);
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfCharacter) != NULL);
    ft_destroy(s);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    CString bak = str_to_cstr(str_format(&ta.allocator, "%.bak", fmt_cstr(path)), &ta.allocator);
    PlatformFileData main = os_read_file(path, &ta.allocator), copy = os_read_file(bak, &ta.allocator);
    main.buffer[main.buffer_len / 2] ^= 0x5a, copy.buffer[8] ^= 0x01;
    os_write_file_atomic(path, main.buffer, main.buffer_len, 0);
    os_write_file_atomic(bak, copy.buffer, copy.buffer_len, 0);
    EcsWorld *w = ecs_world_create();
    ArenaAllocator *arena = arena_create(MB(16), MB(1));
    Allocator al = make_arena_allocator(arena);
    test_check_true(!ff_town_server_init(w, &al, path));
    ff_town_server_shutdown(w);
    ecs_world_destroy(w);
    arena_destroy(arena);
    PlatformFileData after = os_read_file(path, &ta.allocator);
    test_check_true(after.success && after.buffer_len == main.buffer_len && !memcmp(after.buffer, main.buffer, main.buffer_len));
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
}

// a quest the log cannot take pays nothing: begin with 100 running, end with 300 completed; and a roster with no free
// slot refuses a new profile but still plays a saved one
void test_ff_town_capacity(void) {
  local_shared FtSim *s;
  local_shared FfPurse before;
  local_shared FfQuestLog log_before;
  local_shared u32 first;
  local_shared i32 giver, ender;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9001u, 0x77ull);
    first = ff_quest_id("QUEST_TUTORIAL01"), giver = ft_giver(first);
    ender = ft_npc(ff_quest_prop(first)->end_character);
  }
  lane_sync();
  ft_run(s, 60);
  ft_ask(s, 0, FF_REQ_TUTORIAL, 16, 0, 0, 0);
  if (is_main_thread()) {
    // setup: a log already running FF_TOWN_QUESTS quests none of which is this one
    FfQuestLog *log = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfQuestLog);
    log->count = FF_TOWN_QUESTS;
    for (u32 i = 0; i < FF_TOWN_QUESTS; ++i) log->id[i] = (u16)(first + 1000 + i), log->state[i] = 0;
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(giver));
  if (is_main_thread()) before = *FT_SERVER(s, 0, FfPurse), log_before = *FT_SERVER(s, 0, FfQuestLog);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)giver, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) != 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfQuestLog), &log_before, sizeof log_before) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfQuestLog), &log_before, sizeof log_before) == 0);
    // setup: room for the quest, then the completed list full
    FfQuestLog *log = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfQuestLog);
    log->count = 0;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)giver, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfQuestLog)->count == 1);
    FfQuestLog *log = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfQuestLog);
    log->done_count = FF_TOWN_DONE;
    for (u32 i = 0; i < FF_TOWN_DONE; ++i) log->done[i] = (u16)(first + 2000 + i);
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(ender));
  if (is_main_thread()) before = *FT_SERVER(s, 0, FfPurse), log_before = *FT_SERVER(s, 0, FfQuestLog);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_END, (u32)ender, first, 0, 0);
  ft_ask(s, 0, FF_REQ_QUEST_END, (u32)ender, first, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) != 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfPurse), &before, sizeof before) == 0 && before.penya == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfQuestLog), &log_before, sizeof log_before) == 0);
    test_check_true(FT_SERVER(s, 0, FfProgress)->xp == 0);
    // setup: every other roster slot taken by a saved guest
    FfRoster *r = ecs_resource_get_mut(s->sw, FfRoster);
    for (u32 i = r->count; i < FF_TOWN_ROSTER; ++i) {
      ff_town_new(&r->saves[i]);
      r->saves[i].kind = FF_TOWN_KEY_GUEST, r->saves[i].guest = 0x1000ull + i;
    }
    r->count = FF_TOWN_ROSTER;
    ft_client_open(s, 1, 9002u, 0x55ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfSession *full = ecs_component_get(s->c[1].w, ft_owned(s->c[1].w, 1u, true), FfSession);
    test_check_true(full && full->refused == FF_TID_FULL && !ft_avatar(s, 1));
    FfSession shown;
    test_check_true(ff_town_read_session(s->c[1].w, ft_owned(s->c[1].w, 1u, true), s->c[1].cl, &shown));
    test_check_true(shown.state == FF_SESSION_REFUSED && shown.refused == FF_TID_FULL);
    ft_client_close(s, 1);
    ft_client_open(s, 1, 9003u, 0x1000ull + FF_TOWN_ROSTER - 1);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(ft_avatar(s, 1) != 0);
    ft_destroy(s);
  }
  lane_sync();
}

// a starter's DEX 15 and the Vagrant's factor 1 make a 1-in-100 critical (GetCriticalProb, MoverAttack.cpp:609-614):
// swings drawing from the server's one advancing stream land it about that often
void test_ff_town_critical(void) {
  if (is_main_thread()) {
    FfTownSave save;
    ff_town_new(&save);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownFight *f = ALLOC(&ta.allocator, FfTownFight);
    *f = (FfTownFight){.dice = 1u};
    u32 crits = 0, hits = 0;
    for (u32 i = 0; i < 10000; ++i) {
      FfTownHit h = {.fighter = {.level = save.character.level, .strength = save.progress.str, .stamina = save.progress.sta,
                                 .dexterity = save.progress.dex, .intelligence = save.progress.intl}};
      hits += ff_town_swing(f, &h, &ff_mob_specs[0]) > 0;
      crits += h.fighter.critical;
    }
    test_check_true(save.progress.dex == 15);
    test_check_true(hits > 5000 && crits >= 40 && crits <= 200);
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
}

// two players who are not grouped fight one Small Aibatt: each gets EXP by its share of the damage, the drop goes to
// the one who dealt most (AddExperienceKillMember, Mover.cpp:6085-6164; DropItemByDied, :7238-7254)
void test_ff_town_shared_kill(void) {
  local_shared FtSim *s;
  local_shared i32 mob;
  local_shared u32 serial;
  local_shared v3 at;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5001u, 0x5001ull);
    ft_client_open(s, 1, 5002u, 0x5002ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    test_check_true(mob >= 0);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_walk(s, 1, v3_add(at, (v3){-1.0f, 0.0f, 0.0f}));
  // the first player swings twice for each of the second's
  for (u32 swing = 0; swing < 240; ++swing) {
    local_shared b32 alive;
    if (is_main_thread()) alive = ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_ALIVE;
    lane_sync();
    if (!alive) break;
    ft_ask(s, swing % 3 == 2 ? 1u : 0u, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_CORPSE);
    const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMobEnemies);
    i32 hit[2] = {0};
    for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j)
      for (u32 k = 0; k < 2; ++k)
        if (e->hit[j] > 0 && e->enemy[j] == ft_avatar(s, k)) hit[k] = e->hit[j];
    test_check_true(hit[0] > 0 && hit[1] > 0 && hit[0] + hit[1] == e->total && e->total == ff_mob_specs[0].hp);
    u32 top = hit[1] > hit[0];
    for (u32 k = 0; k < 2; ++k) {
      i64 share = (i64)((f32)ff_mob_specs[0].xp * ((f32)hit[k] / (f32)e->total));
      test_check_true(FT_SERVER(s, k, FfCharacter)->level == 1 && FT_SERVER(s, k, FfProgress)->xp == share);
      test_check_true((ft_ground_owned(s->sw, ft_avatar(s, k)) != NULL) == (k == top));
    }
    ft_destroy(s);
  }
  lane_sync();
}

// the character's own requests: the guide chapter only rises and stops at the last, stat words that would overflow
// or pass the points pay nothing, a skill short of its level or prerequisite is refused, a living character cannot
// revive and a dead one revives at the lodestar with a fifth of its pools, and attack mode holds standing recovery
void test_ff_town_character(void) {
  local_shared FtSim *s;
  local_shared FfProgress before;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 4001u, 0x9e3779b97f4a7c15ull * 4001u);
  }
  lane_sync();
  ft_run(s, 60);
  ft_tutorial_quests(s, 0);
  ft_ask(s, 0, FF_REQ_TUTORIAL, 5, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_TUTORIAL, 17, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
    test_check_true(FT_SERVER(s, 0, FfProgress)->tutorial == 16 && FT_CLIENT(s, 0, FfProgress)->tutorial == 16);
    before = *FT_SERVER(s, 0, FfProgress);
    test_check_true(before.stat_points > 0);
  }
  lane_sync();
  // two words whose i32 sum wraps negative, a negative word, and one point more than the character has
  ft_ask(s, 0, FF_REQ_STATS, 0x7fffffffu, 0x7fffffffu, 0, 0);
  ft_ask(s, 0, FF_REQ_STATS, 0xffffffffu, 2, 0, 0);
  ft_ask(s, 0, FF_REQ_STATS, (u32)before.stat_points + 1u, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
    test_check_true(memcmp(FT_SERVER(s, 0, FfProgress), &before, sizeof before) == 0);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfProgress), &before, sizeof before) == 0);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_STATS, (u32)before.stat_points, 0, 0, 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_CLIENT(s, 0, FfProgress);
    test_check_true(g->str == before.str + before.stat_points && g->stat_points == 0);
    // setup: level 5 and points for Brandish (dwReqDisLV 5, dwReSkill1 Clean Hit at 3)
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 5;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill_points = 20;
    test_check_true(ff_job_skills[1].req_level == 5 && ff_job_skills[1].re_skill1 == 0 && ff_job_skills[1].re_level1 == 3);
  }
  lane_sync();
  ft_ask_skills(s, 0, 0, 1, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RESKILLPOINT);
    test_check_true(FT_SERVER(s, 0, FfProgress)->skill[1] == 0 && FT_SERVER(s, 0, FfProgress)->skill_points == 20);
  }
  lane_sync();
  ft_ask_skills(s, 0, 3, 1, 0, 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_CLIENT(s, 0, FfProgress);
    test_check_true(g->skill[0] == 3 && g->skill[1] == 1 && g->skill_points == 20 - 3 * ff_job_skills[0].points - ff_job_skills[1].points);
  }
  lane_sync();
  local_shared FfCharacter alive;
  if (is_main_thread()) alive = *FT_SERVER(s, 0, FfCharacter);
  lane_sync();
  ft_ask(s, 0, FF_REQ_REVIVE, 0, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RESKILLPOINT);
    // only the standing recovery, whichever tick it fell on, may have raised its HP
    FfCharacter now = *FT_SERVER(s, 0, FfCharacter);
    test_check_true(now.hp >= alive.hp);
    now.hp = alive.hp;
    test_check_true(memcmp(&now, &alive, sizeof alive) == 0);
    // setup: the character dead where it stands (mob retaliation is not in this test)
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 0;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_REVIVE, 0, 0, 0, 0);
  if (is_main_thread()) {
    // fRate 0.2 of each maximum (OnRevivalLodestar, DPSrvr.cpp:1096,1124-1133), at the revival point
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(c->max_hp > 5 && c->hp == (i32)(c->max_hp * 0.2f) && FT_CLIENT(s, 0, FfCharacter)->hp == c->hp);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, ff_play_revival) < 1.0f);
    test_check_true(v3_distancesq(FT_CLIENT(s, 0, FfBody)->pos, ff_play_revival) < 1.0f);
    // setup: struck a moment ago (OnDamaged sets m_nAtkCnt, AttackArbiter.cpp:756) at 1 HP
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->atk_cnt = 1;
  }
  lane_sync();
  ft_run(s, 9 * 60);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 1);
  lane_sync();
  ft_run(s, 5 * 60);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp > 1);
    ft_destroy(s);
  }
  lane_sync();
}

// the npc that offers the bank (MMI_BANKING)
hz_internal i32 ft_banker(void) {
  for (i32 i = 0; i < FF_NPC_COUNT; ++i)
    for (u32 m = 0; m < ff_npcs[i].menu_count; ++m)
      if (ff_npc_menus[ff_npcs[i].first_menu + m].id == FF_MMI_BANKING) return i;
  return -1;
}

// the bank's state a refused request must leave on both sides, with the server's PIN, session and feed
typedef struct FtBankState {
  FfPurse purse;
  FfBank bank;
  u32 pin, npc, feed;
} FtBankState;

hz_internal FtBankState ft_bank_state(FtSim *s, u32 k) {
  const FfAvatar *a = FT_SERVER(s, k, FfAvatar);
  return (FtBankState){*FT_SERVER(s, k, FfPurse), *FT_SERVER(s, k, FfBank), a->bank_pin, a->bank_npc, FT_SERVER(s, k, FfFeed)->seq};
}

// main lane: purse and bank as they were on the server and the client, the PIN and session as they were, and one new
// feed entry: the refusal tid of request op
hz_internal void ft_bank_unchanged(FtSim *s, u32 k, const FtBankState *was, u32 tid, u32 op) {
  const FfAvatar *a = FT_SERVER(s, k, FfAvatar);
  const FfFeed *f = FT_SERVER(s, k, FfFeed);
  test_check_true(!memcmp(FT_SERVER(s, k, FfPurse), &was->purse, sizeof was->purse) &&
                  !memcmp(FT_SERVER(s, k, FfBank), &was->bank, sizeof was->bank));
  test_check_true(!memcmp(FT_CLIENT(s, k, FfPurse), &was->purse, sizeof was->purse) &&
                  !memcmp(FT_CLIENT(s, k, FfBank), &was->bank, sizeof was->bank));
  test_check_true(a->bank_pin == was->pin && a->bank_npc == was->npc);
  u32 at = (f->seq - 1) % FF_TOWN_FEED;
  test_check_true(f->seq == was->feed + 1 && f->kind[at] == FF_FEED_REFUSED && f->a[at] == tid && f->b[at] == (i32)op);
  test_check_true(f->req[at] == FT_SERVER(s, k, FfAvatar)->applied && FT_CLIENT(s, k, FfFeed)->req[at] == f->req[at]);
}

// every lane: one request that must change nothing but the feed
hz_internal void ft_bank_refused(FtSim *s, u32 k, u32 op, u32 a, u32 b, u32 c, u32 d, u32 tid) {
  local_shared FtBankState was;
  if (is_main_thread()) was = ft_bank_state(s, k);
  lane_sync();
  ft_ask(s, k, op, a, b, c, d);
  if (is_main_thread()) ft_bank_unchanged(s, k, &was, tid, op);
  lane_sync();
}

// every lane: a request whose PIN the server compares, then the rest of the second the throttle keeps between two
hz_internal void ft_pin_ask(FtSim *s, u32 k, u32 op, u32 a, u32 b) {
  ft_ask(s, k, op, a, b, 0, 0);
  ft_run(s, FF_TOWN_PIN_TICKS);
}

hz_internal void ft_pin_refused(FtSim *s, u32 k, u32 op, u32 a, u32 b, u32 tid) {
  ft_bank_refused(s, k, op, a, b, 0, 0, tid);
  ft_run(s, FF_TOWN_PIN_TICKS);
}

// main lane: the session both sides hold
hz_internal void ft_bank_open_is(FtSim *s, u32 k, u32 open) {
  test_check_true(FT_SERVER(s, k, FfBank)->open == open && FT_CLIENT(s, k, FfBank)->open == open &&
                  FT_SERVER(s, k, FfAvatar)->bank_npc == open);
}

hz_internal u32 ft_last_kind(const FfFeed *f) { return f->seq ? f->kind[(f->seq - 1) % FF_TOWN_FEED] : 0; }

// main lane: the prompt the stock client opens for the newest entry of the feed in its snapshot
hz_internal u32 ft_bank_prompt(FtSim *s, u32 k) {
  const FfFeed *f = &s->c[k].view.said.feed;
  u32 at = (f->seq - 1) % FF_TOWN_FEED;
  return f->seq ? ff_town_bank_answer(f->kind[at], f->a[at], f->b[at]) : FF_TOWN_BANK_ASK_NONE;
}

// call path 03, spec §7 tests 1-17 and 26-28: a fresh Vagrant with the tutorial's 1600 Penya at the banker; every
// request goes through FfInput, every refusal leaves both sides as they were
void test_ff_town_bank(void) {
  local_shared FtSim *s;
  local_shared i32 banker, lollipop, biscuit;
  local_shared u32 lolli, bisc;
  const u64 guest = 0x9e3779b97f4a7c15ull * 4101u;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 4101u, guest);
    banker = ft_banker();
    lolli = ff_item_id("II_GEN_FOO_INS_LOLLIPOP"), bisc = ff_item_id("II_GEN_FOO_INS_BISCUIT");
    test_check_true(banker >= 0 && lolli == 2800 && bisc == 2801);
  }
  lane_sync();
  ft_run(s, 60);
  ft_tutorial_quests(s, 0);
  ft_walk(s, 0, ft_at_npc(banker));
  const u32 B = (u32)banker;
  if (is_main_thread()) {
    const FfPurse *p = FT_SERVER(s, 0, FfPurse);
    lollipop = ft_bag_slot(p, lolli), biscuit = ft_bag_slot(p, bisc);
    // BASE_VALUE_TBL (1. Database.sql:2741): lollipop x3, biscuit x1; 0 + 100 + 500 + 1000 Penya (propQuest.inc)
    test_check_true(ft_bag_count(p, lolli) == 3 && ft_bag_count(p, bisc) == 1 && p->penya == 1600);
    const FfBank *b = FT_SERVER(s, 0, FfBank);
    test_check_true(!b->open && !b->locked && FT_SERVER(s, 0, FfAvatar)->bank_pin == 0);
    // a bank still at 0000: the banker's menu asks to set a PIN
    test_check_true(ff_town_bank_menu(s->c[0].view.said.bank.locked) == FF_TOWN_BANK_ASK_SET);
  }
  lane_sync();
  // 1. no session: port-only refusal #8
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 1, FF_TID_BANK_CLOSED);
  // 2. the first PIN (OnChangeBankPass, DPSrvr.cpp:3976-3978)
  local_shared FfPurse purse;
  if (is_main_thread()) purse = *FT_SERVER(s, 0, FfPurse);
  lane_sync();
  ft_pin_ask(s, 0, FF_REQ_BANK_PIN, 0, 1234);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfAvatar)->bank_pin == 1234);
    test_check_true(FT_SERVER(s, 0, FfBank)->locked && FT_CLIENT(s, 0, FfBank)->locked);
    ft_bank_open_is(s, 0, 0);
    test_check_true(ft_last_kind(FT_SERVER(s, 0, FfFeed)) == FF_FEED_BANK_PIN);
    test_check_true(ft_bank_prompt(s, 0) == FF_TOWN_BANK_ASK_PIN && ff_town_bank_menu(s->c[0].view.said.bank.locked) == FF_TOWN_BANK_ASK_PIN);
    test_check_true(!memcmp(FT_SERVER(s, 0, FfPurse), &purse, sizeof purse) && !memcmp(FT_CLIENT(s, 0, FfPurse), &purse, sizeof purse));
  }
  lane_sync();
  // 3. a wrong old PIN (:3980-3985); 4. a PIN past four digits (the strlen > 4 analogue, :3963-3967)
  ft_pin_refused(s, 0, FF_REQ_BANK_PIN, 1111, 5678, FF_TID_BANK_PIN);
  if (is_main_thread()) test_check_true(ft_bank_prompt(s, 0) == FF_TOWN_BANK_ASK_CHANGE);
  lane_sync();
  ft_pin_refused(s, 0, FF_REQ_BANK_PIN, 1234, 10000, FF_TID_INVALID);
  if (is_main_thread()) test_check_true(ft_bank_prompt(s, 0) == FF_TOWN_BANK_ASK_NONE);
  lane_sync();
  // 5. wrong PINs, then 0000: each refused, and no lockout after four (:4034-4039)
  for (u32 i = 0; i < 3; ++i) ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, B, 4321, FF_TID_BANK_PIN);
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, B, 0, FF_TID_BANK_PIN);
  if (is_main_thread()) test_check_true(ft_bank_prompt(s, 0) == FF_TOWN_BANK_ASK_PIN);
  lane_sync();
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 1234);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1);
  lane_sync();
  // 6. one lollipop in
  ft_ask(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 1);
  if (is_main_thread()) {
    const FfBank *b = FT_SERVER(s, 0, FfBank);
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), lolli) == 2 && b->item[0] == lolli && b->count[0] == 1);
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 1600 && !memcmp(FT_CLIENT(s, 0, FfBank), b, sizeof *b));
  }
  lane_sync();
  // 7. five asked, two held: n = min(5, 2) (:3493-3494), merged under dwPackMax 99 (propItem.txt:1744)
  ft_ask(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 5);
  if (is_main_thread()) {
    const FfPurse *p = FT_SERVER(s, 0, FfPurse);
    test_check_true(!p->item[lollipop] && ft_bag_count(p, lolli) == 0 && FT_SERVER(s, 0, FfBank)->count[0] == 3);
    test_check_true(!memcmp(FT_CLIENT(s, 0, FfPurse), p, sizeof *p));
  }
  lane_sync();
  // 8. zero asked puts one (:3495-3496)
  ft_ask(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)biscuit, 0);
  if (is_main_thread()) {
    const FfBank *b = FT_SERVER(s, 0, FfBank);
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), bisc) == 0 && b->item[1] == bisc && b->count[1] == 1);
  }
  lane_sync();
  // 9. two out of the three (:3835)
  ft_ask(s, 0, FF_REQ_BANK_GET, B, 0, 0, 2);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), lolli) == 2 && FT_SERVER(s, 0, FfBank)->count[0] == 1);
    test_check_true(ft_bag_count(FT_CLIENT(s, 0, FfPurse), lolli) == 2 && FT_CLIENT(s, 0, FfBank)->count[0] == 1);
  }
  lane_sync();
  // 9b. zero asked takes one (OnGetItemBank, :3814-3815), and it goes back in
  ft_ask(s, 0, FF_REQ_BANK_GET, B, 0, 0, 0);
  if (is_main_thread()) {
    for (u32 side = 0; side < 2; ++side) {
      const FfBank *b = side ? FT_CLIENT(s, 0, FfBank) : FT_SERVER(s, 0, FfBank);
      test_check_true(ft_bag_count(side ? FT_CLIENT(s, 0, FfPurse) : FT_SERVER(s, 0, FfPurse), lolli) == 3 && !b->item[0] && !b->count[0]);
    }
    lollipop = ft_bag_slot(FT_SERVER(s, 0, FfPurse), lolli);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 1);
  if (is_main_thread())
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), lolli) == 2 && FT_SERVER(s, 0, FfBank)->item[0] == lolli &&
                    FT_SERVER(s, 0, FfBank)->count[0] == 1);
  lane_sync();
  // 10-12, 14. Penya in and out, each clamped to what its source holds (:3869-3870, :3922-3923)
  static const i32 moves[4][3] = {{100, 1500, 100}, {-50, 1550, 50}, {2000, 0, 1600}, {-5000, 1600, 0}};
  for (u32 i = 0; i < 4; ++i) {
    ft_ask(s, 0, FF_REQ_BANK_PENYA, B, 0, (u32)moves[i][0], 0);
    if (is_main_thread()) {
      test_check_true(FT_SERVER(s, 0, FfPurse)->penya == moves[i][1] && FT_SERVER(s, 0, FfBank)->penya[0] == moves[i][2]);
      test_check_true(FT_CLIENT(s, 0, FfPurse)->penya == moves[i][1] && FT_CLIENT(s, 0, FfBank)->penya[0] == moves[i][2]);
    }
    lane_sync();
    // 13. after 12 the purse is empty: n clamps to 0, and CanAdd(bank, 0) is FALSE (:108-111)
    if (i == 2) ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 0, 1, 0, FF_TID_INVALID);
  }
  // 15. the bank is empty: n = 0; and 0 itself (:3854)
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 0, (u32)-1, 0, FF_TID_INVALID);
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 0, 0, 0, FF_TID_INVALID);
  // 16. the account's other two slots (:3446, :3867)
  local_shared i32 empty;
  if (is_main_thread()) lollipop = ft_bag_slot(FT_SERVER(s, 0, FfPurse), lolli);
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 1, (u32)lollipop, 1, FF_TID_INVALID);
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 2, 1, 0, FF_TID_INVALID);
  // 17. an empty bag slot (:3448-3450) and an empty bank slot (:3809-3811)
  if (is_main_thread()) {
    empty = -1;
    for (i32 i = 0; i < FF_TOWN_BAG && empty < 0; ++i)
      if (!FT_SERVER(s, 0, FfPurse)->item[i]) empty = i;
    test_check_true(empty >= 0);
  }
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)empty, 1, FF_TID_INVALID);
  ft_bank_refused(s, 0, FF_REQ_BANK_GET, B, 0, 41, 1, FF_TID_INVALID);
  // 28. one Penya deposit pressed again on two later input ticks under its one sequence while no snapshot acknowledges
  // it: three actionable inputs, one deposit
  if (is_main_thread()) {
    s->drop_snapshots = true, s->c[0].repress = 2;
    ff_town_ask(&s->c[0].asks, FF_REQ_BANK_PENYA, B, 0, 60, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(!s->c[0].repress);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 1540 && FT_SERVER(s, 0, FfBank)->penya[0] == 60);
    test_check_true(FT_CLIENT(s, 0, FfPurse)->penya == 1540 && FT_CLIENT(s, 0, FfBank)->penya[0] == 60);
  }
  lane_sync();
  // 26. after 200 more in, the character leaves and comes back on another ticket: the bank and its PIN stay, the
  // session does not (m_bBank = FALSE at login, Mover.cpp:1468)
  ft_ask(s, 0, FF_REQ_BANK_PENYA, B, 0, 200, 0);
  ft_leave(s, 0);
  if (is_main_thread()) ft_client_open(s, 0, 4102u, guest);
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    for (u32 side = 0; side < 2; ++side) {
      const FfBank *b = side ? FT_CLIENT(s, 0, FfBank) : FT_SERVER(s, 0, FfBank);
      const FfPurse *p = side ? FT_CLIENT(s, 0, FfPurse) : FT_SERVER(s, 0, FfPurse);
      test_check_true(b->penya[0] == 260 && b->item[0] == lolli && b->count[0] == 1 && b->item[1] == bisc && b->count[1] == 1);
      test_check_true(!b->open && b->locked && p->penya == 1340 && ft_bag_count(p, lolli) == 2);
    }
    test_check_true(FT_SERVER(s, 0, FfAvatar)->bank_pin == 1234);
  }
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 1, FF_TID_BANK_CLOSED);
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, B, 0, FF_TID_BANK_PIN);
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 1234);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1);
  lane_sync();
  // 27. the PIN back to 0000: unlocked again, so the banker's menu asks to set one (OnOpenBankWnd, :3216); the session
  // stays as it was (:3976-3978)
  ft_pin_ask(s, 0, FF_REQ_BANK_PIN, 1234, 0);
  if (is_main_thread()) {
    test_check_true(!FT_SERVER(s, 0, FfBank)->locked && !FT_CLIENT(s, 0, FfBank)->locked && FT_SERVER(s, 0, FfAvatar)->bank_pin == 0);
    test_check_true(ff_town_bank_menu(s->c[0].view.said.bank.locked) == FF_TOWN_BANK_ASK_SET);
    ft_bank_open_is(s, 0, B + 1);
    ft_destroy(s);
  }
  lane_sync();
}

// main lane: a character standing at the banker in a roster file, with its bank, bag and Penya
hz_internal void ft_bank_seed(FfTownSave *save, i32 banker) {
  v3 at = ft_at_npc(banker);
  test_check_true(ft_stand(at, &at.y));
  save->body.pos = at;
  save->bank_pin = 1234;
  save->bank = (FfBank){0};
  save->purse.penya = 0;
  for (u32 i = 0; i < FF_TOWN_BAG; ++i) save->purse.item[i] = 0, save->purse.count[i] = 0, save->purse.hitpoint[i] = 0;
}

// call path 03, spec §7 tests 18-20, from a roster file: a full bank and a full bag say TID_GAME_SLOTFULL with nothing
// moved, int32 overflows are refused, and the PIN and the bank come back from the file after a restart
void test_ff_town_bank_full(void) {
  local_shared FtSim *s;
  local_shared CString path;
  local_shared i32 banker;
  local_shared u32 lolli, sword;
  const u64 guests[2] = {0x4301ull, 0x4302ull};
  if (is_main_thread()) {
    path = "out/ff_town_bank_full.hzt";
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 4301u, guests[0]);
    ft_client_open(s, 1, 4302u, guests[1]);
    banker = ft_banker();
    lolli = ff_item_id("II_GEN_FOO_INS_LOLLIPOP"), sword = ff_item_id("II_WEA_SWO_WOODEN");
    test_check_true(lolli == 2800 && sword == 21 && ff_item_prop(sword)->pack_max == 1 && ff_item_prop(lolli)->pack_max == 99);
  }
  lane_sync();
  ft_run(s, 60);
  ft_leave(s, 0);
  ft_leave(s, 1);
  if (is_main_thread()) {
    ft_destroy(s);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_read(&disk, &ta.allocator) && disk.count == 2);
    os_file_lock_release(&disk.lock);
    for (u32 i = 0; i < 2; ++i) {
      FfTownSave *a = disk.saves[0].guest == guests[i] ? &disk.saves[0] : &disk.saves[1];
      ft_bank_seed(a, banker);
      if (i == 0) {
        // 18: bank slot 0 has 41 wooden swords and lollipop x98, the bag lollipop x2; 20b: bank 2,147,483,000
        for (u32 j = 0; j < 41; ++j) a->bank.item[j] = sword, a->bank.count[j] = 1;
        a->bank.item[41] = lolli, a->bank.count[41] = 98;
        a->purse.item[0] = lolli, a->purse.count[0] = 2;
        a->purse.penya = 1000, a->bank.penya[0] = 2147483000;
      } else {
        // 19: 42 bag slots used, one of them lollipop x1, and lollipop x1 in the bank; 20a: purse 2,147,483,000
        a->purse.item[0] = lolli, a->purse.count[0] = 1;
        for (u32 j = 1; j < FF_TOWN_BAG; ++j) a->purse.item[j] = sword, a->purse.count[j] = 1;
        a->bank.item[0] = lolli, a->bank.count[0] = 1;
        a->purse.penya = 2147483000, a->bank.penya[0] = 1000;
      }
    }
    disk.due = true;
    test_check_true(ff_town_roster_write(&disk, 0));
    tctx_temp_allocator_end(ta);
    s = ft_create(path);
    ft_client_open(s, 0, 4303u, guests[0]);
    ft_client_open(s, 1, 4304u, guests[1]);
  }
  lane_sync();
  ft_run(s, 90);
  const u32 B = (u32)banker;
  if (is_main_thread()) {
    // locked is rebuilt from the PIN the file kept
    test_check_true(FT_SERVER(s, 0, FfBank)->locked && FT_CLIENT(s, 1, FfBank)->locked);
    v3 d = v3_sub(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[banker].position);
    test_check_true(v3_dot(d, d) < FF_TOWN_MENU_RANGE_SQ);
  }
  lane_sync();
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 1234);
  ft_pin_ask(s, 1, FF_REQ_BANK_OPEN, B, 1234);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1), ft_bank_open_is(s, 1, B + 1);
  lane_sync();
  // 18. the stack takes 99 - 98 = 1 and no slot is empty: IsFull (Item.h:629-658), nothing partial
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 0, 0, 2, FF_TID_SLOTFULL);
  ft_ask(s, 0, FF_REQ_BANK_PUT, B, 0, 0, 1);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBank)->count[41] == 99 && FT_SERVER(s, 0, FfPurse)->count[0] == 1);
    test_check_true(FT_CLIENT(s, 0, FfBank)->count[41] == 99 && FT_CLIENT(s, 0, FfPurse)->count[0] == 1);
  }
  lane_sync();
  // 19. a bag of 42 used slots takes nothing, though the lollipop could stack (MAX_INVENTORY > GetCount(), :3818)
  ft_bank_refused(s, 1, FF_REQ_BANK_GET, B, 0, 0, 1, FF_TID_SLOTFULL);
  // 20. 2,147,483,000 + 1000 wraps an int32: CanAdd is FALSE (DPSrvr.cpp:115)
  ft_bank_refused(s, 1, FF_REQ_BANK_PENYA, B, 0, (u32)-1000, 0, FF_TID_INVALID);
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 0, 1000, 0, FF_TID_INVALID);
  // the PIN changed through the client's request on this file-backed server
  ft_pin_ask(s, 0, FF_REQ_BANK_PIN, 1234, 4321);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfAvatar)->bank_pin == 4321);
  lane_sync();
  // the server stops and starts again on the file: the PIN changed, the bank as it was, the session not
  ft_leave(s, 0);
  ft_leave(s, 1);
  if (is_main_thread()) {
    ft_destroy(s);
    s = ft_create(path);
    ft_client_open(s, 0, 4305u, guests[0]);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    const FfBank *b = FT_CLIENT(s, 0, FfBank);
    test_check_true(b->count[41] == 99 && b->item[40] == sword && b->penya[0] == 2147483000 && b->locked && !b->open);
    test_check_true(FT_SERVER(s, 0, FfAvatar)->bank_pin == 4321 && FT_CLIENT(s, 0, FfPurse)->penya == 1000);
  }
  lane_sync();
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, B, 1234, FF_TID_BANK_PIN);
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 4321);
  if (is_main_thread()) {
    ft_bank_open_is(s, 0, B + 1);
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}


// every lane: client k picks up a drop whose fall, before each server tick, is set so that tick is late ticks before its
// last on the ground, until the server has taken the request
hz_internal void ft_pickup_at(FtSim *s, u32 k, u32 serial, i32 late) {
  local_shared u32 seq;
  if (is_main_thread()) {
    ff_town_ask(&s->c[k].asks, FF_REQ_PICKUP, serial, 0, 0, 0);
    seq = s->c[k].asks.seq + 1;
  }
  lane_sync();
  for (u32 t = 0; t < 60; ++t) {
    local_shared b32 done;
    if (is_main_thread()) {
      FfGround *g = ft_ground_mut(s, serial);
      if (g) g->drop_tick = net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0) + 1u + (u32)late - FF_TOWN_DROP_TICKS;
      done = ecs_component_get(s->sw, ft_avatar(s, k), FfAvatar)->applied == seq;
    }
    lane_sync();
    if (done) break;
    ft_run(s, 1);
  }
  ft_run(s, 30);
}

// a drop is the server's and every viewer's (ADDOBJ): each client's copy holds its place and expiry; another player is
// refused it for seven seconds while its owner is in the world, then may take it (IsLoot, MoverActEvent.cpp:2193-2236);
// the owner takes one at the expiry instant and is refused one just past it (CItem::Process deletes after MIN(3),
// Item.cpp:553); a drop whose owner left is anyone's at once; the ground takes any number of drops
void test_ff_town_drops(void) {
  local_shared FtSim *s;
  local_shared u32 first, second, third, fourth, fifth, gem;
  local_shared i32 penya;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 4201u, 0x9e3779b97f4a7c15ull * 4201u);
    ft_client_open(s, 1, 4202u, 0x9e3779b97f4a7c15ull * 4202u);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(ff_combat_reach(FT_SERVER(s, 1, FfBody)->pos, at, 0, ff_player_spec.radius, ff_equipment_gold_radius(8)));
    first = ft_drop(s, (FfGround){.amount = 7, .owner = ft_avatar(s, 0), .pos = at});
    second = ft_drop(s, (FfGround){.amount = 8, .owner = ft_avatar(s, 0), .pos = at});
    test_check_true(first && second && first != second);
    // MIN(3) in whole ticks: exact four days into a server's run (20,736,000 ticks) and across the counter's wrap
    for (u32 base = 20736000u; base; base = base == 20736000u ? 0xffffff00u : 0)
      test_check_true(!ff_town_ground_expired(base + 10800u, base) && ff_town_ground_expired(base + 10801u, base));
    test_check_true(ft_ground(s->sw, first)->drop_tick == net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0));
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    for (u32 k = 0; k < 2; ++k) {
      const FfGround *d = ft_ground(s->sw, first), *seen = ft_ground(s->c[k].w, first);
      test_check_true(seen && seen->amount == d->amount);
      test_check_true(seen && (k ? seen->owner != 0 : seen->owner == ft_own(s, 0)));
      test_check_true(seen->pos.x == d->pos.x && seen->pos.z == d->pos.z && seen->drop_tick == d->drop_tick);
    }
    penya = FT_SERVER(s, 1, FfPurse)->penya;
  }
  lane_sync();
  ft_ask(s, 1, FF_REQ_PICKUP, first, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 1, FfFeed)) == FF_TID_PRIORITY);
    test_check_true(FT_SERVER(s, 1, FfPurse)->penya == penya && FT_CLIENT(s, 1, FfPurse)->penya == penya);
    test_check_true(ft_ground_count(s->sw) == 2 && ft_ground_count(s->c[1].w) == 2);
  }
  lane_sync();
  ft_run(s, FT_LOOT_TICKS);
  ft_ask(s, 1, FF_REQ_PICKUP, first, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 1, FfPurse)->penya == penya + 7 && FT_CLIENT(s, 1, FfPurse)->penya == penya + 7);
    test_check_true(!ft_ground(s->sw, first) && !ft_ground(s->c[0].w, first));
  }
  lane_sync();
  ft_pickup_at(s, 0, second, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 8 && FT_CLIENT(s, 0, FfPurse)->penya == 8);
    third = ft_drop(s, (FfGround){.amount = 9, .owner = ft_avatar(s, 0), .pos = FT_SERVER(s, 0, FfBody)->pos});
  }
  lane_sync();
  ft_pickup_at(s, 0, third, -1);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 8 && ft_ground_count(s->sw) == 0 && ft_ground_count(s->c[0].w) == 0);
    fourth = ft_drop(s, (FfGround){.amount = 5, .owner = ft_avatar(s, 1), .pos = FT_SERVER(s, 0, FfBody)->pos});
  }
  lane_sync();
  ft_leave(s, 1);
  ft_ask(s, 0, FF_REQ_PICKUP, fourth, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 13);
    gem = ff_item_id("II_GEN_GEM_GEM_TWINKLESTONE");
    fifth = ft_drop(s, (FfGround){.item = gem, .amount = 1, .owner = ft_avatar(s, 0), .pos = FT_SERVER(s, 0, FfBody)->pos});
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_PICKUP, fifth, 0, 0, 0);
  if (is_main_thread()) {
    // an item on the ground goes into the bag (DoLoot, MoverActEvent.cpp:2262)
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), gem) == 1 && ft_bag_count(FT_CLIENT(s, 0, FfPurse), gem) == 1);
    test_check_true(!ft_ground(s->sw, fifth) && FT_SERVER(s, 0, FfPurse)->penya == 13);
    // v15 keeps any number on the ground: past the 64 this port once held, each new drop still lies there
    u32 before = ft_ground_count(s->sw);
    for (u32 i = 0; i < 65; ++i) test_check_true(ft_drop(s, (FfGround){.amount = 1, .pos = FT_SERVER(s, 0, FfBody)->pos}) != 0);
    test_check_true(ft_ground_count(s->sw) == before + 65);
    ft_destroy(s);
  }
  lane_sync();
}

// AddExperienceSolo on one enemy's share (Mover.cpp:6150, 6198-6222): hit over the whole recorded damage, 70% at one or
// two levels above the mob, 40% at three or four, 10% at five or more, never past the level's nLimitExp. The share is an
// EXPFLOAT, a double (data.h:367), times the float 0.7f, so 100 of it is 69.99999881 and truncates to 69
// the test's own AddExperienceKillMember per-person float (Mover.cpp:6136) through AddExperienceSolo's EXPFLOAT
// scaling and nLimitExp cap (:6198-6222)
hz_internal i64 ft_exp_share(i32 xp, i32 hit, i32 total, i32 level, i32 mob_level, i64 cap) {
  if (hit <= 0 || total <= 0) return 0;
  f32 person = (f32)((f64)xp * (f64)((f32)hit / (f32)total));
  i32 gap = level - mob_level;
  f64 e = (f64)person;
  if (gap == 1 || gap == 2) e *= (f64)0.7f;
  else if (gap == 3 || gap == 4) e *= (f64)0.4f;
  else if (gap >= 5) e *= (f64)0.1f;
  if (e > (f64)cap) e = (f64)cap;
  return (i64)e;
}

void test_ff_town_exp_share(void) {
  if (is_main_thread()) {
    test_check_true(ft_exp_share(300, 1, 3, 1, 1, 1000) == 100);
    test_check_true(ft_exp_share(300, 1, 3, 1, 4, 1000) == 100);
    test_check_true(ft_exp_share(300, 1, 3, 11, 10, 1000) == 69 && ft_exp_share(300, 1, 3, 12, 10, 1000) == 69);
    test_check_true(ft_exp_share(300, 1, 3, 13, 10, 1000) == 40 && ft_exp_share(300, 1, 3, 14, 10, 1000) == 40);
    test_check_true(ft_exp_share(300, 1, 3, 15, 10, 1000) == 10 && ft_exp_share(300, 1, 3, 19, 10, 1000) == 10);
    test_check_true(ft_exp_share(300, 3, 3, 1, 1, 50) == 50);
    test_check_true(ft_exp_share(300, 0, 3, 1, 1, 1000) == 0 && ft_exp_share(300, 1, 0, 1, 1, 1000) == 0);
  }
  lane_sync();
}

// AddExperienceKillMember (Mover.cpp:6094-6164): an enemy 64 m or more from the mob gets no EXP, yet its damage stays
// in the whole the others' shares divide by; DropItemByDied (:7238-7254) has no range check, so the drop is still its
void test_ff_town_share_range(void) {
  local_shared FtSim *s;
  local_shared i32 mob;
  local_shared u32 serial;
  local_shared v3 at;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5101u, 0x5101ull);
    ft_client_open(s, 1, 5102u, 0x5102ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_walk(s, 1, v3_add(at, (v3){-1.0f, 0.0f, 0.0f}));
  // the first hit that lands makes the near avatar its target, so it stays put while the other walks off; a miss would
  // leave the other's hits to make it the target, and the mob would follow it out of the near one's reach
  for (u32 swing = 0; swing < 40; ++swing) {
    local_shared b32 landed;
    if (is_main_thread()) {
      const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMobEnemies);
      landed = false;
      for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j) landed |= e->enemy[j] == ft_avatar(s, 0) && e->hit[j] > 0;
    }
    lane_sync();
    if (landed) break;
    ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  for (u32 swing = 0; swing < 200; ++swing) {
    local_shared b32 more;
    if (is_main_thread()) more = ft_mob_get(s->sw, (u32)mob)->hp * 4 > ft_mob_get(s->sw, (u32)mob)->max_hp;
    lane_sync();
    if (!more) break;
    ft_ask(s, 1, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  ft_walk(s, 1, v3_add(at, (v3){-FF_TOWN_SHARE_RANGE - 2.0f, 0.0f, 0.0f}));
  ft_kill(s, 0, mob, serial);
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_CORPSE);
    test_check_true(v3_distancesq(FT_SERVER(s, 1, FfBody)->pos, at) >= FF_TOWN_SHARE_RANGE * FF_TOWN_SHARE_RANGE);
    const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMobEnemies);
    i32 hit[2] = {0};
    for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j)
      for (u32 k = 0; k < 2; ++k)
        if (e->hit[j] > 0 && e->enemy[j] == ft_avatar(s, k)) hit[k] = e->hit[j];
    test_check_true(hit[0] > 0 && hit[1] > hit[0] && hit[0] + hit[1] == e->total);
    const FfMobSpec *m = &ff_mob_specs[0];
    test_check_true(ft_exp_share(m->xp, hit[1], e->total, 1, m->level, 1000) == 1);
    test_check_true(FT_SERVER(s, 1, FfProgress)->xp == 0);
    test_check_true(FT_SERVER(s, 0, FfProgress)->xp == ft_exp_share(m->xp, hit[0], e->total, 1, m->level, 1000));
    test_check_true(ft_ground_owned(s->sw, ft_avatar(s, 1)) && !ft_ground_owned(s->sw, ft_avatar(s, 0)));
    ft_destroy(s);
  }
  lane_sync();
}

// who a death rewards beyond EXP. GetMaxEnemyHitID (Mover.cpp:4994-5005) keeps a strictly larger share over a map by
// OBJID, so of two equal shares the lower id (here the lower avatar entity) owns the drop; the owner's quests roll the quest items, into its bag
// (QuestItemGenerator, :7408-7525); the kill counter goes to the final hitter alone (DoDie, :5283-5330). With the top
// hitter gone the killer owns the drop (DropItemByDied, :7238-7254), and a quest item its full bag cannot take lies at
// its feet for it alone (m_idHolder, :7495-7507), refused to anyone else however long it lies (IsLoot,
// MoverActEvent.cpp:2200)
void test_ff_town_kill_rewards(void) {
  local_shared FtSim *s;
  local_shared i32 mob;
  local_shared u32 serial, counted, item, held;
  local_shared v3 at;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5201u, 0x5201ull);
    ft_client_open(s, 1, 5202u, 0x5202ull);
    ft_client_open(s, 2, 5203u, 0x5203ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(ft_avatar(s, 0) < ft_avatar(s, 1));
    // QUEST 54 drops item 2950 from the Small Aibatt (mover 20) at every roll while it is begun
    item = 0;
    for (u32 i = 0; i < FF_QUEST_DROP_COUNT; ++i)
      if (ff_quest_drops[i].quest == 54 && ff_quest_drops[i].mover == ff_mob_specs[0].id && ff_quest_drops[i].state == FF_QS_BEGIN &&
          ff_quest_drops[i].probability >= 3000000000u)
        item = ff_quest_drops[i].item;
    test_check_true(item != 0);
    counted = 0;
    for (u32 i = 0; i < FF_QUEST_PROP_COUNT && !counted; ++i) {
      const FfQuestProp *p = &ff_quest_props[i];
      if (p->id != 54 && p->party != 2 && (p->kill_npc[0] == ff_mob_specs[0].id || p->kill_npc[1] == ff_mob_specs[0].id)) counted = p->id;
    }
    test_check_true(counted != 0);
    for (u32 k = 0; k < 3; ++k) ft_give_quest(s, k, 54, FF_QS_BEGIN), ft_give_quest(s, k, counted, FF_QS_BEGIN);
    mob = ft_mob_resting(s, 0, ff_play_start);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
  }
  lane_sync();
  for (u32 k = 0; k < 3; ++k) ft_walk(s, k, v3_add(at, (v3){0.5f * (f32)k - 0.5f, 0.0f, 1.0f}));
  if (is_main_thread()) {
    // setup: the second player, then the first, dealt 1000 each
    ft_ledger(s, mob, ft_avatar(s, 1), 1000, ft_avatar(s, 0), 1000);
  }
  lane_sync();
  ft_kill(s, 2, mob, serial);
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_CORPSE);
    test_check_true(ft_ground_owned(s->sw, ft_avatar(s, 0)) && !ft_ground_owned(s->sw, ft_avatar(s, 1)) &&
                    !ft_ground_owned(s->sw, ft_avatar(s, 2)));
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), item) == 1 && ft_bag_count(FT_CLIENT(s, 0, FfPurse), item) == 1);
    test_check_true(ft_bag_count(FT_SERVER(s, 1, FfPurse), item) == 0 && ft_bag_count(FT_SERVER(s, 2, FfPurse), item) == 0);
    test_check_true(ft_kills(ft_log(s, 2), counted) == 1 && ft_kills(ft_log(s, 0), counted) == 0 && ft_kills(ft_log(s, 1), counted) == 0);
  }
  lane_sync();
  ft_run(s, 60 * 20);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, at);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
    // setup: the first player's bag full, with no stack the quest item could join
    FfPurse *p = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    for (u32 i = 0; i < FF_TOWN_BAG; ++i)
      if (!p->item[i] || p->item[i] == item) p->item[i] = ff_item_id("II_ARM_M_VAG_BOOTS01"), p->count[i] = 1;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_walk(s, 2, v3_add(at, (v3){-1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) {
    // setup: the second player dealt 1000 and the first 20; then the second leaves, and RemoveAllEnemies takes its share
    // (User.cpp:4072), so the first owns the drop
    ft_ledger(s, mob, ft_avatar(s, 1), 1000, ft_avatar(s, 0), 20);
  }
  lane_sync();
  ft_leave(s, 1);
  ft_kill(s, 0, mob, serial);
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_CORPSE);
    const FfGround *penya = NULL, *quest = NULL;
    ecs_query_foreach(ecs_query(s->sw, EcsIn(FfGround)), it) {
      const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
      for (i32 i = 0; i < it.count; i++) {
        if (g[i].serial && !g[i].item && g[i].owner == ft_avatar(s, 0) && m_absf(g[i].pos.x - at.x) <= 1.0f) penya = &g[i];
        // the Twinklestone is also an ordinary Small Aibatt drop, so the held one is the quest item
        if (g[i].serial && g[i].item == item && g[i].holder) quest = &g[i];
      }
    }
    test_check_true(penya != NULL && quest != NULL);
    test_check_true(quest->holder == ecs_component_get(s->sw, ft_avatar(s, 0), FfAvatar)->slot + 1 && quest->amount == 1);
    test_check_true(v3_distancesq(quest->pos, FT_SERVER(s, 0, FfBody)->pos) < 0.01f && !quest->owner);
    test_check_true(ft_kills(ft_log(s, 0), counted) == 1 && ft_kills(ft_log(s, 2), counted) == 1);
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), item) == 0);
    held = quest->serial;
  }
  lane_sync();
  ft_walk(s, 2, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_run(s, FT_LOOT_TICKS + 30u);
  ft_ask(s, 2, FF_REQ_PICKUP, held, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 2, FfFeed)) == FF_TID_PRIORITY && ft_ground(s->sw, held) != NULL);
    test_check_true(ft_bag_count(FT_SERVER(s, 2, FfPurse), item) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// CMover::DropItem's one loop (Mover.cpp:7718-7934): the level gate xRandom(100) < 100/80/60/30/10 at a level gap of
// at most 1/2/4/7/more, Penya min + xRandom(max - min) at 100/100/80/65/50%, each DropItem row at xRandom(3e9) <
// dwProbability with xRandom(dwNumber) + 1 of it, and the rows stop at Maxitem counted drops; dwNumber -1 drops one
// and is not counted
void test_ff_town_loot(void) {
  if (is_main_thread()) {
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownDropRoll *out = ALLOC_ARRAY(&ta.allocator, FfTownDropRoll, 8);
    FfMobDropSpec *rows = ALLOC_ARRAY(&ta.allocator, FfMobDropSpec, 5);
    rows[0] = (FfMobDropSpec){.item = 11, .probability = 3000000000u, .spec = 7, .count = 3, .counted = 1};
    rows[1] = (FfMobDropSpec){.item = 12, .probability = 3000000000u, .spec = 7, .count = 1, .counted = 0};
    rows[2] = (FfMobDropSpec){.item = 13, .probability = 3000000000u, .spec = 7, .count = 1, .counted = 1};
    rows[3] = (FfMobDropSpec){.item = 14, .probability = 3000000000u, .spec = 7, .count = 1, .counted = 1};
    rows[4] = (FfMobDropSpec){.item = 15, .probability = 3000000000u, .spec = 8, .count = 1, .counted = 1};
    FfMobSpec m = ff_mob_specs[0];
    m.max_item = 2;
    u64 rng = 1;
    u32 n = ff_town_loot(&rng, 0, &m, rows, 5, NULL, 0, 7, out);
    test_check_true(n == 4 && !out[0].item && out[0].amount >= 6 && out[0].amount <= 8);
    test_check_true(out[1].item == 11 && out[1].amount >= 1 && out[1].amount <= 3 && out[2].item == 12 && out[3].item == 13);
    // the Small Aibatt's own rows: Penya 6-9 every time a gate passes, a Twinklestone on 13.97% of the words
    test_check_true(ff_mob_specs[0].gold_min == 6 && ff_mob_specs[0].gold_max == 9 && ff_mob_specs[0].max_item == 2);
    for (i32 g = 0; g < 5; ++g) {
      i32 gap = g == 0 ? 0 : g == 1 ? 2 : g == 2 ? 3 : g == 3 ? 5 : 8;
      i32 gate = g == 0 ? 100 : g == 1 ? 80 : g == 2 ? 60 : g == 3 ? 30 : 10;
      i32 lo = g <= 1 ? 6 : g == 2 ? 4 : 3, hi = g <= 1 ? 8 : g == 2 ? 6 : g == 3 ? 5 : 4;
      i32 passed = 0, gems = 0;
      b32 bounded = true;
      for (i32 i = 0; i < 20000; ++i) {
        u32 k = ff_town_loot(&rng, gap, &ff_mob_specs[0], ff_mobdrop_specs, FF_MOBDROP_SPEC_COUNT, ff_mobkind_specs,
                             FF_MOBKIND_SPEC_COUNT, 0, out);
        passed += k > 0;
        for (u32 j = 0; j < k; ++j) {
          if (!out[j].item) bounded = bounded && j == 0 && out[j].amount >= lo && out[j].amount <= hi;
          gems += out[j].item == ff_item_id("II_GEN_GEM_GEM_TWINKLESTONE");
        }
      }
      test_check_true(bounded);
      test_check_true(passed >= 200 * gate - 400 && passed <= 200 * gate + 400);
      test_check_true(gems >= passed * 1397 / 10000 - 300 && gems <= passed * 1397 / 10000 + 300);
    }
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
}

// the server's mover on open flat ground by the start, measured over the steps of whole ticks once the input is under
// way: W runs 6.256 m/s and S backs 1.251 m/s, a step every 16 ms; A turns about 250 degrees a second (oracle
// v15-vectors README section 5), and a jump rises 3.9 m
void test_ff_town_motion(void) {
  local_shared FtSim *s;
  local_shared v3 from, ahead;
  local_shared f32 angle;
  local_shared NetTick first;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 6001u, 0x6001ull);
    ahead = (v3){0};
    for (i32 d = 0; d < 16 && !ahead.x; ++d) {
      v3 to = {ff_play_start.x + 20.0f * m_cosf((f32)d * M_PI / 8.0f), 0, ff_play_start.z + 20.0f * m_sinf((f32)d * M_PI / 8.0f)};
      f32 y0, y1;
      if (ft_clear(ff_play_start, to, true) && ft_stand(ff_play_start, &y0) && ft_stand(to, &y1) && m_absf(y1 - y0) < 0.05f) ahead = to;
    }
    test_check_true(ahead.x != 0);
  }
  lane_sync();
  ft_run(s, 60);
  // a click a metre on turns it that way
  ft_walk(s, 0, v3_add(ff_play_start, v3_scale(v3_sub(ahead, ff_play_start), 0.05f)));
  for (u32 k = 0; k < 3; ++k) {
    if (is_main_thread()) s->c[0].going = false, s->c[0].keys = k == 0 ? FF_KEY_AHEAD : k == 1 ? FF_KEY_BACK : FF_KEY_LEFT;
    lane_sync();
    ft_run(s, 30);
    if (is_main_thread()) {
      from = FT_SERVER(s, 0, FfBody)->pos, angle = FT_SERVER(s, 0, FfStride)->angle;
      first = ecs_resource_get(s->sw, NetSimTime)->first_tick;
    }
    lane_sync();
    ft_run(s, k == 2 ? 30u : 90u);
    if (is_main_thread()) {
      NetTick last = ecs_resource_get(s->sw, NetSimTime)->first_tick;
      f32 seconds = (f32)((u64)last * 25 / 24 - (u64)first * 25 / 24) * FF_STEP_SECONDS;
      v3 to = FT_SERVER(s, 0, FfBody)->pos;
      f32 speed = m_sqrtf((to.x - from.x) * (to.x - from.x) + (to.z - from.z) * (to.z - from.z)) / seconds;
      f32 turned = FT_SERVER(s, 0, FfStride)->angle - angle;
      while (turned < 0) turned += 360.0f;
      while (turned >= 360.0f) turned -= 360.0f;
      log_info("Flaris motion %: % m/s, % degrees/s", fmt_u32(k), fmt_f32(speed), fmt_f32(turned / seconds));
      if (k == 0) test_check_true(m_absf(speed - 6.256f) < 0.05f);
      if (k == 1) test_check_true(m_absf(speed - 1.251f) < 0.02f);
      if (k == 2) test_check_true(speed < 0.01f && m_absf(turned / seconds - 250.0f) < 5.0f);
      s->c[0].keys = 0;
    }
    lane_sync();
    ft_run(s, 30);
  }
  // Space once: the apex 3.9 m up, landing on step 80 (1.28 s, test_player_motion.py; the oracle's 63 ms tap saw
  // 1.14 to 1.20 s), timed by the server's steps from the first tick off the ground to the first back on it
  local_shared f32 ground, apex;
  local_shared NetTick off, on;
  if (is_main_thread()) ground = apex = FT_SERVER(s, 0, FfBody)->pos.y, off = on = 0, s->c[0].keys = FF_KEY_JUMP;
  lane_sync();
  for (u32 t = 0; t < 600 && !on; ++t) {
    ft_run(s, 1);
    if (is_main_thread()) {
      s->c[0].keys = 0;
      f32 y = FT_SERVER(s, 0, FfBody)->pos.y;
      NetTick tick = ecs_resource_get(s->sw, NetSimTime)->first_tick;
      apex = m_maxf(apex, y);
      if (!off && y > ground) off = tick;
      if (off && y <= ground) on = tick;
    }
    lane_sync();
  }
  if (is_main_thread()) {
    f32 air = (f32)((u64)on * 25 / 24 - (u64)off * 25 / 24) * FF_STEP_SECONDS;
    log_info("Flaris motion jump: apex % m, % s in the air", fmt_f32(apex - ground), fmt_f32(air));
    test_check_true(m_absf(apex - ground - 3.9f) < 0.01f && air >= 1.14f && air <= 1.30f);
  }
  lane_sync();
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// the skill request (OnUseSkill): the server drops Clean Hit unlearned without a word and refuses it without the FP,
// changing nothing; it
// accepts it learned with the FP, spends them and starts the skill's swing on its tick, refuses another request while
// it plays, and lands the hit at the clip's marker
void test_ff_town_skill(void) {
  local_shared FtSim *s;
  local_shared i32 mob;
  local_shared u32 serial;
  local_shared v3 at;
  local_shared i32 fp;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 7001u, 0x7001ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    test_check_true(mob >= 0);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 1, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == 0);
    test_check_true(FT_SERVER(s, 0, FfStride)->swings == 0 && ft_mob_get(s->sw, (u32)mob)->hp == ft_mob_get(s->sw, (u32)mob)->max_hp);
    // setup: level 5 with the points for Clean Hit 3, then no FP
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 5;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill_points = 20;
  }
  lane_sync();
  ft_ask_skills(s, 0, 3, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfProgress)->skill[0] == 3);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 0;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 1, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_REQFP && FT_SERVER(s, 0, FfStride)->swings == 0);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 20;
  }
  lane_sync();
  ft_run(s, 2);
  if (is_main_thread()) {
    fp = FT_SERVER(s, 0, FfProgress)->fp;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 1, 0);
  }
  lane_sync();
  // the skill's swing is under way on the server and in the owner's prediction once the answer is back
  for (u32 waited = 0; waited < 60; ++waited) {
    local_shared b32 started;
    if (is_main_thread()) started = FT_SERVER(s, 0, FfStride)->swings == 1;
    lane_sync();
    if (started) break;
    ft_run(s, 1);
  }
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 0, FfStride);
    FfSkillSpec k = ff_combat_skill_at(&ff_skill_specs[0], 3);
    test_check_true((t->flags & FF_STRIDE_SWING) && (t->flags & FF_STRIDE_SWING_SKILL) && t->skill == 1 && t->rank == 3);
    test_check_true(FT_SERVER(s, 0, FfProgress)->fp == fp - MAX(0, k.fp));
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  lane_sync();
  ft_run(s, 20);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_TOOFAST);
    test_check_true(FT_CLIENT(s, 0, FfStride) && (FT_CLIENT(s, 0, FfStride)->flags & FF_STRIDE_SWING_SKILL));
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    const FfMob *m = ft_mob_get(s->sw, (u32)mob);
    test_check_true(FT_SERVER(s, 0, FfStride)->contacts >= 1 && !(FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING));
    test_check_true(m->hits >= 1 && (m->hp < m->max_hp || m->state != FF_TOWN_MOB_ALIVE));
    ft_destroy(s);
  }
  lane_sync();
}

static u32 ft_lethal_cell(void *context, f32 x, f32 z) {
  UNUSED(context), UNUSED(x), UNUSED(z);
  return FF_ATTR_DIE;
}

void test_ff_town_counted_actions(void) {
  local_shared FtSim *s;
  local_shared i32 npc, boots;
  local_shared u32 first, bad, last, seen;
  if (is_main_thread()) {
    FfInput in = {.keys = UINT32_MAX, .op = UINT32_MAX, .seq = 1, .action.count = 7};
    test_check_true(FfInput_net_desc.validate(&in));
    test_check_true(in.keys == 1024 && in.op == FF_REQ_COUNT && in.action.count == 1 && !ff_town_valid_payload(&in));
    test_check_true(ff_town_requested(&in, UINT32_MAX) && !ff_town_requested(&in, 1));
    in.action.count = 0;
    test_check_true(!ff_town_requested(&in, 0));
    in = (FfInput){.op = FF_REQ_GUEST, .a = UINT32_MAX, .b = UINT32_MAX};
    test_check_true(!FfInput_net_desc.validate(&in) && ff_town_valid_payload(&in));
    in.c = 1;
    test_check_true(!ff_town_valid_payload(&in));
    s = ft_create(NULL);
    ft_client_open(s, 0, 7104u, UINT64_MAX);
    npc = ft_npc("MaFl_Luda"), boots = ft_stock("MaFl_Luda", "II_ARM_M_VAG_BOOTS01");
    seen = 0;
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(npc));
  if (is_main_thread()) {
    FfTownAsks *q = &s->c[0].asks;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->penya = 1000;
    s->drop_inputs = s->drop_snapshots = true;
    first = ff_town_ask(q, FF_REQ_BUY, (u32)npc, (u32)boots, 0, 1);
    bad = ff_town_ask(q, FF_REQ_BUY, (u32)npc, (u32)boots, 1, 1);
    last = ff_town_ask(q, FF_REQ_BUY, (u32)npc, (u32)boots, 0, 1);
    test_check_true(bad == ff_town_next_seq(first) && last == ff_town_next_seq(bad));
  }
  lane_sync();
  ft_run(s, 12);
  if (is_main_thread()) {
    test_check_true(s->c[0].asks.seq == first && FT_SERVER(s, 0, FfFeed)->ack != first);
    s->drop_inputs = false;
  }
  lane_sync();
  ft_run(s, 26);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfFeed)->ack == first && FT_SERVER(s, 0, FfPurse)->penya == 996);
    test_check_true(s->c[0].asks.seq == first && s->c[0].asks.count == 3 && s->c[0].view.said.feed.ack != first);
    s->drop_snapshots = false;
  }
  lane_sync();
  for (u32 tick = 0; tick < 120 && seen != 7; ++tick) {
    ft_run(s, 2);
    if (is_main_thread()) {
      const FfFeed *answer = &s->c[0].view.said.feed;
      if (answer->ack == first) { test_check_true(!answer->refused && !(seen & 6)); seen |= 1; }
      if (answer->ack == bad) { test_check_true(answer->refused == FF_TID_INVALID && (seen & 1) && !(seen & 4)); seen |= 2; }
      if (answer->ack == last) { test_check_true(!answer->refused && seen == 3); seen |= 4; }
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(seen == 7 && s->c[0].asks.seq == last && !s->c[0].asks.count);
    const FfPurse *p = FT_SERVER(s, 0, FfPurse);
    test_check_true(p->penya == 992 && ft_bag_count(p, ff_item_id("II_ARM_M_VAG_BOOTS01")) == 2);
    ft_destroy(s);
  }
  lane_sync();
}

// the client's skill hit-stop from replayed snapshots: the server counts each swing's contacts from 0 at its start
// beside the avatar's running total, so when swing A's hit and release go unseen and B arrives at frame 0 the hit is
// A's and B's pose runs on; B's own hit holds 4 steps, alone or arriving with A's, even when B skipped a marker before
// the one it fired (ActionMoverState.cpp:656-658)
void test_ff_town_client_hit_stop(void) {
  if (is_main_thread()) {
    FfTownSeen view = {0};
    FfTownAsks asks = {0};
    FfInteraction i = {0};
    FfPlay p = {.remote = true, .target = -1, .cmd = -1, .cmd_target = -1, .next_action = -1, .request_slot = -1};
    // a melee skill's clip with two markers or more (Brandish's three), so a swing can skip one and fire the next
    u32 clip = 0;
    for (u32 k = 0; k < FF_SKILL_SPEC_COUNT && !clip; ++k)
      for (u32 c = 0; c < ARRAY_SIZE(ff_motion_defs) && !clip; ++c)
        if (ff_skill_specs[k].motion && ff_motion_defs[c].token &&
            cstr_equal(ff_motion_defs[c].token, (CString)ff_skill_specs[k].motion) && ff_motion_defs[c].mark_count > 1 &&
            ff_motion_defs[c].marks[1].key > ff_motion_defs[c].marks[0].key)
          clip = c + 1;
    test_check_true(clip);
    const FfMotionDef *def = &ff_motion_defs[clip - 1];
    i32 key = def->marks[1].key;
    FfStride *t = &view.said.stride;
    *t = (FfStride){.contacts = 7, .hits = 3};
    ff_town_swing_begin(t, (v3){0}, (v3){0, 0, 1}, def, 1, true);
    test_check_true(t->swings == 1 && !t->hits && t->fired == -1);
    ff_town_contact(t);
    test_check_true(t->contacts == 8 && t->hits == 1);
    *t = (FfStride){.flags = FF_STRIDE_SWING | FF_STRIDE_SWING_SKILL, .clip = clip, .skill = 1, .swings = 1,
                    .step = .5f, .fired = -1};
    ff_town_client_combat(&view, &asks, &p, &i);
    test_check_true(p.swing.skill && !p.swing_hold && view.swings_seen == 1);
    t->swings = 2, t->contacts = 1, t->hits = 0;
    ff_town_client_combat(&view, &asks, &p, &i);
    test_check_true(!p.swing_hold && !p.shown_frame && view.contacts_seen == 1);
    t->contacts = 2, t->hits = 1, t->fired = key, t->frame = (f32)key;
    ff_town_client_combat(&view, &asks, &p, &i);
    test_check_true(p.swing_hold == 4 && !p.shown_frame);
    // swing 3 skipped its first marker and fired its second, arriving with swing 2's unseen later hit
    t->swings = 3, t->contacts = 4, t->hits = 1, t->fired = key, t->frame = (f32)key + .5f;
    ff_town_client_combat(&view, &asks, &p, &i);
    test_check_true(p.swing_hold == 4 && p.shown_frame == (f32)key + .5f);
    t->swings = 4, t->contacts = 6, t->hits = 0, t->fired = -1, t->frame = 0;
    ff_town_client_combat(&view, &asks, &p, &i);
    test_check_true(!p.swing_hold && view.contacts_seen == 6);
  }
  lane_sync();
}

void test_ff_town_client_combat(void) {
  local_shared FtSim *s;
  local_shared i32 mob;
  local_shared v3 at;
  local_shared u32 serial, earlier, request, denied;
  local_shared b32 saw_earlier, saw_accept, saw_deny;
  local_shared FfPlay p;
  local_shared FfInteraction i;
  local_shared FfTownSeen view;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 7103u, 0x7103ull);
    view = (FfTownSeen){0};
    i = (FfInteraction){0};
    saw_earlier = saw_accept = saw_deny = false;
    denied = 0;
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    const FfMob *m = ft_mob_get(s->sw, (u32)mob);
    serial = m->serial, at = m->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1,0,0}));
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 5;
    g->skill[0] = 3;
    g->fp = ff_combat_skill_at(&ff_skill_specs[0], 3).fp;
    ecs_component_get_mut(s->sw, e, FfAvatar)->recovery_at = 1000000;
    FfPlayMob target = {.spec = &ff_mob_specs[0], .hp = 1, .serial = serial, .pos = at, .model.count = 1};
    p = (FfPlay){.remote = true, .hp = 57, .target = 0, .mobs = &target, .count = 1, .cmd = 0, .cmd_target = 0,
                 .cmd_serial = serial, .next_action = -1, .request_slot = -1};
    test_check_true(ff_play_arrive(&p, at) == FF_ARRIVE_STOP && p.request_slot == 0 && !p.swing.active && !p.motion_seq);
    p.count = 0, p.mobs = NULL, p.target = -1;
    earlier = ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial + 1, 0, 0);
    p.request_slot = 1, p.request_target = mob, p.request_serial = serial;
    test_check_true(ff_town_read_avatar(s->c[0].cl, FT_CLIENT(s, 0, NetGhost)->id, &view));
    ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
    request = view.attack_request;
    test_check_true(request == ff_town_next_seq(earlier) && !p.motion_seq);
  }
  lane_sync();
  for (u32 tick = 0; tick < 360; ++tick) {
    ft_run(s, 1);
    if (is_main_thread()) {
      test_check_true(ff_town_read_avatar(s->c[0].cl, FT_CLIENT(s, 0, NetGhost)->id, &view));
      if (view.said.feed.ack == request && !saw_accept) p.swing.active = true;
      for (i32 render = 0; render < 3; ++render) {
        ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
        FfMotion m = ff_motion_start(at, 0);
        ff_play_step(&p, &i, &m, (FfMotionInput){0}, false, ff_player_spec.speed, &ff_motion_world, NULL, NULL);
        test_check_true(p.swing.frame == view.said.stride.frame && p.motion_seq == view.said.stride.swings);
      }
      if (view.said.feed.ack == earlier) {
        saw_earlier = true;
        test_check_true(view.attack_request == request && p.request_slot == 1 && !p.motion_seq);
      }
      if (view.said.feed.ack == request && !saw_accept) {
        saw_accept = true;
        test_check_true(view.said.feed.accepted_attack == request && !view.attack_request && p.request_slot < 0);
        test_check_true(p.target < 0 && !p.fp && !view.said.progress.fp && p.swing.active && p.swing.skill && p.motion_seq == 1);
        test_check_true(cstr_equal(p.player_motion, (CString)ff_skill_specs[0].motion) && i.mode == FF_INTERACT_IDLE);
        p.request_slot = 1, p.request_target = mob, p.request_serial = serial + 1;
        ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
        denied = view.attack_request;
        test_check_true(denied == ff_town_next_seq(request));
      }
      if (denied && view.said.feed.ack == denied) {
        saw_deny = true;
        test_check_true(view.said.feed.accepted_attack == request && !view.attack_request && p.request_slot < 0 && p.motion_seq == 1);
      }
    }
    lane_sync();
    if (saw_deny && !p.swing.active) break;
  }
  if (is_main_thread()) {
    test_check_true(saw_earlier);
    test_check_true(saw_accept);
    test_check_true(saw_deny);
    test_check_true(!p.swing.active && !p.player_motion);
    test_check_true(!s->c[0].asks.count && denied == FT_SERVER(s, 0, FfFeed)->ack);
    FfMotionWorld cells = ff_motion_world;
    cells.attribute = ft_lethal_cell;
    FfMotion m = ff_motion_start(at, 0);
    m.move = FF_MOVE_FORWARD;
    FfMotion crossing = m;
    ff_motion_process(&crossing, ff_player_spec.speed, &cells);
    test_check_true(crossing.died);
    p.target = mob, p.request_slot = 1;
    test_check_true(!ff_play_step(&p, &i, &m, (FfMotionInput){.ahead = 1}, false, ff_player_spec.speed, &cells, NULL, NULL));
    test_check_true(p.hp == 57 && p.target == mob && p.request_slot == 1 && !p.player_motion && p.motion_seq == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// two players who are not grouped and a finishing blow bigger than the HP left: the enemies' record takes the HP each
// hit removed (AttackArbiter.cpp:687-698 before OnAttacked :212-224 and AddEnemy MoverAttack.cpp:1689), so the
// first player, who took more of it, owns the drop though the second rolled more; EXP by that share, the kill counter
// to the finisher
void test_ff_town_overkill(void) {
  local_shared FtSim *s;
  local_shared i32 mob;
  local_shared u32 serial, counted;
  local_shared v3 at;
  local_shared i32 left;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5301u, 0x5301ull);
    ft_client_open(s, 1, 5302u, 0x5302ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    test_check_true(mob >= 0);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
    counted = 0;
    for (u32 i = 0; i < FF_QUEST_PROP_COUNT && !counted; ++i) {
      const FfQuestProp *p = &ff_quest_props[i];
      if (p->id != 54 && p->party != 2 && (p->kill_npc[0] == ff_mob_specs[0].id || p->kill_npc[1] == ff_mob_specs[0].id)) counted = p->id;
    }
    test_check_true(counted != 0);
    for (u32 k = 0; k < 2; ++k) ft_give_quest(s, k, counted, FF_QS_BEGIN);
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_walk(s, 1, v3_add(at, (v3){-1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) {
    // setup: 27 HP left with no enemies yet; the second player at level 3 with a Long Sword (32-37 a hit here)
    EcsEntity e = ecs_resource_get(s->sw, FfTownMobs)->entity[mob];
    ecs_component_get_mut(s->sw, e, FfMob)->hp = 27;
    *ecs_component_get_mut(s->sw, e, FfMobEnemies) = (FfMobEnemies){.serial = serial};
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfCharacter)->level = 3;
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfGear)->item[FF_PARTS_RWEAPON] = ff_item_id("II_WEA_SWO_LONG");
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfGear)->count[FF_PARTS_RWEAPON] = 1;
    // a fixed stream, so the first player's swing is neither blocked nor critical
    ecs_resource_get_mut(s->sw, FfTownFight)->dice = 1;
  }
  lane_sync();
  for (u32 swing = 0; swing < 20; ++swing) {
    local_shared b32 hit;
    if (is_main_thread()) hit = ft_mob_get(s->sw, (u32)mob)->hp < 27;
    lane_sync();
    if (hit) break;
    ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  if (is_main_thread()) {
    left = ft_mob_get(s->sw, (u32)mob)->hp;
    // the first player's hit left less than it took, and less than the second player's smallest roll
    test_check_true(left > 0 && 27 - left > left && left < 32);
  }
  lane_sync();
  ft_kill(s, 1, mob, serial);
  if (is_main_thread()) {
    test_check_true(ft_mob_get(s->sw, (u32)mob)->state == FF_TOWN_MOB_CORPSE);
    const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMobEnemies);
    i32 hit[2] = {0};
    for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j)
      for (u32 k = 0; k < 2; ++k)
        if (e->hit[j] > 0 && e->enemy[j] == ft_avatar(s, k)) hit[k] = e->hit[j];
    test_check_true(e->total == 27 && hit[0] == 27 - left && hit[1] == left);
    // AddExperienceSolo's share, truncated: level 1 takes all of it, level 3 is two above the mob and takes 70%
    i64 xp0 = (i64)((f32)ff_mob_specs[0].xp * ((f32)hit[0] / 27.0f));
    i64 xp1 = (i64)((f32)ff_mob_specs[0].xp * ((f32)hit[1] / 27.0f) * .7f);
    test_check_true(FT_SERVER(s, 0, FfProgress)->xp == xp0 && FT_SERVER(s, 1, FfProgress)->xp == xp1);
    test_check_true(ft_ground_owned(s->sw, ft_avatar(s, 0)) != NULL && ft_ground_owned(s->sw, ft_avatar(s, 1)) == NULL);
    test_check_true(ft_kills(ft_log(s, 1), counted) == 1 && ft_kills(ft_log(s, 0), counted) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

void test_ff_town_swing_hand(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, wood, sword, sword_slot;
  local_shared v3 at;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 7063u, 7063u);
    s->latency_us = 1000, s->jitter_us = 1;
    wood = ff_item_id("II_WEA_SWO_WOODEN"), sword = ff_item_id("II_WEA_SWO_LONG");
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = (u32)ft_mob_resting(s, 0, ff_play_start);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
    serial = m->serial, at = m->pos, m->hp = m->max_hp = 1000;
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 3;
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    g->skill[0] = 1;
    FfPurse *p = ecs_component_get_mut(s->sw, e, FfPurse);
    test_check_true(ff_town_create_item(p, sword, 1));
    sword_slot = (u32)ft_bag_slot(p, sword);
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  ft_ask(s, 0, FF_REQ_USE, sword_slot, 0, 0, 0);
  for (u32 run = 0; run < 5; ++run) {
    b32 skill = run == 1 || run == 3, replace = run == 2 || run == 3, boots = run == 4;
    local_shared u32 attack, change;
    local_shared i32 hp, mp, fp;
    if (is_main_thread()) {
      test_check_true(FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == sword && ft_bag_free(FT_SERVER(s, 0, FfPurse)) > 0);
      ecs_resource_get_mut(s->sw, FfTownFight)->dice = 1;
      FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
      mp = g->mp, fp = g->fp = 20;
      hp = ft_mob_get(s->sw, mob)->hp;
      attack = ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, skill, 0);
      change = 0;
    }
    lane_sync();
    for (u32 i = 0; i < 120; ++i) {
      ft_run(s, 1);
      local_shared b32 answered;
      if (is_main_thread()) {
        const FfFeed *f = FT_SERVER(s, 0, FfFeed);
        if (!change && f->ack == attack) {
          test_check_true(!f->refused && (FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING));
          u32 arg = replace ? (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), wood) : boots ? FF_PARTS_FOOT : FF_PARTS_RWEAPON;
          change = ff_town_ask(&s->c[0].asks, replace ? FF_REQ_USE : FF_REQ_TAKE_OFF, arg, 0, 0, 0);
        }
        answered = change && f->ack == change;
        if (answered) {
          test_check_true(f->refused == (boots ? 0 : FF_TID_CANNOT_EQUIP));
          test_check_true((FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING) && ft_mob_get(s->sw, mob)->strike_seq == run);
        }
      }
      lane_sync();
      if (answered) break;
    }
    ft_run(s, 120);
    if (is_main_thread()) {
      const FfMob *m = ft_mob_get(s->sw, mob), *seen = ft_mob_get(s->c[0].w, mob);
      // With STR 15 and seed 1, v15's L3 Long Sword basic deals 35. Rank-one Clean Hit rolls 64 at [64,73]
      // (MoverAttack.cpp:1459-1538); EventFunc.lua's +1 and the Aibatt's 1 skill defense cancel.
      i32 damage = skill ? 64 : 35;
      test_check_true(change && FT_SERVER(s, 0, FfFeed)->ack == change && s->c[0].view.said.feed.ack == change);
      test_check_true(FT_SERVER(s, 0, FfFeed)->refused == (boots ? 0 : FF_TID_CANNOT_EQUIP));
      test_check_true(m->strike_seq == run + 1 && seen && seen->strike_seq == m->strike_seq);
      test_check_true(m->hp == hp - damage && m->strike_damage[run] == damage && m->strike_flags[run] == (skill ? FF_AF_MELEESKILL : FF_AF_GENERIC));
      test_check_true(FT_SERVER(s, 0, FfProgress)->mp == mp && FT_SERVER(s, 0, FfProgress)->fp == fp - (skill ? 5 : 0));
      test_check_true(FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == sword && s->c[0].view.said.gear.item[FF_PARTS_RWEAPON] == sword);
      test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), wood) == 1 && ft_bag_count(FT_SERVER(s, 0, FfPurse), sword) == 0);
      if (boots) test_check_true(!FT_SERVER(s, 0, FfGear)->item[FF_PARTS_FOOT] && !s->c[0].view.said.gear.item[FF_PARTS_FOOT]);
      test_check_true(!(FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING));
    }
    lane_sync();
  }
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_PARTS_RWEAPON, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!FT_SERVER(s, 0, FfFeed)->refused && !FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RWEAPON]);
    test_check_true(!s->c[0].view.said.gear.item[FF_PARTS_RWEAPON] && ft_bag_count(&s->c[0].view.said.purse, sword) == 1);
    ft_destroy(s);
  }
  lane_sync();
}

void test_ff_town_skill_obstruction(void) {
  const v3 actor = {6970.798f, 99.714f, -3040.713f};
  const v3 across = {6971.479f, 99.714f, -3040.294f};
  const v3 front = {6970.968f, 99.714f, -3040.608f};
  local_shared FtSim *s;
  local_shared u32 slot, serial;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 7061u, 7061u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    slot = (u32)ft_mob_resting(s, 0, ff_play_start);
    FfMob *mob = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMob);
    serial = mob->serial;
    mob->pos = across;
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfBody)->pos = actor;
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 5;
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    g->skill[0] = 1, g->fp = 20;
    ecs_component_get_mut(s->sw, e, FfAvatar)->recovery_at = 100;
    v3 raise = {0, .5f, 0};
    f32 f;
    test_check_true(ff_combat_reach(actor, across, ff_skill_specs[0].reach, ff_player_spec.radius, ff_mob_specs[mob->spec].radius));
    test_check_true(ff_collision_line(v3_add(actor, raise), v3_add(across, raise), FF_COLL_SERVER, &f));
    test_check_true(!ff_collision_line(v3_add(actor, raise), v3_add(front, raise), FF_COLL_SERVER, &f));
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, slot, serial, 1, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(FT_SERVER(s, 0, FfStride)->swings == 0 && FT_SERVER(s, 0, FfProgress)->fp == 20);
    test_check_true(ft_mob_get(s->sw, slot)->strike_seq == 0);
    ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMob)->pos = front;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, slot, serial, 1, 0);
  if (is_main_thread()) {
    FfSkillSpec learned = ff_combat_skill_at(&ff_skill_specs[0], 1);
    test_check_true(FT_SERVER(s, 0, FfStride)->swings == 1 && FT_SERVER(s, 0, FfProgress)->fp == 20 - learned.fp);
    ft_destroy(s);
  }
  lane_sync();
}

void test_ff_town_chain_substep(void) {
  local_shared FtSim *s;
  local_shared FfPlay ref;
  local_shared FfPlayMob target;
  local_shared u32 slot, markers;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 7062u, 7062u);
    s->c[0].keys = FF_KEY_CHAIN;
  }
  lane_sync();
  ft_run(s, 71);
  if (is_main_thread()) {
    test_check_true(ff_town_steps(s->tick + 1) == 2);
    slot = (u32)ft_mob_resting(s, 0, ff_play_start);
    const FfMob *mob = ft_mob_get(s->sw, slot);
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    c->level = 2;
    FfStride *t = ecs_component_get_mut(s->sw, e, FfStride);
    FfFighter stats = ff_town_gear_fighter(c, FT_SERVER(s, 0, FfProgress), FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, (CString)ff_job_specs[0].attack_motion);
    ff_town_swing_begin(t, FT_SERVER(s, 0, FfBody)->pos, mob->pos, clip, ff_combat_attack_speed(&stats), false);
    t->serial = mob->serial, t->target = slot, t->frame = t->last, t->flags |= FF_STRIDE_SWING_END;
    target = (FfPlayMob){.serial = mob->serial, .hp = 100000, .spec = &ff_mob_specs[mob->spec], .pos = mob->pos};
    ref = (FfPlay){.swing = ff_town_swing_of(t), .fighter = stats, .hp = c->hp, .chain = true, .next_action = -1,
                   .pending_serial = target.serial, .count = 1, .mobs = &target};
    markers = 0;
  }
  lane_sync();
  for (u32 n = 0; n < 160; ++n) {
    NetTick before = s->tick;
    ft_run(s, 1);
    if (is_main_thread() && s->tick != before) {
      // the swing advances one action step a tick, whatever the movement's 16 ms steps
      i32 fired = ref.swing.fired;
      ff_play_swing(&ref);
      if (ref.swing.fired >= 0 && fired != ref.swing.fired) ++markers;
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      test_check_true((t->flags & FF_STRIDE_SWING) == (ref.swing.active ? FF_STRIDE_SWING : 0));
      test_check_true(t->frame == ref.swing.frame && t->old == ref.swing.old && t->pause == ref.swing.pause);
      test_check_true(t->swings == 2 && t->releases == (ref.swing.active ? 1u : 2u) && t->combo == ref.combo);
      test_check_true(t->contacts == markers && t->contacts == ft_mob_get(s->sw, slot)->strike_seq);
    }
    lane_sync();
    if (!ref.swing.active) break;
  }
  if (is_main_thread()) {
    test_check_true(!ref.swing.active && markers > 0);
    ft_destroy(s);
  }
  lane_sync();
}

// a refused request on the tick a swing marker lands: the marker hits once, its cursor moves once, the request is
// acknowledged once and changes nothing, on that tick and the next; the same for the swing's end chaining the next
// attack (ActionMoverState.cpp:802-849)
hz_internal void ft_marker_and_refusal(FtSim *s, b32 release) {
  local_shared i32 mob, luda, stock;
  local_shared u32 serial, tries;
  local_shared v3 at;
  local_shared b32 met;
  local_shared u32 mark[3], marks, aim, asked, misses;
  local_shared i32 lat;
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    test_check_true(mob >= 0);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
    luda = ft_npc("MaFl_Luda"), stock = ft_stock("MaFl_Luda", "II_WEA_SWO_LONG");
    // setup: a mob that outlives the test, and level 2 so a held attack chains ATK2
    ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob)->hp = 1000000;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 2;
    met = false, marks = misses = 0, aim = 0, asked = 0, lat = -1;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) s->c[0].keys = FF_KEY_CHAIN;
  lane_sync();
  // the buy from across town is timed to land on the next marker's tick: its delay is the last refusal's, and the next
  // marker comes as long after the last as the one before it did after its own; a marker resolves its swing once, a
  // miss included, so the mob's strike count moves where its hit count may not
  // each lane counts its own turns: a shared counter would be stepped once per lane
  for (u32 turn = 0; turn < 12000 && !met; ++turn) {
    local_shared u32 contacts, releases, strikes, ack, swings, fseq;
    local_shared i32 combo;
    local_shared FfPurse purse;
    if (is_main_thread()) {
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      tries = turn;
      contacts = t->contacts, releases = t->releases, combo = t->combo, swings = t->swings;
      strikes = ft_mob_get(s->sw, (u32)mob)->strike_seq, ack = FT_SERVER(s, 0, FfFeed)->ack, fseq = FT_SERVER(s, 0, FfFeed)->seq;
      purse = *FT_SERVER(s, 0, FfPurse);
      if (!(t->flags & FF_STRIDE_SWING) && !s->c[0].asks.count) ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
      else if (tries >= aim && !s->c[0].asks.count) {
        ff_town_ask(&s->c[0].asks, FF_REQ_BUY, (u32)luda, (u32)stock, 0, 1);
        asked = tries, aim = 0xFFFFFFFFu;
      }
    }
    lane_sync();
    ft_run(s, 1);
    if (is_main_thread()) {
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      u32 last = (f->seq + FF_TOWN_FEED - 1) % FF_TOWN_FEED;
      b32 refused = f->ack != ack && f->seq != fseq && f->kind[last] == FF_FEED_REFUSED && f->a[last] == FF_TID_RANGE &&
                    f->b[last] == FF_REQ_BUY;
      b32 marker = release ? t->releases != releases : t->contacts != contacts;
      if (refused) lat = (i32)(tries - asked);
      if (refused && marks < 3) aim = tries + 1;
      if (marker) {
        mark[0] = mark[1], mark[1] = mark[2], mark[2] = tries, ++marks;
        // a miss tries a tick to either side next time
        i32 skew = (i32)(misses % 3) - 1;
        ++misses;
        if (marks >= 3 && lat >= 0) aim = (u32)MAX((i32)tries + 1, (i32)(mark[2] + mark[1] - mark[0]) - lat + skew);
      }
      // a release that chains starts ATK2 on that tick
      if (refused && marker && (release ? t->combo == combo + 1 : t->swings == swings)) {
        met = true;
        test_check_true(f->ack == ack + 1 && !memcmp(FT_SERVER(s, 0, FfPurse), &purse, sizeof purse));
        test_check_true(FT_SERVER(s, 0, FfAvatar)->contacts == t->contacts && FT_SERVER(s, 0, FfAvatar)->releases == t->releases);
        if (release) test_check_true(t->releases == releases + 1 && t->swings == swings + 1);
        else test_check_true(t->contacts == contacts + 1 && ft_mob_get(s->sw, (u32)mob)->strike_seq == strikes + 1);
        contacts = t->contacts, releases = t->releases, combo = t->combo, strikes = ft_mob_get(s->sw, (u32)mob)->strike_seq;
      }
    }
    lane_sync();
    if (met) {
      ft_run(s, 1);
      if (is_main_thread()) {
        const FfStride *t = FT_SERVER(s, 0, FfStride);
        test_check_true(FT_SERVER(s, 0, FfFeed)->ack == ack + 1 && !memcmp(FT_SERVER(s, 0, FfPurse), &purse, sizeof purse));
        test_check_true(FT_SERVER(s, 0, FfAvatar)->contacts == t->contacts && FT_SERVER(s, 0, FfAvatar)->releases == t->releases);
        if (release) test_check_true(t->combo == combo);
        else test_check_true(t->contacts == contacts && ft_mob_get(s->sw, (u32)mob)->strike_seq == strikes);
      }
      lane_sync();
    }
  }
  if (is_main_thread()) test_check_true(met);
  lane_sync();
}

void test_ff_town_marker_refusal(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5401u, 0x5401ull);
  }
  lane_sync();
  ft_run(s, 60);
  ft_marker_and_refusal(s, false);
  ft_marker_and_refusal(s, true);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// review r3 item 4: the Small Aibatt's generator as v15 builds it, propMoverEx.inc:76-81 then propDropEvent.inc:1265's
// Lollipop for levels 1-4, and kills against words of the retail generator computed apart from the port
// (g_next * 1103515245 + 12345, xUtil.h:14-23): the gate, GetAt's draw for every row, gold, rows in order, Maxitem
void test_ff_town_drop_rows(void) {
  if (is_main_thread()) {
    u32 gem = ff_item_id("II_GEN_GEM_GEM_TWINKLESTONE"), lollipop = ff_item_id("II_GEN_FOO_INS_LOLLIPOP");
    for (i32 spec = 0; spec < 2; ++spec) {
      u32 n = 0, at[2] = {0};
      for (u32 i = 0; i < FF_MOBDROP_SPEC_COUNT; ++i)
        if (ff_mobdrop_specs[i].spec == spec) at[MIN(n, 1u)] = n < 2 ? i : at[1], ++n;
      test_check_true(n == 2);
      test_check_true(ff_mobdrop_specs[at[0]].item == gem && ff_mobdrop_specs[at[0]].counted == 1);
      test_check_true(ff_mobdrop_specs[at[0]].probability == (spec == 0 ? 300000000u : 200000000u));
      test_check_true(ff_mobdrop_specs[at[1]].item == lollipop && ff_mobdrop_specs[at[1]].counted == 0);
      test_check_true(ff_mobdrop_specs[at[1]].probability == 700000000u && ff_mobdrop_specs[at[1]].count == 1);
    }
    test_check_true(ff_mob_specs[0].level == 1 && ff_mob_specs[0].max_item == 2);
    // the word before 3,100,000,000: modulo 3e9 it is 100,000,000, under the gem threshold
    u64 rng = 1703117187u;
    test_check_true(ff_town_roll(&rng, 3000000000u) == 100000000u && rng == 3100000000u);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownDropRoll *out = ALLOC_ARRAY(&ta.allocator, FfTownDropRoll, FF_MOBDROP_SPEC_COUNT + 1);
    struct { u64 seed; i32 delta; u32 n, item[3]; i32 amount[3]; u64 after; } want[] = {
      {1, 0, 2, {0, gem}, {7, 1}, 2516284547u},  // the gem row's word is 3,295,386,429
      {3, 0, 2, {0, lollipop}, {8, 1}, 1035215989u},
      {58, 0, 3, {0, gem, lollipop}, {6, 1, 1}, 0},
      {2, 0, 1, {0}, {8}, 3840747375u},
      {1, 2, 0, {0}, {0}, 1103527590u},  // 1,103,527,590 % 100 is 90, past the 80 gate
    };
    for (u32 v = 0; v < ARRAY_SIZE(want); ++v) {
      rng = want[v].seed;
      u32 n = ff_town_loot(&rng, want[v].delta, &ff_mob_specs[0], ff_mobdrop_specs, FF_MOBDROP_SPEC_COUNT,
                           ff_mobkind_specs, FF_MOBKIND_SPEC_COUNT, 0, out);
      test_check_true(n == want[v].n);
      for (u32 i = 0; i < n && i < 3; ++i) test_check_true(out[i].item == want[v].item[i] && out[i].amount == want[v].amount[i]);
      if (want[v].after) test_check_true(rng == want[v].after);
    }
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
}

// the oracle's melee vectors (v15-vectors.json melee.wooden, melee.longsword, mob.swings_death_revival) for a
// level-1 to 3 Vagrant with stats 15 against a Small Aibatt: every plain hit (no miss, block or critical) the port can
// deal falls in the band the reference measured, and every value of each band is reachable. The bands sit one above
// the event-free formula because CEventLua's attack term starts at 1 (EventFunc.lua:419-428); the Aibatt's own plain
// hits on the starter kit, 10 and 11, sit one below it for the defense term (:438-447)
void test_ff_town_melee_oracle(void) {
  if (is_main_thread()) {
    struct { CString weapon; i32 level, lo, hi; } want[] = {
      {"II_WEA_SWO_WOODEN", 1, 15, 16}, {"II_WEA_SWO_WOODEN", 2, 16, 17}, {"II_WEA_SWO_LONG", 1, 33, 36},
      {"II_WEA_SWO_LONG", 2, 34, 37},   {"II_WEA_SWO_LONG", 3, 35, 38},
    };
    for (u32 v = 0; v < ARRAY_SIZE(want); ++v) {
      const FfItemProp *w = ff_item_prop(ff_item_id(want[v].weapon));
      test_check_true(w != NULL);
      u64 seen = 0;
      b32 inside = true;
      for (u32 seed = 1; seed <= 20000; ++seed) {
        FfFighter f = {.level = want[v].level, .strength = 15, .stamina = 15, .dexterity = 15, .intelligence = 15,
                       .weapon_min = w->ability_min, .weapon_max = w->ability_max,
                       .hand = {.weapon_type = w->weapon_type}, .seed = seed};
        i32 d = ff_combat_basic(&f, &ff_mob_specs[0]);
        if (f.flags != FF_AF_GENERIC) continue;
        inside = inside && d >= want[v].lo && d <= want[v].hi;
        if (d >= want[v].lo && d <= want[v].hi) seen |= 1ull << (d - want[v].lo);
      }
      test_check_true(inside && seen == (1ull << (want[v].hi - want[v].lo + 1)) - 1);
    }
    i32 armor_min = 0, armor_max = 0;
    CString kit[3] = {"II_ARM_M_VAG_SUIT01", "II_ARM_M_VAG_GAUNTLET01", "II_ARM_M_VAG_BOOTS01"};
    for (u32 i = 0; i < 3; ++i) {
      const FfItemProp *p = ff_item_prop(ff_item_id(kit[i]));
      test_check_true(p != NULL);
      if (p) armor_min += p->ability_min, armor_max += p->ability_max;
    }
    u64 seen = 0;
    b32 inside = true;
    for (u32 seed = 1; seed <= 20000; ++seed) {
      FfFighter f = {.level = 1, .strength = 15, .stamina = 15, .dexterity = 15, .intelligence = 15,
                     .armor_min = armor_min, .armor_max = armor_max};
      u32 dice = seed, flags = 0;
      const FfMobSpec *m = &ff_mob_specs[0];
      i32 d = ff_mob_hit(m, m->atk_min, m->atk_max, 1, &f, &dice, &flags);
      if (flags != FF_AF_GENERIC) continue;
      inside = inside && d >= 10 && d <= 11;
      if (d >= 10 && d <= 11) seen |= 1ull << (d - 10);
    }
    test_check_true(inside && seen == 3);
  }
  lane_sync();
}

// MI_LAWOLF1's DropKind rows (Mover.cpp:7939-8072) against words of the retail generator computed from pack v3 apart
// from the port (dwCorrectionValue 13, m_adwExpDropLuck, m_anIndex[13] = 3): with its DropItem rows left out, the gate,
// GetAt and Penya draws, then per row a candidate, an ability option 0-10 and a luck draw for it and each lower one,
// and GenRandomOptItem's two draws after a weapon or armour drops
void test_ff_town_drop_kind(void) {
  local_shared FtSim *s;
  local_shared i32 wolf, slot;
  local_shared u32 serial;
  local_shared v3 at;
  if (is_main_thread()) {
    wolf = -1;
    for (u32 i = 0; i < FF_MOB_SPEC_COUNT; ++i)
      if (ff_mob_specs[i].id == 36u) wolf = (i32)i;
    test_check_true(wolf >= 0);
    const FfMobSpec *m = &ff_mob_specs[wolf];
    test_check_true(m->level == 13 && m->correction == 13 && m->random_opts == 4 && !m->unowned && !m->kind_once);
    u32 parmil = ff_item_id("II_WEA_SWO_PARMIL"), rows = 0;
    b32 sword = false;
    for (u32 i = 0; i < FF_MOBKIND_SPEC_COUNT; ++i) {
      if (ff_mobkind_specs[i].spec != wolf) continue;
      ++rows;
      sword = sword || (ff_mobkind_specs[i].item == parmil && ff_mobkind_specs[i].kind == 0 &&
                        ff_mobkind_specs[i].luck == 9 && ff_mobkind_specs[i].option == 1);
    }
    test_check_true(rows == 9 && sword && ff_luck_specs[9 * 11].chance == 95454545u);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownDropRoll *out = ALLOC_ARRAY(&ta.allocator, FfTownDropRoll, FF_MOBKIND_SPEC_COUNT + 1);
    struct { u64 seed; u32 n; CString item[2]; i32 penya; u64 after; } want[] = {
      {1, 2, {"II_ARM_F_VAG_HELMET03"}, 28, 1964990155u},
      {2, 1, {0}, 25, 3874278506u},
      {12, 2, {"II_ARM_M_VAG_HELMET03"}, 25, 850558586u},
      {20, 2, {"II_ARM_ARM_SHI_ROUND"}, 27, 2980367886u},
      {73, 2, {"II_WEA_AXE_RODNEY"}, 26, 3209928201u},  // ability option +1
      {99, 3, {"II_ARM_F_VAG_HELMET03", "II_ARM_M_VAG_SUIT03"}, 30, 905661424u},
    };
    for (u32 v = 0; v < ARRAY_SIZE(want); ++v) {
      u64 rng = want[v].seed;
      u32 n = ff_town_loot(&rng, 0, m, NULL, 0, ff_mobkind_specs, FF_MOBKIND_SPEC_COUNT, wolf, out);
      test_check_true(n == want[v].n && !out[0].item && out[0].amount == want[v].penya && rng == want[v].after);
      for (u32 i = 1; i < n && i < 3; ++i)
        test_check_true(out[i].item == ff_item_id(want[v].item[i - 1]) && out[i].amount == 1);
    }
    tctx_temp_allocator_end(ta);
    s = ft_create(NULL);
    ft_client_open(s, 0, 8049u, 8049u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    EcsEntity avatar = ft_avatar(s, 0);
    slot = ft_mob_resting(s, wolf, ff_play_start);
    test_check_true(slot >= 0);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMob);
    at = m->pos = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){1, 0, 0});
    m->hp = 1, serial = m->serial;
    // moved with its spawn point, so neither leash sends it home, and outside the row's aggressive share, so it does
    // not rage at an avatar standing in town and turn home to heal (AIMonster.cpp:429-430, 1610-1615)
    FfMobBrain *b = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobBrain);
    b->anchor = b->hit_at = b->stuck_at = at, b->active_attack = false;
    ecs_component_get_mut(s->sw, avatar, FfCharacter)->level = ff_mob_specs[wolf].level;
    ecs_component_get_mut(s->sw, avatar, FfAvatar)->rng = 30;
  }
  lane_sync();
  ft_kill(s, 0, slot, serial);
  if (is_main_thread()) {
    test_check_true(ft_ground_count(s->sw) == 3);
    for (u32 i = 0; i < 3; ++i) {
      u32 item = !i ? 0 : ff_item_id(i == 1 ? "II_GEN_GEM_GEM_SLAIN" : "II_ARM_ARM_SHI_ROUND");
      const FfGround *g = ft_ground(s->sw, i + 1);
      test_check_true(g && g->item == item && g->amount == (i ? 1 : 27) && g->owner == ft_avatar(s, 0));
      v3 d = v3_sub(g->pos, at);
      test_check_true(d.y == 0 && m_absf(d.x) <= 1 && m_absf(d.z) <= 1);
      test_check_true((v3_dot(d, d) == 0) == (i == 2));
    }
    ft_destroy(s);
  }
  lane_sync();
}

// review r3 item 4: GetHitPower and PostCalcGeneric's outcome for a Long Sword at level 1 on a Small Aibatt against
// words of the retail generator computed apart from the port; the hand the server resolves; every swing's outcome
// replicated as the server decided it, misses included; attack mode from the attacker's own swing
void test_ff_town_hits(void) {
  local_shared FtSim *s;
  local_shared i32 mob, hp;
  local_shared u32 serial, hits_seq;
  local_shared v3 at;
  if (is_main_thread()) {
    struct { u32 seed; i32 damage; u32 flags, after; } want[] = {
      {1, 33, FF_AF_GENERIC, 3295386429u},
      {11, 3, FF_AF_GENERIC | FF_AF_BLOCKING, 279744999u},
      {12, 0, FF_AF_MISS, 357293397u},
      {58, 42, FF_AF_GENERIC | FF_AF_CRITICAL, 1882518727u},
      {2530, 51, FF_AF_GENERIC | FF_AF_CRITICAL | FF_AF_FLYING, 3180757455u},
    };
    for (u32 v = 0; v < ARRAY_SIZE(want); ++v) {
      FfFighter f = {.level = 1, .strength = 15, .stamina = 15, .dexterity = 15, .intelligence = 15, .weapon_min = 12,
                     .weapon_max = 14, .hand = {.weapon_type = FF_WT_MELEE_SWD}, .seed = want[v].seed};
      i32 d = ff_combat_basic(&f, &ff_mob_specs[0]);
      test_check_true(d == want[v].damage && f.flags == want[v].flags && f.seed == want[v].after);
    }
    s = ft_create(NULL);
    ft_client_open(s, 0, 5401u, 0x5401ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    mob = ft_mob_resting(s, 0, ff_play_start);
    test_check_true(mob >= 0);
    serial = ft_mob_get(s->sw, (u32)mob)->serial, at = ft_mob_get(s->sw, (u32)mob)->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
  for (u32 hand = 0; hand < 2; ++hand) {
    if (is_main_thread()) {
      FfGear *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfGear);
      g->item[FF_PARTS_RWEAPON] = hand ? ff_item_id("II_WEA_AXE_LUDA") : 0, g->count[FF_PARTS_RWEAPON] = hand ? 1 : 0;
    }
    lane_sync();
    ft_ask(s, 0, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
    if (is_main_thread()) {
      test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_HAND);
      test_check_true(!(FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING) && ft_mob_get(s->sw, (u32)mob)->strike_seq == 0);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    FfGear *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfGear);
    g->item[FF_PARTS_RWEAPON] = ff_item_id("II_WEA_SWO_LONG"), g->count[FF_PARTS_RWEAPON] = 1;
    FfCharacter *c = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter);
    hp = c->hp = c->max_hp / 2, hits_seq = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  ft_kill(s, 0, mob, serial);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfMob *m = ft_mob_get(s->sw, (u32)mob), *seen = ft_mob_get(s->c[0].w, (u32)mob);
    test_check_true(m->state == FF_TOWN_MOB_CORPSE && seen && seen->strike_seq == m->strike_seq && m->strike_seq > 0);
    i32 total = 0;
    u32 landed = 0;
    for (u32 q = m->strike_seq > FF_MOB_STRIKES ? m->strike_seq - FF_MOB_STRIKES : 0; q < m->strike_seq; ++q) {
      u32 i = q % FF_MOB_STRIKES;
      test_check_true(seen->strike_damage[i] == m->strike_damage[i] && seen->strike_flags[i] == m->strike_flags[i]);
      test_check_true(m->strike_avatar[i] == FT_SERVER(s, 0, FfAvatar)->slot + 1);
      test_check_true((m->strike_flags[i] & FF_AF_MISS) ? m->strike_damage[i] == 0 : (m->strike_flags[i] & FF_AF_GENERIC) != 0);
      total += m->strike_damage[i], landed += m->strike_damage[i] > 0;
    }
    // every hit the mob took is a strike: with all of them still in the ring they sum to its HP
    if (m->strike_seq <= FF_MOB_STRIKES) test_check_true(total == m->max_hp && landed == m->hits);
    // the fight began under ten seconds ago: no standing recovery since (Mover.cpp:8384-8405), only the mob's strikes
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    test_check_true(f->seq - hits_seq <= FF_TOWN_FEED && FT_SERVER(s, 0, FfCharacter)->hp == hp - fm_feed_sum(f, hits_seq, FF_FEED_STRUCK));
    hp = FT_SERVER(s, 0, FfCharacter)->hp;
  }
  lane_sync();
  ft_run(s, 60 * 14);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp > hp);
    ft_destroy(s);
  }
  lane_sync();
}

// review r3 item 5: nothing valid is lost. The ground takes every drop, a held quest reward among them; a pickup is
// judged at the place the server keeps with the item's reach; a full request queue declines visibly, and every queued
// request is taken exactly once, in order, through lost packets, while a skipped sequence is never taken
void test_ff_town_lossless(void) {
  local_shared FtSim *s;
  local_shared i32 luda, boots;
  local_shared u32 held, far_serial;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 5501u, 0x5501ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    v3 slope = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){6, 0, 6});
    test_check_true(flyff_world_height(slope.x, slope.z, &slope.y));
    far_serial = ft_drop(s, (FfGround){.amount = 50, .pos = slope});
  }
  lane_sync();
  ft_run(s, 45);
  if (is_main_thread()) {
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfPlay *p = ALLOC(&ta.allocator, FfPlay);
    *p = (FfPlay){.hp = 1, .remote = true, .allocator = &ta.allocator, .server_time = (f32)ft_server_now(s),
                 .server_tick = net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0)};
    ff_town_client_ground(s->c[0].w, p, &s->c[0].view.said.feed);
    const FfGround *g = ft_ground(s->sw, far_serial);
    FfPlayCoin *c = p->coins;
    test_check_true(g && c && c->serial == far_serial && c->amount == g->amount && v3_distancesq(c->pos, g->pos) == 0);
    f32 limit = ff_equipment_gold_radius(50) * .8f + ff_player_spec.radius * .8f + 1.0f;
    v3 outside = v3_add(g->pos, (v3){limit + .05f, 0, 0});
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBody)->pos = p->position = outside;
    test_check_true(!ff_play_pickup(p));
    p->position.x -= .10f;
    test_check_true(ff_play_pickup(p) && p->picked_count == 1 && p->picked[0] == far_serial);
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_PICKUP, far_serial, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE && ft_ground(s->sw, far_serial));
    f32 limit = ff_equipment_gold_radius(50) * .8f + ff_player_spec.radius * .8f + 1.0f;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBody)->pos = v3_add(ft_ground(s->sw, far_serial)->pos, (v3){limit - .05f, 0, 0});
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_PICKUP, far_serial, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!ft_ground(s->sw, far_serial) && FT_SERVER(s, 0, FfPurse)->penya == 50);
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    for (u32 i = 0; i < 100; ++i) test_check_true(ft_drop(s, (FfGround){.amount = 1 + (i32)i, .pos = at}) != 0);
    test_check_true(ft_ground_count(s->sw) == 100);
    // a quest item with no room in the bag lies at its holder's feet for it alone (Mover.cpp:7495-7507), ground or not
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfTownCtx *x = ALLOC(&ta.allocator, FfTownCtx);
    EcsEntity e = ft_avatar(s, 0);
    *x = (FfTownCtx){.world = s->sw, .ground = ecs_resource_get_mut(s->sw, FfTownGround), .now = (f32)ft_server_now(s),
                     .tick = net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0), .p = {.body = ecs_component_get_mut(s->sw, e, FfBody), .avatar = ecs_component_get_mut(s->sw, e, FfAvatar),
                           .feed = ecs_component_get_mut(s->sw, e, FfFeed)}};
    ff_town_qh_event(x, "quest_item_no_space", 1, (i32)ff_item_id("II_GEN_FOO_INS_LOLLIPOP"), 2);
    held = ecs_resource_get(s->sw, FfTownGround)->next_serial;
    tctx_temp_allocator_end(ta);
    const FfGround *g = ft_ground(s->sw, held);
    test_check_true(g && g->holder == FT_SERVER(s, 0, FfAvatar)->slot + 1 && g->amount == 2 && ft_ground_count(s->sw) == 101);
    luda = ft_npc("MaFl_Luda"), boots = ft_stock("MaFl_Luda", "II_ARM_M_VAG_BOOTS01");
    test_check_true(luda >= 0 && boots >= 0);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->penya = 1000;
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(luda));
  if (is_main_thread()) {
    FfTownAsks *q = &s->c[0].asks;
    for (u32 i = 0; i < 16; ++i) test_check_true(ff_town_ask(q, FF_REQ_BUY, (u32)luda, (u32)boots, 0, 1));
    test_check_true(!ff_town_ask(q, FF_REQ_BUY, (u32)luda, (u32)boots, 0, 1) && q->declined && q->count == 16);
    s->loss_ppm = 300000;
  }
  lane_sync();
  ft_run(s, 900);
  if (is_main_thread()) {
    const FfPurse *p = FT_SERVER(s, 0, FfPurse);
    test_check_true(s->c[0].asks.count == 0 && FT_SERVER(s, 0, FfAvatar)->applied == s->c[0].asks.seq);
    test_check_true(ft_bag_count(p, ff_item_id("II_ARM_M_VAG_BOOTS01")) == 16 && p->penya == 1000 - 16 * 4);
    s->loss_ppm = 0;
    // a request past the next sequence is not the next action: the server never takes it
    s->c[0].asks.seq = ff_town_next_seq(s->c[0].asks.seq);
    ff_town_ask(&s->c[0].asks, FF_REQ_BUY, (u32)luda, (u32)boots, 0, 1);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), ff_item_id("II_ARM_M_VAG_BOOTS01")) == 16 && s->c[0].asks.count == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// ---------- NPC buffs: call path 01 (handoffs/call-paths/01-npc-buffs.md §7) ----------

#define FT_BUFF_TICKS 216000u // SetBuffSkill's 3,600,000 ms (character.inc:7020-7028) at 60 ticks a second
#define FT_HELPER "MaFl_Helper_ver12"

hz_internal u32 ft_tick(FtSim *s) { return ecs_resource_get(s->sw, NetSimTime)->first_tick; }

// every lane: the server's simulation through tick t
hz_internal void ft_run_to(FtSim *s, u32 t) {
  local_shared u32 left;
  for (;;) {
    if (is_main_thread()) left = t > ft_tick(s) ? t - ft_tick(s) : 0;
    lane_sync();
    if (!left) break;
    ft_run(s, left > 3 ? left - 2 : 1);
  }
}

hz_internal u32 ft_buff(CString symbol) {
  for (i32 i = 0; i < FF_NPC_BUFF_COUNT; ++i)
    if (cstr_equal((CString)ff_npc_buffs[i].symbol, symbol)) return ff_npc_buffs[i].id;
  return 0;
}

static const char *const ft_pang[9] = {"SI_ASS_HEAL_PATIENCE", "SI_ASS_CHEER_QUICKSTEP", "SI_ASS_CHEER_HASTE",
                                       "SI_ASS_CHEER_CATSREFLEX", "SI_ASS_CHEER_CANNONBALL", "SI_ASS_CHEER_MENTALSIGN",
                                       "SI_ASS_CHEER_HEAPUP", "SI_ASS_CHEER_BEEFUP", "SI_ASS_CHEER_ACCURACY"};

// the Buff Pang's level-7 rows named, as held buffs
hz_internal FfBuffs ft_buffs_of(const char *const *symbols, u32 n) {
  FfBuffs b = {.count = n};
  for (u32 i = 0; i < n; ++i) b.skill[i] = (u16)ft_buff((CString)symbols[i]), b.level[i] = 7, b.total[i] = FT_BUFF_TICKS;
  return b;
}

hz_internal u32 ft_feed_count(const FfFeed *f, u32 since, u32 kind) {
  u32 n = 0;
  for (u32 q = MAX(since, f->seq > FF_TOWN_FEED ? f->seq - FF_TOWN_FEED : 0); q < f->seq; ++q) n += f->kind[q % FF_TOWN_FEED] == kind;
  return n;
}

// where a mover stands d metres from the npc along a bearing, measured in 3D as IsCloseNpc does
hz_internal b32 ft_spot_at(i32 npc, f32 bearing, f32 d, v3 *out) {
  v3 at = ff_npcs[npc].position;
  for (f32 r = d - 4.0f; r <= d; r += 0.02f) {
    v3 p = {at.x + r * m_cosf(bearing), 0, at.z + r * m_sinf(bearing)};
    if (!ft_stand(p, &p.y) || m_absf(v3_length(v3_sub(p, at)) - d) > 0.03f) continue;
    *out = p;
    return true;
  }
  return false;
}

// two points d1 and d2 metres from the npc on one bearing, a straight walk from where the client stands and between them
hz_internal b32 ft_spots(FtSim *s, i32 npc, f32 d1, f32 d2, v3 *a, v3 *b) {
  v3 from = FT_SERVER(s, 0, FfBody)->pos;
  for (u32 k = 0; k < 128; ++k) {
    f32 bearing = (f32)k * M_PI / 64.0f;
    if (ft_spot_at(npc, bearing, d1, a) && ft_spot_at(npc, bearing, d2, b) && ft_clear(from, *a, true) && ft_clear(*a, *b, true))
      return true;
  }
  return false;
}

hz_internal f32 ft_npc_distance(FtSim *s, u32 k, i32 npc) { return v3_length(v3_sub(FT_SERVER(s, k, FfBody)->pos, ff_npcs[npc].position)); }

hz_internal FfFighter ft_server_fighter(FtSim *s, u32 k) {
  return ff_town_gear_fighter(FT_SERVER(s, k, FfCharacter), FT_SERVER(s, k, FfProgress), FT_SERVER(s, k, FfGear), FT_SERVER(s, k, FfBuffs));
}

// xRandom's next word (xUtil.h:14-23) written out, as m_nCount = xRandom(128) takes it (Mover.cpp:232): the phase of
// the mover made next on a stream at dice
hz_internal u32 ft_phase(u32 dice) { return (u32)(dice * 1103515245u + 12345u) % 128u % 64u; }

// the first tick at or after due on which ProcessBuff runs every 64 ticks at that phase (Mover.cpp:3786-3790)
hz_internal u32 ft_check_at(u32 due, u32 phase) { return due + (64u - (due + phase) % 64u) % 64u; }

// a marker the shadow swing reaches
hz_internal b32 ft_count(void *context) {
  ++*(u32 *)context;
  return true;
}

#define FT_WITNESS 1024

// the owner's predicted words tick by tick: the server's after each of its ticks, and the client's prediction of its
// newest tick as it stood then (net_debug_*_predicted_hash: FfBody, FfStride and the rest, bit for bit)
typedef struct FtWitness {
  u64 server[FT_WITNESS], client[FT_WITNESS];
  NetTick server_tick[FT_WITNESS], client_tick[FT_WITNESS];
} FtWitness;

// main lane, after each server tick
hz_internal void ft_witness(FtSim *s, u32 k, FtWitness *w) {
  NetTick t = ft_tick(s);
  w->server[t % FT_WITNESS] = net_debug_server_predicted_hash(s->srv, s->c[k].conn), w->server_tick[t % FT_WITNESS] = t;
  f32 fraction;
  NetTick p = netcode_client_server_tick(s->c[k].cl, &fraction);
  if (p) w->client[p % FT_WITNESS] = net_debug_client_predicted_hash(s->c[k].cl, p), w->client_tick[p % FT_WITNESS] = p;
}

// the ticks in [from, to] both sides hold, and how many of them the prediction got right
hz_internal void ft_witnessed(const FtWitness *w, NetTick from, NetTick to, u32 *held, u32 *agree) {
  *held = *agree = 0;
  for (NetTick t = from; t <= to; ++t) {
    u32 at = t % FT_WITNESS;
    if (w->server_tick[at] != t || w->client_tick[at] != t || !w->server[at] || !w->client[at]) continue;
    ++*held, *agree += w->server[at] == w->client[at];
  }
}

// every lane: n server ticks one at a time, the witness taken after each
hz_internal void ft_run_witnessed(FtSim *s, u32 n, FtWitness *w) {
  for (u32 i = 0; i < n; ++i) {
    ft_run(s, 1);
    if (is_main_thread()) ft_witness(s, 0, w);
    lane_sync();
  }
}

// GetAttackSpeed for a Vagrant (propJob.inc:3 fAttackSpeed 75) with a Wooden Sword (propItem.txt:701 fAttackSpeed 0.085),
// written out from MoverAttack.cpp:156-189; plus is GetAttackSpeedPlusValue(A) (:69-85)
hz_internal f32 ft_v15_attack_speed(i32 dex, i32 level, f32 plus, i32 haste) {
  i32 a = (i32)(75.0f + (0.085f * (4.0f * (f32)dex + (f32)level / 8.0f)) - 3.0f);
  f32 speed = ((50.0f / (200.f - (f32)a)) / 2.0f) + plus;
  speed += (f32)haste / 1000.0f;
  return speed;
}

// the hit rate ff_combat_basic draws against: its first xRand draw r hits while r < rate
hz_internal i32 ft_hit_rate(FfFighter f, const FfMobSpec *m) {
  i32 hits = 0, last = -1;
  for (u32 r = 0; r < 100; ++r) {
    u32 seed = 0;
    while ((seed * 1103515245u + 12345u) % 100u != r) ++seed;
    f.seed = seed;
    ff_combat_basic(&f, m);
    if (f.flags == FF_AF_MISS) continue;
    ++hits, last = (i32)r;
  }
  return hits == last + 1 ? hits : -1;
}

// v15's player-against-monster rate (GetAttackResult, MoverAttack.cpp:255-278), truncated, then GetAdjHitRate and the
// [MIN_HR 20, 96] clamp
hz_internal i32 ft_v15_hit_rate(i32 dex, i32 level, i32 mob_level, i32 er, i32 adj) {
  i32 rate = (i32)(((dex * 1.6f) / (f32)(dex + er)) * 1.5f * ((level * 1.2f) / (f32)(level + mob_level)) * 100.0f) + adj;
  return rate > 96 ? 96 : rate < 20 ? 20 : rate;
}

hz_internal const FfMobSpec *ft_mob_spec(CString name) {
  for (i32 i = 0; i < FF_MOB_SPEC_COUNT; ++i)
    if (cstr_equal(ff_mob_specs[i].name, name)) return &ff_mob_specs[i];
  return NULL;
}

// spec 01 tests 3-9 (and oracle group 7's L8 pools) through the server's derived stats: what each buff changes, alone
// and together, on a fresh level-1 Vagrant with the BASE_VALUE_TBL kit and the Wooden Sword
hz_internal void ft_buff_formulas(void) {
  FfTownSave v;
  ff_town_new(&v);
  test_check_true(v.gear.item[FF_PARTS_RWEAPON] == ff_item_id("II_WEA_SWO_WOODEN") && v.character.max_hp == 230);
  for (u32 i = 0; i < 9; ++i) test_check_true(ft_buff((CString)ft_pang[i]) != 0);
  FfBuffs none = {0}, all = ft_buffs_of(ft_pang, 9), heap = ft_buffs_of(&ft_pang[6], 1), patience = ft_buffs_of(&ft_pang[0], 1);
  FfBuffs haste = ft_buffs_of(&ft_pang[2], 1), cat = ft_buffs_of(&ft_pang[3], 1), cannon = ft_buffs_of(&ft_pang[4], 1);
  FfBuffs accuracy = ft_buffs_of(&ft_pang[8], 1);
  const char *const hc[2] = {"SI_ASS_CHEER_HASTE", "SI_ASS_CHEER_CANNONBALL"}, *const ca[2] = {"SI_ASS_CHEER_CANNONBALL", "SI_ASS_CHEER_ACCURACY"};
  FfBuffs haste_cannon = ft_buffs_of(hc, 2), cannon_accuracy = ft_buffs_of(ca, 2);
  i32 hp, mp, fp;
  // 3: int(0.45 x 0.5 x (1 + STA/50) + STA x 10 + 80) + DST_HP_MAX (MoverParam.cpp:2788-2800, 2856-2875)
  struct { const FfBuffs *b; i32 hp; } maxima[] = {{&none, 230}, {&heap, 370}, {&patience, 310}, {&all, 450}};
  for (u32 i = 0; i < ARRAY_SIZE(maxima); ++i) {
    FfFighter f = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, maxima[i].b);
    ff_combat_max_pools(&f, &hp, &mp, &fp);
    test_check_true(hp == maxima[i].hp);
  }
  // 4: GetStr..GetInt with all nine
  FfFighter f = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, &all);
  test_check_true(ff_fighter_stat(&f, 0) == 22 && ff_fighter_stat(&f, 1) == 29 && ff_fighter_stat(&f, 2) == 22 && ff_fighter_stat(&f, 3) == 22);
  test_check_true(f.adj_speed == 16 && f.adj_attack_speed == 240 && f.adj_block_melee == 4 && f.adj_hitrate == 7);
  // 5: A = 77 with no buffs (+0.64 at A/10 = 7), 79 with Cannonball's DEX 22 (+0.64 again)
  struct { const FfBuffs *b; i32 dex, haste; f32 shown; } swing[] = {
    {&none, 15, 0, 0.8432520f}, {&haste, 15, 240, 1.0832520f}, {&haste_cannon, 22, 240, 1.0866116f}, {&all, 22, 240, 1.0866116f}};
  for (u32 i = 0; i < ARRAY_SIZE(swing); ++i) {
    FfFighter g = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, swing[i].b);
    f32 want = ft_v15_attack_speed(swing[i].dex, 1, 0.64f, swing[i].haste);
    test_check_true(ff_combat_attack_speed(&g) == want && m_absf(want - swing[i].shown) < 1e-6f);
  }
  // 6: GetSpeed's fSrc + fSrc x 16/100 on MI_MALE's fSpeed 0.1 (propMover.txt:4)
  test_check_true(ff_player_spec.speed == 0.1f && ff_town_run_speed(&none) == 0.1f);
  test_check_true(ff_town_run_speed(&all) == 0.1f + 0.1f * (16 / 100.0f) && m_absf(ff_town_run_speed(&all) / 0.1f - 1.16f) < 1e-6f);
  // 7 and 8: Small Mushpang (propMover.txt:11, level 3, ER 6) and MI_DORIDOMA1 (propMover.txt:31, level 11, ER 18)
  const FfMobSpec *mush = ft_mob_spec("Small Mushpang");
  test_check_true(mush && mush->level == 3 && mush->er == 6);
  if (mush) {
    FfMobSpec dori = *mush;
    dori.level = 11, dori.er = 18;
    struct { const FfMobSpec *m; const FfBuffs *b; i32 dex, adj, want; } hits[] = {
      {mush, &none, 15, 0, 51}, {mush, &cannon, 22, 0, 56}, {mush, &cannon_accuracy, 22, 7, 63}, {mush, &accuracy, 15, 7, 58},
      {&dori, &none, 15, 0, 20}, {&dori, &accuracy, 15, 7, 20}};
    for (u32 i = 0; i < ARRAY_SIZE(hits); ++i) {
      FfFighter g = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, hits[i].b);
      i32 got = ft_hit_rate(g, hits[i].m);
      log_info("Flaris buff hit rate %: % (v15 %)", fmt_u32(i), fmt_i32(got), fmt_i32(hits[i].want));
      test_check_true(got == hits[i].want && got == ft_v15_hit_rate(hits[i].dex, 1, hits[i].m->level, hits[i].m->er, hits[i].adj));
    }
  }
  // 9: GetBlockFactor (MoverAttack.cpp:731-760) on a monster's swing: r = xRandom(80), r >= 75 takes a tenth, 5 < r < nBR
  // blocks it all. The monsters' attack is raised so every hit reaches the roll, which is then the swing's last draw: the
  // dice's state after it, mod 80. A Small Aibatt at a level-1 Vagrant: nBR = int(15/8 x 0.2 + 1/30 + 4) = 4, so Cat's
  // Reflex changes none of the 80 rolls
  test_check_true((i32)((15 / 8.0f) * 0.2f + ((1.0f / (2 * 15.0f) + 0.0f) + 4.0f)) == 4);
  const FfMobSpec *bat = ft_mob_spec("Small Aibatt");
  test_check_true(bat && bat->level == 1 && bat->dex == 15);
  FfMobSpec strong = bat ? *bat : (FfMobSpec){0};
  strong.atk_min = strong.atk_max = 100000;
  u64 low = 0, high = 0;
  b32 same = true, factors = true;
  for (u32 seed = 1; bat && seed <= 20000; ++seed) {
    FfFighter plain = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, &none);
    FfFighter reflex = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, &cat);
    plain.seed = reflex.seed = seed;
    i32 a = ff_mob_hit(&strong, strong.atk_min, strong.atk_max, 1, &plain, &plain.seed, &plain.flags),
        b = ff_mob_hit(&strong, strong.atk_min, strong.atk_max, 1, &reflex, &reflex.seed, &reflex.flags);
    same = same && a == b && plain.flags == reflex.flags && plain.seed == reflex.seed;
    if (plain.flags & FF_AF_MISS) continue;
    u32 r = plain.seed % 80u;
    if (r < 64) low |= 1ull << r;
    else high |= 1ull << (r - 64);
    factors = factors && ((plain.flags & FF_AF_BLOCKING) != 0) == (r >= 75);
  }
  test_check_true(same && factors && low == UINT64_MAX && high == 0xffffu && cat.count == 1);
  // and where it shows: DEX 45 against DEX 15 at equal levels, nBR = int(45/8 x 0.2 + 1/30 + min(10, 62 x 30/800)) = 3,
  // 7 with Cat's +4; roll 6 is blocked only with it
  test_check_true((i32)((45 / 8.0f) * 0.2f + (1.0f / 30.0f + 62.0f * 30.0f / 800.0f)) == 3);
  test_check_true((i32)((45 / 8.0f) * 0.2f + (1.0f / 30.0f + 62.0f * 30.0f / 800.0f) + 4.0f) == 7);
  FfProgress nimble = v.progress;
  nimble.dex = 45;
  u32 sixes = 0;
  b32 blocks = true;
  for (u32 seed = 1; bat && seed <= 20000; ++seed) {
    FfFighter plain = ff_town_gear_fighter(&v.character, &nimble, &v.gear, &none);
    FfFighter reflex = ff_town_gear_fighter(&v.character, &nimble, &v.gear, &cat);
    plain.seed = reflex.seed = seed;
    i32 a = ff_mob_hit(&strong, strong.atk_min, strong.atk_max, 1, &plain, &plain.seed, &plain.flags),
        b = ff_mob_hit(&strong, strong.atk_min, strong.atk_max, 1, &reflex, &reflex.seed, &reflex.flags);
    if (plain.flags & FF_AF_MISS) continue;
    u32 r = plain.seed % 80u;
    blocks = blocks && ((plain.flags & FF_AF_BLOCKING) != 0) == (r >= 75) && ((reflex.flags & FF_AF_BLOCKING) != 0) == (r >= 75 || r == 6);
    if (r != 6) continue;
    ++sixes;
    blocks = blocks && a > b && b == ff_combat_final(ff_combat_scaled(100000, strong.npc_atk_bp) / 10, 0);
  }
  test_check_true(blocks && sixes > 0);
  // the phase each spawn draws from the one xRand stream: all 64 offsets in 64 spawns, an odd one included
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfTownFight *fight = ALLOC(&ta.allocator, FfTownFight);
  *fight = (FfTownFight){.dice = 0x9102u};
  u64 phases = 0;
  for (u32 i = 0; i < 64; ++i) {
    u32 want = ft_phase(fight->dice), got = ff_town_buff_phase(fight);
    test_check_true(got == want);
    phases |= 1ull << got;
  }
  tctx_temp_allocator_end(ta);
  test_check_true(phases == UINT64_MAX && ft_phase(0x9102u) == 19 && ft_phase(0x9101u) == 38);
  // the oracle's level 8 (v15-vectors.json buffs.pang.L8): HP/MP/FP 240/67/36, then 462/86/65 with all nine
  v.character.level = 8;
  FfFighter l8 = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, &none);
  ff_combat_max_pools(&l8, &hp, &mp, &fp);
  test_check_true(hp == 240 && mp == 67 && fp == 36);
  l8 = ff_town_gear_fighter(&v.character, &v.progress, &v.gear, &all);
  ff_combat_max_pools(&l8, &hp, &mp, &fp);
  test_check_true(hp == 462 && mp == 86 && fp == 65);
}

void test_ff_town_buff_formulas(void) {
  if (is_main_thread()) ft_buff_formulas();
  lane_sync();
}

// spec 01 tests 1-6, 10, 11 and 16 through FfInput: out of reach is silent, at 31.9 m the nine land, the same request
// twice back to back and once 60,000 ticks on renew the time without adding again, Quickstep runs the mover 1.16 times as
// far, and all nine expire on the first 64-tick check at or after the renewed clock's end with the hit points above
// the maximum until their next write
void test_ff_town_buff_pang(void) {
  local_shared FtSim *s;
  local_shared i32 npc;
  local_shared v3 far, near, ahead, turn;
  local_shared u32 seq, start, expire;
  local_shared NetTick run_tick;
  if (is_main_thread()) {
    s = ft_create(NULL);
    // setup: the xRand stream at a known word, so this avatar's ProcessBuff phase is 19
    ecs_resource_get_mut(s->sw, FfTownFight)->dice = 0x9102u;
    ft_client_open(s, 0, 9101u, 0x9101ull);
    npc = ft_npc(FT_HELPER);
    test_check_true(npc >= 0 && ff_town_npc_close(s->sw, (u32)npc, FF_MMI_NPC_BUFF, ff_npcs[npc].position));
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(npc));
  if (is_main_thread()) test_check_true(ft_spots(s, npc, 33.0f, 31.9f, &far, &near));
  lane_sync();
  // 1
  ft_walk(s, 0, far);
  if (is_main_thread()) {
    f32 d = ft_npc_distance(s, 0, npc);
    v3 p = FT_SERVER(s, 0, FfBody)->pos;
    log_info("Flaris buff: asking % m from the Buff Pang at %,%,% for %,%,%", fmt_f32(d), fmt_f32(p.x), fmt_f32(p.y), fmt_f32(p.z),
             fmt_f32(far.x), fmt_f32(far.y), fmt_f32(far.z));
    test_check_true(d > 32.5f && d < 34.0f);
    seq = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    test_check_true(feed->ack == s->c[0].asks.seq && feed->seq == seq && !feed->refused);
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && FT_CLIENT(s, 0, FfBuffs)->count == 0);
  }
  lane_sync();
  // 2-5
  ft_walk(s, 0, near);
  local_shared FfCharacter before;
  if (is_main_thread()) {
    f32 d = ft_npc_distance(s, 0, npc);
    log_info("Flaris buff: asking % m from the Buff Pang", fmt_f32(d));
    test_check_true(d > 31.0f && d < 32.0f);
    seq = FT_SERVER(s, 0, FfFeed)->seq;
    before = *FT_SERVER(s, 0, FfCharacter);
    test_check_true(before.hp == 230 && before.max_hp == 230);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b->count == 9 && ft_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_BUFF) == 9);
    for (u32 i = 0; i < 9; ++i)
      test_check_true(b->skill[i] == ft_buff((CString)ft_pang[i]) && b->level[i] == 7 && b->total[i] == FT_BUFF_TICKS && b->start[i] == b->start[0]);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfBuffs), b, sizeof *b) == 0);
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(c->max_hp == 450 && c->hp == before.hp && FT_CLIENT(s, 0, FfCharacter)->max_hp == 450);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 22 && ff_fighter_stat(&f, 1) == 29 && ff_fighter_stat(&f, 2) == 22 && ff_fighter_stat(&f, 3) == 22);
    test_check_true(ff_combat_attack_speed(&f) == ft_v15_attack_speed(22, 1, 0.64f, 240));
    // the buff window: the nine from the owner's snapshot, timed from their start at the tick the client predicts
    const FfTownSeen *view = &s->c[0].view;
    f32 fraction;
    NetTick shown = netcode_client_server_tick(s->c[0].cl, &fraction);
    FfTownBuffView v = ff_town_buff_view(&view->said.buffs, shown);
    test_check_true(v.count == 9 && shown >= b->start[0]);
    for (u32 i = 0; i < 9; ++i)
      test_check_true(v.row[i]->id == b->skill[i] && v.remaining_ms[i] == (u32)((u64)(b->start[0] + FT_BUFF_TICKS - shown) * 1000 / 60) &&
                      v.remaining_ms[i] > 3590000u && v.remaining_ms[i] <= 3600000u);
    test_check_true(cstr_equal((CString)v.row[2]->name, "Haste") && cstr_equal((CString)v.row[0]->name, "Patience"));
    // the character panel from the same snapshot over the gear it wears: GetStr..GetInt 22/29/22/22, the attack and
    // defense they give, the server's 230 of 450
    local_shared FfPlay shown_play, plain_play;
    i32 bonus[4] = {0}, plain_bonus[4] = {0};
    FfBuffs none = {0};
    FfItems worn;
    ff_town_items_load(&worn, &view->said.purse, &view->said.bank, &view->said.gear);
    shown_play = (FfPlay){.remote = true}, plain_play = (FfPlay){.remote = true};
    ff_town_play_gear(&shown_play, bonus, &worn);
    ff_town_play_gear(&plain_play, plain_bonus, &worn);
    ff_town_play_character(&shown_play, bonus, &view->said.character, &view->said.progress, &view->said.buffs);
    ff_town_play_character(&plain_play, plain_bonus, &view->said.character, &view->said.progress, &none);
    test_check_true(ff_play_stat(&shown_play, 0) == 22 && ff_play_stat(&shown_play, 1) == 29 && ff_play_stat(&shown_play, 2) == 22 &&
                    ff_play_stat(&shown_play, 3) == 22 && ff_play_stat(&plain_play, 0) == 15);
    log_info("Flaris buff panel: attack %-% defense % (unbuffed %-% %)", fmt_i32(shown_play.attack_min), fmt_i32(shown_play.attack_max),
             fmt_i32(shown_play.defense), fmt_i32(plain_play.attack_min), fmt_i32(plain_play.attack_max), fmt_i32(plain_play.defense));
    test_check_true(shown_play.attack_min > plain_play.attack_min && shown_play.attack_max > plain_play.attack_max &&
                    shown_play.defense > plain_play.defense);
    test_check_true(shown_play.hp == 230 && shown_play.max_hp == 450 && shown_play.max_mp > plain_play.max_mp);
    seq = FT_SERVER(s, 0, FfFeed)->seq;
    start = b->start[0];
    // 16: the request's consumed sequence delivered again
    FfTownAsks *q = &s->c[0].asks;
    u32 at = (q->first + q->count) % ARRAY_SIZE(q->op);
    test_check_true(!q->count && q->seq == FT_SERVER(s, 0, FfFeed)->ack);
    q->request[at] = q->seq, q->op[at] = FF_REQ_NPC_BUFF, q->a[at] = (u32)npc, q->b[at] = q->c[at] = q->d[at] = 0, ++q->count;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(FT_SERVER(s, 0, FfFeed)->seq == seq && !s->c[0].asks.count && b->count == 9 && b->start[0] == start);
  }
  lane_sync();
  // and a fresh one: a refresh, once
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(FT_SERVER(s, 0, FfFeed)->seq == seq + 9 && ft_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_BUFF) == 9);
    test_check_true(b->count == 9 && b->start[0] > start && FT_SERVER(s, 0, FfCharacter)->max_hp == 450);
    for (u32 i = 0; i < 9; ++i) test_check_true(b->total[i] == FT_BUFF_TICKS && b->start[i] == b->start[0]);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 22 && f.adj_speed == 16);
    start = b->start[0];
  }
  lane_sync();
  // 10: 1,000,000 ms on, 2,600,000 left: max(3,600,000, 2,600,000) and a new clock, nothing added twice
  ft_run_to(s, start + 60000u);
  if (is_main_thread()) test_check_true(ff_town_buff_left(FT_SERVER(s, 0, FfBuffs), 0, ft_tick(s)) == FT_BUFF_TICKS - 60000u);
  lane_sync();
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b->count == 9 && b->start[0] > start + 60000u && b->total[0] == FT_BUFF_TICKS);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 22 && ff_fighter_stat(&f, 1) == 29 && FT_SERVER(s, 0, FfCharacter)->max_hp == 450);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfBuffs), b, sizeof *b) == 0);
    f32 fraction;
    FfTownBuffView v = ff_town_buff_view(&s->c[0].view.said.buffs, netcode_client_server_tick(s->c[0].cl, &fraction));
    test_check_true(v.count == 9 && v.remaining_ms[0] > 3590000u && v.remaining_ms[8] == v.remaining_ms[0]);
    start = b->start[0];
    // 11's tick from the pinned phase, not the avatar's: the first (tick + 19) % 64 == 0 at or after the end
    expire = ft_check_at(start + FT_BUFF_TICKS, 19);
    test_check_true((expire + 19) % 64 == 0 && expire >= start + FT_BUFF_TICKS && expire <= start + FT_BUFF_TICKS + 63u);
  }
  lane_sync();
  // 6: on the straight, level ground before the start (test_ff_town_motion's)
  ft_walk(s, 0, ff_play_start);
  if (is_main_thread()) {
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    ahead = (v3){0};
    for (i32 d = 0; d < 32 && !ahead.x; ++d) {
      v3 to = {at.x + 20.0f * m_cosf((f32)d * M_PI / 16.0f), 0, at.z + 20.0f * m_sinf((f32)d * M_PI / 16.0f)};
      f32 y0, y1;
      if (ft_clear(at, to, true) && ft_stand(at, &y0) && ft_stand(to, &y1) && m_absf(y1 - y0) < 0.05f) ahead = to;
    }
    test_check_true(ahead.x != 0);
    turn = v3_add(at, v3_scale(v3_sub(ahead, at), 0.05f));
  }
  lane_sync();
  ft_walk(s, 0, turn);
  if (is_main_thread()) s->c[0].going = false, s->c[0].keys = FF_KEY_AHEAD;
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) run_tick = ft_tick(s), ahead = FT_SERVER(s, 0, FfBody)->pos;
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    NetTick last = ft_tick(s);
    f32 seconds = (f32)((u64)last * 25 / 24 - (u64)run_tick * 25 / 24) * FF_STEP_SECONDS;
    v3 to = FT_SERVER(s, 0, FfBody)->pos;
    f32 speed = m_sqrtf((to.x - ahead.x) * (to.x - ahead.x) + (to.z - ahead.z) * (to.z - ahead.z)) / seconds;
    log_info("Flaris buff: Quickstep runs % m/s", fmt_f32(speed));
    test_check_true(m_absf(speed - 6.256f * 1.16f) < 0.06f);
    s->c[0].keys = 0;
  }
  lane_sync();
  // 11: still held one tick before the check, gone on it
  ft_run_to(s, expire - 1u);
  if (is_main_thread()) {
    test_check_true(ft_tick(s) == expire - 1u && FT_SERVER(s, 0, FfBuffs)->count == 9);
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(c->hp == 450 && c->max_hp == 450);
    // setup: MP and FP above the unbuffed maxima, as oracle §7 saw them at death (82 of 63, 61 of 32)
    FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
    g->mp = 82, g->fp = 61;
  }
  lane_sync();
  ft_run_to(s, expire);
  if (is_main_thread()) {
    test_check_true(ft_tick(s) == expire && FT_SERVER(s, 0, FfBuffs)->count == 0);
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    test_check_true(c->hp == 450 && c->max_hp == 230 && FT_SERVER(s, 0, FfProgress)->mp == 82 && FT_SERVER(s, 0, FfProgress)->fp == 61);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 15 && ff_fighter_stat(&f, 1) == 15 && ff_fighter_stat(&f, 2) == 15 && ff_fighter_stat(&f, 3) == 15);
    test_check_true(ff_combat_attack_speed(&f) == ft_v15_attack_speed(15, 1, 0.64f, 0) && ff_town_run_speed(FT_SERVER(s, 0, FfBuffs)) == 0.1f);
    // an inventory change that touches nothing else
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->penya += 5;
  }
  lane_sync();
  ft_run(s, 20);
  if (is_main_thread()) {
    // the client shows the server's pools as they are, through the bag's own refresh of the maxima (ff_town_play_gear)
    const FfTownSeen *view = &s->c[0].view;
    test_check_true(view->said.buffs.count == 0 && view->said.purse.penya == FT_SERVER(s, 0, FfPurse)->penya);
    local_shared FfPlay shown_play;
    const i32 bonus[4] = {0};
    shown_play = (FfPlay){.remote = true};
    ff_town_play_character(&shown_play, bonus, &view->said.character, &view->said.progress, &view->said.buffs);
    ff_play_pools(&shown_play, false);
    log_info("Flaris buff: shown % of %, % of %, % of %", fmt_i32(shown_play.hp), fmt_i32(shown_play.max_hp), fmt_i32(shown_play.mp),
             fmt_i32(shown_play.max_mp), fmt_i32(shown_play.fp), fmt_i32(shown_play.max_fp));
    test_check_true(shown_play.hp == 450 && shown_play.max_hp == 230 && shown_play.mp == 82 && shown_play.fp == 61);
    test_check_true(shown_play.max_mp < 82 && shown_play.max_fp < 61 && ff_play_stat(&shown_play, 0) == 15);
    f32 fraction;
    test_check_true(ff_town_buff_view(&view->said.buffs, netcode_client_server_tick(s->c[0].cl, &fraction)).count == 0);
  }
  lane_sync();
  ft_run(s, 4 * 60);
  if (is_main_thread()) {
    // the standing recovery's SetPointParam clamps them (MoverParam.cpp:892-903)
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 230 && FT_CLIENT(s, 0, FfCharacter)->hp == 230);
    test_check_true(FT_CLIENT(s, 0, FfBuffs)->count == 0 && FT_CLIENT(s, 0, FfCharacter)->max_hp == 230);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 01 tests 12-14: a level-61 character reads nine TID_GAME_NPCBUFF_LEVELLIMIT lines with the rows' range and gains
// nothing; an index naming no NPC is acknowledged and changes nothing; beside the Buff Pang an event's MaFl_Helper, asked
// by its own index with the Pang's Haste held, refuses its event Haste (TID_GAME_NPCBUFF_FAILED, by name) and casts its
// other three, a helper of that character without the buff menu casts nothing, and the Pang's index casts only the
// Pang's rows; death takes every buff
void test_ff_town_buff_refusals(void) {
  local_shared FtSim *s;
  local_shared i32 npc;
  local_shared v3 near;
  local_shared u32 seq, seen;
  local_shared FfCharacter before;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9201u, 0x9201ull);
    npc = ft_npc(FT_HELPER);
    test_check_true(npc >= 0);
    near = ft_at_npc(npc);
    // an event's MaFl_Helper three metres from the Pang, offering MMI_NPC_BUFF as character.inc gives it, and beside it
    // an instant banker (MaFl_InstantBank), whose character offers no buff menu; the Pang stays where the town has it
    test_check_true(ff_town_event_npc(s->sw, "MaFl_Helper", v3_add(ff_npcs[npc].position, (v3){0.0f, 0.0f, 3.0f})));
    test_check_true(ff_town_event_npc(s->sw, "MaFl_InstantBank", v3_add(ff_npcs[npc].position, (v3){1.5f, 0.0f, 3.0f})));
    test_check_true(ff_town_npc_close(s->sw, FF_NPC_COUNT, FF_MMI_NPC_BUFF, near) && !ff_town_npc_close(s->sw, FF_NPC_COUNT + 1, FF_MMI_NPC_BUFF, near));
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, near);
  if (is_main_thread()) {
    // setup: level 61, past the rows' 1-60
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 61;
    seq = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) before = *FT_SERVER(s, 0, FfCharacter), seen = s->c[0].view.said.feed.seq;
  lane_sync();
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    test_check_true(feed->seq == seq + 9 && ft_feed_count(feed, seq, FF_FEED_BUFF_LEVEL) == 9);
    for (u32 i = 0; i < 9; ++i) test_check_true(feed->a[(seq + i) % FF_TOWN_FEED] == ft_buff((CString)ft_pang[i]));
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && FT_CLIENT(s, 0, FfBuffs)->count == 0);
    test_check_true(memcmp(FT_SERVER(s, 0, FfCharacter), &before, sizeof before) == 0);
    // what the client shows of the entries it received, in order
    const FfFeed *heard = &s->c[0].view.said.feed;
    test_check_true(heard->seq == seen + 9);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    for (u32 n = seen; n < heard->seq; ++n) {
      u32 at = n % FF_TOWN_FEED;
      String line = ff_town_buff_said(&ta.allocator, heard->kind[at], heard->a[at], heard->b[at]);
      test_check_true(heard->a[at] == ft_buff((CString)ft_pang[n - seen]) && str_equal(line, STR_FROM_CSTR("Only level 1~60 character can get buffs.")));
    }
    tctx_temp_allocator_end(ta);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 1;
    seq = feed->seq;
  }
  lane_sync();
  // no NPC at this index: the request is acknowledged, nothing is said and nothing changes
  ft_ask(s, 0, FF_REQ_NPC_BUFF, FF_NPC_COUNT + 5u, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    test_check_true(feed->ack == s->c[0].asks.seq && !feed->refused && feed->seq == seq && FT_SERVER(s, 0, FfBuffs)->count == 0);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_NPC_BUFF, UINT32_MAX, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    test_check_true(feed->ack == s->c[0].asks.seq && !feed->refused && feed->seq == seq && FT_SERVER(s, 0, FfBuffs)->count == 0);
  }
  lane_sync();
  // the Pang's index: its nine, none of the helper's
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b->count == 9 && ff_town_buff_held(b, ft_buff("SI_ASS_CHEER_HASTE")) && !ff_town_buff_held(b, ft_buff("SI_GEN_EVE_QUICKSTEP")));
    seq = FT_SERVER(s, 0, FfFeed)->seq, seen = s->c[0].view.said.feed.seq;
  }
  lane_sync();
  // 13: the helper's index while the Pang's nine are held: each of its four rows has its Assist buff held, so each is
  // refused by name and nothing is cast
  ft_ask(s, 0, FF_REQ_NPC_BUFF, FF_NPC_COUNT, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    test_check_true(ft_feed_count(feed, seq, FF_FEED_BUFF_FAILED) == 4 && feed->seq == seq + 4 && FT_SERVER(s, 0, FfBuffs)->count == 9);
    static const char *const refused[4] = {"You cannot use Quick Step (Event) right now.", "You cannot use Haste (Event) right now.",
                                           "You cannot use Heap Up (Event) right now.", "You cannot use Accuracy (Event) right now."};
    const FfFeed *heard = &s->c[0].view.said.feed;
    test_check_true(heard->seq == seen + 4);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    for (u32 n = seen; n < heard->seq; ++n) {
      u32 at = n % FF_TOWN_FEED;
      test_check_true(heard->kind[at] == FF_FEED_BUFF_FAILED &&
                      str_equal(ff_town_buff_said(&ta.allocator, heard->kind[at], heard->a[at], heard->b[at]), cstr_to_str(refused[n - seen])));
    }
    tctx_temp_allocator_end(ta);
    // setup: of the Pang's nine only Haste still held
    EcsEntity e = ft_avatar(s, 0);
    FfBuffs *b = ecs_component_get_mut(s->sw, e, FfBuffs);
    *b = ft_buffs_of(&ft_pang[2], 1);
    b->start[0] = ft_tick(s);
    ff_town_max_hp(ecs_component_get_mut(s->sw, e, FfCharacter), FT_SERVER(s, 0, FfProgress), FT_SERVER(s, 0, FfGear), b);
    seq = feed->seq, seen = heard->seq;
  }
  lane_sync();
  ft_run(s, 10);
  // the helper without the menu casts nothing, though its character's rows would land three
  ft_ask(s, 0, FF_REQ_NPC_BUFF, FF_NPC_COUNT + 1u, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    test_check_true(feed->ack == s->c[0].asks.seq && !feed->refused && feed->seq == seq && FT_SERVER(s, 0, FfBuffs)->count == 1);
  }
  lane_sync();
  // and the one with it, with only Haste held: its event Haste is refused, the other three land
  ft_ask(s, 0, FF_REQ_NPC_BUFF, FF_NPC_COUNT, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *feed = FT_SERVER(s, 0, FfFeed);
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(ft_feed_count(feed, seq, FF_FEED_BUFF_FAILED) == 1 && ft_feed_count(feed, seq, FF_FEED_BUFF) == 3 && feed->seq == seq + 4);
    test_check_true(b->count == 4 && ff_town_buff_held(b, ft_buff("SI_GEN_EVE_QUICKSTEP")) && !ff_town_buff_held(b, ft_buff("SI_GEN_EVE_HASTE")));
    test_check_true(memcmp(FT_CLIENT(s, 0, FfBuffs), b, sizeof *b) == 0);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(f.adj_speed == 15 && f.adj_sta == 10 && f.adj_hitrate == 10 && f.adj_attack_speed == 240);
    const FfFeed *heard = &s->c[0].view.said.feed;
    u32 failed = 0;
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    for (u32 n = seen; n < heard->seq; ++n) {
      u32 at = n % FF_TOWN_FEED;
      if (heard->kind[at] != FF_FEED_BUFF_FAILED) continue;
      ++failed;
      test_check_true(str_equal(ff_town_buff_said(&ta.allocator, heard->kind[at], heard->a[at], heard->b[at]),
                                STR_FROM_CSTR("You cannot use Haste (Event) right now.")));
    }
    tctx_temp_allocator_end(ta);
    test_check_true(failed == 1 && heard->seq == seen + 4);
  }
  lane_sync();
  // 14
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 9 + 3);
  lane_sync();
  if (is_main_thread()) {
    // a monster's hit frame on the next tick takes every hit point left (ff_town_struck)
    FfMobBrain *b = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[0], FfMobBrain);
    b->landed_on = ft_avatar(s, 0), b->landed_tick = net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0) + 1;
    b->landed_damage = 100000, b->landed_flags = FF_AF_GENERIC;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && FT_CLIENT(s, 0, FfBuffs)->count == 0);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 15 && ff_fighter_stat(&f, 1) == 15 && ff_fighter_stat(&f, 2) == 15 && ff_fighter_stat(&f, 3) == 15);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->max_hp == 230 && FT_CLIENT(s, 0, FfCharacter)->max_hp == 230);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 01 test 15: a character leaves 600,000 ms after the cast and comes back ten minutes later with 3,000,000 ms
// (180,000 ticks) still on each buff and its parameters on; again from the roster file after a restart; and the nine
// expire 180,000 ticks after that return
void test_ff_town_buff_roster(void) {
  local_shared FtSim *s;
  local_shared CString path;
  local_shared i32 npc;
  local_shared v3 near;
  local_shared u32 start, left, expire;
  const u64 guest = 0x9301ull;
  if (is_main_thread()) {
    path = "out/ff_town_buff_roster.hzt";
    ft_roster_clear(path);
    s = ft_create(path);
    ecs_resource_get_mut(s->sw, FfTownFight)->dice = 0x9101u;
    ft_client_open(s, 0, 9301u, guest);
    npc = ft_npc(FT_HELPER);
    test_check_true(npc >= 0);
    near = ft_at_npc(npc);
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, near);
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 9);
    start = FT_SERVER(s, 0, FfBuffs)->start[0];
  }
  lane_sync();
  ft_run_to(s, start + 36000u - 1u);
  if (is_main_thread()) ft_client_leave(s, 0);
  lane_sync();
  ft_run(s, 2);
  if (is_main_thread()) {
    ecs_entity_destroy(s->sw, s->c[0].conn_entity);
    const FfRoster *r = ecs_resource_get(s->sw, FfRoster);
    const FfTownSave *v = &r->saves[0];
    test_check_true(r->count == 1 && !v->live && v->buffs_paused && v->buffs.count == 9);
    left = v->buffs.total[0];
    log_info("Flaris buff: % ticks left at the leave", fmt_u32(left));
    test_check_true(left <= 180000u && left >= 179998u);
    for (u32 i = 0; i < 9; ++i) test_check_true(v->buffs.total[i] == left);
  }
  lane_sync();
  // ten minutes away
  ft_run(s, 36000);
  if (is_main_thread()) ft_client_open(s, 0, 9302u, guest);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b->count == 9 && b->total[0] == left && ff_town_buff_left(b, 0, ft_tick(s)) > left - 70u);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfBuffs), b, sizeof *b) == 0);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 22 && FT_SERVER(s, 0, FfCharacter)->max_hp == 450);
    // the window after the return: the time left at the leave, counting down from the rejoin
    f32 fraction;
    NetTick shown = netcode_client_server_tick(s->c[0].cl, &fraction);
    FfTownBuffView v = ff_town_buff_view(&s->c[0].view.said.buffs, shown);
    test_check_true(v.count == 9 && v.remaining_ms[0] == (u32)((u64)(b->start[0] + left - shown) * 1000 / 60) &&
                    v.remaining_ms[0] <= left * 1000u / 60u && v.remaining_ms[0] > left * 1000u / 60u - 3000u);
    // the quiet reconnect drew the stream's next phase, not the first one again
    test_check_true(FT_SERVER(s, 0, FfAvatar)->buff_phase == ft_phase(0x9101u * 1103515245u + 12345u) && ft_phase(0x9101u) == 38 &&
                    ft_phase(0x9101u * 1103515245u + 12345u) == 39);
  }
  lane_sync();
  // the server stops and starts again from the file
  ft_leave(s, 0);
  if (is_main_thread()) {
    left = ecs_resource_get(s->sw, FfRoster)->saves[0].buffs.total[0];
    ft_destroy(s);
    s = ft_create(path);
    ecs_resource_get_mut(s->sw, FfTownFight)->dice = 0x9104u;
    ft_client_open(s, 0, 9303u, guest);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b->count == 9 && b->total[0] == left && left > 179800u);
    test_check_true(memcmp(FT_CLIENT(s, 0, FfBuffs), b, sizeof *b) == 0);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(ff_fighter_stat(&f, 0) == 22 && ff_fighter_stat(&f, 1) == 29 && FT_SERVER(s, 0, FfCharacter)->max_hp == 450);
    start = b->start[0];
    // the check at the restarted server's pinned phase 45
    expire = ft_check_at(start + left, 45);
    test_check_true(ft_phase(0x9104u) == 45 && (expire + 45) % 64 == 0 && expire >= start + left);
  }
  lane_sync();
  ft_run_to(s, expire - 1u);
  if (is_main_thread()) test_check_true(ft_tick(s) == expire - 1u && FT_SERVER(s, 0, FfBuffs)->count == 9);
  lane_sync();
  ft_run_to(s, expire);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && FT_SERVER(s, 0, FfCharacter)->max_hp == 230);
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}

// the roster's buffs as the file holds them: a v5 file loads with none and is written back as v7; a file naming one
// skill twice is damaged (CBuffMgr's map holds one per skill, buff.cpp:659-675), so the server starts from its .bak and
// keeps the file as .bad; a remaining time past an hour comes back as 216,000 ticks
void test_ff_town_buff_roster_file(void) {
  local_shared FtSim *s;
  local_shared CString path;
  local_shared i32 npc;
  const u64 guest = 0x9401ull;
  if (is_main_thread()) {
    path = "out/ff_town_buff_roster_file.hzt";
    ft_roster_clear(path);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_parse(&disk, "tests/fixtures/roster-v4-import.hzt") == FF_ROSTER_OK && disk.count == 1);
    test_check_true(disk.saves[0].buffs.count == 0 && disk.saves[0].character.level == 2);
    disk.due = true;
    test_check_true(ff_town_roster_write(&disk, 0));
    PlatformFileData f = os_read_file(path, &ta.allocator);
    test_check_true(f.success &&
                    str_starts_with(STR(f.buffer, f.buffer_len), STR_FROM_CSTR("type FfRosterFile\nversion 8\n")));
    FfRoster again = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_parse(&again, path) == FF_ROSTER_OK && again.count == 1 && again.saves[0].buffs.count == 0 &&
                    again.saves[0].character.level == 2 && again.saves[0].purse.penya == 125);
    tctx_temp_allocator_end(ta);
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 9401u, guest);
    npc = ft_npc(FT_HELPER);
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(npc));
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  ft_leave(s, 0);
  if (is_main_thread()) {
    test_check_true(ecs_resource_get(s->sw, FfRoster)->saves[0].buffs.count == 9);
    ft_destroy(s);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    // the writer's own file, generated again with the second buff's skill made the first's: two records for Patience
    PlatformFileData good = os_read_file(path, &ta.allocator);
    FfRosterFile *file = ALLOC(&ta.allocator, FfRosterFile);
    u32 version = 0;
    test_check_true(good.success && hzt_read_file(STR(good.buffer, good.buffer_len), &FfRosterFile_typeinfo, file, &version, NULL) &&
                    version == FF_TOWN_ROSTER_VERSION && file->characters.len == 1 &&
                    file->characters.items[0].buffs.len == 9);
    file->characters.items[0].buffs.items[1].skill = file->characters.items[0].buffs.items[0].skill;
    StringBuilder sb = sb_create(4096, &ta.allocator);
    hzt_write_file_generated(&sb, &FfRosterFile_typeinfo, file, FF_TOWN_ROSTER_VERSION);
    test_check_true(os_write_file_atomic(path, (const u8 *)sb_get(&sb), sb_length(&sb), 0) == OS_WRITE_OK);
    FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_parse(&disk, path) != FF_ROSTER_OK);
    s = ft_create(path);
    CString bad = str_to_cstr(str_format(&ta.allocator, "%.bad", fmt_cstr(path)), &ta.allocator);
    test_check_true(s != NULL && os_file_exists(bad));
    const FfTownSave *kept = &ecs_resource_get(s->sw, FfRoster)->saves[0];
    test_check_true(kept->buffs.count == 9 && kept->buffs.skill[0] != kept->buffs.skill[1]);
    tctx_temp_allocator_end(ta);
  }
  lane_sync();
  if (is_main_thread()) {
    ft_destroy(s);
    // an hour and more left on Patience
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_read(&disk, &ta.allocator) && disk.count == 1 && disk.saves[0].buffs.count == 9);
    os_file_lock_release(&disk.lock);
    disk.saves[0].buffs.total[0] = 999999999u, disk.due = true;
    test_check_true(ff_town_roster_write(&disk, 0));
    tctx_temp_allocator_end(ta);
    s = ft_create(path);
    ft_client_open(s, 0, 9402u, guest);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b && b->count == 9 && b->total[0] == 216000u && b->total[1] <= 216000u && b->total[1] > 215000u);
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}


// every lane: ticks until the server's avatar starts a swing past the count it had
hz_internal void ft_swing_started(FtSim *s, u32 swings) {
  for (u32 n = 0; n < 90; ++n) {
    local_shared b32 started;
    ft_run(s, 1);
    if (is_main_thread()) started = FT_SERVER(s, 0, FfStride)->swings != swings;
    lane_sync();
    if (started) break;
  }
}

// spec 01 tests 6 and 11 on the consumers, the nine cast through FfInput: ProcessBuff runs before the mover and the
// swing clock (Mover.cpp:3786-3807, 3862), so on the check tick a running avatar already runs at its own speed, and a
// running ATKn advances at its own attack speed from where it stands, cursor, hold and markers kept (:3084-3097), and one
// chained then starts at it. The owner's prediction matches the server tick for tick, through a receipt it hears late
// and a removal it cannot foresee, once the snapshots that settle them arrive
void test_ff_town_buff_clocks(void) {
  local_shared FtSim *s;
  local_shared FtWitness *w;
  local_shared i32 npc, mob;
  local_shared u32 serial, expire, granted, resumed, held, agree, swings;
  local_shared u32 compared[2], straddle;
  local_shared b32 matched;
  local_shared v3 from, to, ahead, turn, track[4];
  local_shared f32 hasted, plain;
  local_shared FfStride prev;
  if (is_main_thread()) {
    s = ft_create(NULL);
    // setup: the xRand stream at a known word, so this avatar's ProcessBuff phase is 7
    ecs_resource_get_mut(s->sw, FfTownFight)->dice = 0x9106u;
    ft_client_open(s, 0, 9501u, 0x9501ull);
    npc = ft_npc(FT_HELPER);
    test_check_true(npc >= 0 && ft_phase(0x9106u) == 7);
    w = ALLOC(&s->a, FtWitness);
    mem_zero(w, sizeof *w);
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(npc));
  if (is_main_thread()) test_check_true(ft_spots(s, npc, 2.0f, 31.0f, &from, &to));
  lane_sync();
  ft_walk(s, 0, from);
  // the receipt, heard late: the cast lands while the owner runs and no snapshot reaches it
  if (is_main_thread()) {
    s->c[0].goal = to, s->c[0].going = true, ++s->c[0].click;
    s->drop_snapshots = true;
    ff_town_ask(&s->c[0].asks, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  }
  lane_sync();
  ft_run_witnessed(s, 40, w);
  if (is_main_thread()) {
    const FfBuffs *b = FT_SERVER(s, 0, FfBuffs);
    test_check_true(b->count == 9 && FT_CLIENT(s, 0, FfBuffs)->count == 0);
    granted = b->start[0], resumed = ft_tick(s);
    // setup: the pools at their new maxima, so the server's standing recovery (which the owner does not predict) writes
    // nothing while the prediction is compared
    EcsEntity e = ft_avatar(s, 0);
    FfFighter f = ft_server_fighter(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    ff_combat_max_pools(&f, &c->max_hp, &g->mp, &g->fp);
    c->hp = c->max_hp;
    ft_witnessed(w, granted + 1, resumed, &held, &agree);
    log_info("Flaris buff clocks: receipt unheard % of % predicted ticks right", fmt_u32(agree), fmt_u32(held));
    test_check_true(held > 10 && agree < held);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run_witnessed(s, 90, w);
  if (is_main_thread()) {
    // still running: the arrival is the server's ff_town_arrival alone
    ft_witnessed(w, resumed + 15u, ft_tick(s), &held, &agree);
    log_info("Flaris buff clocks: receipt settled % of % predicted ticks right", fmt_u32(agree), fmt_u32(held));
    test_check_true(held >= 15 && agree == held && FT_CLIENT(s, 0, FfBuffs)->count == 9);
  }
  lane_sync();
  // the removal while running straight on level ground before the start (test_ff_town_motion's)
  ft_walk(s, 0, ff_play_start);
  if (is_main_thread()) {
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    ahead = (v3){0};
    for (i32 d = 0; d < 32 && !ahead.x; ++d) {
      v3 p = {at.x + 30.0f * m_cosf((f32)d * M_PI / 16.0f), 0, at.z + 30.0f * m_sinf((f32)d * M_PI / 16.0f)};
      f32 y0, y1;
      if (ft_clear(at, p, true) && ft_stand(at, &y0) && ft_stand(p, &y1) && m_absf(y1 - y0) < 0.05f) ahead = p;
    }
    test_check_true(ahead.x != 0);
    turn = v3_add(at, v3_scale(v3_sub(ahead, at), 0.05f));
  }
  lane_sync();
  ft_walk(s, 0, turn);
  if (is_main_thread()) {
    s->c[0].going = false, s->c[0].keys = FF_KEY_AHEAD;
    // setup: the nine end within the run, on a check of phase 7
    expire = ft_check_at(ft_tick(s) + 64u, 7);
    FfBuffs *b = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBuffs);
    for (u32 i = 0; i < b->count; ++i) b->total[i] = expire - b->start[i];
  }
  lane_sync();
  for (u32 n = 0; n < 600; ++n) {
    local_shared b32 done;
    ft_run(s, 1);
    if (is_main_thread()) {
      NetTick t = ft_tick(s);
      ft_witness(s, 0, w);
      if (t + 5u == expire) s->drop_snapshots = true;
      if (t == expire + 15u) s->drop_snapshots = false, resumed = t;
      if (t + 2u >= expire && t <= expire + 1u) track[t + 2u - expire] = FT_SERVER(s, 0, FfBody)->pos;
      done = t >= expire + 60u;
    }
    lane_sync();
    if (done) break;
  }
  if (is_main_thread()) {
    s->c[0].keys = 0;
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && FT_CLIENT(s, 0, FfBuffs)->count == 0);
    // the server's own run: Quickstep up to the tick before the check, its speed on it
    f32 moved[3];
    for (u32 k = 0; k < 3; ++k) {
      f32 dx = track[k + 1].x - track[k].x, dz = track[k + 1].z - track[k].z;
      moved[k] = m_sqrtf(dx * dx + dz * dz);
    }
    log_info("Flaris buff clocks: % % % m on ticks %..%", fmt_f32(moved[0]), fmt_f32(moved[1]), fmt_f32(moved[2]),
             fmt_u32(expire - 1u), fmt_u32(expire + 1u));
    test_check_true(m_absf(moved[0] - (f32)ff_town_steps(expire - 1u) * 0.116f) < 0.002f);
    test_check_true(m_absf(moved[1] - (f32)ff_town_steps(expire) * 0.1f) < 0.002f);
    test_check_true(m_absf(moved[2] - (f32)ff_town_steps(expire + 1u) * 0.1f) < 0.002f);
    // the owner predicted the buffed run exactly, could not foresee the check, and was exact again once reconciled
    ft_witnessed(w, expire - 50u, expire - 6u, &held, &agree);
    log_info("Flaris buff clocks: Quickstep % of % predicted ticks right", fmt_u32(agree), fmt_u32(held));
    test_check_true(held > 35 && agree == held);
    ft_witnessed(w, expire, resumed, &held, &agree);
    log_info("Flaris buff clocks: removal unheard % of % predicted ticks right", fmt_u32(agree), fmt_u32(held));
    test_check_true(held > 10 && agree < held);
    ft_witnessed(w, resumed + 20u, resumed + 40u, &held, &agree);
    log_info("Flaris buff clocks: removal settled % of % predicted ticks right", fmt_u32(agree), fmt_u32(held));
    test_check_true(held >= 15 && agree == held);
  }
  lane_sync();
  // Haste on an input-started basic attack, then its removal mid-swing
  ft_walk(s, 0, ft_at_npc(npc));
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 9);
    mob = ft_mob_resting(s, 0, ff_npcs[npc].position);
    test_check_true(mob >= 0);
    serial = ft_mob_get(s->sw, (u32)mob)->serial;
    // setup: a mob that outlives the test, and level 12 so a held attack chains ATK2 to ATK4
    ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob)->hp = 1000000;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 12;
    to = ft_mob_get(s->sw, (u32)mob)->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(to, (v3){1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) {
    FfFighter f = ft_server_fighter(s, 0);
    hasted = ff_combat_attack_speed(&f), plain = ft_v15_attack_speed(15, 12, 0.64f, 0);
    test_check_true(hasted == ft_v15_attack_speed(22, 12, 0.64f, 240) && hasted > plain);
    s->c[0].keys = FF_KEY_CHAIN;
    swings = FT_SERVER(s, 0, FfStride)->swings;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  lane_sync();
  ft_swing_started(s, swings);
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 0, FfStride);
    const FfMotionDef *clip = t->clip ? &ff_motion_defs[t->clip - 1] : NULL;
    test_check_true(t->swings == swings + 1 && clip && (t->flags & FF_STRIDE_SWING) && !(t->flags & FF_STRIDE_SWING_SKILL));
    test_check_true(t->started_speed[swings % FF_TOWN_SWINGS] == hasted && clip && t->step == ff_swing_rate(clip->rate, hasted));
    // setup: the nine end a few ticks into this swing, on a check of phase 7
    expire = ft_check_at(ft_tick(s) + 12u, 7);
    FfBuffs *b = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBuffs);
    for (u32 i = 0; i < b->count; ++i) b->total[i] = expire - b->start[i];
    prev = *t, matched = true, compared[0] = compared[1] = 0, straddle = 0;
  }
  lane_sync();
  for (u32 n = 0; n < 400; ++n) {
    local_shared b32 done;
    local_shared NetTick last;
    if (is_main_thread()) last = ft_tick(s);
    lane_sync();
    ft_run(s, 1);
    if (is_main_thread()) {
      NetTick tick = ft_tick(s);
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      f32 speed = tick < expire ? hasted : plain;
      if (tick == last + 1u && (prev.flags & FF_STRIDE_SWING) && !(prev.flags & FF_STRIDE_SWING_SKILL) &&
          t->releases == prev.releases && t->swings == prev.swings) {
        // the server's tick against the clip advanced at this tick's speed from the last tick's state
        FfSwing shadow = ff_town_swing_of(&prev);
        u32 contacts = prev.contacts;
        shadow.step = ff_swing_rate(ff_motion_defs[prev.clip - 1].rate, speed);
        ff_swing_step(&shadow, ft_count, &contacts);
        matched = matched && t->frame == shadow.frame && t->old == shadow.old && t->pause == shadow.pause && t->contacts == contacts;
        ++compared[tick >= expire];
        if (tick == expire) straddle += prev.frame > 0 && shadow.active;
      }
      prev = *t;
      done = tick > expire + 30u;
    }
    lane_sync();
    if (done) break;
  }
  if (is_main_thread()) {
    log_info("Flaris buff clocks: % hasted and % plain ticks against the clip, % across the check", fmt_u32(compared[0]),
             fmt_u32(compared[1]), fmt_u32(straddle));
    test_check_true(matched && compared[0] > 0 && compared[1] > 0 && straddle == 1);
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0);
    s->c[0].keys = 0;
  }
  lane_sync();
  // the removal on the very tick ATK1 lets go with the attack key held: ATK2 chains on it at the unbuffed speed. Nothing
  // else is asked, so the swing that starts is the chain's
  ft_run(s, 120);
  ft_walk(s, 0, ft_at_npc(npc));
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 9);
    // setup: the mob the first swing angered calm again, resting where it stands, and still outliving the test
    EcsEntity e = ecs_resource_get(s->sw, FfTownMobs)->entity[mob];
    FfMob *m = ecs_component_get_mut(s->sw, e, FfMob);
    FfMobBrain *b = ecs_component_get_mut(s->sw, e, FfMobBrain);
    m->hp = 1000000, m->act = FF_TOWN_ACT_IDLE, m->speed = 1, m->target = 0, m->moving = false;
    b->target = b->damaged = 0, b->returning = b->has_dest = b->arrived = b->striking = false, b->tm_move = INT64_MAX / 2;
    to = m->pos;
  }
  lane_sync();
  ft_walk(s, 0, v3_add(to, (v3){1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 0, FfStride);
    test_check_true(!(t->flags & FF_STRIDE_SWING) && !s->c[0].asks.count);
    s->c[0].keys = FF_KEY_CHAIN;
    swings = t->swings;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, (u32)mob, serial, 0, 0);
  }
  lane_sync();
  ft_swing_started(s, swings);
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 0, FfStride);
    const FfMotionDef *atk1 = ff_model_motion_def(ff_player_type, ff_player_spec.id, (CString)ff_job_specs[0].attack_motion);
    test_check_true(t->swings == swings + 1 && atk1 && t->clip == (u32)(atk1 - ff_motion_defs) + 1 && t->combo == 0 &&
                    t->started_speed[swings % FF_TOWN_SWINGS] == hasted);
    // the tick its release comes at Haste's speed: the clip run forward from this tick's state
    FfSwing shadow = ff_town_swing_of(t);
    u32 contacts = t->contacts;
    expire = ft_tick(s);
    for (b32 released = false; !released;) {
      ++expire;
      released = ff_swing_step(&shadow, ft_count, &contacts) == FF_SWING_RELEASED;
    }
    // setup: this avatar's ProcessBuff falls on that tick, and the nine end on it
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfAvatar)->buff_phase = (64u - expire % 64u) % 64u;
    FfBuffs *b = ecs_component_get_mut(s->sw, e, FfBuffs);
    for (u32 i = 0; i < b->count; ++i) b->total[i] = expire - b->start[i];
    prev = *t, straddle = 0;
  }
  lane_sync();
  for (u32 n = 0; n < 400; ++n) {
    local_shared b32 done;
    ft_run(s, 1);
    if (is_main_thread()) {
      NetTick tick = ft_tick(s);
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      if (tick + 1u == expire) {
        // one tick before: ATK1 still runs at Haste's speed and the nine are held
        test_check_true(t->swings == swings + 1 && t->combo == 0 && t->clip == prev.clip && FT_SERVER(s, 0, FfBuffs)->count == 9);
        straddle |= 1;
      }
      if (tick == expire) {
        const FfMotionDef *atk2 = ff_model_motion_def(ff_player_type, ff_player_spec.id, (CString)ff_job_specs[0].attack2_motion);
        log_info("Flaris buff clocks: ATK1 lets go on %: combo %, swings %, ATK2 at % (Haste %)", fmt_u32(tick), fmt_i32(t->combo),
                 fmt_u32(t->swings), fmt_f32(t->started_speed[(t->swings - 1) % FF_TOWN_SWINGS]), fmt_f32(hasted));
        test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && !s->c[0].asks.count && t->releases == prev.releases + 1);
        test_check_true(t->swings == swings + 2 && t->combo == 1 && atk2 && t->clip == (u32)(atk2 - ff_motion_defs) + 1);
        test_check_true(t->started_speed[(swings + 1) % FF_TOWN_SWINGS] == plain && t->step == ff_swing_rate(atk2->rate, plain));
        straddle |= 2;
      }
      done = tick >= expire;
    }
    lane_sync();
    if (done) break;
  }
  if (is_main_thread()) {
    test_check_true(straddle == 3);
    s->c[0].keys = 0;
    ft_destroy(s);
  }
  lane_sync();
}

// every lane: one request queued on client k with no waiting; its sequence number
hz_internal u32 ft_queue(FtSim *s, u32 k, u32 op, u32 a, u32 b) {
  local_shared u32 seq;
  if (is_main_thread()) {
    seq = ff_town_ask(&s->c[k].asks, op, a, b, 0, 0);
    test_check_true(seq != 0);
  }
  lane_sync();
  return seq;
}

// main lane: the server stands client k's avatar at a spot, as a revival does (ff_town_revive)
hz_internal void ft_place(FtSim *s, u32 k, v3 at) {
  EcsEntity e = ft_avatar(s, k);
  ecs_component_get_mut(s->sw, e, FfBody)->pos = at;
  ff_town_stand(ecs_component_get_mut(s->sw, e, FfStride));
  s->c[k].going = false;
}

// every lane: one server tick at a time until the server has taken request seq of client k; the ft_tick it took it on
hz_internal u32 ft_landed(FtSim *s, u32 k, u32 seq) {
  local_shared b32 done;
  local_shared u32 at;
  for (u32 n = 0; n < 120; ++n) {
    if (is_main_thread()) done = FT_SERVER(s, k, FfAvatar)->applied == seq, at = ft_tick(s);
    lane_sync();
    if (done) break;
    ft_run(s, 1);
  }
  if (is_main_thread()) test_check_true(done);
  lane_sync();
  return at;
}

// every lane: client k's PIN queued when the server is lead ticks short of tick, then the tick the server took it on
hz_internal u32 ft_pin_at(FtSim *s, u32 k, u32 tick, u32 lead, u32 op, u32 a, u32 b) {
  ft_run_to(s, tick - lead);
  return ft_landed(s, k, ft_queue(s, k, op, a, b));
}

// every lane: one tick at a time until client k plays a character again; the tick it did
hz_internal u32 ft_rejoined(FtSim *s, u32 k) {
  local_shared b32 done;
  local_shared u32 at;
  for (u32 n = 0; n < 240; ++n) {
    if (is_main_thread()) done = ft_avatar(s, k) && ft_own(s, k), at = ft_tick(s);
    lane_sync();
    if (done) break;
    ft_run(s, 1);
  }
  if (is_main_thread()) test_check_true(done);
  lane_sync();
  return at;
}

// approved departure 2: the server compares one PIN a second for a character; a faster one is taken and ignored, with
// no feed entry, no change and no lockout. The spec's departure tests (a)-(c) at 30, 59 and 60 ticks from one baseline,
// one clock for both ops in either order, and that clock kept across the same character's rejoin but not shared with
// another character's. Each request's landing tick is read from the server
void test_ff_town_bank_throttle(void) {
  local_shared FtSim *s;
  local_shared i32 banker;
  local_shared u32 lead;
  local_shared FtBankState was;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 4401u, 0x4401ull);
    ft_client_open(s, 1, 4402u, 0x4402ull);
    banker = ft_banker();
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(banker));
  const u32 B = (u32)banker;
  ft_pin_ask(s, 0, FF_REQ_BANK_PIN, 0, 1234);
  // a wrong PIN is compared; how far ahead of the server a queued request lands
  if (is_main_thread()) lead = ft_tick(s);
  lane_sync();
  u32 wrong = ft_landed(s, 0, ft_queue(s, 0, FF_REQ_BANK_OPEN, B, 4321));
  if (is_main_thread()) {
    lead = wrong - lead;
    test_check_true(FT_SERVER(s, 0, FfAvatar)->pin_tick - 1 == wrong && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BANK_PIN);
    was = ft_bank_state(s, 0);
  }
  lane_sync();
  // (a) a second wrong PIN 30 ticks later: taken, and nothing changes, not even the feed
  u32 at = ft_pin_at(s, 0, wrong + 30, lead, FF_REQ_BANK_OPEN, B, 4321);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong == 30 && FT_SERVER(s, 0, FfFeed)->seq == was.feed);
    test_check_true(!memcmp(FT_SERVER(s, 0, FfBank), &was.bank, sizeof was.bank) && !memcmp(FT_CLIENT(s, 0, FfBank), &was.bank, sizeof was.bank));
    test_check_true(!memcmp(FT_SERVER(s, 0, FfPurse), &was.purse, sizeof was.purse) && FT_SERVER(s, 0, FfAvatar)->bank_pin == 1234);
  }
  lane_sync();
  // (b) the right PIN 30 ticks after a wrong one is ignored; sent again 60 ticks after that same wrong one, it opens.
  // From a second wrong one, the right PIN at 59 ticks is still ignored
  static const u32 gaps[4] = {30, 60, 59, 75};
  for (u32 i = 0; i < 4; ++i) {
    if (i % 2 == 0) {
      ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
      ft_run(s, 60);
      wrong = ft_landed(s, 0, ft_queue(s, 0, FF_REQ_BANK_OPEN, B, 4321));
      if (is_main_thread()) was = ft_bank_state(s, 0);
      lane_sync();
    }
    at = ft_pin_at(s, 0, wrong + gaps[i], lead, FF_REQ_BANK_OPEN, B, 1234);
    ft_run(s, 10);
    if (is_main_thread()) {
      test_check_true(at - wrong == gaps[i] && FT_SERVER(s, 0, FfFeed)->seq == was.feed);
      ft_bank_open_is(s, 0, i % 2 ? B + 1 : 0);
    }
    lane_sync();
  }
  // (c) the right PIN 60 ticks after a wrong one opens on the first try
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  ft_run(s, 60);
  wrong = ft_landed(s, 0, ft_queue(s, 0, FF_REQ_BANK_OPEN, B, 4321));
  if (is_main_thread()) was = ft_bank_state(s, 0);
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 60, lead, FF_REQ_BANK_OPEN, B, 1234);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong == 60);
    ft_bank_open_is(s, 0, B + 1);
    test_check_true(FT_SERVER(s, 0, FfFeed)->seq == was.feed && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BANK_PIN);
  }
  lane_sync();
  // one clock for both ops: the right old PIN 30 ticks after a wrong BANK_OPEN changes nothing, 60 ticks after it does
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  ft_run(s, 60);
  wrong = ft_landed(s, 0, ft_queue(s, 0, FF_REQ_BANK_OPEN, B, 4321));
  if (is_main_thread()) was = ft_bank_state(s, 0);
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 30, lead, FF_REQ_BANK_PIN, 1234, 5555);
  ft_run(s, 10);
  if (is_main_thread())
    test_check_true(at - wrong == 30 && FT_SERVER(s, 0, FfAvatar)->bank_pin == 1234 && FT_SERVER(s, 0, FfFeed)->seq == was.feed);
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 60, lead, FF_REQ_BANK_PIN, 1234, 5555);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong == 60 && FT_SERVER(s, 0, FfAvatar)->bank_pin == 5555);
    test_check_true(ft_last_kind(FT_SERVER(s, 0, FfFeed)) == FF_FEED_BANK_PIN);
  }
  lane_sync();
  // and the other order: the right PIN 30 ticks after a wrong old PIN does not open, 60 ticks after it does
  ft_run(s, 60);
  wrong = ft_landed(s, 0, ft_queue(s, 0, FF_REQ_BANK_PIN, 1111, 2222));
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BANK_PIN);
    was = ft_bank_state(s, 0);
  }
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 30, lead, FF_REQ_BANK_OPEN, B, 5555);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong == 30 && FT_SERVER(s, 0, FfFeed)->seq == was.feed);
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 60, lead, FF_REQ_BANK_OPEN, B, 5555);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong == 60);
    ft_bank_open_is(s, 0, B + 1);
  }
  lane_sync();
  // a rejoin inside the second: another character's PIN is compared at once; the same character's new avatar keeps the
  // clock, so its right PIN inside the second (on the new connection's own lead) is ignored, and past it opens
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  ft_run(s, 60);
  wrong = ft_landed(s, 0, ft_queue(s, 0, FF_REQ_BANK_OPEN, B, 4321));
  at = ft_pin_at(s, 1, wrong + 10, lead, FF_REQ_BANK_PIN, 0, 4321);
  if (is_main_thread()) test_check_true(at - wrong < 30 && FT_SERVER(s, 1, FfAvatar)->bank_pin == 4321);
  lane_sync();
  ft_leave(s, 0);
  if (is_main_thread()) ft_client_open(s, 0, 4403u, 0x4401ull);
  lane_sync();
  at = ft_rejoined(s, 0);
  if (is_main_thread()) {
    test_check_true(at + lead < wrong + 59 && FT_SERVER(s, 0, FfAvatar)->pin_tick - 1 == wrong);
    was = ft_bank_state(s, 0);
  }
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 55, lead, FF_REQ_BANK_OPEN, B, 5555);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong >= 50 && at - wrong < 60 && FT_SERVER(s, 0, FfFeed)->seq == was.feed);
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  at = ft_pin_at(s, 0, wrong + 80, lead, FF_REQ_BANK_OPEN, B, 5555);
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(at - wrong >= 60);
    ft_bank_open_is(s, 0, B + 1);
    ft_destroy(s);
  }
  lane_sync();
}

// call path 03, spec §7 tests 21-25: the session ends when the avatar walks out of the
// banker's 32 m (IsCloseNpc's strict |v - npc|^2 < 1024, npchecker.cpp:67), when the client sees it move
// (WndWorld.cpp:8313-8323), on BANK_CLOSE, and it never opens from 40 m or answers another banker
void test_ff_town_bank_reach(void) {
  local_shared FtSim *s;
  local_shared i32 banker, lollipop;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 4201u, 0x4201ull);
    banker = ft_banker();
    test_check_true(banker >= 0);
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(banker));
  const u32 B = (u32)banker;
  if (is_main_thread()) lollipop = ft_bag_slot(FT_SERVER(s, 0, FfPurse), ff_item_id("II_GEN_FOO_INS_LOLLIPOP"));
  lane_sync();
  // the PIN is still 0000, which BANK_OPEN may name (OnConfirmBank compares strings only, :4014)
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1);
  lane_sync();
  // 21. a modified client that never sends the close: 31.9 m keeps the session. The spots lie on one bearing the
  // avatar walks straight along, 31.9 m and just past 32 m from the banker in 3D
  local_shared v3 near, far;
  if (is_main_thread()) {
    s->c[0].modified = true;
    test_check_true(ft_spots(s, banker, 31.9f, 32.05f, &near, &far));
  }
  lane_sync();
  ft_walk(s, 0, near);
  if (is_main_thread()) {
    v3 d = v3_sub(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[banker].position);
    test_check_true(v3_dot(d, d) < FF_TOWN_MENU_RANGE_SQ);
    ft_bank_open_is(s, 0, B + 1);
  }
  lane_sync();
  // 22. at 32 m the server ends it within the tick; nothing at that spot or back at the banker reopens it
  ft_walk(s, 0, far);
  if (is_main_thread()) {
    v3 d = v3_sub(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[banker].position);
    test_check_true(v3_dot(d, d) >= FF_TOWN_MENU_RANGE_SQ);
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_GET, B, 0, 0, 1, FF_TID_BANK_CLOSED);
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 0, (u32)-1, 0, FF_TID_BANK_CLOSED);
  ft_walk(s, 0, ft_at_npc(banker));
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 1, FF_TID_BANK_CLOSED);
  // 23. the stock client: a one-metre step sends one BANK_CLOSE well inside the banker's reach
  if (is_main_thread()) s->c[0].modified = false;
  lane_sync();
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1), s->c[0].closes = 0;
  lane_sync();
  ft_walk(s, 0, v3_add(ft_at_npc(banker), (v3){1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) {
    v3 d = v3_sub(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[banker].position);
    test_check_true(v3_dot(d, d) < 16.0f && s->c[0].closes == 1);
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_PUT, B, 0, (u32)lollipop, 1, FF_TID_BANK_CLOSED);
  // 23b. the step taken while the open is still unanswered, its snapshot held back until the avatar stands inside 32 m,
  // and the request queue full on every moving frame: the close is kept until it queues, behind the open, and sent once
  local_shared u32 last;
  if (is_main_thread()) {
    s->drop_snapshots = true, s->c[0].closes = 0;
    ff_town_ask(&s->c[0].asks, FF_REQ_BANK_OPEN, B, 0, 0, 0);
    while (s->c[0].asks.count < ARRAY_SIZE(s->c[0].asks.op)) last = ff_town_ask(&s->c[0].asks, FF_REQ_BANK_PENYA, B, 1, 1, 0);
  }
  lane_sync();
  ft_walk(s, 0, ft_at_npc(banker));
  if (is_main_thread()) {
    test_check_true(s->c[0].view.bank_leave && !s->c[0].view.bank_close && FT_SERVER(s, 0, FfBank)->open == B + 1);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 240);
  if (is_main_thread()) {
    v3 d = v3_sub(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[banker].position);
    test_check_true(v3_dot(d, d) < 16.0f && s->c[0].closes == 1 && !s->c[0].asks.count);
    test_check_true(FT_SERVER(s, 0, FfAvatar)->applied == ff_town_next_seq(last) && !s->c[0].view.bank_leave);
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  // 23c. standing still, the bank window closes (the inventory closed it: FfItemUi.bank_closing) on a frame the queue is
  // full: the close takes the same retried path, and is sent once
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 0);
  if (is_main_thread()) {
    ft_bank_open_is(s, 0, B + 1);
    s->drop_snapshots = true, s->c[0].closes = 0;
    while (s->c[0].asks.count < ARRAY_SIZE(s->c[0].asks.op)) last = ff_town_ask(&s->c[0].asks, FF_REQ_BANK_PENYA, B, 1, 1, 0);
    s->c[0].leave_bank = true;
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(s->c[0].view.bank_leave && !s->c[0].view.bank_close && !s->c[0].leave_bank);
    test_check_true(FT_SERVER(s, 0, FfBank)->open == B + 1);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 240);
  if (is_main_thread()) {
    test_check_true(s->c[0].closes == 1 && !s->c[0].asks.count && FT_SERVER(s, 0, FfAvatar)->applied == ff_town_next_seq(last));
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  // 23d. a won OPEN answers with the session alone: the PIN form cancelled while it waits (FfItemUi.bank_closing) queues
  // the close behind it, and the session it won is never shown
  if (is_main_thread()) {
    s->drop_snapshots = true, s->c[0].shown = 0, s->c[0].open_req = 0;
    ff_town_ask(&s->c[0].asks, FF_REQ_BANK_OPEN, B, 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBank)->open == B + 1);
    s->c[0].leave_bank = true;
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    test_check_true(s->c[0].view.bank_leave && s->c[0].view.bank_close);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 240);
  if (is_main_thread()) {
    test_check_true(!s->c[0].shown && !s->c[0].asks.count && !s->c[0].view.bank_leave);
    ft_bank_open_is(s, 0, 0);
  }
  lane_sync();
  // ... and a replacement pressing OK from the cancel on queues its OPEN only once that close is acked: it opens the
  // bank, shown only once it is answered
  if (is_main_thread()) {
    s->drop_snapshots = true;
    ff_town_ask(&s->c[0].asks, FF_REQ_BANK_OPEN, B, 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) s->c[0].leave_bank = true, s->c[0].reopen = B + 1;
  lane_sync();
  ft_run(s, FF_TOWN_PIN_TICKS);
  if (is_main_thread()) {
    test_check_true(s->c[0].view.bank_close && s->c[0].reopen && FT_SERVER(s, 0, FfBank)->open == B + 1);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 240);
  if (is_main_thread()) {
    test_check_true(!s->c[0].shown && !s->c[0].reopen && !s->c[0].asks.count && !s->c[0].view.bank_leave);
    ft_bank_open_is(s, 0, B + 1);
    s->c[0].open_req = 0;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  ft_run(s, FF_TOWN_PIN_TICKS);
  // 23e. the same with the queue full behind the open: the frame an ack first frees a slot, the replacement presses OK
  // after the close's retry has missed it; the owed close still holds the OPEN out, so the close queues first and
  // the replacement's session survives it
  if (is_main_thread()) {
    s->drop_snapshots = true, s->c[0].shown = 0, s->c[0].closes = 0;
    ff_town_ask(&s->c[0].asks, FF_REQ_BANK_OPEN, B, 0, 0, 0);
    while (s->c[0].asks.count < ARRAY_SIZE(s->c[0].asks.op)) ff_town_ask(&s->c[0].asks, FF_REQ_BANK_PENYA, B, 1, 1, 0);
    s->c[0].leave_bank = true, s->c[0].reopen = B + 1;
  }
  lane_sync();
  ft_run(s, FF_TOWN_PIN_TICKS);
  if (is_main_thread()) {
    test_check_true(s->c[0].view.bank_leave && !s->c[0].view.bank_close && s->c[0].reopen);
    test_check_true(FT_SERVER(s, 0, FfBank)->open == B + 1);
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 240);
  if (is_main_thread()) {
    test_check_true(s->c[0].closes == 1 && !s->c[0].reopen && !s->c[0].asks.count && !s->c[0].view.bank_leave);
    test_check_true(!s->c[0].shown);
    ft_bank_open_is(s, 0, B + 1);
    s->c[0].open_req = 0;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  ft_run(s, FF_TOWN_PIN_TICKS);
  // 24. an explicit close (OnCloseBankWnd, :3253-3261)
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1);
  lane_sync();
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, 0);
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_GET, B, 0, 0, 1, FF_TID_BANK_CLOSED);
  // 25. 40 m out: d^2 = 1600, no banker in reach (:4012-4013)
  ft_walk(s, 0, v3_add(ff_npcs[banker].position, (v3){40.0f, 0.0f, 0.0f}));
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, B, 0, FF_TID_RANGE);
  if (is_main_thread()) ft_bank_open_is(s, 0, 0);
  lane_sync();
  // 22b. two bankers exactly 32 m apart, an instant banker (MaFl_InstantBank) beside the town's, the avatar stood by the server
  // where a revival stands it: a session answers only its own banker, holds at 31.96875 m, and ends on the tick the
  // avatar stands exactly 32 m off (d^2 = 1024 is out: IsCloseNpc's strict <), where a deposit landing that tick is
  // refused
  ft_walk(s, 0, ft_at_npc(banker));
  const u32 E = FF_NPC_COUNT;
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->penya = 100;
  lane_sync();
  local_shared v3 spot;
  local_shared u32 lead, seq, crossing;
  local_shared FtBankState was;
  if (is_main_thread()) {
    s->c[0].modified = true;
    spot = FT_SERVER(s, 0, FfBody)->pos;
    v3 event = v3_add(spot, (v3){32.0f, 0.0f, 0.0f});
    test_check_true(ff_town_event_npc(s->sw, "MaFl_InstantBank", event) && v3_distancesq(event, spot) == 1024.0f);
    ft_place(s, 0, v3_add(spot, (v3){1.0f, 0.0f, 0.0f}));
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(at.x == spot.x + 1.0f && at.y == spot.y && at.z == spot.z);
    test_check_true(ff_town_npc_close(s->sw, B, FF_MMI_BANKING, at) && ff_town_npc_close(s->sw, E, FF_MMI_BANKING, at));
  }
  lane_sync();
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, B, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, B + 1);
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, E, 0, 1, 0, FF_TID_BANK_CLOSED);
  ft_ask(s, 0, FF_REQ_BANK_CLOSE, 0, 0, 0, 0);
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, E, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, E + 1);
  lane_sync();
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, B, 0, 1, 0, FF_TID_BANK_CLOSED);
  if (is_main_thread()) ft_place(s, 0, v3_add(spot, (v3){0.03125f, 0.0f, 0.0f}));
  lane_sync();
  ft_run(s, 10);
  ft_ask(s, 0, FF_REQ_BANK_PENYA, E, 0, 1, 0);
  if (is_main_thread()) {
    ft_bank_open_is(s, 0, E + 1);
    test_check_true(FT_SERVER(s, 0, FfBank)->penya[0] == 1);
    lead = ft_tick(s);
    seq = ff_town_ask(&s->c[0].asks, FF_REQ_BANK_PENYA, E, 0, 1, 0);
  }
  lane_sync();
  u32 landed = ft_landed(s, 0, seq);
  if (is_main_thread()) {
    lead = landed - lead, crossing = landed + 20;
    test_check_true(FT_SERVER(s, 0, FfBank)->penya[0] == 2);
  }
  lane_sync();
  ft_run_to(s, crossing - lead);
  if (is_main_thread()) seq = ff_town_ask(&s->c[0].asks, FF_REQ_BANK_PENYA, E, 0, 1, 0), was = ft_bank_state(s, 0);
  lane_sync();
  ft_run_to(s, crossing - 1);
  if (is_main_thread()) ft_place(s, 0, spot);
  lane_sync();
  landed = ft_landed(s, 0, seq);
  if (is_main_thread()) {
    test_check_true(landed == crossing && FT_SERVER(s, 0, FfBank)->penya[0] == 2 && FT_SERVER(s, 0, FfPurse)->penya == was.purse.penya);
    test_check_true(!FT_SERVER(s, 0, FfBank)->open && !FT_SERVER(s, 0, FfAvatar)->bank_npc);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BANK_CLOSED);
    ft_destroy(s);
  }
  lane_sync();
}

// ---- call path 05: Vagrant skills and the Action Slot (spec 05 §7), all through client 0's requests ----

#define FT_SKILL_STEPS 8

typedef struct {
  u32 starts, strikes, releases;
  i32 fp[FT_SKILL_STEPS], ap[FT_SKILL_STEPS], skill[FT_SKILL_STEPS], rank[FT_SKILL_STEPS], damage[FT_SKILL_STEPS];
  u32 flags[FT_SKILL_STEPS], start_tick[FT_SKILL_STEPS], release_tick[FT_SKILL_STEPS];
} FtSkillRun;

// main thread: the Aibatt calm, resting where it stands: no anger, wander or strike of its own AI disturbs the chain
hz_internal void ft_skill_calm(FtSim *s, u32 mob) {
  EcsEntity e = ecs_resource_get(s->sw, FfTownMobs)->entity[mob];
  FfMob *m = ecs_component_get_mut(s->sw, e, FfMob);
  FfMobBrain *b = ecs_component_get_mut(s->sw, e, FfMobBrain);
  m->act = FF_TOWN_ACT_IDLE, m->target = 0, m->moving = false;
  b->target = b->damaged = 0, b->returning = b->has_dest = b->arrived = b->striking = false, b->tm_move = INT64_MAX / 2;
}

// main thread: the §7 Vagrant at a level with its three job skills' ranks, FP and Action Points, the Action Point clock
// restarted now, and the Aibatt calm at its full HP
hz_internal void ft_skill_vagrant(FtSim *s, u32 mob, i32 level, i32 ch, i32 br, i32 oc, i32 fp, i32 ap) {
  ft_skill_calm(s, mob);
  EcsEntity e = ft_avatar(s, 0);
  ecs_component_get_mut(s->sw, e, FfCharacter)->level = level;
  FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
  g->skill[0] = ch, g->skill[1] = br, g->skill[2] = oc, g->fp = fp;
  ecs_component_get_mut(s->sw, e, FfSkillBar)->action_point = ap;
  ecs_component_get_mut(s->sw, e, FfAvatar)->point_tick = ft_tick(s) + 1;
  FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
  m->hp = m->max_hp = 120;
}

// main thread: the mob outlasts any chain (1000 HP)
hz_internal void ft_skill_durable(FtSim *s, u32 mob) {
  ft_skill_calm(s, mob);
  FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
  m->hp = m->max_hp = 1000;
}

// every lane: client 0 asks op, then the server runs until the request is answered, the avatar's swings and its
// Action Slot have ended and nothing is asked (most: client frames at most); each swing it starts records the FP and
// Action Points left as it starts and its skill, each strike on the mob its damage. Once the swing numbered stop has
// started the client stops its Action Slot (0: never)
hz_internal void ft_skill_run(FtSim *s, FtSkillRun *r, u32 mob, u32 op, u32 a, u32 b, u32 c, u32 d, u32 most, u32 stop) {
  local_shared u32 swings, strikes, releases;
  if (is_main_thread()) {
    *r = (FtSkillRun){0};
    swings = FT_SERVER(s, 0, FfStride)->swings, strikes = ft_mob_get(s->sw, mob)->strike_seq;
    releases = FT_SERVER(s, 0, FfStride)->releases;
    ff_town_ask(&s->c[0].asks, op, a, b, c, d);
  }
  lane_sync();
  for (u32 i = 0; i < most; ++i) {
    ft_run(s, 1);
    local_shared b32 idle;
    if (is_main_thread()) {
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      if (ft_mob_get(s->sw, mob)->state == FF_TOWN_MOB_ALIVE) ft_skill_calm(s, mob);
      if (t->swings != swings && r->starts < FT_SKILL_STEPS) {
        u32 n = r->starts++;
        r->fp[n] = FT_SERVER(s, 0, FfProgress)->fp, r->ap[n] = FT_SERVER(s, 0, FfSkillBar)->action_point;
        r->skill[n] = t->skill, r->rank[n] = t->rank, swings = t->swings, r->start_tick[n] = ft_tick(s);
        if (r->starts == stop) ff_town_ask(&s->c[0].asks, FF_REQ_SKILL_STOP, 0, 0, 0, 0);
      }
      if (t->releases != releases && r->releases < FT_SKILL_STEPS) r->release_tick[r->releases++] = ft_tick(s), releases = t->releases;
      const FfMob *m = ft_mob_get(s->sw, mob);
      for (; strikes != m->strike_seq && r->strikes < FT_SKILL_STEPS; ++strikes) {
        r->flags[r->strikes] = m->strike_flags[strikes % FF_MOB_STRIKES];
        r->damage[r->strikes++] = m->strike_damage[strikes % FF_MOB_STRIKES];
      }
      idle = i >= 20 && !s->c[0].asks.count && !(t->flags & FF_STRIDE_SWING) && FT_SERVER(s, 0, FfSkillBar)->queue < 0;
    }
    lane_sync();
    if (idle) break;
  }
}

// every lane: client 0 opens beside the nearest Small Aibatt (HP 120, armor 3, level 1: propMover.txt:7)
hz_internal void ft_skill_open(FtSim **s, u32 *mob, u32 *serial, u32 id) {
  local_shared v3 at;
  if (is_main_thread()) {
    *s = ft_create(NULL);
    ft_client_open(*s, 0, id, id);
  }
  lane_sync();
  ft_run(*s, 60);
  if (is_main_thread()) {
    i32 found = ft_mob(*s, 0, ff_play_start);
    test_check_true(found >= 0);
    ft_skill_calm(*s, (u32)found);
    const FfMob *m = ft_mob_get((*s)->sw, (u32)found);
    test_check_true(m->max_hp == 120 && ff_mob_specs[m->spec].level == 1);
    *mob = (u32)found, *serial = m->serial, at = m->pos;
  }
  lane_sync();
  ft_walk(*s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
}

// §7 cases 1, 10 and 11: below a skill's dwReqDisLV, at level 0 or past its ExpertMax the request is dropped without a
// word (DPSrvrLux.cpp:74-75, MoverSkill.cpp:631-632); short of its prerequisite's rank it says "SkillLevel1 "
// (MoverSkill.cpp:638-646), short of its FP TID_GAME_REQFP (MoverSkill.cpp:730-735). None of them spends FP, starts a
// clip or touches the target
void test_ff_town_skill_gates(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, said;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9501u);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->level == 1 && g->str == 15 && g->sta == 15 && g->fp == 32);
    test_check_true(FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == ff_item_id("II_WEA_SWO_WOODEN"));
    test_check_true(!g->skill[0] && !g->skill[1] && !g->skill[2]);
    test_check_true(ff_job_skills[0].req_level == 3 && ff_job_skills[1].req_level == 5 && ff_job_skills[2].req_level == 10);
    said = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  // case 1: a fresh L1 Vagrant, then the same character given Clean Hit 1 at level 1
  for (u32 ranked = 0; ranked < 2; ++ranked) {
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 0, 1200, 0);
    if (is_main_thread()) {
      test_check_true(!run.starts && !run.strikes && FT_SERVER(s, 0, FfProgress)->fp == 32);
      test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said && ft_mob_get(s->sw, mob)->hp == 120);
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill[0] = 1;
    }
    lane_sync();
  }
  // case 10: FP 4 for Clean Hit 3's 5
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 0, 0, 4, 0);
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_REQFP && FT_SERVER(s, 0, FfFeed)->seq == said + 1);
    test_check_true(!run.starts && FT_SERVER(s, 0, FfProgress)->fp == 4 && ft_mob_get(s->sw, mob)->hp == 120);
    said = FT_SERVER(s, 0, FfFeed)->seq;
    // case 11: Brandish 1 at level 4, then 5
    ft_skill_vagrant(s, mob, 4, 3, 1, 0, 38, 0);
  }
  lane_sync();
  for (i32 level = 4; level <= 5; ++level) {
    if (is_main_thread()) ft_skill_vagrant(s, mob, level, 3, 1, 0, 38, 0);
    lane_sync();
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 2, 0, 1200, 0);
    if (is_main_thread()) {
      test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said);
      if (level == 4) test_check_true(!run.starts && FT_SERVER(s, 0, FfProgress)->fp == 38 && ft_mob_get(s->sw, mob)->hp == 120);
      else test_check_true(run.starts == 1 && run.skill[0] == 2 && run.rank[0] == 1 && run.fp[0] == 28 && run.strikes == 3);
    }
    lane_sync();
  }
  // short of the prerequisite's rank (Brandish needs Clean Hit 3) with FP short as well: the raw "SkillLevel1 " answers
  // before the FP check (MoverSkill.cpp:638-646)
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 2, 1, 0, 4, 0);
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 2, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_SKILLLEVEL1 && FT_SERVER(s, 0, FfFeed)->seq == said + 1);
    test_check_true(!run.starts && FT_SERVER(s, 0, FfProgress)->fp == 4 && ft_mob_get(s->sw, mob)->hp == 120);
    said = FT_SERVER(s, 0, FfFeed)->seq;
    // a rank past ExpertMax 10 at use, and a level short with FP short, are dropped without a word
    ft_skill_vagrant(s, mob, 11, 11, 0, 0, 38, 0);
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(!run.starts && FT_SERVER(s, 0, FfFeed)->seq == said && FT_SERVER(s, 0, FfProgress)->fp == 38);
    ft_skill_vagrant(s, mob, 4, 3, 1, 0, 4, 0);
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 2, 0, 1200, 0);
  if (is_main_thread())
    test_check_true(!run.starts && FT_SERVER(s, 0, FfFeed)->seq == said && ft_mob_get(s->sw, mob)->hp == 120);
  lane_sync();
  // Over Cutter 1 with Brandish 3 at level 9, then 10
  for (i32 level = 9; level <= 10; ++level) {
    if (is_main_thread()) ft_skill_vagrant(s, mob, level, 3, 3, 1, 38, 0);
    lane_sync();
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 3, 0, 1200, 0);
    if (is_main_thread()) {
      test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said);
      if (level == 9) test_check_true(!run.starts && FT_SERVER(s, 0, FfProgress)->fp == 38 && ft_mob_get(s->sw, mob)->hp == 120);
      else test_check_true(run.starts == 1 && run.skill[0] == 3 && run.fp[0] == 23);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// §7 cases 3, 4, 5 and 9 at L11, STR 15, STA 15, the wooden sword 3-4 and FP 38: each skill's FP goes as its clip
// starts, and each hit marker the clip crosses is an OnMeleeSkill with its own GetMeleeSkillPower roll in [pMin, pMax],
// Event.lua's +1 against CalcDefenseNPC's 1 and never a critical (ActionMoverState.cpp:632-657, MoverActEvent.cpp:
// 139-156, MoverAttack.cpp:1459-1539): Clean Hit's one, Brandish's three. A kill reports the HP that was left
// (AttackArbiter.cpp:687-697). The server's clip runs one action step a tick with no hit-stop (Mover.cpp:3813-3819;
// ActionMoverState.cpp:656-658 is __CLIENT), so it lets go once ceil(0.65 * frames / step) steps have advanced it. No
// cooldown: a Clean Hit asked while one plays is dropped silently, one asked as it lets go starts. The tick that starts
// a clip does not advance it, and the release is the step after the last advance
void test_ff_town_skill_damage(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, said;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9502u);
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 0), said = FT_SERVER(s, 0, FfFeed)->seq;
  lane_sync();
  // case 3: Clean Hit 3, power 59-68, FP 38 to 33
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.skill[0] == 1 && run.rank[0] == 3 && run.fp[0] == 33 && run.strikes == 1);
    test_check_true(run.damage[0] >= 59 && run.damage[0] <= 68 && ft_mob_get(s->sw, mob)->hp == 120 - run.damage[0]);
    test_check_true(ft_mob_get(s->sw, mob)->strike_flags[0] == FF_AF_MELEESKILL && !(FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING));
    const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, (CString)ff_skill_specs[0].motion);
    u32 steps = (u32)m_ceilf(0.65f * (f32)clip->frames / ff_swing_rate(clip->rate, 1));
    test_check_true(run.releases == 1 && run.release_tick[0] - run.start_tick[0] == steps + 1);
  }
  lane_sync();
  // case 9: a Clean Hit, a second asked while it plays, a third asked as it lets go (on a target that outlasts them)
  local_shared u32 stage, swings;
  local_shared b32 done;
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 33, 0);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
    m->hp = m->max_hp = 1000;
    stage = 0, swings = FT_SERVER(s, 0, FfStride)->swings;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 1, 0);
  }
  lane_sync();
  for (u32 i = 0; i < 1200; ++i) {
    ft_run(s, 1);
    if (is_main_thread()) {
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      b32 swinging = (t->flags & FF_STRIDE_SWING) != 0;
      ft_skill_calm(s, mob);
      if (stage == 0 && t->swings == swings + 1 && swinging) {
        test_check_true(FT_SERVER(s, 0, FfProgress)->fp == 28);
        ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 1, 0), stage = 1;
      } else if (stage == 1 && !s->c[0].asks.count && !swinging) {
        test_check_true(t->swings == swings + 1 && FT_SERVER(s, 0, FfProgress)->fp == 28);
        ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 1, 0), stage = 2;
      }
      done = stage == 2 && t->swings == swings + 2 && !swinging;
    }
    lane_sync();
    if (done) break;
  }
  if (is_main_thread()) {
    test_check_true(done && FT_SERVER(s, 0, FfProgress)->fp == 23 && FT_SERVER(s, 0, FfFeed)->seq == said);
    test_check_true(ft_mob_get(s->sw, mob)->strike_seq == 3);
  }
  lane_sync();
  // case 4: Brandish 3, power 29-38 at each of its three markers, FP -10 once
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 0);
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 2, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.skill[0] == 2 && run.rank[0] == 3 && run.fp[0] == 28 && run.strikes == 3);
    i32 sum = 0;
    for (u32 k = 0; k < 3; ++k) {
      test_check_true(run.damage[k] >= 29 && run.damage[k] <= 38 && run.flags[k] == FF_AF_MELEESKILL);
      sum += run.damage[k];
    }
    test_check_true(ft_mob_get(s->sw, mob)->hp == 120 - sum && FT_SERVER(s, 0, FfProgress)->fp == 28);
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 0);
  }
  lane_sync();
  // case 5: Over Cutter 1, power 128-136 against 120 HP: the blow reports the 120, FP -15, and the Aibatt, which can
  // fly by attack, dies flung
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 3, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.skill[0] == 3 && run.rank[0] == 1 && run.fp[0] == 23 && run.strikes == 1);
    const FfMob *m = ft_mob_get(s->sw, mob);
    test_check_true(run.damage[0] == 120 && m->state != FF_TOWN_MOB_ALIVE && m->death_force);
    ft_destroy(s);
  }
  lane_sync();
}

// §7 case 6 and oracle ORACLE-G13-OC-BURUDENG-1: one QUEUESTART over [Clean Hit, Brandish, Over Cutter] on a target
// that outlasts it lands five hits, 1 + 3 + 1, from three FP debits (38 to 33, 23 and 8) as each clip starts, slot 1
// costing 6 Action Points and slot 2 8; Over Cutter's hit is uncapped and its survivor is not flung. On the 120-HP Aibatt
// Brandish kills: Over Cutter's 8 points go as its command is issued, the dead target refuses it, and nothing more starts
void test_ff_town_skill_chain(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  local_shared i32 ap;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9506u);
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6 | 3u << 12, 0, 0, 0);
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
    m->hp = m->max_hp = 1000;
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 1, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 3 && run.skill[0] == 1 && run.skill[1] == 2 && run.skill[2] == 3);
    test_check_true(run.fp[0] == 33 && run.fp[1] == 23 && run.fp[2] == 8 && run.ap[0] == 20 && run.ap[1] == 14 && run.ap[2] == 6);
    test_check_true(run.strikes == 5 && run.damage[0] >= 59 && run.damage[0] <= 68 && run.damage[4] >= 128 && run.damage[4] <= 136);
    i32 sum = 0;
    for (u32 k = 0; k < 5; ++k) {
      sum += run.damage[k];
      test_check_true(run.flags[k] == FF_AF_MELEESKILL);
    }
    for (u32 k = 1; k < 4; ++k) test_check_true(run.damage[k] >= 29 && run.damage[k] <= 38);
    const FfMob *m = ft_mob_get(s->sw, mob);
    test_check_true(m->state == FF_TOWN_MOB_ALIVE && m->hp == 1000 - sum && !m->death_force);
    // the regen's +2 past 3000 ms may land after Over Cutter has started
    ap = FT_SERVER(s, 0, FfSkillBar)->action_point;
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->queue == -1 && FT_SERVER(s, 0, FfProgress)->fp == 8 && (ap == 6 || ap == 8));
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 1, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 2 && run.skill[0] == 1 && run.skill[1] == 2 && run.fp[1] == 23);
    test_check_true(run.strikes == 3 || run.strikes == 4);
    i32 sum = 0;
    for (u32 k = 0; k < run.strikes; ++k) sum += run.damage[k];
    const FfMob *m = ft_mob_get(s->sw, mob);
    test_check_true(sum == 120 && m->state != FF_TOWN_MOB_ALIVE && !m->death_force);
    ap = FT_SERVER(s, 0, FfSkillBar)->action_point;
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->queue == -1 && FT_SERVER(s, 0, FfProgress)->fp == 23 && (ap == 6 || ap == 8));
    // a finisher flings only a mover that can fly by attack, and only with its killing blow
    FfMobSpec rooted = ff_mob_specs[m->spec];
    rooted.fly_by_attack = 0;
    test_check_true(ff_town_flung(&(FfTownHit){.force = true}, &ff_mob_specs[m->spec]));
    test_check_true(!ff_town_flung(&(FfTownHit){.force = true}, &rooted));
    test_check_true(!ff_town_flung(&(FfTownHit){.force = false}, &ff_mob_specs[m->spec]));
    ft_destroy(s);
  }
  lane_sync();
}

#define FT_APPROACH_GO 0
#define FT_APPROACH_LOWFP 1
#define FT_APPROACH_STOP 2

// every lane: a [Clean Hit, Brandish] bar on the durable mob; as Clean Hit lands the mob is moved 6 m off, so Brandish's
// command waits out of reach with its 6 points spent and no FP; after 12 ticks the client walks to the mob (go), or
// does with FP 5 (lowfp), or stops the bar (stop)
hz_internal void ft_skill_approach(FtSim *s, u32 mob, u32 serial, u32 how) {
  local_shared u32 stage, swings, strikes, waited, said;
  local_shared b32 done;
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
    m->hp = m->max_hp = 1000;
    stage = 0, waited = 0, swings = FT_SERVER(s, 0, FfStride)->swings, strikes = m->strike_seq;
    said = FT_SERVER(s, 0, FfFeed)->seq;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 1, 1);
  }
  lane_sync();
  for (u32 i = 0; i < 2400; ++i) {
    ft_run(s, 1);
    if (is_main_thread()) {
      const FfStride *t = FT_SERVER(s, 0, FfStride);
      const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar);
      ft_skill_calm(s, mob);
      FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->point_tick = ft_tick(s) + 1;
      if (stage == 0 && m->strike_seq != strikes) {
        m->pos = v3_add(m->pos, (v3){6.0f, 0.0f, 0.0f});
        stage = 1;
      } else if (stage == 1 && !(t->flags & FF_STRIDE_SWING)) {
        test_check_true(bar->queue == 1 && bar->approach && bar->target == mob && bar->serial == serial);
        test_check_true(bar->action_point == 14 && FT_SERVER(s, 0, FfProgress)->fp == 33 && t->swings == swings + 1);
        if (++waited == 12) {
          stage = 2;
          if (how == FT_APPROACH_LOWFP) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 5;
          if (how == FT_APPROACH_STOP) ff_town_ask(&s->c[0].asks, FF_REQ_SKILL_STOP, 0, 0, 0, 0);
          else s->c[0].goal = m->pos, s->c[0].going = true, ++s->c[0].click;
        }
      } else if (stage == 2 && how != FT_APPROACH_STOP && !s->c[0].going) {
        s->c[0].goal = m->pos, s->c[0].going = true, ++s->c[0].click;
      }
      done = stage == 2 && bar->queue < 0 && !(t->flags & FF_STRIDE_SWING) && !s->c[0].asks.count;
      if (done && how == FT_APPROACH_GO) {
        test_check_true(t->swings == swings + 2 && t->skill == 2 && FT_SERVER(s, 0, FfProgress)->fp == 23);
        test_check_true(m->strike_seq == strikes + 4 && bar->action_point == 14);
        test_check_true(ff_combat_reach(FT_SERVER(s, 0, FfBody)->pos, m->pos, 4.0f, 0, 0));
      } else if (done) {
        test_check_true(t->swings == swings + 1 && bar->action_point == 14 && !bar->approach);
        test_check_true(m->strike_seq == strikes + 1 && FT_SERVER(s, 0, FfProgress)->fp == (how == FT_APPROACH_LOWFP ? 5 : 33));
        if (how == FT_APPROACH_LOWFP)
          test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_REQFP && FT_SERVER(s, 0, FfFeed)->seq == said + 1);
        else test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said);
      }
    }
    lane_sync();
    if (done) break;
  }
  if (is_main_thread()) {
    test_check_true(done);
    s->c[0].going = false;
  }
  lane_sync();
}

// §8.7: each later slot is a command the server issues as the last clip lets go, its Action Points spent first
// (UserTaskBar.cpp:203-242). Out of reach the avatar follows its target and nothing more is spent until the 15 Hz
// arrival test finds it in reach and DoUseSkill starts the clip (MoverMsg.cpp:389-419, MoverMove.cpp:279-325). A
// refusal there ends the bar with its points kept spent (FP short says TID_GAME_REQFP), and a stop during the approach
// ends it without a word
void test_ff_town_skill_approach(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  ft_skill_open(&s, &mob, &serial, 9507u);
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6, 0, 0, 0);
  for (u32 how = FT_APPROACH_GO; how <= FT_APPROACH_STOP; ++how) {
    local_shared v3 at;
    if (is_main_thread()) at = ft_mob_get(s->sw, mob)->pos;
    lane_sync();
    ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
    ft_skill_approach(s, mob, serial, how);
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// main thread: the mob of this serial as a client's world holds it
hz_internal const FfMob *ft_mob_seen(EcsWorld *w, u32 serial) {
  ecs_query_foreach(ecs_query(w, EcsIn(FfMob)), it) {
    const FfMob *m = ecs_iter_get_component(&it, FfMob, 0);
    for (i32 i = 0; i < it.count; i++)
      if (m[i].serial == serial) return &m[i];
  }
  return NULL;
}

// main thread: GetMeleeSkillPower's damage band for a fighter's skill at a rank against a mob (MoverAttack.cpp:
// 1459-1538): ff_combat_skill_range's ends, the event's +1, the mob's defense and the level delta
hz_internal void ft_skill_band(const FfFighter *f, u32 skill, i32 rank, const FfMobSpec *m, i32 *lo, i32 *hi) {
  FfSkillSpec at = ff_combat_skill_at(ff_town_skill_spec(ff_job_skills[skill - 1].id), rank);
  ff_combat_skill_range(f, &at, lo, hi);
  i32 def = (i32)(m->armor / 7.f + 1);
  *lo = ff_combat_final(MAX(0, *lo + FF_EVENT_LUA_POWER - def), m->level - f->level);
  *hi = ff_combat_final(MAX(0, *hi + FF_EVENT_LUA_POWER - def), m->level - f->level);
}

// DoUseSkill's hold check (MoverSkill.cpp:600-619): Clean Hit, Brandish and Over Cutter ask dwHanded HD_ONE
// (propSkill.txt:3-5). The Wooden Sword (HD_ONE) casts all three at L11, STR 15; the Mile staff (HD_TWO,
// propItem.txt:541) and an empty hand (II_WEA_HAN_HAND, dwHanded "=", NULL_ID; Mover.cpp:2949-2953) are refused with
// TID_GAME_WRONGITEM before any FP is spent or swing starts, on the server or its owner. GetMeleeSkillPower's held-
// weapon terms (MoverAttack.cpp:1476-1478, 1496-1525) are checked as arithmetic only: the Wooden Sword's bands are the
// cast's, Clean Hit 3 59-68, Brandish 3 29-38 and Over Cutter 1 128-136; the staff's 35-38 with its +6 would give
// 150-162, 119-131 and 209-219, with +0 106-118, 76-87 and 170-180, and an empty hand's Clean Hit 57-65. Setup: a
// Magician keeps the Vagrant skills, so the staff goes straight into the gear as a Magician's would hold it
void test_ff_town_skill_weapon_bonus(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  local_shared b32 ready;
  local_shared u32 wood, staff;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9511u);
  if (is_main_thread()) {
    const FfItemProp *w = ff_item_prop(ff_item_id("II_WEA_STA_MILE")), *o = ff_item_prop(ff_item_id("II_WEA_SWO_WOODEN"));
    const FfItemProp *bare = ff_item_prop(FF_II_WEA_HAN_HAND);
    ready = w && w->ability_min == 35 && w->ability_max == 38 && w->add_skill_min == 6 && w->add_skill_max == 6 &&
            w->handed == FF_HD_TWO && o && o->ability_min == 3 && o->ability_max == 4 && o->handed == FF_HD_ONE &&
            bare && bare->handed < 0 && FF_JOB_SKILL_COUNT >= 3;
    test_check_true(ready);
    for (u32 n = 0; ready && n < 3; ++n) test_check_true(ff_job_skills[n].handed == FF_HD_ONE);
    if (ready) wood = o->id, staff = w->id;
  }
  lane_sync();
  if (!ready) {
    if (is_main_thread()) ft_destroy(s);
    lane_sync();
    return;
  }
  // the arithmetic: the fighter the server builds from the gear, its bands against this mob
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 0);
    const FfMobSpec *m = &ff_mob_specs[ft_mob_get(s->sw, mob)->spec];
    EcsEntity e = ft_avatar(s, 0);
    FfGear gear = *ecs_component_get(s->sw, e, FfGear);
    const struct { u32 item, skill; i32 rank, lo, hi; b32 plain; } band[] = {
      {1, 1, 3, 59, 68, false}, {1, 2, 3, 29, 38, false}, {1, 3, 1, 128, 136, false},
      {2, 1, 3, 150, 162, false}, {2, 2, 3, 119, 131, false}, {2, 3, 1, 209, 219, false},
      {2, 1, 3, 106, 118, true}, {2, 2, 3, 76, 87, true}, {2, 3, 1, 170, 180, true}, {0, 1, 3, 57, 65, false},
    };
    for (u32 n = 0; n < ARRAY_SIZE(band); ++n) {
      gear.item[FF_PARTS_RWEAPON] = band[n].item == 1 ? wood : band[n].item == 2 ? staff : 0;
      FfFighter f = ff_town_gear_fighter(ecs_component_get(s->sw, e, FfCharacter), ecs_component_get(s->sw, e, FfProgress),
                                         &gear, ecs_component_get(s->sw, e, FfBuffs));
      if (band[n].plain) f.hand.add_skill_min = f.hand.add_skill_max = 0;
      i32 lo, hi;
      ft_skill_band(&f, band[n].skill, band[n].rank, m, &lo, &hi);
      test_check_true(f.strength == 15 && lo == band[n].lo && hi == band[n].hi);
    }
  }
  lane_sync();
  // the legal casts: the Wooden Sword in the right hand
  const struct { u32 item, skill, strikes; i32 lo, hi; } want[] = {
    {1, 1, 1, 59, 68}, {1, 2, 3, 29, 38}, {1, 3, 1, 128, 136}, {2, 1, 0, 0, 0}, {2, 2, 0, 0, 0}, {2, 3, 0, 0, 0}, {0, 1, 0, 0, 0},
  };
  for (u32 n = 0; n < ARRAY_SIZE(want); ++n) {
    local_shared u32 said, client_swings;
    local_shared i32 seen_hp;
    if (is_main_thread()) {
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfGear)->item[FF_PARTS_RWEAPON] =
          want[n].item == 1 ? wood : want[n].item == 2 ? staff : 0;
      ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 0), ft_skill_durable(s, mob);
    }
    lane_sync();
    ft_run(s, 2);
    if (is_main_thread()) {
      said = FT_SERVER(s, 0, FfFeed)->seq, client_swings = FT_CLIENT(s, 0, FfStride)->swings;
      const FfMob *seen = ft_mob_seen(s->c[0].w, serial);
      seen_hp = seen ? seen->hp : -1;
    }
    lane_sync();
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, want[n].skill, 0, 1200, 0);
    if (is_main_thread()) {
      if (want[n].strikes) {
        test_check_true(run.starts == 1 && run.skill[0] == (i32)want[n].skill && run.strikes == want[n].strikes);
        for (u32 k = 0; k < want[n].strikes && k < FT_SKILL_STEPS; ++k)
          test_check_true(run.damage[k] >= want[n].lo && run.damage[k] <= want[n].hi && run.flags[k] == FF_AF_MELEESKILL);
      } else {
        test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_WRONGITEM && FT_SERVER(s, 0, FfFeed)->seq == said + 1);
        test_check_true(!run.starts && !run.strikes && FT_SERVER(s, 0, FfProgress)->fp == 38 && ft_mob_get(s->sw, mob)->hp == 1000);
        test_check_true(FT_CLIENT(s, 0, FfStride)->swings == client_swings && !(FT_CLIENT(s, 0, FfStride)->flags & FF_STRIDE_SWING));
        const FfMob *seen = ft_mob_seen(s->c[0].w, serial);
        test_check_true(FT_CLIENT(s, 0, FfProgress)->fp == 38 && seen && seen->hp == seen_hp);
      }
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// the screen point at the centre of a HUD rect on a w x h canvas, placed as ff_hud_hit places it
hz_internal vec2 ft_hud_point(FfPlayHudRect r, f32 w, f32 h) {
  if (r.anchor == UI_ATTACH_POINT_RIGHT_TOP) r.x += w;
  if (r.anchor == UI_ATTACH_POINT_CENTER_TOP) r.x += w / 2;
  if (r.anchor == UI_ATTACH_POINT_LEFT_BOTTOM) r.y += h;
  vec2 at;
  at.x = r.x + r.w / 2, at.y = r.y + r.h / 2;
  return at;
}

// SetSkillQueue and the taskbar's drop refuse a skill not yet learned without a word (WndTaskBar.cpp:1806-1813,
// 1917-1924), as the server's OnSkillTaskBar check does: a level-11 Vagrant with Clean Hit 3 and Brandish 0 has a bar
// naming Brandish refused, its double-click (ff_hud_place) and a rank-0 Clean Hit's drag from the shortcut bar left
// out; Clean Hit 3's drag is taken, and Brandish once learned joins, the server taking the bar, then refusing a bar
// naming a rank-0 Over Cutter whole. A drop past the bar's end and a double-click on a full bar open no draft
void test_ff_town_action_slot_learned(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  local_shared FfPlayHud hud;
  local_shared FfPlay p;
  local_shared FfPlayMob near;
  local_shared FfDraw drawn;
  local_shared i32 ch, br;
  ft_skill_open(&s, &mob, &serial, 9512u);
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 0, 0, 38, 20);
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6, 0, 0, 0);
  if (is_main_thread()) {
    const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID && !bar->slot[0] && !bar->slot[1]);
    ch = ff_town_slot_of_job(1), br = ff_town_slot_of_job(2);
    test_check_true(ch == 1 && br > 2);
    drawn = (FfDraw){0};
    near = (FfPlayMob){.spec = &ff_mob_specs[0], .hp = 120, .serial = serial, .state = FF_MOB_IDLE,
                       .model = {.draws = &drawn, .count = 1}};
    hud = (FfPlayHud){0};
    // the client's play state as ff_town_character leaves it: Clean Hit at 0 with a point to spend
    p = (FfPlay){.remote = true, .level = 11, .skill_points = 1, .hp = 100, .target = 0, .mobs = &near, .count = 1,
                 .cmd = -1, .cmd_target = -1, .next_action = -1, .request_slot = -1};
    ff_hud_place(&hud, &p, br);
    test_check_true(!hud.drafting && !hud.bar_dirty && !hud.draft_count);
    // a press on the shortcut, a release on the first Action Slot (OnDropIcon)
    for (u32 learned = 0; learned < 2; ++learned) {
      p.slot_rank[ch] = learned ? 3 : 0, p.clean_hit = learned != 0;
      InputSystem keys = {0};
      keys.mouse_pos = ft_hud_point(ff_hud_box(ff_hud_slots[0], 32.0f * (f32)ch, 0, 32, 32), 1280, 720);
      keys.buttons[MOUSE_LEFT].pressed_this_frame = keys.buttons[MOUSE_LEFT].is_pressed = true;
      ff_play_hud_input(&hud, &p, &keys, 1280, 720);
      test_check_true(hud.drag == ch + 1);
      keys = (InputSystem){0};
      keys.mouse_pos = ft_hud_point(ff_hud_box(ff_hud_slots[1], 0, 0, 28, 32), 1280, 720);
      keys.buttons[MOUSE_LEFT].released_this_frame = true;
      ff_play_hud_input(&hud, &p, &keys, 1280, 720);
      test_check_true(learned ? hud.bar_dirty && hud.draft_count == 1 && hud.draft[0] == ch
                              : !hud.drafting && !hud.bar_dirty && !hud.draft_count);
    }
    p.slot_rank[br] = 1;
    ff_hud_place(&hud, &p, br);
    test_check_true(hud.bar_dirty && hud.draft_count == 2 && hud.draft[1] == br);
    // setup: Brandish learned on the server too, as the skill tree's request would leave it
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill[1] = 1;
    ff_town_client_bar(&s->c[0].view, &s->c[0].asks, &hud, &p);
    test_check_true(!hud.bar_dirty && hud.drafting);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar);
    test_check_true(bar->slot[0] == 1 && bar->slot[1] == 2 && !bar->slot[2]);
    ff_town_client_bar(&s->c[0].view, &s->c[0].asks, &hud, &p);
    test_check_true(!hud.drafting && hud.count == 2 && hud.queue[0] == ch && hud.queue[1] == br);
    // a learned skill dropped past the bar's end, and a double-click on a full bar, open no draft
    p.slot_rank[ch] = 3;
    InputSystem keys = {0};
    keys.mouse_pos = ft_hud_point(ff_hud_box(ff_hud_slots[0], 32.0f * (f32)ch, 0, 32, 32), 1280, 720);
    keys.buttons[MOUSE_LEFT].pressed_this_frame = keys.buttons[MOUSE_LEFT].is_pressed = true;
    ff_play_hud_input(&hud, &p, &keys, 1280, 720);
    keys = (InputSystem){0};
    keys.mouse_pos = ft_hud_point(ff_hud_box(ff_hud_slots[1], 28.0f * 3, 0, 28, 32), 1280, 720);
    keys.buttons[MOUSE_LEFT].released_this_frame = true;
    u32 notices = hud.notice_seq;
    ff_play_hud_input(&hud, &p, &keys, 1280, 720);
    test_check_true(!hud.drafting && !hud.bar_dirty && hud.notice_seq == notices + 1 && hud.count == 2);
    hud.count = 5;
    ff_hud_place(&hud, &p, ch);
    test_check_true(!hud.drafting && !hud.bar_dirty);
    hud.count = 2;
  }
  lane_sync();
  // the bar the server holds is not empty: one naming Over Cutter at rank 0 is refused whole, and the owner keeps it
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6 | 3u << 12, 0, 0, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar), *own = FT_CLIENT(s, 0, FfSkillBar);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
    test_check_true(bar->slot[0] == 1 && bar->slot[1] == 2 && !bar->slot[2]);
    test_check_true(own && own->slot[0] == 1 && own->slot[1] == 2 && !own->slot[2]);
    ff_town_client_bar(&s->c[0].view, &s->c[0].asks, &hud, &p);
    test_check_true(!hud.drafting && hud.count == 2);
    ft_destroy(s);
  }
  lane_sync();
}

// §7 cases 6, 7 and 13 and §2.10: the Action Slot. A bar out of CheckAddSkill's order is refused whole and the old one
// kept (spec 05 §9.2), and so is any edit while the bar runs (SetSkillQueue, WndTaskBar.cpp:1786); points that run
// short end it; a stop lets the playing clip land and starts nothing more. The bar and its points go to the roster with
// the character
void test_ff_town_action_slot(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9503u);
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 3u | 1u << 6, 0, 0, 0);
  if (is_main_thread()) {
    const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID && !bar->slot[0] && !bar->slot[1]);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6 | 3u << 12, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 3u << 6 | 2u << 12, 0, 0, 0);
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 12, 0, 0, 0);
  if (is_main_thread()) {
    const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar), *seen = &s->c[0].view.said.skill_bar;
    test_check_true(bar->slot[0] == 1 && bar->slot[1] == 2 && bar->slot[2] == 3 && !bar->slot[3] && !bar->slot[4]);
    test_check_true(!memcmp(seen->slot, bar->slot, sizeof bar->slot) && seen->action_point == 20 && bar->queue == -1);
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 10), ft_skill_durable(s, mob);
  }
  lane_sync();
  // case 7: 10 points run Clean Hit and Brandish (10 - 6 = 4), and 4 - 8 ends the bar before Over Cutter. An edit
  // asked as Clean Hit starts is refused and the running bar is the one kept
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 1, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 2 && run.skill[0] == 1 && run.skill[1] == 2 && run.fp[0] == 33 && run.fp[1] == 23);
    test_check_true(run.ap[0] == 10 && run.ap[1] == 4 && FT_SERVER(s, 0, FfSkillBar)->action_point == 4);
    test_check_true(run.strikes == 4 && FT_SERVER(s, 0, FfSkillBar)->queue == -1 && FT_SERVER(s, 0, FfProgress)->fp == 23);
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20), ft_skill_durable(s, mob);
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 1, 1);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->queue >= 0);
    ff_town_ask(&s->c[0].asks, FF_REQ_SKILL_BAR, 1u, 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfSkillBar *bar = FT_SERVER(s, 0, FfSkillBar);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID && bar->slot[1] == 2 && bar->slot[2] == 3);
    ff_town_ask(&s->c[0].asks, FF_REQ_SKILL_STOP, 0, 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 400);
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 5), ft_skill_durable(s, mob);
  }
  lane_sync();
  // 5 points end it after Clean Hit, and keep the 5
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 1, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.fp[0] == 33 && FT_SERVER(s, 0, FfSkillBar)->action_point == 5);
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->queue == -1 && FT_SERVER(s, 0, FfProgress)->fp == 33);
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20), ft_skill_durable(s, mob);
  }
  lane_sync();
  // the stop (OnEndSkillQueue) while Clean Hit plays: it lands, nothing follows, no point is spent
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 1, 1, 1200, 1);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.strikes == 1 && run.fp[0] == 33 && FT_SERVER(s, 0, FfSkillBar)->action_point == 20);
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->queue == -1 && ft_mob_get(s->sw, mob)->hp == 1000 - run.damage[0]);
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread())
    test_check_true(s->c[0].view.said.skill_bar.queue == -1 && s->c[0].view.said.skill_bar.action_point == 20);
  lane_sync();
  ft_leave(s, 0);
  if (is_main_thread()) {
    const FfTownSave *kept = &ecs_resource_get(s->sw, FfRoster)->saves[0];
    test_check_true(kept->skill_bar.slot[0] == 1 && kept->skill_bar.slot[1] == 2 && kept->skill_bar.slot[2] == 3);
    test_check_true(kept->skill_bar.action_point == 20);
    ft_destroy(s);
  }
  lane_sync();
}

// an Action Point for each hit of a first basic swing that took HP (MoverActEvent.cpp:1542-1547, 1655-1667): never for
// a miss, a later swing of the chain, or a target another blow killed first; the regen clock is held fresh throughout
void test_ff_town_hit_points(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, hits, misses;
  local_shared i32 ap, hp;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9508u);
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 0, 0, 0, 38, 0);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
    m->hp = m->max_hp = 100000;
    hits = misses = 0, hp = FT_SERVER(s, 0, FfCharacter)->hp;
  }
  lane_sync();
  for (u32 i = 0; i < 300 && !(hits >= 20 && misses >= 2); ++i) {
    if (is_main_thread()) {
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->point_tick = ft_tick(s) + 1;
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = hp;
      // below the cap of 100, however many swings the dice take to show two misses
      ap = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->action_point %= 50;
    }
    lane_sync();
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 0, 0, 600, 0);
    if (is_main_thread()) {
      test_check_true(run.starts == 1 && run.strikes == 1);
      b32 hit = run.damage[0] > 0;
      hits += hit, misses += !hit;
      test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == ap + (hit ? 1 : 0));
    }
    lane_sync();
  }
  if (is_main_thread()) {
    log_info("first swings: % hits, % misses", fmt_u32(hits), fmt_u32(misses));
    test_check_true(hits >= 20 && misses >= 2);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->point_tick = ft_tick(s) + 1;
    ap = FT_SERVER(s, 0, FfSkillBar)->action_point;
    s->c[0].keys = FF_KEY_CHAIN;
  }
  lane_sync();
  // the chain: ATK1 to ATK3 at L11, only the first can gain
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, 0, 0, 600, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 3 && run.strikes == 3);
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == ap + (run.damage[0] > 0 ? 1 : 0));
    s->c[0].keys = 0;
  }
  lane_sync();
  // two avatars swing at a 1-HP mob: whoever kills it gains, a blow on the corpse does not
  local_shared v3 at;
  local_shared b32 dead;
  local_shared i32 before[2];
  if (is_main_thread()) {
    ft_client_open(s, 1, 9509u, 9509u);
    at = ft_mob_get(s->sw, mob)->pos;
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 1, v3_add(at, (v3){-1.0f, 0.0f, 0.0f}));
  if (is_main_thread()) {
    ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob)->hp = 1;
    for (u32 k = 0; k < 2; ++k) {
      ecs_component_get_mut(s->sw, ft_avatar(s, k), FfCharacter)->level = 11;
      before[k] = ecs_component_get_mut(s->sw, ft_avatar(s, k), FfSkillBar)->action_point %= 50;
    }
    dead = false;
  }
  lane_sync();
  for (u32 tries = 0; tries < 20 && !dead; ++tries) {
    if (is_main_thread())
      for (u32 k = 0; k < 2; ++k) {
        ecs_component_get_mut(s->sw, ft_avatar(s, k), FfAvatar)->point_tick = ft_tick(s) + 1;
        ff_town_ask(&s->c[k].asks, FF_REQ_ATTACK, mob, serial, 0, 0);
      }
    lane_sync();
    ft_run(s, 120);
    if (is_main_thread()) dead = ft_mob_get(s->sw, mob)->state != FF_TOWN_MOB_ALIVE;
    lane_sync();
  }
  if (is_main_thread()) {
    i32 gained = FT_SERVER(s, 0, FfSkillBar)->action_point - before[0] + FT_SERVER(s, 1, FfSkillBar)->action_point - before[1];
    test_check_true(dead && gained == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// §7 case 8: past 3000 ms since the last gain the 15 Hz process adds (int)(elapsed / 3000 * 2): +2 at tick 184 (180 is
// exactly 3000, not past it), 14 at tick 1288, and never past 100 (Mover.cpp:3407-3441)
void test_ff_town_action_points(void) {
  local_shared FtSim *s;
  local_shared u32 base;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9504u, 9504u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    base = ft_tick(s) - ft_tick(s) % 4;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->action_point = 0;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->point_tick = base + 1;
  }
  lane_sync();
  ft_run_to(s, base + 183);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == 0);
  lane_sync();
  ft_run_to(s, base + 190);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == 2 && FT_SERVER(s, 0, FfAvatar)->point_tick == base + 185);
  }
  lane_sync();
  ft_run_to(s, base + 1300);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == 14 && FT_SERVER(s, 0, FfAvatar)->point_tick == base + 1289);
    test_check_true(s->c[0].view.said.skill_bar.action_point == 14);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->action_point = 99;
  }
  lane_sync();
  ft_run_to(s, base + 1300 + 400);
  local_shared i32 hp;
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == 100);
    // dead, the process never runs (IsLive, Mover.cpp:3945-3946), and the clock it left runs on: revived 600 ticks
    // later, the next process, 604 ticks (10067 ms) on, adds (int)(10067 / 3000 * 2) = 6
    base = ft_tick(s) + 4 - ft_tick(s) % 4;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->action_point = 0;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->point_tick = base + 1;
    FfCharacter *c = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter);
    hp = c->hp, c->hp = 0;
  }
  lane_sync();
  ft_run_to(s, base + 600);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == 0);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = hp;
  }
  lane_sync();
  ft_run_to(s, base + 610);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfSkillBar)->action_point == 6 && FT_SERVER(s, 0, FfAvatar)->point_tick == base + 605);
    ft_destroy(s);
  }
  lane_sync();
}

// a v7 roster text as the v6 server wrote it: version 6, no action_ lines, and the generated record of that body
hz_internal String ft_roster_barless(String v7, Allocator *a) {
  StringBuilder body = sb_create(4096, a);
  for (u32 at = 0, past = false; at < v7.len;) {
    u32 end = at;
    while (end < v7.len && v7.value[end] != '\n') ++end;
    String line = STR(v7.value + at, end - at);
    if (str_equal(line, STR_FROM_CSTR("---"))) past = true;
    if (past && !str_contains(line, STR_FROM_CSTR("action_"))) sb_append_str(&body, line), sb_append_char(&body, '\n');
    at = end + 1;
  }
  u64 hash = 0;
  test_check_true(hzt_body_hash((const u8 *)sb_get(&body), sb_length(&body), &hash));
  StringBuilder sb = sb_create(4096, a);
  sb_append(&sb, "type FfRosterFile\nversion 6\ngenerated ");
  for (i32 shift = 60; shift >= 0; shift -= 4) sb_append_char(&sb, "0123456789abcdef"[(hash >> shift) & 15u]);
  sb_append_char(&sb, '\n');
  sb_append_len(&sb, sb_get(&body), sb_length(&body));
  return STR(sb_get(&sb), sb_length(&sb));
}

// the Action Slot in the roster file: a v5 file and a v6 one, written without either field, load with an empty bar and
// no points; the bar and its points come back from the v7 file the server writes, and a v7 record holding a bar the
// server would refuse over the wire (out of order, or of a skill not learned) is a damaged file
void test_ff_town_skill_roster(void) {
  if (!is_main_thread()) return;
  CString path = "out/ff_town_skill_roster.hzt";
  ft_roster_clear(path);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
  test_check_true(ff_town_roster_parse(&disk, "tests/fixtures/roster-v4-import.hzt") == FF_ROSTER_OK && disk.count == 1);
  const FfSkillBar *v5 = &disk.saves[0].skill_bar;
  test_check_true(!v5->slot[0] && !v5->slot[4] && v5->action_point == 0 && v5->queue == -1);
  disk.saves[0].progress.skill[0] = 3, disk.saves[0].progress.skill[1] = 3, disk.saves[0].progress.skill[2] = 1;
  disk.saves[0].skill_bar = (FfSkillBar){.slot = {1, 2, 3}, .action_point = 42, .queue = 3};
  disk.due = true;
  test_check_true(ff_town_roster_write(&disk, 0));
  PlatformFileData f = os_read_file(path, &ta.allocator);
  String v7text = STR(f.buffer, f.buffer_len);
  test_check_true(f.success && str_starts_with(v7text, STR_FROM_CSTR("type FfRosterFile\nversion 8\n")));
  FfRoster again = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
  test_check_true(ff_town_roster_parse(&again, path) == FF_ROSTER_OK && again.count == 1);
  const FfSkillBar *v7 = &again.saves[0].skill_bar;
  test_check_true(v7->slot[0] == 1 && v7->slot[1] == 2 && v7->slot[2] == 3 && !v7->slot[3] && !v7->slot[4]);
  test_check_true(v7->action_point == 42 && v7->queue == -1 && again.saves[0].character.level == 2);
  // the same character as a v6 file, which never had the Action Slot's lines
  String v6text = ft_roster_barless(v7text, &ta.allocator);
  test_check_true(str_contains(v7text, STR_FROM_CSTR("action_slot")) && !str_contains(v6text, STR_FROM_CSTR("action_")));
  test_check_true(os_write_file_atomic(path, (const u8 *)v6text.value, v6text.len, 0) == OS_WRITE_OK);
  FfRoster v6 = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
  test_check_true(ff_town_roster_parse(&v6, path) == FF_ROSTER_OK && v6.count == 1);
  test_check_true(!v6.saves[0].skill_bar.slot[0] && v6.saves[0].skill_bar.action_point == 0 && v6.saves[0].character.level == 2);
  test_check_true(v6.saves[0].progress.skill[0] == 3);
  // [Over Cutter, Clean Hit], [Clean Hit, -, Brandish], an unlearned skill or points past 100 are a damaged file
  FfRosterFile *file = ALLOC(&ta.allocator, FfRosterFile);
  u32 version = 0;
  test_check_true(hzt_read_file(v7text, &FfRosterFile_typeinfo, file, &version, NULL) &&
                  version == FF_TOWN_ROSTER_VERSION);
  static const u8 bad[4][5] = {{3, 1}, {1, 0, 2}, {1, 2, 3}, {1, 2, 3}};
  for (u32 k = 0; k < 4; ++k) {
    FfRosterFile *copy = ALLOC(&ta.allocator, FfRosterFile);
    test_check_true(hzt_read_file(v7text, &FfRosterFile_typeinfo, copy, &version, NULL));
    mem_cpy(copy->characters.items[0].action_slot, bad[k], sizeof bad[k]);
    if (k == 2) copy->characters.items[0].skill[2] = 0;
    if (k == 3) copy->characters.items[0].action_point = 101;
    StringBuilder sb = sb_create(4096, &ta.allocator);
    hzt_write_file_generated(&sb, &FfRosterFile_typeinfo, copy, FF_TOWN_ROSTER_VERSION);
    test_check_true(os_write_file_atomic(path, (const u8 *)sb_get(&sb), sb_length(&sb), 0) == OS_WRITE_OK);
    test_check_true(ff_town_roster_parse(&v6, path) != FF_ROSTER_OK);
  }
  tctx_temp_allocator_end(ta);
  ft_roster_clear(path);
}

// over the network: a character leaves with a bar and points, the server restarts on its roster, and the same profile
// gets them back with the bar idle while a second profile gets an empty bar; then the same file rewritten as v6 (no
// Action Slot lines) gives the character back with an empty bar and no points
void test_ff_town_skill_rejoin(void) {
  local_shared FtSim *s;
  local_shared CString path;
  const u64 guest = 0x5eed5eed12345678ull, other = 0x0badc0de87654321ull;
  if (is_main_thread()) {
    path = "out/ff_town_skill_rejoin.hzt";
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 9601u, guest);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 11;
    FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
    g->skill[0] = 3, g->skill[1] = 3, g->skill[2] = 1;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6 | 3u << 12, 0, 0, 0);
  if (is_main_thread()) {
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->action_point = 42;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->save_dirty = true;
  }
  lane_sync();
  ft_run(s, 10);
  ft_leave(s, 0);
  for (u32 round = 0; round < 2; ++round) {
    if (is_main_thread()) {
      ft_destroy(s);
      if (round == 1) {
        TempAllocator ta = tctx_temp_allocator_begin(NULL);
        PlatformFileData f = os_read_file(path, &ta.allocator);
        test_check_true(f.success);
        String v6 = ft_roster_barless(STR(f.buffer, f.buffer_len), &ta.allocator);
        test_check_true(os_write_file_atomic(path, (const u8 *)v6.value, v6.len, 0) == OS_WRITE_OK);
        tctx_temp_allocator_end(ta);
      }
      s = ft_create(path);
      ft_client_open(s, 0, 9602u + round, guest);
      ft_client_open(s, 1, 9604u + round, other);
    }
    lane_sync();
    ft_run(s, 90);
    if (is_main_thread()) {
      const FfSkillBar *mine = &s->c[0].view.said.skill_bar, *theirs = &s->c[1].view.said.skill_bar;
      test_check_true(FT_SERVER(s, 0, FfCharacter)->level == 11 && FT_SERVER(s, 0, FfProgress)->skill[1] == 3);
      if (round == 0) {
        test_check_true(mine->slot[0] == 1 && mine->slot[1] == 2 && mine->slot[2] == 3 && !mine->slot[3]);
        test_check_true(mine->action_point == 42 && mine->queue == -1);
      } else test_check_true(!mine->slot[0] && mine->action_point == 0 && mine->queue == -1);
      test_check_true(!theirs->slot[0] && theirs->action_point == 0 && theirs->queue == -1);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}

// §7 case 2: at L11 with 28 SP, Clean Hit 0 to 3 costs 3, Brandish 0 to 3 3 and Over Cutter 0 to 1 1 (oracle §13:
// 28, 25, 22, 21); a rank past dwExpertMax 10, or ranks costing more SP than are held, are refused whole with
// TID_RESKILLPOINT_ERROR and spend nothing (DPSrvr.cpp:3282-3296)
void test_ff_town_skill_ranks(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9505u, 9505u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    for (u32 i = 0; i < 3; ++i) test_check_true(ff_job_skills[i].points == 1 && ff_job_skills[i].expert_max == 10);
    // every learned level reads its own propSkill row, not the first: the FP of ranks 1 to 10 (oracle §13)
    static const i32 fp[3][10] = {{5, 5, 5, 5, 8, 8, 8, 8, 10, 10}, {10, 10, 10, 12, 12, 12, 15, 15, 15, 15},
                                  {15, 15, 15, 18, 18, 18, 20, 20, 22, 22}};
    for (u32 i = 0; i < 3; ++i)
      for (i32 rank = 1; rank <= 10; ++rank) {
        FfSkillSpec at = ff_combat_skill_at(ff_town_skill_spec(ff_job_skills[i].id), rank);
        test_check_true(at.rank == rank && at.fp == fp[i][rank - 1]);
      }
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 11;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill_points = 28;
  }
  lane_sync();
  ft_ask_skills(s, 0, 3, 0, 0, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfProgress)->skill_points == 25 && FT_SERVER(s, 0, FfProgress)->skill[0] == 3);
  lane_sync();
  ft_ask_skills(s, 0, 3, 3, 0, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfProgress)->skill_points == 22 && FT_SERVER(s, 0, FfProgress)->skill[1] == 3);
  lane_sync();
  ft_ask_skills(s, 0, 3, 3, 1, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfProgress)->skill_points == 21 && FT_SERVER(s, 0, FfProgress)->skill[2] == 1);
  lane_sync();
  ft_ask_skills(s, 0, 10, 3, 1, 0);
  ft_ask_skills(s, 0, 11, 3, 1, 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RESKILLPOINT && g->skill[0] == 10 && g->skill_points == 14);
  }
  lane_sync();
  ft_ask_skills(s, 0, 10, 10, 10, 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->skill[1] == 3 && g->skill[2] == 1 && g->skill_points == 14);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RESKILLPOINT);
    ft_destroy(s);
  }
  lane_sync();
}

// ---------- Call Path 02: the mobs' AI, their strikes, a character's death and revival ----------

// a server on the Flaris field's first row, Small Aibatts, with count of them and its rect and timer kept
hz_internal FtSim *fm_create(CString roster, i32 count) {
  test_check_true(ff_spawn_specs[0].spec == 0 && cstr_equal(ff_mob_specs[0].name, "Small Aibatt"));
  FfSpawnSpec row = ff_spawn_specs[0];
  row.count = count;
  return ft_create_rows(roster, &row, 1);
}

hz_internal FfMob *fm_mob(FtSim *s, u32 slot) {
  return ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMob);
}

hz_internal FfMobBrain *fm_brain(FtSim *s, u32 slot) {
  return ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobBrain);
}

// the tick the server last simulated
hz_internal NetTick fm_tick(FtSim *s) { return net_sim_tick(ecs_resource_get(s->sw, NetSimTime), 0); }

// main lane: the steps that bring the server to the tick just before the next world process
hz_internal u32 fm_to_process(FtSim *s) { return (u32)((FF_TOWN_PROCESS - 1 - fm_tick(s) % FF_TOWN_PROCESS) % FF_TOWN_PROCESS); }

// every lane: exactly one more server tick, with the client frames due before it
hz_internal void fm_step(FtSim *s) {
  local_shared NetTick from;
  local_shared b32 moved;
  if (is_main_thread()) from = fm_tick(s);
  lane_sync();
  for (;;) {
    ft_run(s, 1);
    if (is_main_thread()) moved = fm_tick(s) != from;
    lane_sync();
    if (moved) break;
  }
  if (is_main_thread()) test_check_true(fm_tick(s) == from + 1);
  lane_sync();
}

hz_internal void fm_steps(FtSim *s, u32 n) {
  for (u32 i = 0; i < n; ++i) fm_step(s);
}

hz_internal f32 fm_xz(v3 a, v3 b) { return m_sqrtf(ff_town_xz(a, b)); }

hz_internal b32 fm_whole(f32 x) { return m_absf(x - (f32)(i32)(x + (x < 0 ? -0.5f : 0.5f))) < 1e-3f; }

// main lane, setup: avatar k stands on the ground at p
hz_internal void fm_place(FtSim *s, u32 k, v3 p) {
  flyff_world_height(p.x, p.z, &p.y);
  ecs_component_get_mut(s->sw, ft_avatar(s, k), FfBody)->pos = p;
}

// main lane, setup: the row's one mob back on its anchor, resting, with avatar k a metre off; returns its slot
hz_internal u32 fm_face(FtSim *s, u32 k) {
  i32 slot = ft_mob_resting(s, 0, ff_play_start);
  test_check_true(slot >= 0);
  FfMob *m = fm_mob(s, (u32)slot);
  m->pos = fm_brain(s, (u32)slot)->anchor;
  fm_place(s, k, v3_add(m->pos, (v3){1.0f, 0.0f, 0.0f}));
  return (u32)slot;
}

// every lane: avatar k swings at the mob until it rages; the tick it did
hz_internal NetTick fm_anger(FtSim *s, u32 k, u32 slot) {
  local_shared NetTick at;
  local_shared b32 done;
  if (is_main_thread()) at = 0, done = false;
  lane_sync();
  for (u32 t = 0; t < 600 && !done; ++t) {
    if (is_main_thread() && t % 60 == 0) ff_town_ask(&s->c[k].asks, FF_REQ_ATTACK, slot, fm_mob(s, slot)->serial, 0, 0);
    lane_sync();
    fm_step(s);
    if (is_main_thread() && fm_mob(s, slot)->act == FF_TOWN_ACT_RAGE) done = true, at = fm_tick(s);
    lane_sync();
  }
  if (is_main_thread()) test_check_true(done);
  lane_sync();
  return at;
}

// every lane: ticks until avatar k is dead, at most limit; the tick it died, 0 if it lives
hz_internal NetTick fm_until_dead(FtSim *s, u32 k, u32 limit) {
  local_shared NetTick at;
  if (is_main_thread()) at = 0;
  lane_sync();
  for (u32 t = 0; t < limit && !at; ++t) {
    fm_step(s);
    if (is_main_thread() && FT_SERVER(s, k, FfCharacter)->hp <= 0) at = fm_tick(s);
    lane_sync();
  }
  return at;
}

hz_internal u32 fm_feed_count(const FfFeed *f, u32 from, u32 kind) {
  u32 n = 0;
  for (u32 q = MAX(from, f->seq > FF_TOWN_FEED ? f->seq - FF_TOWN_FEED : 0); q < f->seq; ++q) n += f->kind[q % FF_TOWN_FEED] == kind;
  return n;
}

// spec 02 test 1: an Aibatt is never aggressive (AIMonster.cpp:429-430): a character parked a metre off for 60 s draws
// no swing. A mob its row counts aggressive with a prop of level 7 or more (Respawn.cpp:620-633) rages at an avatar
// inside its scan range, 8 m for this prop (ScanTarget, AIInterface.cpp:166-256)
void test_ff_mob_idle(void) {
  local_shared FtSim *s;
  local_shared u32 slot;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7101u, 0x7101ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, 0);
    const FfMobBrain *b = fm_brain(s, 0);
    test_check_true(m->state == FF_TOWN_MOB_ALIVE && m->hp == 120 && m->max_hp == 120 && m->act == FF_TOWN_ACT_IDLE);
    test_check_true(!b->active_attack && !b->counted);
    fm_place(s, 0, v3_add(m->pos, (v3){1.0f, 0.0f, 0.0f}));
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 230 && FT_SERVER(s, 0, FfProgress)->mp == 63 &&
                    FT_SERVER(s, 0, FfProgress)->fp == 32);
  }
  lane_sync();
  ft_run(s, 3600);
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, 0);
    test_check_true(m->act == FF_TOWN_ACT_IDLE && m->swing_seq == 0 && !fm_brain(s, 0)->target);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 230 && FT_SERVER(s, 0, FfAvatar)->deaths == 0);
    slot = fm_face(s, 0);
    fm_place(s, 0, v3_add(fm_mob(s, slot)->pos, (v3){0.0f, 0.0f, 7.5f}));
    fm_brain(s, slot)->active_attack = true;
  }
  lane_sync();
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    test_check_true(m->act == FF_TOWN_ACT_RAGE && m->target == FT_SERVER(s, 0, FfAvatar)->slot + 1);
    ft_destroy(s);
  }
  lane_sync();
}

typedef struct FmTrack {
  v3 last;
  b32 had;
  i64 arrived;
} FmTrack;

// spec 02 test 2: each wander pick is the mob's place plus whole metres in [-10, 10], within 30 m of its anchor; the
// rest after an arrival is 5000 + xRandom(1000) ms seen on a world process; a step is the prop's halved speed
// (AIMonster.cpp:174-217, 520-528; CreateObj.cpp:644-651). An 18-mob row counts 3 aggressive slots at the rate 0.2,
// yet no level-1 prop attacks first (test 18, Respawn.cpp:620-633)
void test_ff_mob_wander(void) {
  local_shared FtSim *s;
  local_shared FmTrack *tr;
  local_shared u32 picks, rests;
  if (is_main_thread()) {
    s = fm_create(NULL, 18);
    tr = ALLOC_ARRAY(&s->a, FmTrack, 18);
    picks = rests = 0;
  }
  lane_sync();
  ft_run(s, 61);
  if (is_main_thread()) {
    u32 counted = 0, active = 0;
    for (u32 k = 0; k < 18; ++k) {
      const FfMob *m = fm_mob(s, k);
      const FfMobBrain *b = fm_brain(s, k);
      test_check_true(m->state == FF_TOWN_MOB_ALIVE && m->hp == 120);
      const FfSpawnSpec *g = &ecs_resource_get(s->sw, FfTownMobs)->rows[0];
      test_check_true(b->anchor.x >= g->xmin && b->anchor.x <= g->xmax && b->anchor.z >= g->zmin && b->anchor.z <= g->zmax);
      counted += b->counted, active += b->active_attack;
      tr[k] = (FmTrack){.last = m->pos, .had = b->has_dest, .arrived = -1};
    }
    test_check_true(counted == 3 && active == 0);
  }
  lane_sync();
  for (u32 t = 0; t < 18000; ++t) {
    fm_step(s);
    if (is_main_thread()) {
      for (u32 k = 0; k < 18; ++k) {
        const FfMob *m = fm_mob(s, k);
        const FfMobBrain *b = fm_brain(s, k);
        FmTrack *r = &tr[k];
        // a pick, not a walk home a mob that ground collision left past RANGE_MOVE begins instead (AIMonster.cpp:174-217)
        if (b->has_dest && !r->had && !b->returning) {
          v3 d = v3_sub(b->dest, r->last);
          test_check_true(fm_whole(d.x) && fm_whole(d.z) && m_absf(d.x) <= 10.001f && m_absf(d.z) <= 10.001f);
          test_check_true(ff_town_xz(b->dest, b->anchor) <= FF_TOWN_RANGE_MOVE * FF_TOWN_RANGE_MOVE);
          if (r->arrived >= 0) {
            // the rest is drawn on the process after the arrival; a pick it then makes past RANGE_MOVE is retried on
            // each later process
            i64 rest = b->tm_move - ff_town_ms((NetTick)r->arrived);
            test_check_true(rest >= 5000 && rest <= 5999 + ff_town_ms(FF_TOWN_PROCESS) + 1);
            test_check_true((i64)fm_tick(s) - r->arrived >= 300);
            ++rests;
          }
          ++picks;
        }
        if (!b->has_dest && r->had) r->arrived = (i64)fm_tick(s);
        if (m->moving && b->has_dest) test_check_true(m_absf(fm_xz(m->pos, r->last) - 0.0375f) < 2e-3f);
        test_check_true(m->act == FF_TOWN_ACT_IDLE && m->speed == 1 && m->swing_seq == 0);
        r->had = b->has_dest, r->last = m->pos;
      }
    }
    lane_sync();
  }
  if (is_main_thread()) {
    log_info("Flaris wander: % picks, % rests measured", fmt_u32(picks), fmt_u32(rests));
    test_check_true(picks >= 500 && rests >= 400);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 02 tests 3-7 and 12: one hit enrages it at twice its speed and the first swing comes on the next process; each
// later one 5000..6999 ms on (AIMonster.cpp:156-172, 1259-1307, 2063-2071); hits land at 96% for a Vagrant with every
// outcome inside ATK1's or ATK3's range, no recovery between them, until the character dies with nothing lost and the
// mob, its target gone, stands where it is with the HP it has (AIMonster.cpp:1573-1608)
void test_ff_mob_rage(void) {
  local_shared FtSim *s;
  local_shared u32 slot, seen, swings, landed, sum;
  local_shared NetTick rage, last_swing;
  local_shared i32 hp;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7301u, 0x7301ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 0);
    FfFighter d = ff_town_gear_fighter(FT_SERVER(s, 0, FfCharacter), FT_SERVER(s, 0, FfProgress), FT_SERVER(s, 0, FfGear),
                                       FT_SERVER(s, 0, FfBuffs));
    test_check_true(ff_mob_hit_rate(&ff_mob_specs[0], &d) == 96);
  }
  lane_sync();
  rage = fm_anger(s, 0, slot);
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    test_check_true(m->speed == FF_TOWN_CHASE && m->target == FT_SERVER(s, 0, FfAvatar)->slot + 1 && rage % FF_TOWN_PROCESS == 0);
    test_check_true(fm_brain(s, slot)->tm_attack_delay == ff_town_ms(rage));
    seen = FT_SERVER(s, 0, FfFeed)->seq;
    swings = m->swing_seq, landed = sum = 0, last_swing = 0;
    hp = FT_SERVER(s, 0, FfCharacter)->hp;
  }
  lane_sync();
  for (u32 t = 0; t < 12000; ++t) {
    fm_step(s);
    local_shared b32 dead;
    if (is_main_thread()) {
      const FfMob *m = fm_mob(s, slot);
      NetTick now = fm_tick(s);
      if (m->swing_seq != swings) {
        test_check_true(m->swing_seq == swings + 1 && now % FF_TOWN_PROCESS == 0);
        if (!last_swing) test_check_true(now == rage + FF_TOWN_PROCESS);
        else test_check_true(now - last_swing >= 300 && now - last_swing <= 420 + FF_TOWN_PROCESS);
        swings = m->swing_seq, last_swing = now;
      }
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      for (; seen < f->seq; ++seen) {
        u32 at = seen % FF_TOWN_FEED;
        if (f->kind[at] == FF_FEED_DEATH) test_check_true(f->a[at] == slot);
        if (f->kind[at] != FF_FEED_STRUCK) continue;
        u32 flags = f->a[at] >> 16;
        i32 d = f->b[at];
        test_check_true((f->a[at] & 0xffffu) == slot);
        if (flags & FF_AF_MISS) {
          test_check_true(d == 0 && m->swing_method != 3);
          continue;
        }
        b32 capped = d == hp;
        if (m->swing_method == 3) test_check_true(capped || d == 2 || d == 3 || (d >= 14 && d <= 27));
        else test_check_true(capped || d == 1 || d == 2 || (d >= 10 && d <= 17));
        hp -= d, sum += (u32)d, ++landed;
      }
      // in attack mode the whole fight: the HP only falls
      test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == hp);
      dead = hp <= 0;
    }
    lane_sync();
    if (dead) break;
  }
  if (is_main_thread()) {
    const FfAvatar *a = FT_SERVER(s, 0, FfAvatar);
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    log_info("Flaris rage: % swings, % landed for 230 HP", fmt_u32(swings), fmt_u32(landed));
    test_check_true(sum == 230 && landed >= 9 && swings >= landed);
    test_check_true(a->deaths == 1 && a->atk_cnt == 0 && f->kind[(f->seq - 1) % FF_TOWN_FEED] == FF_FEED_DEATH);
    test_check_true(FT_SERVER(s, 0, FfProgress)->xp == 0 && ft_ground_count(s->sw) == 0);
    hp = fm_mob(s, slot)->hp;
    test_check_true(hp < 120);
  }
  lane_sync();
  fm_steps(s, 2 * FF_TOWN_PROCESS);
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    // STATE_IDLE again where it stood: no walk home inside RANGE_MOVE, the HP it had, its wander resumed
    test_check_true(m->act == FF_TOWN_ACT_IDLE && m->hp == hp && m->target == 0 && m->speed == 1);
    test_check_true(fm_xz(m->pos, fm_brain(s, slot)->anchor) < 1.0f);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 02 tests 4-6 and 18: the hit chance for a fresh Vagrant; the damage formula enumerated over every critical,
// attack, defense-item and block outcome as independent draws, against spec 02's exact distribution; and ff_mob_hit
// on the mover's own xRand, where a critical is an even word under 100, so the next-but-one word drawn for the attack
// is even too and the critical maxima are 16 and 26, not the 17 and 27 independent draws reach. MonsterHitRate 2.0
// doubles the attack before defense (MoverAttack.cpp:1153-1157); the deathblow is 1 in 22 at full HP and none at 5 of 120
void test_ff_mob_hit_odds(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7401u, 0x7401ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(ff_mob_deathblow_odds(120, 120) == 22 && ff_mob_deathblow_odds(5, 120) == 0 &&
                    ff_mob_deathblow_odds(6, 120) == 1);
    const FfMobSpec *m = &ff_mob_specs[0];
    FfFighter d = ff_town_gear_fighter(FT_SERVER(s, 0, FfCharacter), FT_SERVER(s, 0, FfProgress), FT_SERVER(s, 0, FfGear),
                                       FT_SERVER(s, 0, FfBuffs));
    test_check_true(ff_mob_hit_rate(m, &d) == 96 && m->dex / 10 == 1);
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    f64 *one = ALLOC_ARRAY(&ta.allocator, f64, 64), *three = ALLOC_ARRAY(&ta.allocator, f64, 64);
    for (u32 v = 0; v < 64; ++v) one[v] = three[v] = 0;
    i32 top[2][2] = {{0, 0}, {0, 0}};
    i32 items = MAX(1, d.armor_max - d.armor_min);
    for (u32 blow = 0; blow < 2; ++blow) {
      f64 *into = blow ? three : one;
      for (i32 crit = 0; crit < 2; ++crit) {
        i32 lo = blow ? m->atk3_min : m->atk_min, hi = blow ? m->atk3_max : m->atk_max;
        if (crit) ff_mob_critical(m, &d, &lo, &hi);
        f64 w = (crit ? 1.0 : 99.0) / 100.0 / MAX(1, hi - lo) / items;
        for (i32 atk = lo; atk < MAX(lo + 1, hi); ++atk) {
          i32 power = ff_mob_power(m, &d, atk, 1);
          for (i32 it = 0; it < items; ++it) {
            i32 pre = ff_mob_defended(m, &d, power, d.armor_min + it);
            for (i32 roll = 0; roll < (pre > 0 ? 80 : 1); ++roll) {
              u32 flags = FF_AF_GENERIC;
              i32 v = ff_mob_dealt(m, &d, power, pre, roll, &flags);
              test_check_true(v >= 1 && v < 64);
              into[v] += w / (pre > 0 ? 80 : 1);
              if (crit && !(flags & FF_AF_BLOCKING)) top[blow][0] = MAX(top[blow][0], v);
            }
          }
        }
      }
    }
    f64 total = 0, sum1 = 0, sum3 = 0;
    for (u32 v = 0; v < 64; ++v) {
      total += one[v], sum1 += one[v] * v, sum3 += three[v] * v;
      if (!(v == 1 || v == 2 || (v >= 10 && v <= 17))) test_check_true(one[v] == 0);
      if (!(v == 2 || v == 3 || (v >= 14 && v <= 27))) test_check_true(three[v] == 0);
    }
    log_info("Flaris mob formula: P(10) %, P(11) %, P(1) %, mean % and ATK3 %", fmt_f64(one[10]), fmt_f64(one[11]),
             fmt_f64(one[1]), fmt_f64(sum1), fmt_f64(sum3));
    test_check_true(m_absf((f32)(total - 1)) < 1e-6f && top[0][0] == 17 && top[1][0] == 27);
    test_check_true(m_absf((f32)(one[10] - 297.0 / 800)) < 1e-6f && m_absf((f32)(one[11] - 223.0 / 400)) < 1e-6f);
    test_check_true(m_absf((f32)(one[1] - 199.0 / 3200)) < 1e-6f);
    test_check_true(m_absf((f32)(sum1 - 10.033125)) < 1e-5f && m_absf((f32)(sum3 - 14.8083125)) < 1e-5f);
    // the production draws: every critical a mover's xRand can roll, from 400000 starting words
    PCG32_State rng = pcg32_new(2, 54);
    u32 n = 400000, plain = 0, crits = 0;
    for (u32 i = 0; i < n; ++i) {
      u32 seed = pcg32_next(&rng), d1 = seed, d2 = seed, d3 = seed, f1, f2, f3;
      i32 a = ff_mob_hit(m, m->atk_min, m->atk_max, 1, &d, &d1, &f1);
      i32 b = ff_mob_hit(m, m->atk_min, m->atk_max, 2, &d, &d2, &f2);
      i32 c = ff_mob_hit(m, m->atk3_min, m->atk3_max, 1, &d, &d3, &f3);
      test_check_true(one[a] > 0 && three[c] > 0 && d1 == d3);
      if (f1 & FF_AF_CRITICAL) {
        ++crits;
        test_check_true((seed * 1103515245u + 12345u) % 2 == 0);
        if (!(f1 & FF_AF_BLOCKING)) top[0][1] = MAX(top[0][1], a);
        if (!(f3 & FF_AF_BLOCKING)) top[1][1] = MAX(top[1][1], c);
      }
      if (f1 != FF_AF_GENERIC) continue;
      test_check_true((a == 10 || a == 11) && b == a + 16);
      ++plain;
    }
    log_info("Flaris mob xRand: % criticals, maxima % and %", fmt_u32(crits), fmt_i32(top[0][1]), fmt_i32(top[1][1]));
    test_check_true(crits > n / 200 && top[0][1] == 16 && top[1][1] == 26 && plain > n / 2);
    tctx_temp_allocator_end(ta);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 02 test 8: after a hit, no recovery for the 150 processes of attack mode, then +16 HP three seconds after its
// last push of the clock and every three seconds after (Mover.cpp:8384-8405, 9227-9230)
void test_ff_mob_recovery(void) {
  local_shared FtSim *s;
  local_shared NetTick start, rise[2];
  local_shared i32 hp;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7501u, 0x7501ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    FfCharacter *c = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter);
    hp = c->hp = 150;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->atk_cnt = 1;
    start = fm_tick(s), rise[0] = rise[1] = 0;
  }
  lane_sync();
  for (u32 t = 0; t < 1000; ++t) {
    fm_step(s);
    if (is_main_thread()) {
      i32 now = FT_SERVER(s, 0, FfCharacter)->hp;
      if (now != hp) {
        test_check_true(now == hp + 16 && !rise[1]);
        rise[rise[0] ? 1 : 0] = fm_tick(s), hp = now;
      }
    }
    lane_sync();
  }
  if (is_main_thread()) {
    i64 first = (i64)(rise[0] - start);
    test_check_true(rise[0] && rise[1] && first >= 149 * FF_TOWN_PROCESS + 176 && first <= 150 * FF_TOWN_PROCESS + 184);
    test_check_true(rise[1] - rise[0] == 184 && hp == 182);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 02 test 9: 120 m from where it was last hit, or 150 m from its anchor, it walks home at 2.66 with no target
// (AIMonster.cpp:286-299, 1666-1695); a hit then is a miss for nothing (AttackArbiter.cpp:424-428); within 7 m of home
// it is whole again (300-310, 334-338); held still, it is put home 20 s after it turned (367-372)
void test_ff_mob_leash(void) {
  local_shared FtSim *s;
  local_shared u32 slot, seq;
  local_shared v3 anchor, pin;
  local_shared NetTick turned, home;
  local_shared i32 hp;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7601u, 0x7601ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) slot = fm_face(s, 0), anchor = fm_brain(s, slot)->anchor;
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) {
    test_check_true(fm_xz(fm_brain(s, slot)->hit_at, anchor) < 0.01f);
    fm_place(s, 0, v3_add(anchor, (v3){0.0f, 0.0f, -200.0f}));
  }
  lane_sync();
  for (u32 t = 0; t < 4000; ++t) {
    fm_step(s);
    local_shared b32 back;
    if (is_main_thread()) back = fm_mob(s, slot)->act != FF_TOWN_ACT_RAGE;
    lane_sync();
    if (back) break;
  }
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    const FfMobBrain *b = fm_brain(s, slot);
    f32 off = fm_xz(m->pos, b->hit_at);
    log_info("Flaris leash: turned % m from the hit", fmt_f32(off));
    test_check_true(m->act == FF_TOWN_ACT_RETURN && m->speed == FF_TOWN_HOMEWARD && m->target == 0 && !b->target);
    test_check_true(off > FF_TOWN_LEASH_DAMAGE && off <= FF_TOWN_LEASH_DAMAGE + FF_TOWN_CHASE * 0.0375f * FF_TOWN_PROCESS + 0.01f);
    pin = m->pos, seq = m->strike_seq, hp = m->hp;
    fm_place(s, 0, v3_add(pin, (v3){1.0f, 0.0f, 0.0f}));
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, slot, m->serial, 0, 0);
  }
  lane_sync();
  for (u32 t = 0; t < 90; ++t) {
    if (is_main_thread()) fm_mob(s, slot)->pos = pin;
    lane_sync();
    fm_step(s);
    local_shared b32 struck;
    if (is_main_thread()) struck = fm_mob(s, slot)->strike_seq != seq;
    lane_sync();
    if (struck) break;
  }
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    u32 i = seq % FF_MOB_STRIKES;
    test_check_true(m->strike_seq == seq + 1 && m->strike_damage[i] == 0 && (m->strike_flags[i] & FF_AF_MISS));
    test_check_true(m->hp == hp && m->act == FF_TOWN_ACT_RETURN);
  }
  lane_sync();
  for (u32 t = 0; t < 4000; ++t) {
    fm_step(s);
    local_shared b32 back;
    if (is_main_thread()) back = fm_mob(s, slot)->act == FF_TOWN_ACT_IDLE;
    lane_sync();
    if (back) break;
  }
  if (is_main_thread()) {
    FfMob *m = fm_mob(s, slot);
    FfMobBrain *b = fm_brain(s, slot);
    test_check_true(m->act == FF_TOWN_ACT_IDLE && m->hp == m->max_hp && m->speed == 1 && !b->returning);
    test_check_true(fm_xz(m->pos, anchor) < FF_TOWN_RANGE_HOME);
    // 100 m out, so 150 m from the anchor comes before 120 m from the hit
    m->pos = v3_add(anchor, (v3){0.0f, 0.0f, -100.0f});
    flyff_world_height(m->pos.x, m->pos.z, &m->pos.y);
    b->tm_move = INT64_MAX / 2, b->has_dest = false;
    fm_place(s, 0, v3_add(m->pos, (v3){1.0f, 0.0f, 0.0f}));
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) fm_place(s, 0, v3_add(anchor, (v3){0.0f, 0.0f, -300.0f}));
  lane_sync();
  for (u32 t = 0; t < 4000; ++t) {
    fm_step(s);
    local_shared b32 back;
    if (is_main_thread()) back = fm_mob(s, slot)->act != FF_TOWN_ACT_RAGE;
    lane_sync();
    if (back) break;
  }
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    f32 off = fm_xz(m->pos, anchor);
    test_check_true(m->act == FF_TOWN_ACT_RETURN && off > FF_TOWN_LEASH_BEGIN && off <= FF_TOWN_LEASH_BEGIN + 0.31f);
    test_check_true(fm_xz(m->pos, fm_brain(s, slot)->hit_at) < FF_TOWN_LEASH_DAMAGE);
    pin = m->pos, turned = fm_tick(s), home = 0;
  }
  lane_sync();
  for (u32 t = 0; t < 1300 && !home; ++t) {
    if (is_main_thread()) fm_mob(s, slot)->pos = pin;
    lane_sync();
    fm_step(s);
    if (is_main_thread() && fm_xz(fm_mob(s, slot)->pos, anchor) < 1.0f) home = fm_tick(s);
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(home && home - turned >= 1200 && home - turned <= 1200 + FF_TOWN_PROCESS);
    test_check_true(fm_mob(s, slot)->pos.x == anchor.x && fm_mob(s, slot)->pos.z == anchor.z);
  }
  lane_sync();
  fm_steps(s, 2 * FF_TOWN_PROCESS);
  if (is_main_thread()) {
    test_check_true(fm_mob(s, slot)->act == FF_TOWN_ACT_IDLE && fm_mob(s, slot)->hp == fm_mob(s, slot)->max_hp);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 02 tests 10-11: its target inside a RA_SAFETY region sends it home on the next process (AIMonster.cpp:1610-1615);
// moved under 2 m in the 15 s since its last swing, it warps onto its target (1631-1650)
void test_ff_mob_safety_stuck(void) {
  local_shared FtSim *s;
  local_shared u32 slot;
  local_shared v3 pin, town;
  local_shared NetTick warp;
  local_shared i64 due;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7701u, 0x7701ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) slot = fm_face(s, 0);
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) {
    // the safe point nearest its anchor: a metre inside the closest RA_SAFETY rect
    town = (v3){0};
    v3 anchor = fm_brain(s, slot)->anchor;
    for (u32 i = 0; i < FF_SAFETY_RECT_COUNT; ++i) {
      const FfSafetyRect *r = &ff_safety_rects[i];
      v3 c = {m_clampf(anchor.x, r->xmin + 1.0f, r->xmax - 1.0f), 0.0f, m_clampf(anchor.z, r->zmin + 1.0f, r->zmax - 1.0f)};
      if (ff_town_safe(c) && fm_xz(c, anchor) < FF_TOWN_LEASH_DAMAGE - 10.0f && (!town.x || fm_xz(c, anchor) < fm_xz(town, anchor)))
        town = c;
    }
    test_check_true(town.x != 0 && ff_town_safe(town) && !ff_town_safe(fm_brain(s, slot)->anchor));
    fm_place(s, 0, town);
  }
  lane_sync();
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) test_check_true(fm_mob(s, slot)->act == FF_TOWN_ACT_RETURN);
  lane_sync();
  for (u32 t = 0; t < 4000; ++t) {
    fm_step(s);
    local_shared b32 back;
    if (is_main_thread()) back = fm_mob(s, slot)->act == FF_TOWN_ACT_IDLE;
    lane_sync();
    if (back) break;
  }
  if (is_main_thread()) fm_place(s, 0, v3_add(fm_mob(s, slot)->pos, (v3){1.0f, 0.0f, 0.0f}));
  lane_sync();
  fm_anger(s, 0, slot);
  fm_steps(s, 2 * FF_TOWN_PROCESS);
  if (is_main_thread()) {
    test_check_true(fm_mob(s, slot)->swing_seq > 0);
    pin = fm_mob(s, slot)->pos, due = fm_brain(s, slot)->tm_attack, warp = 0;
    fm_place(s, 0, v3_add(pin, (v3){12.0f, 0.0f, 0.0f}));
  }
  lane_sync();
  for (u32 t = 0; t < 1200 && !warp; ++t) {
    if (is_main_thread()) fm_mob(s, slot)->pos = pin;
    lane_sync();
    fm_step(s);
    if (is_main_thread() && fm_xz(fm_mob(s, slot)->pos, FT_SERVER(s, 0, FfBody)->pos) < 0.01f) warp = fm_tick(s);
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(warp && ff_town_ms(warp) > due && ff_town_ms(warp) - due <= ff_town_ms(FF_TOWN_PROCESS) + 1);
    test_check_true(fm_mob(s, slot)->act == FF_TOWN_ACT_RAGE);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 02 tests 12-14: a revival asked alive changes nothing (DPSrvr.cpp:1067-1070). Dead 600 ticks at a spot in no
// revival rect, two asks revive once at the nearest Lodestar with 20% pools (1086-1133); the stale recovery clock then
// gives +16 on the first process (Mover.cpp:8167-8169, 8387-8399), and for 75 processes no strike lands. Revived 60
// ticks after a death in the fight, the clock still runs from that death
void test_ff_mob_revival(void) {
  local_shared FtSim *s;
  local_shared u32 slot, seq, swings;
  local_shared NetTick died, revived, healed;
  local_shared v3 at, lodestar;
  local_shared i32 hp;
  local_shared f64 clock;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 7801u, 0x7801ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 0);
    seq = FT_SERVER(s, 0, FfFeed)->seq, at = FT_SERVER(s, 0, FfBody)->pos, hp = FT_SERVER(s, 0, FfCharacter)->hp;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_REVIVE, 0, 0, 0, 0);
  if (is_main_thread()) {
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    test_check_true(f->seq == seq && !f->refused && FT_SERVER(s, 0, FfCharacter)->hp == hp);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) == 0 && FT_SERVER(s, 0, FfAvatar)->guard_until == 0);
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
  lane_sync();
  died = fm_until_dead(s, 0, 1200);
  ft_run(s, 600);
  if (is_main_thread()) {
    test_check_true(died && FT_SERVER(s, 0, FfCharacter)->hp == 0 && FT_SERVER(s, 0, FfAvatar)->deaths == 1);
    at = (v3){6925.0f, 96.45f, -2960.0f};
    for (u32 i = 0; i < FF_REVIVAL_RECT_COUNT; ++i) {
      const FfRevivalRect *r = &ff_revival_rects[i];
      test_check_true(!(at.x >= r->xmin && at.x < r->xmax && at.z > r->zmin && at.z <= r->zmax));
    }
    f32 best = -1;
    for (u32 i = 0; i < FF_REVIVAL_SPEC_COUNT; ++i) {
      v3 p = {ff_revival_specs[i].x, ff_revival_specs[i].y, ff_revival_specs[i].z};
      if (best < 0 || v3_distancesq(at, p) < best) best = v3_distancesq(at, p), lodestar = p;
    }
    test_check_true(m_absf(lodestar.x - 6968.385f) < 0.01f && m_absf(lodestar.z + 3328.863f) < 0.01f);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBody)->pos = at;
    seq = FT_SERVER(s, 0, FfFeed)->seq, revived = healed = 0;
    ff_town_ask(&s->c[0].asks, FF_REQ_REVIVE, 0, 0, 0, 0);
    ff_town_ask(&s->c[0].asks, FF_REQ_REVIVE, 0, 0, 0, 0);
  }
  lane_sync();
  for (u32 t = 0; t < 120; ++t) {
    fm_step(s);
    if (is_main_thread()) {
      const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
      const FfProgress *g = FT_SERVER(s, 0, FfProgress);
      if (!revived && c->hp > 0) {
        revived = fm_tick(s);
        test_check_true((c->hp == 46 || (c->hp == 62 && revived % FF_TOWN_PROCESS == 0)) && g->mp == 12 && g->fp == 6);
        test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, lodestar) == 0 && g->xp == 0);
      }
      if (revived && !healed && c->hp == 62) healed = fm_tick(s);
      if (healed) test_check_true(c->hp == 62 && g->mp == 12 && g->fp == 6);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(revived && healed && healed - revived < FF_TOWN_PROCESS);
    test_check_true(fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_REVIVED) == 1 && FT_SERVER(s, 0, FfAvatar)->deaths == 1);
    slot = fm_face(s, 0);
    hp = FT_SERVER(s, 0, FfCharacter)->hp, seq = FT_SERVER(s, 0, FfFeed)->seq, swings = fm_mob(s, slot)->swing_seq;
  }
  lane_sync();
  fm_anger(s, 0, slot);
  for (u32 t = 0; t < 120; ++t) {
    fm_step(s);
    local_shared b32 done;
    if (is_main_thread()) done = fm_mob(s, slot)->swing_seq > swings && !fm_brain(s, slot)->striking;
    lane_sync();
    if (done) break;
  }
  if (is_main_thread()) {
    test_check_true(fm_mob(s, slot)->swing_seq > swings && (i32)(fm_tick(s) - FT_SERVER(s, 0, FfAvatar)->guard_until) < 0);
    test_check_true(FT_SERVER(s, 0, FfAvatar)->guard_until == revived + FF_TOWN_REVIVAL_GUARD * FF_TOWN_PROCESS);
    test_check_true(fm_tick(s) - revived < FF_TOWN_REVIVAL_GUARD * FF_TOWN_PROCESS);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == hp && fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_STRUCK) == 0);
  }
  lane_sync();
  fm_steps(s, FF_TOWN_REVIVAL_GUARD * FF_TOWN_PROCESS);
  if (is_main_thread()) {
    test_check_true((i32)(fm_tick(s) - FT_SERVER(s, 0, FfAvatar)->guard_until) >= 0 && fm_mob(s, slot)->act == FF_TOWN_ACT_RAGE);
    // setup: HP for a hit or two first, so it dies in attack mode with its recovery clock pushed by each process
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 25;
  }
  lane_sync();
  died = fm_until_dead(s, 0, 3600);
  if (is_main_thread()) {
    test_check_true(died && FT_SERVER(s, 0, FfAvatar)->deaths == 2 && FT_SERVER(s, 0, FfAvatar)->atk_cnt == 0);
    clock = FT_SERVER(s, 0, FfAvatar)->recovery_at, revived = healed = 0;
    test_check_true(clock * 60.0 > (f64)died && clock * 60.0 <= (f64)died + 180.5);
  }
  lane_sync();
  ft_run(s, 60);
  ft_ask(s, 0, FF_REQ_REVIVE, 0, 0, 0, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 46);
  lane_sync();
  for (u32 t = 0; t < 240 && !healed; ++t) {
    fm_step(s);
    if (is_main_thread() && FT_SERVER(s, 0, FfCharacter)->hp != 46) {
      healed = fm_tick(s);
      test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 62);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    // the first process strictly after the clock (Mover.cpp:8389)
    test_check_true(healed && (f64)healed / 60.0 > clock && (f64)(healed - FF_TOWN_PROCESS) / 60.0 <= clock + 1e-9);
    test_check_true(healed - died >= 176 && healed - died <= 184);
    ft_destroy(s);
  }
  lane_sync();
}

hz_internal const FfTownSave *fm_save(FtSim *s, u64 guest) {
  const FfRoster *r = ecs_resource_get(s->sw, FfRoster);
  for (u32 i = 0; i < r->count; ++i)
    if (r->saves[i].guest == guest) return &r->saves[i];
  return NULL;
}

// spec 02 tests 15-16: leaving alive mid-fight, the mob drops its target on its next process and stands unhealed, and
// the character comes back as it left; leaving dead, it is saved alive at the Lodestar with 80% HP and MP and FP
// raised to 80% if lower (DestroyPlayer, User.cpp:4004-4048, 4065-4072)
void test_ff_mob_logout(void) {
  local_shared FtSim *s;
  local_shared CString path;
  local_shared u32 slot;
  local_shared i32 hp, mob_hp, mp, fp;
  local_shared v3 at;
  if (is_main_thread()) {
    path = "out/ff_mob_roster_test.hzt";
    ft_roster_clear(path);
    s = fm_create(path, 1);
    ft_client_open(s, 0, 7901u, 0x7901ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) slot = fm_face(s, 0);
  lane_sync();
  fm_anger(s, 0, slot);
  fm_steps(s, 2 * FF_TOWN_PROCESS);
  if (is_main_thread()) {
    hp = FT_SERVER(s, 0, FfCharacter)->hp, mob_hp = fm_mob(s, slot)->hp, at = fm_mob(s, slot)->pos;
    test_check_true(mob_hp < 120);
  }
  lane_sync();
  ft_leave(s, 0);
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) {
    const FfMob *m = fm_mob(s, slot);
    test_check_true(m->act == FF_TOWN_ACT_IDLE && m->hp == mob_hp && m->target == 0 && fm_xz(m->pos, at) < 1e-3f);
    const FfTownSave *v = fm_save(s, 0x7901ull);
    test_check_true(v && !v->live && v->character.hp == hp);
    ft_client_open(s, 0, 7902u, 0x7901ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    i32 now = FT_SERVER(s, 0, FfCharacter)->hp;
    test_check_true(now == hp);
    slot = fm_face(s, 0);
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
  lane_sync();
  test_check_true(fm_until_dead(s, 0, 1200) != 0);
  if (is_main_thread()) {
    mp = FT_SERVER(s, 0, FfProgress)->mp, fp = FT_SERVER(s, 0, FfProgress)->fp, at = FT_SERVER(s, 0, FfBody)->pos;
  }
  lane_sync();
  ft_leave(s, 0);
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) {
    const FfTownSave *v = fm_save(s, 0x7901ull);
    test_check_true(v && v->character.hp == 184 && v->progress.mp == MAX(mp, 50) && v->progress.fp == MAX(fp, 25));
    test_check_true(v3_distancesq(v->body.pos, ff_town_revival_at(at)) == 0);
    test_check_true(fm_mob(s, slot)->act == FF_TOWN_ACT_IDLE);
    ft_client_open(s, 0, 7903u, 0x7901ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    i32 now = FT_SERVER(s, 0, FfCharacter)->hp;
    test_check_true(now == 184 && fm_xz(FT_SERVER(s, 0, FfBody)->pos, ff_town_revival_at(at)) < 1e-3f);
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}

// spec 02 test 17: a corpse is OBJSTA_DEAD 180 steps, OBJSTA_DISAPPEAR until it is deleted on step 241
// (ActionMoverState.cpp:540-579); the row then fires every m_cbTime + 1 seconds on the second's tick, m_uTime x
// xRandom(50, 150) / 100, every other fire only to half the row, a row of one filling nothing (Respawn.cpp:425-486)
void test_ff_mob_respawn(void) {
  local_shared FtSim *s;
  local_shared u32 slot, serial, fires;
  local_shared NetTick died, gone, faded, back, fired;
  local_shared i32 count, rolled;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8101u, 0x8101ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 0);
    serial = fm_mob(s, slot)->serial;
    fm_mob(s, slot)->hp = 1;
  }
  lane_sync();
  ft_kill(s, 0, (i32)slot, serial);
  if (is_main_thread()) {
    died = fm_brain(s, slot)->died_tick, gone = faded = back = fired = 0, fires = 0;
    count = ecs_resource_get(s->sw, FfTownMobs)->countdown[0];
    test_check_true(fm_mob(s, slot)->state == FF_TOWN_MOB_CORPSE && fm_tick(s) - died < 180);
  }
  lane_sync();
  for (u32 t = 0; t < 4800 && !back; ++t) {
    fm_step(s);
    if (is_main_thread()) {
      const FfMob *m = fm_mob(s, slot);
      const FfTownMobs *ms = ecs_resource_get(s->sw, FfTownMobs);
      NetTick now = fm_tick(s);
      if (m->state == FF_TOWN_MOB_DISAPPEAR && !faded) faded = now;
      if (m->state == FF_TOWN_MOB_EMPTY && !gone) gone = now;
      if (ms->countdown[0] > count) {
        // a fire: the next wait rolled, every second's tick
        test_check_true(now % 60 == 0 && ms->countdown[0] >= 7 && ms->countdown[0] <= 22);
        if (fired) test_check_true(now - fired == (NetTick)(rolled + 1) * 60);
        b32 half = !ms->half[0];
        if (m->state == FF_TOWN_MOB_ALIVE) {
          test_check_true(!half && gone);
          back = now;
        } else if (gone) {
          test_check_true(half);
        }
        fired = now, rolled = ms->countdown[0], ++fires;
      } else if (count >= 0 && ms->countdown[0] != count - 1 && now % 60 == 0) {
        test_check_true(false);
      }
      if (now % 60 == 0) count = ms->countdown[0];
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(faded - died == 180 && gone - died == 241 && back);
    const FfMob *m = fm_mob(s, slot);
    const FfMobBrain *b = fm_brain(s, slot);
    test_check_true(m->hp == 120 && m->max_hp == 120 && m->act == FF_TOWN_ACT_IDLE && m->serial == serial + 1);
    test_check_true(fm_xz(m->pos, b->anchor) <= 0.0375f + 1e-4f && b->target == 0);
    ft_destroy(s);
  }
  lane_sync();
}
// review r1 finding 1: A deals the most damage and dies a metre from the mob, then B finishes it. RemoveAllEnemies
// (Mover.cpp:5052-5103, 5270-5284) took A's damage out of the ledger and its total, so B owns the drop and takes the
// whole EXP, while A, one EXP short of its next level, stays dead: no share, no level, no refill in place
void test_ff_mob_death_credit(void) {
  local_shared FtSim *s;
  local_shared u32 slot, serial, seq_a, seq_b;
  local_shared i32 level_a;
  local_shared i64 xp_a;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8201u, 0x8201ull);
    ft_client_open(s, 1, 8202u, 0x8202ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 0);
    fm_place(s, 1, v3_add(fm_mob(s, slot)->pos, (v3){-1.0f, 0.0f, 0.0f}));
    serial = fm_mob(s, slot)->serial;
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) {
    // setup: A hurt it for 100 and B for 10, it has one HP left, and A one
    ft_ledger(s, (i32)slot, ft_avatar(s, 0), 100, ft_avatar(s, 1), 10);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
    test_check_true(fm_brain(s, slot)->target == ft_avatar(s, 0));
  }
  lane_sync();
  test_check_true(fm_until_dead(s, 0, 2400) != 0);
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) {
    const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies);
    u32 named = 0;
    for (u32 j = 0; j < FF_TOWN_ENEMIES; ++j) {
      test_check_true(e->enemy[j] != ft_avatar(s, 0));
      named += e->hit[j] > 0;
    }
    test_check_true(named == 1 && e->total == 10 && fm_mob(s, slot)->hp == 1 && fm_brain(s, slot)->target == 0);
    test_check_true(fm_mob(s, slot)->state == FF_TOWN_MOB_ALIVE && fm_mob(s, slot)->act != FF_TOWN_ACT_RAGE);
    FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    xp_a = g->xp = ff_town_next_xp(c) - 1, level_a = c->level;
    seq_a = FT_SERVER(s, 0, FfFeed)->seq, seq_b = FT_SERVER(s, 1, FfFeed)->seq;
    // setup: B a metre from the mob wherever its walk back left it, and outliving the blows its swings draw
    fm_place(s, 1, v3_add(fm_mob(s, slot)->pos, (v3){-1.0f, 0.0f, 0.0f}));
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfCharacter)->hp = 100000;
  }
  lane_sync();
  ft_kill(s, 1, (i32)slot, serial);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfMobSpec *m = &ff_mob_specs[0];
    const FfCharacter *a = FT_SERVER(s, 0, FfCharacter), *b = FT_SERVER(s, 1, FfCharacter);
    test_check_true(fm_mob(s, slot)->state != FF_TOWN_MOB_ALIVE);
    test_check_true(a->hp == 0 && a->level == level_a && FT_SERVER(s, 0, FfProgress)->xp == xp_a);
    test_check_true(fm_feed_count(FT_SERVER(s, 0, FfFeed), seq_a, FF_FEED_EXP) == 0 && !ft_ground_owned(s->sw, ft_avatar(s, 0)));
    i64 whole = ft_exp_share(m->xp, 1, 1, 1, m->level, ff_level_specs[1].cap);
    test_check_true(b->level >= 1 && fm_feed_sum(FT_SERVER(s, 1, FfFeed), seq_b, FF_FEED_EXP) == (i32)whole && whole > 0);
    ft_destroy(s);
  }
  lane_sync();
}

// review r1 finding 2: 72 mobs, past the old 64-strike cap, reach their hit frames on one tick against eight avatars.
// Each mob resolves its own strike on its own lane and the avatars take them in slot order, so every one lands with
// the damage ff_mob_hit gives that mob's own xRand, whatever the lane count
void test_ff_mob_volley(void) {
  local_shared FtSim *s;
  local_shared NetTick due;
  local_shared u32 alive, seq[8];
  local_shared i32 before[8];
  if (is_main_thread()) {
    s = fm_create(NULL, 72);
    for (u32 k = 0; k < 8; ++k) ft_client_open(s, k, 8301u + k, 0x8301ull + k);
  }
  lane_sync();
  for (u32 t = 0; t < 120; ++t) {
    ft_run(s, 60);
    if (is_main_thread()) {
      alive = 0;
      for (u32 i = 0; i < 72; ++i) alive += fm_mob(s, i)->state == FF_TOWN_MOB_ALIVE;
    }
    lane_sync();
    if (alive == 72) break;
  }
  if (is_main_thread()) {
    test_check_true(alive == 72);
    due = fm_tick(s) + 2;
    for (u32 k = 0; k < 8; ++k) {
      fm_place(s, k, v3_add(ff_play_start, (v3){0.0f, 0.0f, 20.0f * (f32)k}));
      ft_hardy(s, k);
      ecs_component_get_mut(s->sw, ft_avatar(s, k), FfAvatar)->atk_cnt = 1;
      before[k] = 100000, seq[k] = FT_SERVER(s, k, FfFeed)->seq;
    }
    for (u32 i = 0; i < 72; ++i) {
      FfMob *m = fm_mob(s, i);
      FfMobBrain *b = fm_brain(s, i);
      u32 k = i % 8;
      m->pos = v3_add(FT_SERVER(s, k, FfBody)->pos, (v3){1.0f, 0.0f, 0.0f});
      m->act = FF_TOWN_ACT_IDLE, m->moving = false;
      b->has_dest = b->arrived = b->returning = false, b->tm_move = INT64_MAX / 2, b->damaged = 0, b->target = 0;
      b->striking = true, b->strike_tick = due, b->strike_target = ft_avatar(s, k), b->strike_hit = true;
      b->strike_method = i % 3 == 0 ? 3 : 1, b->dice = 0x1000u + i;
    }
  }
  lane_sync();
  fm_steps(s, 2);
  if (is_main_thread()) {
    const FfRates *rates = ecs_resource_get(s->sw, FfRates);
    const FfMobSpec *spec = &ff_mob_specs[0];
    u32 total = 0;
    for (u32 k = 0; k < 8; ++k) {
      const FfFeed *f = FT_SERVER(s, k, FfFeed);
      FfFighter d = ff_town_gear_fighter(FT_SERVER(s, k, FfCharacter), FT_SERVER(s, k, FfProgress), FT_SERVER(s, k, FfGear),
                                         FT_SERVER(s, k, FfBuffs));
      i32 sum = 0;
      u32 n = 0, last = 0;
      test_check_true(f->seq - seq[k] == 9);
      for (u32 q = seq[k]; q < f->seq; ++q) {
        u32 at = q % FF_TOWN_FEED, i = f->a[at] & 0xffffu;
        test_check_true(f->kind[at] == FF_FEED_STRUCK && i % 8 == k && (n == 0 || i > last));
        u32 dice = 0x1000u + i, flags = 0;
        b32 blow = i % 3 == 0;
        i32 want = ff_mob_hit(spec, blow ? spec->atk3_min : spec->atk_min, blow ? spec->atk3_max : spec->atk_max,
                              rates->monster_hit, &d, &dice, &flags);
        test_check_true(f->b[at] == MAX(want, 1) && f->a[at] >> 16 == (flags & 0xffffu) && fm_brain(s, i)->dice == dice);
        test_check_true(fm_brain(s, i)->landed_tick == due && !fm_brain(s, i)->striking);
        sum += f->b[at], last = i, ++n;
      }
      test_check_true(n == 9 && FT_SERVER(s, k, FfCharacter)->hp == before[k] - sum);
      total += n;
    }
    test_check_true(total == 72);
    ft_destroy(s);
  }
  lane_sync();
}

// review r1 finding 3: each method's hit frame comes from its own cooked clip, MTI_ATK1 for methods 1 and 2 and the ATK3
// item's dwUseMotion for the deathblow (AIMonster.cpp:1293-1298, MoverSkill.cpp:3399-3407): 0.7 s, 42 ticks, into
// either for the Small Aibatt by its markers, and the strike lands on exactly that tick (ActionMoverState.cpp:1080,
// 1123-1125). At 6 of 120 HP the deathblow is 1 in 1
void test_ff_mob_impact(void) {
  local_shared FtSim *s;
  local_shared u32 slot, swings, seq, seen;
  local_shared NetTick swung, due;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8401u, 0x8401ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    const FfMobSpec *spec = &ff_mob_specs[0];
    test_check_true(cstr_equal((CString)spec->attack3_motion, "MTI_ATK3"));
    const FfMotionDef *one = ff_model_motion_def(ff_player_type, spec->id, "MTI_ATK1");
    const FfMotionDef *three = ff_model_motion_def(ff_player_type, spec->id, "MTI_ATK3");
    test_check_true(one && three && m_absf(one->hit_time - 0.7f) < 1e-3f && m_absf(three->hit_time - 0.7f) < 1e-3f);
    slot = fm_face(s, 0), seen = 0, due = 0;
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) swings = fm_mob(s, slot)->swing_seq;
  lane_sync();
  for (u32 t = 0; t < 4800 && seen != 3; ++t) {
    if (is_main_thread()) {
      ft_hardy(s, 0);
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->atk_cnt = 1;
      fm_place(s, 0, v3_add(fm_mob(s, slot)->pos, (v3){1.0f, 0.0f, 0.0f}));
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      FfMob *m = fm_mob(s, slot);
      const FfMobBrain *b = fm_brain(s, slot);
      NetTick now = fm_tick(s);
      if (m->swing_seq != swings) {
        swings = m->swing_seq, swung = now, due = b->strike_tick, seq = FT_SERVER(s, 0, FfFeed)->seq;
        test_check_true(due == now + 42 && b->striking && m->swing_method == b->strike_method);
        if (m->hp == 6) test_check_true(m->swing_method == 3);
      }
      if (due && now < due) test_check_true(fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_STRUCK) == 0);
      if (due && now == due) {
        test_check_true(b->landed_tick == due && fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_STRUCK) == 1);
        seen |= m->swing_method == 3 ? 2u : 1u, due = 0;
        // the next swing is the deathblow
        m->hp = 6;
      }
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(seen == 3);
    ft_destroy(s);
  }
  lane_sync();
}

// review r1 finding 5: ATK1's hit frame rechecks 10 m (MoverActEvent.cpp:1648-1657), so an avatar 12 m off by then
// takes nothing; one struck in reach while it walks stops where it is (OBJMSG_STAND, AttackArbiter.cpp:220-227;
// ActionMoverMsg.cpp:108-125). Review r2: the deathblow's OnAttackSP has no such test (:1868-1898), so the same escape
// from a single-target ATK3 still takes the blow. The struck walker holds where the hit found it for that tick only
void test_ff_mob_reach(void) {
  local_shared FtSim *s;
  local_shared u32 slot, seq, swings;
  local_shared NetTick due;
  local_shared i32 hp;
  local_shared v3 stood;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8501u, 0x8501ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) slot = fm_face(s, 0);
  lane_sync();
  fm_anger(s, 0, slot);
  for (u32 pass = 0; pass < 3; ++pass) {
    if (is_main_thread()) {
      ft_hardy(s, 0);
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->atk_cnt = 1;
      fm_place(s, 0, v3_add(fm_mob(s, slot)->pos, (v3){1.0f, 0.0f, 0.0f}));
      swings = fm_mob(s, slot)->swing_seq, due = 0;
      // setup: HP whose deathblow odds are 1 in 1, so its next swing is ATK3
      FfMob *m = fm_mob(s, slot);
      for (i32 h = 1; pass == 2 && h <= m->max_hp; ++h)
        if (ff_mob_deathblow_odds(h, m->max_hp) == 1) m->hp = h, h = m->max_hp;
    }
    lane_sync();
    for (u32 t = 0; t < 1200 && !due; ++t) {
      fm_step(s);
      if (is_main_thread() && fm_mob(s, slot)->swing_seq != swings) due = fm_brain(s, slot)->strike_tick;
      lane_sync();
    }
    if (is_main_thread()) {
      test_check_true(due > fm_tick(s) && (fm_mob(s, slot)->swing_method == 3) == (pass == 2));
      FfMobBrain *b = fm_brain(s, slot);
      b->strike_hit = true;
      hp = FT_SERVER(s, 0, FfCharacter)->hp, seq = FT_SERVER(s, 0, FfFeed)->seq;
      v3 at = fm_mob(s, slot)->pos;
      if (pass != 1) fm_place(s, 0, v3_add(at, (v3){12.0f, 0.0f, 0.0f}));
      // the client walks its avatar 30 m off from 1 m, which the wind-up leaves it inside 10 m for
      else s->c[0].goal = v3_add(at, (v3){31.0f, 0.0f, 0.0f}), s->c[0].going = true, ++s->c[0].click;
    }
    lane_sync();
    while (fm_tick(s) + 1 < due) fm_step(s);
    if (is_main_thread() && pass == 1) test_check_true(FT_SERVER(s, 0, FfStride)->move == FF_MOVE_FORWARD);
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      const FfBody *body = FT_SERVER(s, 0, FfBody);
      if (pass == 0) {
        test_check_true(fm_feed_count(f, seq, FF_FEED_STRUCK) == 0 && FT_SERVER(s, 0, FfCharacter)->hp == hp);
        test_check_true(fm_brain(s, slot)->landed_tick != due);
      } else if (pass == 2) {
        test_check_true(fm_feed_count(f, seq, FF_FEED_STRUCK) == 1 && fm_feed_sum(f, seq, FF_FEED_STRUCK) > 0);
        test_check_true(fm_brain(s, slot)->landed_tick == due && FT_SERVER(s, 0, FfCharacter)->hp < hp);
        test_check_true(fm_xz(body->pos, fm_mob(s, slot)->pos) > 10.0f);
      } else {
        test_check_true(fm_feed_count(f, seq, FF_FEED_STRUCK) == 1 && fm_feed_sum(f, seq, FF_FEED_STRUCK) > 0);
        test_check_true(FT_SERVER(s, 0, FfStride)->move == FF_MOVE_STAND && fm_xz(body->pos, fm_mob(s, slot)->pos) < 10.0f);
        stood = body->pos;
      }
    }
    lane_sync();
    // STAND keeps the click's destination, which ProcessMove turns toward again on the next frame (MoverMove.cpp:344-449)
    if (pass == 1) {
      fm_step(s);
      if (is_main_thread()) {
        f32 moved = fm_xz(FT_SERVER(s, 0, FfBody)->pos, stood);
        test_check_true(FT_SERVER(s, 0, FfStride)->move == FF_MOVE_FORWARD && moved > 0.0f && moved < 0.5f);
      }
      lane_sync();
    }
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// review r1 finding 8: a revival at each of a world process's four phases guards exactly 75 processes, 300 ticks: a hit
// frame at +299 lands nothing and one at +300 lands (m_nDead = PROCESS_COUNT * 5, DPSrvr.cpp:1086; MoverAttack.cpp:1762,
// 1822)
void test_ff_mob_guard_edge(void) {
  local_shared FtSim *s;
  local_shared u32 phases, seq;
  local_shared NetTick revived;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8601u, 0x8601ull);
    phases = 0;
  }
  lane_sync();
  ft_run(s, 120);
  for (u32 round = 0; round < 12 && phases != 15; ++round) {
    // setup: dead where it stands
    if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 0, revived = 0;
    lane_sync();
    fm_steps(s, 1 + round);
    if (is_main_thread()) ff_town_ask(&s->c[0].asks, FF_REQ_REVIVE, 0, 0, 0, 0);
    lane_sync();
    for (u32 t = 0; t < 120 && !revived; ++t) {
      fm_step(s);
      if (is_main_thread() && FT_SERVER(s, 0, FfCharacter)->hp > 0) revived = fm_tick(s);
      lane_sync();
    }
    if (is_main_thread()) {
      test_check_true(revived && FT_SERVER(s, 0, FfAvatar)->guard_until == revived + 300);
      phases |= 1u << (revived % FF_TOWN_PROCESS);
      FfMobBrain *b = fm_brain(s, 0);
      b->landed_on = ft_avatar(s, 0), b->landed_tick = revived + 299, b->landed_damage = 5, b->landed_flags = FF_AF_GENERIC;
      seq = FT_SERVER(s, 0, FfFeed)->seq;
    }
    lane_sync();
    while (fm_tick(s) < revived + 299) fm_step(s);
    if (is_main_thread()) {
      test_check_true(fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_STRUCK) == 0);
      fm_brain(s, 0)->landed_tick = revived + 300;
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      test_check_true(fm_feed_count(f, seq, FF_FEED_STRUCK) == 1 && fm_feed_sum(f, seq, FF_FEED_STRUCK) == 5);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(phases == 15);
    ft_destroy(s);
  }
  lane_sync();
}

// review r1 finding 9, the edges: a mob walking home is whole and stops where it stands at exactly 7 m and not at 7.5
// (IsInRange includes the radius, AIMonster.cpp:219-227, 334-338, 524-527); 20 s on the way home exactly puts it home
// and 19.999 s does not (367-375); a rage check at exactly 2 m from its last spot warps it onto its target and 2.5 m does
// not (1631-1650); out of reach a due process still draws its method (1353-1382); and a hit while it moves draws the
// step toward its attacker only before it commits to its target (2103-2112)
void test_ff_mob_edges(void) {
  local_shared FtSim *s;
  local_shared u32 slot;
  local_shared v3 home, pin;
  local_shared u32 dice;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8701u, 0x8701ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 0);
    fm_place(s, 0, v3_add(fm_mob(s, slot)->pos, (v3){0.0f, 0.0f, 60.0f}));
  }
  lane_sync();
  for (u32 pass = 0; pass < 4; ++pass) {
    if (is_main_thread()) {
      FfMob *m = fm_mob(s, slot);
      FfMobBrain *b = fm_brain(s, slot);
      b->anchor = home = (v3){(f32)(i32)b->anchor.x, b->anchor.y, (f32)(i32)b->anchor.z};
      pin = v3_add(home, (v3){pass == 0 ? 7.0f : pass == 1 ? 7.5f : 20.0f, 0.0f, 0.0f});
      m->hp = 50, m->act = FF_TOWN_ACT_RETURN, m->speed = FF_TOWN_HOMEWARD, m->pos = pin;
      b->returning = b->has_dest = true, b->dest = home, b->target = 0;
    }
    lane_sync();
    for (u32 t = fm_to_process(s); t > 0; --t) {
      if (is_main_thread()) fm_mob(s, slot)->pos = pin;
      lane_sync();
      fm_step(s);
    }
    if (is_main_thread()) {
      fm_mob(s, slot)->pos = pin;
      i64 ms = ff_town_ms(fm_tick(s) + 1);
      fm_brain(s, slot)->tm_return = pass == 2 ? ms - 20000 : pass == 3 ? ms - 19999 : ms;
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      const FfMob *m = fm_mob(s, slot);
      const FfMobBrain *b = fm_brain(s, slot);
      if (pass == 0) test_check_true(m->hp == m->max_hp && !b->returning && !b->has_dest && !m->moving && v3_distancesq(m->pos, pin) == 0);
      if (pass == 1) test_check_true(m->hp == 50 && b->returning && fm_xz(m->pos, home) < 7.5f);
      if (pass == 2) test_check_true(b->returning && fm_xz(m->pos, home) < 0.2f);
      if (pass == 3) test_check_true(b->returning && fm_xz(m->pos, home) > 19.0f);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    FfMob *m = fm_mob(s, slot);
    FfMobBrain *b = fm_brain(s, slot);
    m->pos = b->anchor = home, m->hp = m->max_hp, m->act = FF_TOWN_ACT_IDLE, m->speed = 1;
    b->returning = b->has_dest = false;
    fm_place(s, 0, v3_add(home, (v3){1.0f, 0.0f, 0.0f}));
  }
  lane_sync();
  fm_anger(s, 0, slot);
  for (u32 pass = 0; pass < 2; ++pass) {
    if (is_main_thread()) {
      fm_place(s, 0, v3_add(home, (v3){0.0f, 0.0f, pass == 0 ? 9.0f : -9.0f}));
      pin = (v3){(f32)(i32)fm_mob(s, slot)->pos.x, fm_mob(s, slot)->pos.y, (f32)(i32)fm_mob(s, slot)->pos.z};
    }
    lane_sync();
    for (u32 t = fm_to_process(s); t > 0; --t) {
      if (is_main_thread()) fm_mob(s, slot)->pos = pin;
      lane_sync();
      fm_step(s);
    }
    if (is_main_thread()) {
      FfMobBrain *b = fm_brain(s, slot);
      fm_mob(s, slot)->pos = pin;
      b->stuck_at = v3_add(pin, (v3){pass == 0 ? 2.0f : 2.5f, 0.0f, 0.0f});
      b->tm_attack = ff_town_ms(fm_tick(s) + 1) - 1, b->tm_attack_delay = INT64_MAX / 2;
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      f32 off = fm_xz(fm_mob(s, slot)->pos, FT_SERVER(s, 0, FfBody)->pos);
      test_check_true(fm_mob(s, slot)->act == FF_TOWN_ACT_RAGE && (pass == 0 ? off < 0.5f : off > 5.0f));
    }
    lane_sync();
  }
  for (u32 pass = 0; pass < 3; ++pass) {
    if (is_main_thread()) {
      fm_place(s, 0, v3_add(home, (v3){0.0f, 0.0f, 9.0f}));
      pin = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){0.0f, 0.0f, -6.0f});
    }
    lane_sync();
    for (u32 t = fm_to_process(s); t > 0; --t) {
      if (is_main_thread()) fm_mob(s, slot)->pos = pin;
      lane_sync();
      fm_step(s);
    }
    if (is_main_thread()) {
      FfMob *m = fm_mob(s, slot);
      FfMobBrain *b = fm_brain(s, slot);
      m->pos = b->stuck_at = b->hit_at = pin, m->moving = pass > 0;
      b->tm_attack = INT64_MAX / 2, b->go_target = pass == 2;
      b->tm_attack_delay = pass == 0 ? ff_town_ms(fm_tick(s) + 1) - 1 : INT64_MAX / 2;
      if (pass > 0) b->damaged = ft_avatar(s, 0);
      dice = b->dice;
      if (pass == 0) {
        ff_xrandom(&dice, 100);
        i32 odds = ff_mob_deathblow_odds(m->hp, m->max_hp);
        if (odds > 0) ff_xrandom(&dice, (u32)odds);
      }
      if (pass == 1) ff_xrandom(&dice, 2);
    }
    lane_sync();
    local_shared u32 swings;
    if (is_main_thread()) swings = fm_mob(s, slot)->swing_seq;
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      test_check_true(fm_brain(s, slot)->dice == dice && fm_mob(s, slot)->swing_seq == swings);
      if (pass > 0) test_check_true(fm_brain(s, slot)->go_target);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// review r1 finding 9: a row of one with one attacker is always aggressive (Respawn.cpp:613-635), and its level 7 Small
// Pukepuke rages at an avatar 5 m off, inside its 8 m scan, with no hit (AIMonster.cpp:429-430; AIInterface.cpp:166-256)
void test_ff_mob_singleton(void) {
  local_shared FtSim *s;
  local_shared u32 slot;
  if (is_main_thread()) {
    i32 row = -1;
    for (u32 i = 0; i < FF_SPAWN_SPEC_COUNT && row < 0; ++i)
      if (cstr_equal(ff_mob_specs[ff_spawn_specs[i].spec].name, "Small Pukepuke")) row = (i32)i;
    test_check_true(row >= 0 && ff_mob_specs[ff_spawn_specs[row].spec].level == 7 && ff_spawn_specs[row].attack_count == 1);
    FfSpawnSpec one = ff_spawn_specs[row];
    one.count = 1;
    s = ft_create_rows(NULL, &one, 1);
    ft_client_open(s, 0, 8801u, 0x8801ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = 0;
    test_check_true(fm_mob(s, slot)->state == FF_TOWN_MOB_ALIVE && fm_brain(s, slot)->counted && fm_brain(s, slot)->active_attack);
    FfMobBrain *b = fm_brain(s, slot);
    b->has_dest = false, b->tm_move = INT64_MAX / 2;
    fm_place(s, 0, v3_add(fm_mob(s, slot)->pos, (v3){0.0f, 0.0f, 5.0f}));
  }
  lane_sync();
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) {
    test_check_true(fm_mob(s, slot)->act == FF_TOWN_ACT_RAGE && fm_brain(s, slot)->target == ft_avatar(s, 0));
    ft_destroy(s);
  }
  lane_sync();
}

// a Small Aibatt's strikes kill a character the Buff Pang buffed: RemoveCommonBuffs takes all nine on the tick it dies
// and the maxima drop back (DoDie, Mover.cpp:5381-5385), and its client hears both
void test_ff_mob_death_buffs(void) {
  local_shared FtSim *s;
  local_shared u32 slot;
  local_shared i32 npc;
  local_shared NetTick died;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 8901u, 0x8901ull);
    npc = ft_npc(FT_HELPER);
    test_check_true(npc >= 0);
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(npc));
  ft_ask(s, 0, FF_REQ_NPC_BUFF, (u32)npc, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 9 && FT_SERVER(s, 0, FfCharacter)->max_hp > 230);
    slot = fm_face(s, 0);
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 9);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
  }
  lane_sync();
  died = fm_until_dead(s, 0, 2400);
  if (is_main_thread()) {
    test_check_true(died && fm_tick(s) == died && FT_SERVER(s, 0, FfAvatar)->deaths == 1);
    test_check_true(FT_SERVER(s, 0, FfBuffs)->count == 0 && FT_SERVER(s, 0, FfCharacter)->max_hp == 230);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_CLIENT(s, 0, FfBuffs)->count == 0 && FT_CLIENT(s, 0, FfCharacter)->max_hp == 230);
    ft_destroy(s);
  }
  lane_sync();
}

// main lane: a dice cursor whose next xRandom(2) is want
hz_internal u32 fm_dice_for(u32 want) {
  for (u32 d = 1;; ++d) {
    u32 t = d;
    if (ff_xrandom(&t, 2) == want) return d;
  }
}

// review r2: AIMSG_DAMAGE in rage (AIMonster.cpp:2103-2112): a moving mob not yet committed draws xRandom(2), and a 0 is
// MoveToDst(attacker), whose SetTarget is the target the same process chases (:156-171, 1571-1772). A 1, or a committed
// mob, keeps its quarry. A stands 6 m east, B 6 m west and hurts it; the mob must walk toward the one it chases
void test_ff_mob_redirect(void) {
  local_shared FtSim *s;
  local_shared u32 slot, dice;
  local_shared v3 home;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    ft_client_open(s, 0, 9001u, 0x9001ull);
    ft_client_open(s, 1, 9002u, 0x9002ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) slot = fm_face(s, 0), home = fm_mob(s, slot)->pos;
  lane_sync();
  fm_anger(s, 0, slot);
  for (u32 pass = 0; pass < 3; ++pass) {
    for (u32 t = fm_to_process(s); t > 0; --t) {
      if (is_main_thread()) fm_mob(s, slot)->pos = home, fm_brain(s, slot)->striking = false;
      lane_sync();
      fm_step(s);
    }
    if (is_main_thread()) {
      // setup: chasing A and moving, hurt by B, committed only in pass 2; its next draw 0 except in pass 1
      for (u32 k = 0; k < 2; ++k) {
        ft_hardy(s, k);
        fm_place(s, k, v3_add(home, (v3){k ? -6.0f : 6.0f, 0.0f, 0.0f}));
      }
      FfMob *m = fm_mob(s, slot);
      FfMobBrain *b = fm_brain(s, slot);
      m->pos = b->hit_at = b->stuck_at = home, m->moving = true, m->act = FF_TOWN_ACT_RAGE;
      m->target = FT_SERVER(s, 0, FfAvatar)->slot + 1;
      b->target = ft_avatar(s, 0), b->damaged = ft_avatar(s, 1), b->go_target = pass == 2;
      b->striking = b->arrived = false, b->tm_attack = b->tm_attack_delay = INT64_MAX / 2;
      dice = b->dice = fm_dice_for(pass == 1 ? 1u : 0u);
      if (pass < 2) ff_xrandom(&dice, 2);
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) {
      u32 chased = pass == 0 ? 1u : 0u;
      const FfMob *m = fm_mob(s, slot);
      const FfMobBrain *b = fm_brain(s, slot);
      test_check_true(b->dice == dice && b->go_target && m->act == FF_TOWN_ACT_RAGE);
      test_check_true(b->target == ft_avatar(s, chased) && m->target == FT_SERVER(s, chased, FfAvatar)->slot + 1);
    }
    lane_sync();
    fm_steps(s, FF_TOWN_PROCESS - 1);
    if (is_main_thread()) {
      u32 chased = pass == 0 ? 1u : 0u;
      v3 at = fm_mob(s, slot)->pos;
      test_check_true(fm_xz(at, FT_SERVER(s, chased, FfBody)->pos) < 5.95f && fm_xz(at, FT_SERVER(s, 1 - chased, FfBody)->pos) > 6.05f);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// review r2: RemoveEnemy on the tick a character dies clears the chase and the hit object of a swing in flight
// (Mover.cpp:5052-5103; AIMonster.cpp:2156-2172), so neither the mob that killed it nor one mid-swing at it carries
// the dead life into a revival, however soon; the swing plays out and lands on no one
void test_ff_mob_death_cleanup(void) {
  local_shared FtSim *s;
  local_shared u32 slot, other, seq;
  local_shared NetTick died, revived;
  if (is_main_thread()) {
    s = fm_create(NULL, 2);
    ft_client_open(s, 0, 9101u, 0x9101ull);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 0);
    other = 2;
    for (u32 k = 0; k < 2; ++k) other = k != slot && fm_mob(s, k)->state == FF_TOWN_MOB_ALIVE ? k : other;
    test_check_true(other < 2);
  }
  lane_sync();
  fm_anger(s, 0, slot);
  if (is_main_thread()) {
    // setup: the second mob at its anchor, raging at A with a swing in flight that is not due
    FfMob *m = fm_mob(s, other);
    FfMobBrain *b = fm_brain(s, other);
    m->pos = b->hit_at = b->stuck_at = b->anchor, m->act = FF_TOWN_ACT_RAGE, m->speed = FF_TOWN_CHASE;
    m->target = FT_SERVER(s, 0, FfAvatar)->slot + 1;
    b->target = b->strike_target = ft_avatar(s, 0), b->striking = b->strike_hit = true, b->strike_method = 1;
    b->strike_tick = fm_tick(s) + 100000, b->tm_attack = b->tm_attack_delay = INT64_MAX / 2, b->returning = false;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
  }
  lane_sync();
  died = fm_until_dead(s, 0, 2400);
  if (is_main_thread()) {
    test_check_true(died && fm_tick(s) == died);
    for (u32 k = 0; k < 2; ++k) {
      u32 mob = k ? other : slot;
      test_check_true(fm_brain(s, mob)->target == 0 && fm_mob(s, mob)->target == 0 && fm_brain(s, mob)->strike_target == 0);
    }
    test_check_true(fm_brain(s, other)->striking);
    fm_brain(s, other)->strike_tick = fm_tick(s) + 1;
    seq = FT_SERVER(s, 0, FfFeed)->seq;
    ff_town_ask(&s->c[0].asks, FF_REQ_REVIVE, 0, 0, 0, 0);
  }
  lane_sync();
  fm_step(s);
  if (is_main_thread()) test_check_true(!fm_brain(s, other)->striking && fm_brain(s, other)->landed_on != ft_avatar(s, 0));
  lane_sync();
  if (is_main_thread()) revived = 0;
  lane_sync();
  for (u32 t = 0; t < 240 && !revived; ++t) {
    fm_step(s);
    if (is_main_thread() && FT_SERVER(s, 0, FfCharacter)->hp > 0) revived = fm_tick(s);
    lane_sync();
  }
  fm_steps(s, FF_TOWN_PROCESS);
  if (is_main_thread()) {
    test_check_true(revived && fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_STRUCK) == 0);
    for (u32 k = 0; k < 2; ++k) test_check_true(fm_brain(s, k ? other : slot)->target != ft_avatar(s, 0));
    ft_destroy(s);
  }
  lane_sync();
}

// review r2: B's killing blow lands on the first tick after a departure, before that tick's RemoveAllEnemies, so the
// kill itself drops the departed share (User.cpp:4072) and the EXP divides only what the living dealt
// (AddExperienceKillMember, Mover.cpp:6085-6164); before it, a departure's hole is the next newcomer's entry
void test_ff_mob_departed_share(void) {
  local_shared FtSim *s;
  local_shared u32 slot, serial, seq_b, seq_c;
  local_shared EcsEntity gone;
  local_shared i32 hit_c, level_b, level_c;
  local_shared b32 alive;
  if (is_main_thread()) {
    s = fm_create(NULL, 1);
    for (u32 k = 0; k < 3; ++k) ft_client_open(s, k, 9201u + k, 0x9201ull + k);
  }
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 1);
    v3 at = fm_mob(s, slot)->pos;
    fm_place(s, 0, v3_add(at, (v3){0.0f, 0.0f, 1.0f}));
    fm_place(s, 2, v3_add(at, (v3){-1.0f, 0.0f, 0.0f}));
    for (u32 k = 1; k < 3; ++k) ft_hardy(s, k);
    serial = fm_mob(s, slot)->serial, gone = ft_avatar(s, 0);
    // setup: A dealt 100 and B 1, and enough HP is left that C's swings do not kill it
    ft_ledger(s, (i32)slot, gone, 100, ft_avatar(s, 1), 1);
    fm_mob(s, slot)->hp = fm_mob(s, slot)->max_hp;
  }
  lane_sync();
  ft_leave(s, 0);
  if (is_main_thread()) {
    const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies);
    test_check_true(!e->enemy[0] && !e->hit[0] && e->enemy[1] == ft_avatar(s, 1) && e->hit[1] == 1 && e->total == 1);
  }
  lane_sync();
  for (u32 swing = 0; swing < 40; ++swing) {
    local_shared b32 landed;
    if (is_main_thread())
      landed = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies)->hit[0] > 0;
    lane_sync();
    if (landed) break;
    ft_ask(s, 2, FF_REQ_ATTACK, slot, serial, 0, 0);
  }
  if (is_main_thread()) {
    const FfMobEnemies *e = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies);
    test_check_true(e->hit[0] > 0 && e->enemy[0] == ft_avatar(s, 2) && e->enemy[1] == ft_avatar(s, 1) && e->hit[1] == 1);
    test_check_true(e->total == 1 + e->hit[0] && fm_mob(s, slot)->state == FF_TOWN_MOB_ALIVE);
    // setup: C's landed hit counted as 2 whatever its roll, so B's 2 of 4, C's 2 of 4 and C's stale 2 of 1004 each give
    // a different whole EXP (1, 1, 0); a roll of 1 would make C's share and the stale one both 0
    FfMobEnemies *w = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies);
    w->total += 2 - w->hit[0], w->hit[0] = 2;
    hit_c = 2;
    seq_b = FT_SERVER(s, 1, FfFeed)->seq, seq_c = FT_SERVER(s, 2, FfFeed)->seq;
    level_b = FT_SERVER(s, 1, FfCharacter)->level, level_c = FT_SERVER(s, 2, FfCharacter)->level;
    alive = true;
  }
  lane_sync();
  for (u32 t = 0; t < 2400 && alive; ++t) {
    if (is_main_thread()) {
      // setup each tick: one HP left, and the departed avatar's 1000 back in the ledger as if it left since the last tick
      FfMobEnemies *e = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies);
      fm_mob(s, slot)->hp = 1;
      if (!e->hit[2]) e->enemy[2] = gone, e->hit[2] = 1000, e->total += 1000;
      if (t % 30 == 0) ff_town_ask(&s->c[1].asks, FF_REQ_ATTACK, slot, serial, 0, 0);
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) alive = fm_mob(s, slot)->state == FF_TOWN_MOB_ALIVE;
    lane_sync();
  }
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfMobSpec *m = &ff_mob_specs[0];
    test_check_true(!alive);
    i64 b = ft_exp_share(m->xp, 2, 2 + hit_c, level_b, m->level, ff_level_specs[level_b].cap);
    i64 c = ft_exp_share(m->xp, hit_c, 2 + hit_c, level_c, m->level, ff_level_specs[level_c].cap);
    i64 stale = ft_exp_share(m->xp, hit_c, 1002 + hit_c, level_c, m->level, ff_level_specs[level_c].cap);
    test_check_true(b == 1 && c == 1 && stale == 0);
    test_check_true(fm_feed_sum(FT_SERVER(s, 1, FfFeed), seq_b, FF_FEED_EXP) == (i32)b);
    test_check_true(fm_feed_sum(FT_SERVER(s, 2, FfFeed), seq_c, FF_FEED_EXP) == (i32)c);
    ft_destroy(s);
  }
  lane_sync();
}

// ---------- Call Path 04: parties ----------

hz_internal u32 fp_slot(FtSim *s, u32 k) { return ecs_component_get(s->sw, ft_avatar(s, k), FfAvatar)->slot + 1; }
hz_internal const FfParty *fp_view(FtSim *s, u32 k) { return FT_SERVER(s, k, FfParty); }
hz_internal const FfParty *fp_seen(FtSim *s, u32 k) { return FT_CLIENT(s, k, FfParty); }
hz_internal const FfFeed *fp_feed_of(FtSim *s, u32 k) { return FT_SERVER(s, k, FfFeed); }

hz_internal const FfPartyRow *fp_row(FtSim *s, u32 id) {
  const FfParties *ps = ecs_resource_get(s->sw, FfParties);
  for (u32 i = 0; id && i < FF_PARTIES; ++i) {
    const FfPartyRow *r = ecs_component_get(s->sw, ps->entity[i], FfPartyRow);
    if (r->id == id) return r;
  }
  return NULL;
}

hz_internal u32 fp_rows(FtSim *s) {
  const FfParties *ps = ecs_resource_get(s->sw, FfParties);
  u32 n = 0;
  for (u32 i = 0; i < FF_PARTIES; ++i) n += ecs_component_get(s->sw, ps->entity[i], FfPartyRow)->id != 0;
  return n;
}

// feed entries of a kind since from, matching a and b unless they are ~0u and INT32_MIN
hz_internal u32 fp_feed(const FfFeed *f, u32 from, u32 kind, u32 a, i32 b) {
  u32 n = 0;
  for (u32 q = MAX(from, f->seq > FF_TOWN_FEED ? f->seq - FF_TOWN_FEED : 0); q < f->seq; ++q) {
    u32 at = q % FF_TOWN_FEED;
    n += f->kind[at] == kind && (a == ~0u || f->a[at] == a) && (b == INT32_MIN || f->b[at] == b);
  }
  return n;
}
#define FP_TOLD(s, k, from, event, b) fp_feed(fp_feed_of(s, k), (from), FF_FEED_PARTY, (event), (i32)(b))
#define FP_REFUSED(s, k, from, tid, op) fp_feed(fp_feed_of(s, k), (from), FF_FEED_REFUSED, (tid), (i32)(op))

// a view showing the row: its members, who is away, its level, EXP and modes; no row: no party
hz_internal b32 fp_shows(const FfParty *v, const FfPartyRow *r) {
  if (!v) return false;
  if (!r) return !v->id && !v->size;
  b32 same = v->id == r->id && v->size == r->size && v->level == r->level && v->exp == r->exp && v->point == r->point &&
             v->share_item == r->share_item && v->share_exp == r->share_exp;
  for (u32 i = 0; same && i < r->size; ++i) same = v->member[i] == r->member[i] && ((v->offline >> i) & 1) == !r->avatar[i];
  return same;
}
#define FP_SHOWS(s, k, r) (fp_shows(fp_view(s, k), (r)) && fp_shows(fp_seen(s, k), (r)))

#define FP_CLOCK 60u      // the core's party worker runs every 1000 ms (party.cpp:1100)
#define FP_TIMEOUT 36000u // an away member goes after more than 600 s (party.cpp:1117)

// the test's own xRandom: the port's 32-bit LCG, x * 1103515245 + 12345, modulo the bound
hz_internal u32 fp_xrandom(u64 *state, u32 bound) {
  u32 x = (u32)*state * 1103515245u + 12345u;
  *state = x;
  return x % bound;
}

// the state a refusal must leave as it was: every party row, the views and purses on both sides, the characters
typedef struct {
  FfPartyRow rows[FF_PARTIES];
  FfParty view[FT_MAX], seen[FT_MAX];
  FfCharacter character[FT_MAX];
  FfPurse purse[FT_MAX], seen_purse[FT_MAX];
} FpState;

hz_internal void fp_state(FtSim *s, u32 n, FpState *out) {
  mem_set(out, 0, sizeof *out);
  const FfParties *ps = ecs_resource_get(s->sw, FfParties);
  for (u32 i = 0; i < FF_PARTIES; ++i) out->rows[i] = *ecs_component_get(s->sw, ps->entity[i], FfPartyRow);
  for (u32 k = 0; k < n; ++k) {
    out->view[k] = *fp_view(s, k), out->seen[k] = *fp_seen(s, k);
    out->character[k] = *FT_SERVER(s, k, FfCharacter), out->purse[k] = *FT_SERVER(s, k, FfPurse);
    out->seen_purse[k] = *FT_CLIENT(s, k, FfPurse);
  }
}

// every lane: client k's party request, then the server's answer and the snapshot that carries it
hz_internal void fp_ask(FtSim *s, u32 k, u32 op, u32 a) { ft_ask(s, k, op, a, 0, 0, 0); }

// every lane: a refused or silent request leaves every party, view, character and purse as it was, and the requester
// hears tid (0: nothing)
hz_internal void fp_refused(FtSim *s, u32 n, u32 k, u32 op, u32 a, u32 tid) {
  local_shared FpState *was, *now;
  local_shared u32 seq;
  if (is_main_thread()) {
    was = ALLOC(&s->a, FpState), now = ALLOC(&s->a, FpState);
    fp_state(s, n, was);
    seq = fp_feed_of(s, k)->seq;
  }
  lane_sync();
  fp_ask(s, k, op, a);
  if (is_main_thread()) {
    fp_state(s, n, now);
    test_check_true(mem_cmp(was, now, sizeof *was) == 0);
    const FfFeed *f = fp_feed_of(s, k);
    test_check_true(f->refused == tid && f->ack == s->c[k].asks.seq && s->c[k].view.said.feed.refused == tid);
    test_check_true(tid ? FP_REFUSED(s, k, seq, tid, op) == 1 : f->seq == seq);
    ALLOC_FREE(&s->a, was);
    ALLOC_FREE(&s->a, now);
  }
  lane_sync();
}

// every lane: leader invites member and member accepts
hz_internal void fp_form(FtSim *s, u32 leader, u32 member) {
  local_shared u32 slot;
  if (is_main_thread()) slot = fp_slot(s, member);
  lane_sync();
  fp_ask(s, leader, FF_REQ_PARTY_INVITE, slot);
  fp_ask(s, member, FF_REQ_PARTY_ACCEPT, 0);
}

// a server with a row of n Small Aibatts and clients 0..count-1 standing where they joined
hz_internal FtSim *fp_create(u32 count, u32 mobs, u32 id) {
  FtSim *s = fm_create(NULL, (i32)mobs);
  for (u32 k = 0; k < count; ++k) ft_client_open(s, k, id + k, (u64)(id + k));
  return s;
}

// main lane, setup: the point on the ground dist metres (3D) or just past it from from, along x in the direction dir
hz_internal v3 fp_ground_off(v3 from, f32 dir, f32 dist) {
  f32 x = dist;
  for (u32 i = 0; i < 8; ++i) {
    v3 p = v3_add(from, (v3){dir * x, 0.0f, 0.0f});
    flyff_world_height(p.x, p.z, &p.y);
    x += dist - m_sqrtf(v3_distancesq(p, from));
  }
  for (;;) {
    v3 p = v3_add(from, (v3){dir * x, 0.0f, 0.0f});
    flyff_world_height(p.x, p.z, &p.y);
    if (v3_distancesq(p, from) >= dist * dist) return p;
    x += 1e-3f;
  }
}

hz_internal v3 fp_pos(FtSim *s, u32 k) { return FT_SERVER(s, k, FfBody)->pos; }
hz_internal void fp_put(FtSim *s, u32 k, v3 p) { ecs_component_get_mut(s->sw, ft_avatar(s, k), FfBody)->pos = p; }
hz_internal i64 fp_xp(FtSim *s, u32 k) { return FT_SERVER(s, k, FfProgress)->xp; }

// main lane, setup: a resting Small Aibatt at at with one HP left and nobody's damage on it; its slot
hz_internal i32 fp_mob_at(FtSim *s, v3 at) {
  i32 slot = ft_mob_resting(s, 0, at);
  test_check_true(slot >= 0);
  FfMob *m = fm_mob(s, (u32)slot);
  m->pos = at, m->hp = 1;
  FfMobBrain *b = fm_brain(s, (u32)slot);
  b->anchor = b->hit_at = b->stuck_at = at;
  *ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies) = (FfMobEnemies){.serial = m->serial};
  return slot;
}

// every lane: client k swings at the mob in slot through the real attack path until it dies
hz_internal void fp_finish(FtSim *s, u32 k, i32 slot) {
  local_shared u32 serial;
  if (is_main_thread()) serial = fm_mob(s, (u32)slot)->serial;
  lane_sync();
  ft_kill(s, k, slot, serial);
  if (is_main_thread()) test_check_true(fm_mob(s, (u32)slot)->state != FF_TOWN_MOB_ALIVE);
  lane_sync();
}

// every lane: client k kills a Small Aibatt a metre off with one HP left, k its only enemy
hz_internal void fp_kill(FtSim *s, u32 k) {
  local_shared i32 slot;
  if (is_main_thread()) slot = fp_mob_at(s, fp_ground_off(fp_pos(s, k), 1.0f, 1.0f));
  lane_sync();
  fp_finish(s, k, slot);
}

// main lane, setup: clients from..to-1 stand a metre from client k, on the side away from where fp_kill puts the mob
hz_internal void fp_gather(FtSim *s, u32 k, u32 from, u32 to) {
  v3 at = fp_ground_off(fp_pos(s, k), -1.0f, 1.0f);
  for (u32 j = from; j < to; ++j) fp_put(s, j, at);
}

// main lane: whether the server has taken request id from client k
hz_internal b32 fp_taken(FtSim *s, u32 k, u32 id) {
  return id && ecs_component_get(s->sw, ft_avatar(s, k), FfAvatar)->applied - id < 0x80000000u;
}

// every lane: each client in ks[0..n) writes its request into the input of server tick whens[i]: it is queued the
// frame the client has written the input before that tick's. Steps until the server took every request by the id
// ff_town_ask returned and checks each was taken on its tick
hz_internal void fp_ask_at(FtSim *s, u32 n, const u32 *ks, const u32 *ops, const u32 *as, const u32 *bs,
                           const NetTick *whens) {
  local_shared u32 id[4];
  local_shared NetTick at[4];
  local_shared b32 queued, done, late;
  if (is_main_thread()) {
    for (u32 i = 0; i < n; ++i) {
      id[i] = at[i] = 0;
      test_check_true(!s->c[ks[i]].asks.count);
      for (u32 j = 0; j < i; ++j) test_check_true(ks[j] != ks[i]);
    }
    queued = done = late = false;
  }
  lane_sync();
  for (u32 t = 0; t < 2000 && !queued && !late; ++t) {
    ft_run(s, 1);
    if (is_main_thread()) {
      queued = true;
      for (u32 i = 0; i < n; ++i) {
        if (id[i]) continue;
        NetTick written = s->c[ks[i]].view.input_tick;
        if (written + 1 == whens[i]) id[i] = ff_town_ask(&s->c[ks[i]].asks, ops[i], as[i], bs[i], 0, 0);
        else if (written + 1 > whens[i]) late = true;
        queued = queued && id[i];
      }
    }
    lane_sync();
  }
  for (u32 t = 0; t < 600 && queued && !done; ++t) {
    ft_run(s, 1);
    if (is_main_thread()) {
      done = true;
      for (u32 i = 0; i < n; ++i) {
        if (!at[i] && fp_taken(s, ks[i], id[i])) at[i] = fm_tick(s);
        done = done && at[i];
      }
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(queued && !late && done);
    for (u32 i = 0; i < n; ++i) test_check_true(at[i] == whens[i]);
  }
  lane_sync();
  ft_run(s, 30);
}

hz_internal void fp_ask_on(FtSim *s, u32 n, const u32 *ks, const u32 *ops, const u32 *as, const u32 *bs, NetTick when) {
  NetTick whens[4] = {when, when, when, when};
  fp_ask_at(s, n, ks, ops, as, bs, whens);
}

// every lane: the n requests written into one input tick a quarter second from now
hz_internal void fp_ask_together(FtSim *s, u32 n, const u32 *ks, const u32 *ops, const u32 *as, const u32 *bs) {
  local_shared NetTick when;
  if (is_main_thread()) {
    when = fm_tick(s);
    for (u32 i = 0; i < n; ++i) when = MAX(when, s->c[ks[i]].view.input_tick);
    when += 15;
  }
  lane_sync();
  fp_ask_on(s, n, ks, ops, as, bs, when);
}

// spec 04 tests 1 and 7: an invite is server state on the invitee; its accept makes party 1 [A, B] at level 1 with A
// taking the next item, both views the server's (party.cpp:885-923; DPClient.cpp:4377-4395). A Vagrant 15 joins a
// level 1 as freely: nothing on the path checks a character level
void test_ff_party_create(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, fa, fb;
  if (is_main_thread()) s = fp_create(4, 1, 9300);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    sa = fp_slot(s, 0), sb = fp_slot(s, 1), fa = fp_feed_of(s, 0)->seq, fb = fp_feed_of(s, 1)->seq;
    ecs_component_get_mut(s->sw, ft_avatar(s, 3), FfCharacter)->level = 15;
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sb);
  if (is_main_thread()) {
    const FfParty *b = fp_view(s, 1);
    test_check_true(b->invite_from == sa && !b->id && !b->size && fp_seen(s, 1)->invite_from == sa && fp_rows(s) == 0);
    test_check_true(FP_TOLD(s, 1, fb, FF_PARTY_INVITED, sa) == 1);
  }
  lane_sync();
  fp_ask(s, 1, FF_REQ_PARTY_ACCEPT, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r && fp_rows(s) == 1 && r->size == 2 && r->member[0] == sa && r->member[1] == sb && r->level == 1);
    test_check_true(!r->exp && !r->point && !r->share_item && !r->share_exp && r->last_item == sa);
    test_check_true(FP_SHOWS(s, 0, r) && FP_SHOWS(s, 1, r) && !fp_view(s, 1)->invite_from && !fp_seen(s, 1)->invite_from);
    test_check_true(FP_TOLD(s, 0, fa, FF_PARTY_CREATE, 0) == 1 && FP_TOLD(s, 0, fa, FF_PARTY_JOIN1, sb) == 1);
    test_check_true(FP_TOLD(s, 1, fb, FF_PARTY_JOIN2, sa) == 1);
  }
  lane_sync();
  fp_form(s, 2, 3);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 2);
    test_check_true(r && r->size == 2 && r->member[0] == fp_slot(s, 2) && r->member[1] == fp_slot(s, 3) && FP_SHOWS(s, 3, r));
    test_check_true(FT_SERVER(s, 3, FfCharacter)->level == 15);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 2: a decline clears the invite and tells the leader TID_GAME_PARTYFAILINVATE, or TID_GAME_PARTYDENY for
// the refuse-party option's reason 3 (DPSrvr.cpp:1465-1474; DPClient.cpp:4531-4578)
void test_ff_party_decline(void) {
  local_shared FtSim *s;
  local_shared u32 sb, fa;
  if (is_main_thread()) s = fp_create(2, 1, 9310);
  lane_sync();
  ft_run(s, 60);
  for (u32 reason = 0; reason <= 3; reason += 3) {
    if (is_main_thread()) sb = fp_slot(s, 1), fa = fp_feed_of(s, 0)->seq;
    lane_sync();
    fp_ask(s, 0, FF_REQ_PARTY_INVITE, sb);
    fp_ask(s, 1, FF_REQ_PARTY_DECLINE, reason);
    if (is_main_thread()) {
      u32 told = reason ? FF_PARTY_DENIED : FF_PARTY_DECLINED;
      test_check_true(FP_TOLD(s, 0, fa, told, sb) == 1 && fp_feed_of(s, 0)->refused == 0 && fp_feed_of(s, 1)->refused == 0);
      test_check_true(!fp_view(s, 1)->invite_from && !fp_seen(s, 1)->invite_from && fp_rows(s) == 0);
      test_check_true(FP_SHOWS(s, 0, NULL) && FP_SHOWS(s, 1, NULL));
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// spec 04 tests 3, 4 and 9 (R2, R8, departure 1): an invite to a member of any party, an invite from a member who does
// not lead and an accept with no invite change nothing anywhere; the first two tell the inviter why, the last nothing
void test_ff_party_invite_refusals(void) {
  local_shared FtSim *s;
  local_shared u32 sb, sc;
  if (is_main_thread()) s = fp_create(4, 1, 9320);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  if (is_main_thread()) sb = fp_slot(s, 1), sc = fp_slot(s, 2);
  lane_sync();
  fp_refused(s, 4, 2, FF_REQ_PARTY_INVITE, sb, FF_TID_PARTY_OTHER);
  fp_refused(s, 4, 0, FF_REQ_PARTY_INVITE, sb, FF_TID_PARTY_EXISTCHR);
  fp_refused(s, 4, 1, FF_REQ_PARTY_INVITE, sc, FF_TID_PARTY_LEADER);
  fp_refused(s, 4, 3, FF_REQ_PARTY_ACCEPT, 0, 0);
  fp_refused(s, 4, 3, FF_REQ_PARTY_DECLINE, 0, 0);
  fp_refused(s, 4, 3, FF_REQ_PARTY_INVITE, 0, FF_TID_INVALID);
  fp_refused(s, 4, 0, FF_REQ_PARTY_ITEM, 4, FF_TID_INVALID);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// spec 04 test 5 (R13): A invites C, then joins D's party; C's accept finds A no longer a leader and A hears
// TID_GAME_PARTYNOINVATE (DPCacheSrvr.cpp:821-825); C stays alone and D's party is untouched
void test_ff_party_leader_lost(void) {
  local_shared FtSim *s;
  local_shared u32 sc, fa;
  if (is_main_thread()) s = fp_create(3, 1, 9330);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) sc = fp_slot(s, 1);
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sc);
  fp_form(s, 2, 0);
  if (is_main_thread()) fa = fp_feed_of(s, 0)->seq;
  lane_sync();
  fp_ask(s, 1, FF_REQ_PARTY_ACCEPT, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(FP_REFUSED(s, 0, fa, FF_TID_PARTY_NOINVITE, FF_REQ_PARTY_ACCEPT) == 1);
    test_check_true(r && r->size == 2 && r->member[0] == fp_slot(s, 2) && r->member[1] == fp_slot(s, 0) && fp_rows(s) == 1);
    test_check_true(FP_SHOWS(s, 1, NULL) && !fp_view(s, 1)->invite_from && FP_SHOWS(s, 0, r) && FP_SHOWS(s, 2, r));
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 6 (R3, R14): at seven the leader invites two; the first accept fills the party to eight and the second
// tells the leader TID_GAME_FULLPARTY1, a level 1 party's text (DPClient.cpp:4246-4269); at eight an invite is refused
// with TID_GAME_FULLPARTY3 before it leaves the leader (WndWorld.cpp:11236-11247). Ten clients
void test_ff_party_full(void) {
  local_shared FtSim *s;
  local_shared u32 fl, sx, sy, sz;
  if (is_main_thread()) s = fp_create(10, 1, 9340);
  lane_sync();
  ft_run(s, 60);
  for (u32 k = 1; k < 7; ++k) fp_form(s, 0, k);
  if (is_main_thread()) {
    test_check_true(fp_row(s, 1) && fp_row(s, 1)->size == 7);
    sx = fp_slot(s, 7), sy = fp_slot(s, 8), sz = fp_slot(s, 9), fl = fp_feed_of(s, 0)->seq;
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sx);
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sy);
  fp_ask(s, 7, FF_REQ_PARTY_ACCEPT, 0);
  fp_ask(s, 8, FF_REQ_PARTY_ACCEPT, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->size == 8 && r->member[7] == sx && ff_party_index(r, sy) < 0);
    test_check_true(FP_REFUSED(s, 0, fl, FF_TID_FULLPARTY1, FF_REQ_PARTY_ACCEPT) == 1 && FP_SHOWS(s, 8, NULL));
    for (u32 k = 0; k < 8; ++k) test_check_true(FP_SHOWS(s, k, r));
  }
  lane_sync();
  fp_refused(s, 10, 0, FF_REQ_PARTY_INVITE, sz, FF_TID_FULLPARTY3);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// spec 04 test 8 (R9): a character struck by a mob is in attack mode while 0 < m_nAtkCnt < 150 world processes, 600
// ticks (Mover.cpp:9227-9233): an invite then tells the leader TID_GAME_BATTLE_NOTPARTY; once it runs out the invite is
// delivered
void test_ff_party_attack_mode(void) {
  local_shared FtSim *s;
  local_shared u32 slot, sc, sb, seen;
  local_shared NetTick hit;
  local_shared b32 struck;
  if (is_main_thread()) s = fp_create(3, 1, 9350);
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) sc = fp_slot(s, 2), sb = fp_slot(s, 1);
  lane_sync();
  if (is_main_thread()) slot = fm_face(s, 1);
  lane_sync();
  fm_anger(s, 1, slot);
  if (is_main_thread()) {
    ft_hardy(s, 1);
    seen = fp_feed_of(s, 1)->seq, struck = false;
  }
  lane_sync();
  // the server tick a mob's blow took HP from B, read from B's feed as each tick lands
  for (u32 t = 0; t < 2400 && !struck; ++t) {
    fm_step(s);
    if (is_main_thread()) {
      const FfFeed *f = fp_feed_of(s, 1);
      for (; seen < f->seq; ++seen)
        if (f->kind[seen % FF_TOWN_FEED] == FF_FEED_STRUCK && f->b[seen % FF_TOWN_FEED] > 0) struck = true;
      if (struck) {
        hit = fm_tick(s);
        // setup: the mob gone the tick it struck, so nothing hits B again
        fm_mob(s, slot)->state = FF_TOWN_MOB_CORPSE, fm_brain(s, slot)->died_tick = hit;
      }
    }
    lane_sync();
  }
  if (is_main_thread()) test_check_true(struck);
  lane_sync();
  {
    // A's invite taken 599 ticks after the blow, C's 600
    u32 ks[2] = {0, 2}, ops[2] = {FF_REQ_PARTY_INVITE, FF_REQ_PARTY_INVITE}, as[2] = {sb, sb}, bs[2] = {0, 0};
    NetTick whens[2] = {hit + 599u, hit + 600u};
    fp_ask_at(s, 2, ks, ops, as, bs, whens);
  }
  if (is_main_thread()) {
    test_check_true(fp_feed_of(s, 0)->refused == FF_TID_BATTLE_NOTPARTY && fp_feed_of(s, 2)->refused == 0);
    test_check_true(fp_view(s, 1)->invite_from == sc && fp_seen(s, 1)->invite_from == sc);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 tests 10, 12 and 13: a member's leave shifts the rest up and tells them TID_GAME_PARTYREMOVE, itself
// TID_GAME_PARTYEXIT; the leader's leave makes the old second the leader; a party left with one is deleted, the last
// one hearing TID_GAME_PARTYDESTROY (DPCacheSrvr.cpp:870-962; DPCoreClient.cpp:913-994)
void test_ff_party_leave(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, sc, f[4];
  if (is_main_thread()) s = fp_create(4, 1, 9360);
  lane_sync();
  ft_run(s, 60);
  for (u32 k = 1; k < 4; ++k) fp_form(s, 0, k);
  if (is_main_thread()) {
    sa = fp_slot(s, 0), sb = fp_slot(s, 1), sc = fp_slot(s, 2);
    for (u32 k = 0; k < 4; ++k) f[k] = fp_feed_of(s, k)->seq;
  }
  lane_sync();
  fp_ask(s, 3, FF_REQ_PARTY_LEAVE, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->size == 3 && r->member[0] == sa && r->member[1] == sb && r->member[2] == sc && FP_SHOWS(s, 3, NULL));
    for (u32 k = 0; k < 3; ++k) test_check_true(FP_SHOWS(s, k, r) && FP_TOLD(s, k, f[k], FF_PARTY_REMOVE, fp_slot(s, 3)) == 1);
    test_check_true(FP_TOLD(s, 3, f[3], FF_PARTY_EXIT, 0) == 1);
    for (u32 k = 0; k < 4; ++k) f[k] = fp_feed_of(s, k)->seq;
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_LEAVE, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->size == 2 && r->member[0] == sb && r->member[1] == sc && FP_SHOWS(s, 0, NULL));
    for (u32 k = 1; k < 3; ++k) {
      test_check_true(FP_SHOWS(s, k, r) && FP_TOLD(s, k, f[k], FF_PARTY_REMOVE, sa) == 1);
      test_check_true(FP_TOLD(s, k, f[k], FF_PARTY_LEADER, sb) == 1);
    }
    test_check_true(FP_TOLD(s, 0, f[0], FF_PARTY_EXIT, 0) == 1);
    for (u32 k = 0; k < 4; ++k) f[k] = fp_feed_of(s, k)->seq;
  }
  lane_sync();
  fp_ask(s, 2, FF_REQ_PARTY_LEAVE, 0);
  if (is_main_thread()) {
    test_check_true(fp_rows(s) == 0 && !fp_row(s, 1) && FP_SHOWS(s, 1, NULL) && FP_SHOWS(s, 2, NULL));
    test_check_true(FP_TOLD(s, 1, f[1], FF_PARTY_DESTROY, 0) == 1 && FP_TOLD(s, 1, f[1], FF_PARTY_REMOVE, sc) == 0);
    test_check_true(FP_TOLD(s, 2, f[2], FF_PARTY_EXIT, 0) == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 11 (R16, R17): only the leader kicks, a non-member is TID_GAME_DIFFRENTPARTY; a kicked member hears
// TID_GAME_PARTYEXIT and the rest TID_GAME_PARTYREMOVE
void test_ff_party_kick(void) {
  local_shared FtSim *s;
  local_shared u32 sb, sc, sd, f[3];
  if (is_main_thread()) s = fp_create(4, 1, 9370);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  if (is_main_thread()) sb = fp_slot(s, 1), sc = fp_slot(s, 2), sd = fp_slot(s, 3);
  lane_sync();
  fp_refused(s, 4, 1, FF_REQ_PARTY_KICK, sc, 0);
  fp_refused(s, 4, 0, FF_REQ_PARTY_KICK, sd, FF_TID_PARTY_DIFFERENT);
  if (is_main_thread())
    for (u32 k = 0; k < 3; ++k) f[k] = fp_feed_of(s, k)->seq;
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_KICK, sb);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->size == 2 && r->member[0] == fp_slot(s, 0) && r->member[1] == sc && FP_SHOWS(s, 1, NULL));
    test_check_true(FP_SHOWS(s, 0, r) && FP_SHOWS(s, 2, r) && FP_TOLD(s, 1, f[1], FF_PARTY_EXIT, 0) == 1);
    test_check_true(FP_TOLD(s, 0, f[0], FF_PARTY_REMOVE, sb) == 1 && FP_TOLD(s, 2, f[2], FF_PARTY_REMOVE, sb) == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 14 (R19-R22): the leader hands over by swapping places, so [A, B, C] becomes [C, B, A]
// (party.cpp:163-167, 225-232); to itself is TID_GAME_PARTY_ALREADYMASTER, from a member nothing, to a non-member
// TID_GAME_PARTYNOTEXMEMBER, to a member who is away nothing
void test_ff_party_leader(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, sc, sd;
  if (is_main_thread()) s = fp_create(4, 1, 9380);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  if (is_main_thread()) sa = fp_slot(s, 0), sb = fp_slot(s, 1), sc = fp_slot(s, 2), sd = fp_slot(s, 3);
  lane_sync();
  fp_refused(s, 4, 0, FF_REQ_PARTY_LEADER, sa, FF_TID_PARTY_MASTER);
  fp_refused(s, 4, 1, FF_REQ_PARTY_LEADER, sc, 0);
  fp_refused(s, 4, 0, FF_REQ_PARTY_LEADER, sd, FF_TID_PARTY_NOTMEMBER);
  fp_ask(s, 0, FF_REQ_PARTY_LEADER, sc);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->size == 3 && r->member[0] == sc && r->member[1] == sb && r->member[2] == sa);
    for (u32 k = 0; k < 3; ++k) test_check_true(FP_SHOWS(s, k, r));
  }
  lane_sync();
  ft_leave(s, 1);
  ft_run(s, 30);
  fp_refused(s, 1, 2, FF_REQ_PARTY_LEADER, sb, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->member[0] == sc && r->member[1] == sb && !r->avatar[1]);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 15 (R23, R24, departure 4): the leader's item mode reaches every view; a member's changes nothing, the
// EXP mode of a regular party is ignored (DPCacheSrvr.cpp:1088-1096) and with no party either is TID_GAME_NOPARTY
void test_ff_party_modes(void) {
  local_shared FtSim *s;
  if (is_main_thread()) s = fp_create(4, 1, 9390);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  fp_ask(s, 0, FF_REQ_PARTY_ITEM, 3);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->share_item == 3);
    for (u32 k = 0; k < 3; ++k) test_check_true(FP_SHOWS(s, k, r) && fp_seen(s, k)->share_item == 3);
  }
  lane_sync();
  fp_refused(s, 4, 1, FF_REQ_PARTY_ITEM, 1, 0);
  fp_refused(s, 4, 0, FF_REQ_PARTY_EXP, 1, 0);
  fp_refused(s, 4, 3, FF_REQ_PARTY_ITEM, 1, FF_TID_PARTY_NONE);
  fp_refused(s, 4, 3, FF_REQ_PARTY_EXP, 1, FF_TID_PARTY_NONE);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// every lane: a kill by client 0 of clients 0..n-1 in party 1 at levels l0-l2, standing together; each one's EXP
// gain must be g0-g2 and the party's EXP after it party_exp
hz_internal void fp_share(FtSim *s, u32 n, i32 l0, i32 l1, i32 l2, i64 g0, i64 g1, i64 g2, i32 party_exp) {
  local_shared i64 *xp;
  local_shared u32 *seq;
  if (is_main_thread()) {
    xp = ALLOC_ARRAY(&s->a, i64, n), seq = ALLOC_ARRAY(&s->a, u32, n);
    for (u32 k = 0; k < n; ++k) {
      ecs_component_get_mut(s->sw, ft_avatar(s, k), FfCharacter)->level = k == 0 ? l0 : k == 1 ? l1 : l2;
      xp[k] = fp_xp(s, k), seq[k] = fp_feed_of(s, k)->seq;
    }
    fp_gather(s, 0, 1, n);
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r && r->size == n && r->exp == party_exp && r->level == 1 && r->point == 0);
    for (u32 k = 0; k < n; ++k) {
      i64 gain = k == 0 ? g0 : k == 1 ? g1 : g2;
      test_check_true(fp_xp(s, k) - xp[k] == gain && FT_CLIENT(s, k, FfProgress)->xp == fp_xp(s, k));
      test_check_true(fm_feed_count(fp_feed_of(s, k), seq[k], FF_FEED_EXP) == (gain > 0 ? 1u : 0u));
      test_check_true(fm_feed_sum(fp_feed_of(s, k), seq[k], FF_FEED_EXP) == (i32)gain && FP_SHOWS(s, k, r));
    }
    ALLOC_FREE(&s->a, xp);
    ALLOC_FREE(&s->a, seq);
  }
  lane_sync();
}

// spec 04 tests 16, 17 and 19-21: AddExperienceParty's level-squared shares (Mover.cpp:6258-6294, 6395-6438) at the
// US reduce factors (:6441-6462), floored by AddExperience; a kill whose members average under five levels above the
// mob adds (1 / 25 + 1) * 10 party EXP (DPCoreSrvr.cpp:744-784). The solo reference takes the whole 2
void test_ff_party_exp(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = fp_create(4, 8, 9400);
    test_check_true(ff_mob_specs[0].xp == 2 && ff_mob_specs[0].level == 1);
  }
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_share(s, 2, 1, 1, 0, 1, 1, 0, 10);
  fp_kill(s, 3);
  if (is_main_thread()) test_check_true(fp_xp(s, 3) == 2);
  lane_sync();
  fp_share(s, 2, 3, 1, 0, 1, 0, 0, 20);
  fp_share(s, 2, 10, 1, 0, 0, 0, 0, 30);
  fp_share(s, 2, 11, 1, 0, 0, 0, 0, 30);
  fp_form(s, 0, 2);
  fp_share(s, 3, 1, 1, 1, 0, 0, 0, 40);
  fp_share(s, 3, 1, 1, 2, 0, 0, 1, 50);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// spec 04 test 18: GetPartyMemberFind takes the members strictly inside 64 m of the attacker (Mover.cpp:6049-6083), so
// a member 64 m off leaves a party of one, AddExperienceSolo at the whole 2 and no party EXP; at 63.9 m it is test 16
void test_ff_party_exp_range(void) {
  local_shared FtSim *s;
  if (is_main_thread()) s = fp_create(2, 4, 9410);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  if (is_main_thread()) fp_put(s, 1, fp_ground_off(fp_pos(s, 0), -1.0f, FF_TOWN_SHARE_RANGE));
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    test_check_true(v3_distancesq(fp_pos(s, 0), fp_pos(s, 1)) >= FF_TOWN_SHARE_RANGE * FF_TOWN_SHARE_RANGE);
    test_check_true(fp_xp(s, 0) == 2 && fp_xp(s, 1) == 0 && fp_row(s, 1)->exp == 0);
    fp_put(s, 1, fp_ground_off(fp_pos(s, 0), -1.0f, 63.9f));
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    test_check_true(fp_xp(s, 0) == 3 && fp_xp(s, 1) == 1 && fp_row(s, 1)->exp == 10);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 18a: AddExperienceKillMember walks the enemies by ascending id (Mover.cpp:6113-6138), so the lower id
// takes the party's pooled damage and anchors GetPartyMemberFind whoever killed: with the other member 64 m or more
// from it, the lower id alone takes the whole 2 by AddExperienceSolo and the party gains nothing. Each member is the
// killer once, so a port that anchors on the killer or the first hitter fails one round
void test_ff_party_exp_anchor(void) {
  local_shared FtSim *s;
  local_shared i32 slot;
  local_shared u32 low;
  local_shared i64 xp[2];
  if (is_main_thread()) s = fp_create(2, 4, 9420);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  for (u32 killer = 0; killer < 2; ++killer) {
    if (is_main_thread()) {
      u32 hitter = 1 - killer;
      v3 at = fp_ground_off(fp_pos(s, killer), -1.0f, 1.0f);
      slot = fp_mob_at(s, at);
      fp_put(s, hitter, fp_ground_off(at, -1.0f, 63.5f));
      test_check_true(v3_distancesq(fp_pos(s, hitter), at) < FF_TOWN_SHARE_RANGE * FF_TOWN_SHARE_RANGE);
      test_check_true(v3_distancesq(fp_pos(s, hitter), fp_pos(s, killer)) >= FF_TOWN_SHARE_RANGE * FF_TOWN_SHARE_RANGE);
      ft_ledger(s, slot, ft_avatar(s, hitter), 5, 0, 0);
      low = ft_avatar(s, 0) < ft_avatar(s, 1) ? 0 : 1;
      xp[0] = fp_xp(s, 0), xp[1] = fp_xp(s, 1);
    }
    lane_sync();
    fp_finish(s, killer, slot);
    if (is_main_thread()) {
      test_check_true(fp_xp(s, low) - xp[low] == 2 && fp_xp(s, 1 - low) == xp[1 - low] && fp_row(s, 1)->exp == 0);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// main lane: the damage a mob's ledger holds from avatar e
hz_internal i32 fp_hit_of(FtSim *s, i32 slot, EcsEntity e) {
  const FfMobEnemies *l = ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[slot], FfMobEnemies);
  i32 hit = 0;
  for (u32 i = 0; i < FF_TOWN_ENEMIES; ++i) hit += l->enemy[i] == e ? l->hit[i] : 0;
  return hit;
}

// every lane: client k asks until the server takes one swing at the mob in slot (a refused ask swings nothing),
// then ticks on until exactly that one strike lands; its FF_AF_* flags
hz_internal u32 fp_strike(FtSim *s, u32 k, i32 slot, u32 serial) {
  local_shared u32 seq, swings, flags;
  local_shared b32 swung, landed;
  if (is_main_thread()) {
    seq = fm_mob(s, (u32)slot)->strike_seq, swings = FT_SERVER(s, k, FfStride)->swings;
    flags = 0, swung = landed = false;
  }
  lane_sync();
  for (u32 n = 0; n < 20 && !swung; ++n) {
    ft_ask(s, k, FF_REQ_ATTACK, (u32)slot, serial, 0, 0);
    if (is_main_thread()) swung = FT_SERVER(s, k, FfStride)->swings != swings;
    lane_sync();
  }
  for (u32 t = 0; t < 120 && swung; ++t) {
    if (is_main_thread()) {
      const FfMob *m = fm_mob(s, (u32)slot);
      landed = m->strike_seq != seq;
      if (landed) {
        test_check_true(m->strike_seq == seq + 1 && FT_SERVER(s, k, FfStride)->swings == swings + 1);
        flags = m->strike_flags[seq % FF_MOB_STRIKES];
      }
    }
    lane_sync();
    b32 stop = landed;
    lane_sync();
    if (stop) break;
    ft_run(s, 1);
  }
  if (is_main_thread()) test_check_true(swung && landed);
  lane_sync();
  return flags;
}

// spec 04 case 18a from two real hits: the far member's own swing lands first, then the killer's; production freezes
// both in the ledger, pools the party's damage and anchors the share on the lowest entity of the two
// (Mover.cpp:6049-6083, 6136), which has no member within 64 m, so it takes the whole 2 alone and the party nothing
void test_ff_party_exp_anchor_hits(void) {
  local_shared FtSim *s;
  local_shared i32 slot;
  local_shared u32 low, serial, hitter, stage;
  local_shared v3 at;
  local_shared i64 xp[2];
  if (is_main_thread()) s = fp_create(2, 4, 9550);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  for (u32 killer = 0; killer < 2; ++killer) {
    if (is_main_thread()) stage = 0;
    lane_sync();
    // a swing can miss (AF_MISS): only then is the pair set up again on a fresh Small Aibatt
    for (u32 attempt = 0; attempt < 16 && stage < 3; ++attempt) {
      if (is_main_thread()) {
        hitter = 1 - killer;
        // out on the Small Aibatts' field (MI_AIBATT1's respawn row), where no safety rect lets a target go
        at = (v3){7014, 0, -3425};
        test_check_true(flyff_world_height(at.x, at.z, &at.y) && !ff_town_safe(at));
        slot = fp_mob_at(s, at);
        fp_put(s, killer, fp_ground_off(at, 1.0f, 1.0f));
        // setup: it outlives the first swing, at rest with nobody to chase
        FfMobBrain *rest = fm_brain(s, (u32)slot);
        fm_mob(s, (u32)slot)->hp = 60, fm_mob(s, (u32)slot)->target = 0;
        rest->target = rest->damaged = 0, rest->returning = rest->striking = false;
        serial = fm_mob(s, (u32)slot)->serial;
        fp_put(s, hitter, fp_ground_off(at, -1.0f, 1.0f));
        stage = 0;
      }
      lane_sync();
      u32 flags = fp_strike(s, hitter, slot, serial);
      if (is_main_thread()) {
        if (!(flags & FF_AF_MISS)) {
          test_check_true(fp_hit_of(s, slot, ft_avatar(s, hitter)) > 0 &&
                          fp_hit_of(s, slot, ft_avatar(s, killer)) == 0);
          // setup: back at rest where it stood with one HP, the ledger as the swing left it; the hitter walks off
          FfMob *w = fm_mob(s, (u32)slot);
          w->pos = at, w->hp = 1, w->target = 0, w->moving = false;
          FfMobBrain *b = fm_brain(s, (u32)slot);
          b->anchor = b->hit_at = b->stuck_at = at;
          b->target = b->damaged = 0, b->returning = b->striking = false;
          fp_put(s, hitter, fp_ground_off(at, -1.0f, 63.5f));
          test_check_true(v3_distancesq(fp_pos(s, hitter), at) < FF_TOWN_SHARE_RANGE * FF_TOWN_SHARE_RANGE);
          test_check_true(v3_distancesq(fp_pos(s, hitter), fp_pos(s, killer)) >=
                          FF_TOWN_SHARE_RANGE * FF_TOWN_SHARE_RANGE);
          low = ft_avatar(s, 0) < ft_avatar(s, 1) ? 0 : 1;
          xp[0] = fp_xp(s, 0), xp[1] = fp_xp(s, 1);
          stage = 1;
        }
      }
      lane_sync();
      if (stage != 1) continue;
      flags = fp_strike(s, killer, slot, serial);
      ft_run(s, 30);
      if (is_main_thread()) {
        if (!(flags & FF_AF_MISS)) {
          test_check_true(fm_mob(s, (u32)slot)->state != FF_TOWN_MOB_ALIVE);
          test_check_true(fp_hit_of(s, slot, ft_avatar(s, hitter)) > 0 &&
                          fp_hit_of(s, slot, ft_avatar(s, killer)) == 1);
          test_check_true(fp_xp(s, low) - xp[low] == 2 && fp_xp(s, 1 - low) == xp[1 - low] && fp_row(s, 1)->exp == 0);
          test_check_true(FT_CLIENT(s, low, FfProgress)->xp == fp_xp(s, low));
          stage = 3;
        }
      }
      lane_sync();
    }
    if (is_main_thread()) test_check_true(stage == 3);
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// main lane, setup: the Small Aibatt in slot resting at at with one HP left, the ledger a hit of 5 from avatar owner
hz_internal void fp_mob_owed(FtSim *s, i32 slot, v3 at, EcsEntity owner) {
  FfMob *m = fm_mob(s, (u32)slot);
  m->pos = at, m->target = 0, m->moving = false;
  FfMobBrain *b = fm_brain(s, (u32)slot);
  b->anchor = b->hit_at = b->stuck_at = at;
  b->has_dest = b->arrived = b->returning = false, b->tm_move = INT64_MAX / 2, b->target = b->damaged = 0;
  ft_ledger(s, slot, owner, 5, 0, 0);
}

// main lane: the drops ff_town_loot rolls from an item stream at the owner's level gaps over the Small Aibatt, one
// death after the other; how many, into out
hz_internal u32 fp_rolls(u64 rng, i32 first_gap, i32 second_gap, FfTownDropRoll *out) {
  u32 n = ff_town_loot(&rng, first_gap, &ff_mob_specs[0], ff_mobdrop_specs, FF_MOBDROP_SPEC_COUNT, ff_mobkind_specs,
                       FF_MOBKIND_SPEC_COUNT, 0, out);
  return n + ff_town_loot(&rng, second_gap, &ff_mob_specs[0], ff_mobdrop_specs, FF_MOBDROP_SPEC_COUNT, ff_mobkind_specs,
                          FF_MOBKIND_SPEC_COUNT, 0, out + n);
}

// R1 item 2's two-death boundary: v15 runs SubExperience, DropItemByDied and DoDie death by death (AttackArbiter.cpp
// 786-791, 813-814). A, level 3 and 2 EXP short, holds all but the killing point of two Small Aibatts' damage, so it
// owns both drops and takes 1 EXP of each (ft_exp_share); B and C land the killing blows on one tick. The first death
// leaves A at level 3 and its drop rolls at a gap of 2 (80%, all the gold); the second levels A to 4 before its drop
// rolls at a gap of 3 (60%, 80% of the gold). A's item stream is set where rolling both at 3 would differ
void test_ff_party_level_deaths(void) {
  local_shared FtSim *s;
  local_shared i32 mob[2];
  local_shared u32 serial[2], before, expect, as[2], bs[2], strikes[2];
  local_shared u64 seed;
  local_shared b32 settled;
  local_shared FfTownDropRoll *rolls;
  static const u32 ks[2] = {1, 2}, ops[2] = {FF_REQ_ATTACK, FF_REQ_ATTACK};
  if (is_main_thread()) {
    s = fp_create(3, 8, 9560);
    rolls = ALLOC_ARRAY(&s->a, FfTownDropRoll, 4 * (FF_MOBDROP_SPEC_COUNT + FF_MOBKIND_SPEC_COUNT + 1));
    FfTownDropRoll *wrong = rolls + 2 * (FF_MOBDROP_SPEC_COUNT + FF_MOBKIND_SPEC_COUNT + 1);
    for (seed = 1; seed < 4096; ++seed) {
      u32 n = fp_rolls(seed, 2, 3, rolls), m = fp_rolls(seed, 3, 3, wrong);
      b32 same = n == m;
      for (u32 i = 0; same && i < n; ++i) same = rolls[i].item == wrong[i].item && rolls[i].amount == wrong[i].amount;
      if (!same && n) break;
    }
    test_check_true(seed < 4096);
    expect = fp_rolls(seed, 2, 3, rolls);
    settled = false;
  }
  lane_sync();
  ft_run(s, 60);
  // a killing swing can miss (AF_MISS): only then is the pair set up again on two more Aibatts
  for (u32 attempt = 0; attempt < 8 && !settled; ++attempt) {
    if (is_main_thread()) {
      v3 at = {7014, 0, -3425};
      test_check_true(flyff_world_height(at.x, at.z, &at.y) && !ff_town_safe(at));
      v3 there = fp_ground_off(at, 1.0f, 4.0f);
      mob[0] = mob[1] = -1;
      for (u32 i = 0; i < 8 && mob[1] < 0; ++i) {
        const FfMob *m = ft_mob_get(s->sw, i);
        if (!m || m->state != FF_TOWN_MOB_ALIVE) continue;
        if (mob[0] < 0) mob[0] = (i32)i;
        else mob[1] = (i32)i;
      }
      test_check_true(mob[0] >= 0 && mob[1] >= 0);
      fp_mob_owed(s, mob[0], at, ft_avatar(s, 0));
      fp_mob_owed(s, mob[1], there, ft_avatar(s, 0));
      serial[0] = fm_mob(s, (u32)mob[0])->serial, serial[1] = fm_mob(s, (u32)mob[1])->serial;
      as[0] = (u32)mob[0], as[1] = (u32)mob[1], bs[0] = serial[0], bs[1] = serial[1];
      strikes[0] = fm_mob(s, (u32)mob[0])->strike_seq, strikes[1] = fm_mob(s, (u32)mob[1])->strike_seq;
      fp_put(s, 0, fp_ground_off(at, -1.0f, 2.0f));
      fp_put(s, 1, fp_ground_off(at, -1.0f, 1.0f));
      fp_put(s, 2, fp_ground_off(there, 1.0f, 1.0f));
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 3;
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->xp = ff_level_specs[4].xp - 2;
      test_check_true(ft_exp_share(2, 5, 6, 3, 1, ff_level_specs[3].cap) == 1 && ft_exp_share(2, 1, 6, 1, 1, 100) == 0);
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->rng = seed;
      before = ecs_resource_get(s->sw, FfTownGround)->next_serial;
    }
    lane_sync();
    fp_ask_together(s, 2, ks, ops, as, bs);
    ft_run(s, 60);
    if (is_main_thread()) {
      b32 missed = false;
      for (u32 q = 0; q < 2; ++q) {
        const FfMob *m = fm_mob(s, (u32)mob[q]);
        test_check_true(m->strike_seq == strikes[q] + 1);
        missed |= (m->strike_flags[(m->strike_seq + FF_MOB_STRIKES - 1) % FF_MOB_STRIKES] & FF_AF_MISS) != 0;
      }
      if (!missed) {
        test_check_true(fm_mob(s, (u32)mob[0])->state != FF_TOWN_MOB_ALIVE &&
                        fm_mob(s, (u32)mob[1])->state != FF_TOWN_MOB_ALIVE);
        test_check_true(fm_brain(s, (u32)mob[0])->died_tick == fm_brain(s, (u32)mob[1])->died_tick);
        settled = true;
      }
    }
    lane_sync();
  }
  if (is_main_thread()) {
    test_check_true(settled);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->level == 4 && fp_xp(s, 0) == 0 && FT_CLIENT(s, 0, FfCharacter)->level == 4);
    u32 got = 0;
    for (u32 serial_at = before + 1; serial_at <= ecs_resource_get(s->sw, FfTownGround)->next_serial; ++serial_at) {
      const FfGround *g = ft_ground(s->sw, serial_at);
      if (!g || g->owner != ft_avatar(s, 0)) continue;
      test_check_true(got < expect && g->mob && g->item == rolls[got].item && g->amount == rolls[got].amount);
      ++got;
    }
    test_check_true(got == expect);
    ALLOC_FREE(&s->a, rolls);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 22: [L1, L1] killing together level up at 14 EXP (expTable's expCharacter) and then take 0 a kill at
// the 0.8 factor; the party's 20th +10 reaches expParty's 200 and the party is level 2 with 15 points, both members
// told TID_GAME_PARTYLEVELUP (DPCoreSrvr.cpp:744-784; DPClient.cpp:4929-4941)
void test_ff_party_level(void) {
  local_shared FtSim *s;
  local_shared u32 seq[2];
  if (is_main_thread()) {
    s = fp_create(2, 24, 9430);
    test_check_true(FF_PARTYLEVEL_SPEC_COUNT > 2 && ff_partylevel_specs[1].exp == 200 && ff_partylevel_specs[1].point == 15);
  }
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  if (is_main_thread()) test_check_true(ff_town_next_xp(FT_SERVER(s, 0, FfCharacter)) == 14);
  lane_sync();
  for (i32 kill = 1; kill <= 20; ++kill) {
    if (is_main_thread()) {
      fp_gather(s, 0, 1, 2);
      seq[0] = fp_feed_of(s, 0)->seq, seq[1] = fp_feed_of(s, 1)->seq;
    }
    lane_sync();
    fp_kill(s, 0);
    if (is_main_thread()) {
      const FfPartyRow *r = fp_row(s, 1);
      for (u32 k = 0; k < 2; ++k) {
        const FfCharacter *c = FT_SERVER(s, k, FfCharacter);
        test_check_true(kill < 14 ? c->level == 1 && fp_xp(s, k) == kill : c->level == 2 && fp_xp(s, k) == 0);
        test_check_true(FP_TOLD(s, k, seq[k], FF_PARTY_LEVEL, 2) == (kill == 20 ? 1u : 0u) && FP_SHOWS(s, k, r));
      }
      test_check_true(kill < 20 ? r->level == 1 && r->exp == 10 * kill && r->point == 0 : r->level == 2 && r->exp == 0 && r->point == 15);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// spec 04 test 23: a member's connection going leaves its place, marked away for every view and told
// TID_GAME_PARTYMEMBEROFFLINE (party.cpp:1191-1255); the kills meanwhile share among those here, and the member back
// finds its party as it now stands, its character as it left it, the others told it is online (party.cpp:1165-1189)
void test_ff_party_offline(void) {
  local_shared FtSim *s;
  local_shared u32 sb, seq[3];
  if (is_main_thread()) s = fp_create(3, 6, 9440);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  if (is_main_thread()) sb = fp_slot(s, 1), seq[0] = fp_feed_of(s, 0)->seq, seq[2] = fp_feed_of(s, 2)->seq;
  lane_sync();
  ft_leave(s, 1);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->size == 3 && r->member[1] == sb && !r->avatar[1] && r->away_since[1]);
    for (u32 k = 0; k < 3; k += 2)
      test_check_true(FP_SHOWS(s, k, r) && fp_seen(s, k)->offline == 2u && FP_TOLD(s, k, seq[k], FF_PARTY_OFFLINE, sb) == 1);
    fp_gather(s, 0, 2, 3);
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    test_check_true(fp_xp(s, 0) == 1 && fp_xp(s, 2) == 1 && fp_row(s, 1)->exp == 10);
    seq[0] = fp_feed_of(s, 0)->seq, seq[2] = fp_feed_of(s, 2)->seq;
  }
  lane_sync();
  ft_run(s, 900);
  if (is_main_thread()) ft_client_open(s, 1, 9441, 9441);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(fp_slot(s, 1) == sb && r->avatar[1] == ft_avatar(s, 1) && r->exp == 10 && r->size == 3);
    for (u32 k = 0; k < 3; ++k) test_check_true(FP_SHOWS(s, k, r) && !fp_seen(s, k)->offline);
    for (u32 k = 0; k < 3; k += 2) test_check_true(FP_TOLD(s, k, seq[k], FF_PARTY_ONLINE, sb) == 1);
    test_check_true(fp_xp(s, 1) == 0 && FT_SERVER(s, 1, FfCharacter)->level == 1);
    fp_gather(s, 0, 1, 3);
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    test_check_true(fp_xp(s, 0) == 1 && fp_xp(s, 1) == 0 && fp_xp(s, 2) == 1 && fp_row(s, 1)->exp == 20);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 24: a leader's connection going swaps it with the first member here, so [A, B, C] is [B, A, C]
// (party.cpp:1218-1240); back, A is a member at index 1
void test_ff_party_leader_offline(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, sc;
  if (is_main_thread()) s = fp_create(3, 1, 9450);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  if (is_main_thread()) sa = fp_slot(s, 0), sb = fp_slot(s, 1), sc = fp_slot(s, 2);
  lane_sync();
  ft_leave(s, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->member[0] == sb && r->member[1] == sa && r->member[2] == sc && !r->avatar[1] && r->avatar[0]);
    test_check_true(FP_SHOWS(s, 1, r) && FP_SHOWS(s, 2, r) && fp_seen(s, 1)->offline == 2u);
    ft_client_open(s, 0, 9450, 9450);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r->member[0] == sb && r->member[1] == sa && r->avatar[1] == ft_avatar(s, 0));
    for (u32 k = 0; k < 3; ++k) test_check_true(FP_SHOWS(s, k, r));
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 25: the core's one-second worker drops a member away for more than 600 s (party.cpp:1100-1141): B is a
// member at the last check where it has been away 36,000 ticks or less and gone at the next, A and C told
// TID_GAME_PARTYREMOVE; in [D, E] the same removal leaves one, so the party is deleted and D told TID_GAME_PARTYDESTROY.
// Back, B and E have no party
void test_ff_party_timeout(void) {
  local_shared FtSim *s;
  local_shared u32 sb, last[2], seq[4];
  local_shared NetTick tick;
  if (is_main_thread()) s = fp_create(5, 1, 9460);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  fp_form(s, 3, 4);
  if (is_main_thread()) sb = fp_slot(s, 1);
  lane_sync();
  ft_leave(s, 1);
  ft_leave(s, 4);
  if (is_main_thread()) {
    for (u32 p = 0; p < 2; ++p) {
      const FfPartyRow *r = fp_row(s, p + 1);
      u32 away = r->away_since[1];
      test_check_true(away && !r->avatar[1]);
      last[p] = (away + FP_TIMEOUT) / FP_CLOCK * FP_CLOCK;
    }
    seq[0] = fp_feed_of(s, 0)->seq, seq[2] = fp_feed_of(s, 2)->seq, seq[3] = fp_feed_of(s, 3)->seq;
    tick = fm_tick(s);
  }
  lane_sync();
  ft_run(s, MIN(last[0], last[1]) - (u32)tick - 120);
  for (;;) {
    if (is_main_thread()) {
      tick = fm_tick(s);
      const FfPartyRow *r = fp_row(s, 1);
      test_check_true(tick < last[0] + FP_CLOCK ? r->size == 3 && r->member[1] == sb : r->size == 2 && ff_party_index(r, sb) < 0);
      test_check_true(fp_rows(s) == (tick < last[1] + FP_CLOCK ? 2u : 1u));
    }
    lane_sync();
    if (tick >= MAX(last[0], last[1]) + FP_CLOCK) break;
    fm_step(s);
  }
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    for (u32 k = 0; k < 3; k += 2) test_check_true(FP_TOLD(s, k, seq[k], FF_PARTY_REMOVE, sb) == 1 && FP_SHOWS(s, k, r));
    test_check_true(FP_TOLD(s, 3, seq[3], FF_PARTY_DESTROY, 0) == 1 && FP_SHOWS(s, 3, NULL) && !fp_row(s, 2));
    ft_client_open(s, 1, 9461, 9461);
    ft_client_open(s, 4, 9464, 9464);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(FP_SHOWS(s, 1, NULL) && FP_SHOWS(s, 4, NULL) && fp_rows(s) == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 25 on a check boundary: B goes on a tick the one-second worker checks (a multiple of 60), so the check
// 36,000 ticks later finds it away exactly 600 s and keeps it (party.cpp:1117's strict >), and the next removes it,
// which leaves A alone: the party is deleted and A told TID_GAME_PARTYDESTROY. [C, D] times the leave first
void test_ff_party_timeout_aligned(void) {
  local_shared FtSim *s;
  local_shared u32 sb, lag, away, seq;
  local_shared NetTick tick;
  local_shared b32 aligned;
  if (is_main_thread()) s = fp_create(4, 1, 9540);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 2, 3);
  if (is_main_thread()) tick = fm_tick(s), sb = fp_slot(s, 1);
  lane_sync();
  ft_leave(s, 3);
  if (is_main_thread()) lag = fp_row(s, 2)->away_since[1] - (u32)tick;
  lane_sync();
  for (;;) {
    if (is_main_thread()) aligned = ((u32)fm_tick(s) + lag) % FP_CLOCK == 0;
    lane_sync();
    if (aligned) break;
    fm_step(s);
  }
  ft_leave(s, 1);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    away = r->away_since[1], seq = fp_feed_of(s, 0)->seq;
    test_check_true(away % FP_CLOCK == 0 && !r->avatar[1] && r->size == 2);
  }
  lane_sync();
  ft_run_to(s, away + FP_TIMEOUT);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(ft_tick(s) == away + FP_TIMEOUT && r && r->size == 2 && r->member[1] == sb);
  }
  lane_sync();
  ft_run_to(s, away + FP_TIMEOUT + FP_CLOCK - 1);
  if (is_main_thread()) test_check_true(fp_row(s, 1) && fp_row(s, 1)->size == 2);
  lane_sync();
  ft_run_to(s, away + FP_TIMEOUT + FP_CLOCK);
  if (is_main_thread()) test_check_true(!fp_row(s, 1));
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FP_TOLD(s, 0, seq, FF_PARTY_DESTROY, 0) == 1 && FP_SHOWS(s, 0, NULL));
    ft_destroy(s);
  }
  lane_sync();
}

// spec 04 test 26: the last member here going deletes the party at once (party.cpp:1242-1252); both come back alone
void test_ff_party_all_offline(void) {
  local_shared FtSim *s;
  if (is_main_thread()) s = fp_create(2, 1, 9470);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  ft_leave(s, 1);
  if (is_main_thread()) test_check_true(fp_rows(s) == 1);
  lane_sync();
  ft_leave(s, 0);
  if (is_main_thread()) {
    test_check_true(fp_rows(s) == 0 && !fp_row(s, 1));
    ft_client_open(s, 0, 9470, 9470);
    ft_client_open(s, 1, 9471, 9471);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(FP_SHOWS(s, 0, NULL) && FP_SHOWS(s, 1, NULL) && fp_rows(s) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// every lane: client k picks up the drop, which lies age ticks when the server takes the request: before each server
// tick the drop is moved to the time it would have had if it had fallen age ticks before that tick
hz_internal void fp_pickup_aged(FtSim *s, u32 k, u32 serial, u32 age) {
  local_shared u32 seq;
  local_shared b32 done;
  if (is_main_thread()) {
    ff_town_ask(&s->c[k].asks, FF_REQ_PICKUP, serial, 0, 0, 0);
    seq = s->c[k].asks.seq + 1, done = false;
  }
  lane_sync();
  for (u32 t = 0; t < 120 && !done; ++t) {
    if (is_main_thread()) {
      FfGround *g = ft_ground_mut(s, serial);
      test_check_true(fm_tick(s) + 1 > age);
      if (g) g->drop_tick = (u32)fm_tick(s) + 1 - age;
    }
    lane_sync();
    fm_step(s);
    if (is_main_thread()) done = ecs_component_get(s->sw, ft_avatar(s, k), FfAvatar)->applied == seq;
    lane_sync();
  }
  if (is_main_thread()) test_check_true(done);
  lane_sync();
  ft_run(s, 30);
}

// spec 04 test 27: the top damage dealer owns a death's drop; a stranger is refused it with TID_GAME_PRIORITYITEMPER
// until it has lain SEC(7), 420 ticks, and the owner's party takes it at once (IsLoot, MoverActEvent.cpp:2193-2236)
void test_ff_party_loot_window(void) {
  local_shared FtSim *s;
  local_shared u32 serial;
  local_shared i32 amount, penya;
  if (is_main_thread()) s = fp_create(3, 4, 9480);
  lane_sync();
  ft_run(s, 480);
  fp_form(s, 0, 1);
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *g = ft_ground_owned(s->sw, ft_avatar(s, 0));
    test_check_true(g && g->mob);
    serial = g->serial, amount = g->amount, penya = FT_SERVER(s, 2, FfPurse)->penya;
    fp_put(s, 2, g->pos);
  }
  lane_sync();
  if (is_main_thread()) {
    // the boundary at a long-running server's tick count and across the counter's wrap
    for (u32 base = 15728642u; base; base = base == 15728642u ? 0xffffff00u : 0) {
      test_check_true(ff_town_loot_locked(base + 419u, base) && !ff_town_loot_locked(base + 420u, base));
      test_check_true(ff_town_loot_locked(base, base) && !ff_town_loot_locked(base + 421u, base));
    }
  }
  lane_sync();
  for (u32 age = 1; age <= 420; age += 418) {
    fp_pickup_aged(s, 2, serial, age);
    if (is_main_thread()) {
      test_check_true(fp_feed_of(s, 2)->refused == FF_TID_PRIORITY && ft_ground(s->sw, serial));
      test_check_true(FT_SERVER(s, 2, FfPurse)->penya == penya);
    }
    lane_sync();
  }
  fp_pickup_aged(s, 2, serial, 420);
  if (is_main_thread()) {
    test_check_true(fp_feed_of(s, 2)->refused == 0 && !ft_ground(s->sw, serial));
    test_check_true(FT_SERVER(s, 2, FfPurse)->penya == penya + amount && FT_CLIENT(s, 2, FfPurse)->penya == penya + amount);
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *g = ft_ground_owned(s->sw, ft_avatar(s, 0));
    test_check_true(g && g->mob);
    serial = g->serial, amount = g->amount;
    penya = FT_SERVER(s, 0, FfPurse)->penya + FT_SERVER(s, 1, FfPurse)->penya;
    fp_put(s, 1, g->pos);
  }
  lane_sync();
  fp_pickup_aged(s, 1, serial, 1);
  if (is_main_thread()) {
    test_check_true(fp_feed_of(s, 1)->refused == 0 && !ft_ground(s->sw, serial));
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya + FT_SERVER(s, 1, FfPurse)->penya == penya + amount);
    ft_destroy(s);
  }
  lane_sync();
}

typedef struct {
  i32 amount, gain[2], told[2], lucky;
  u32 crt, crt_after;
  b32 rng_kept;
} FpGold;

// the test's own MSVC rand(): state * 214013 + 2531011, bits 16-30 (xUtil.h:28 random(n) is rand() % n)
hz_internal u32 fp_crt(u32 *state, u32 bound) {
  *state = *state * 214013u + 2531011u;
  return ((*state >> 16) & 0x7fffu) % bound;
}

// every lane: client 1, holding INT_MAX - gap Penya unless gap is 0, picks up 7 Penya client 0's kill dropped with
// client 0 dist metres off; the gains, what each was told, and the CRT draw an odd split owes
hz_internal void fp_gold_split(FtSim *s, f32 dist, i32 gap, FpGold *out) {
  local_shared u32 serial, seq[2];
  local_shared i32 penya[2];
  local_shared u64 rng;
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *g = ft_ground_owned(s->sw, ft_avatar(s, 0));
    test_check_true(g && g->mob && !g->item);
    serial = g->serial;
    ft_ground_mut(s, serial)->amount = out->amount = 7;  // setup: an odd amount
    fp_put(s, 1, g->pos);
    fp_put(s, 0, fp_ground_off(g->pos, -1.0f, dist));
    if (gap) ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfPurse)->penya = 2147483647 - gap;
    rng = ecs_component_get(s->sw, ft_avatar(s, 1), FfAvatar)->rng;
    out->crt = out->crt_after = ecs_resource_get(s->sw, FfTownGround)->crt;
    out->lucky = dist < FF_PARTY_LOOT_RANGE ? (i32)fp_crt(&out->crt_after, 2) : -1;
    for (u32 k = 0; k < 2; ++k) penya[k] = FT_SERVER(s, k, FfPurse)->penya, seq[k] = fp_feed_of(s, k)->seq;
  }
  lane_sync();
  ft_ask(s, 1, FF_REQ_PICKUP, serial, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!ft_ground(s->sw, serial) && fp_feed_of(s, 1)->refused == 0);
    out->rng_kept = ecs_component_get(s->sw, ft_avatar(s, 1), FfAvatar)->rng == rng;
    for (u32 k = 0; k < 2; ++k) {
      out->gain[k] = FT_SERVER(s, k, FfPurse)->penya - penya[k];
      out->told[k] = fm_feed_sum(fp_feed_of(s, k), seq[k], FF_FEED_PENYA);
      test_check_true(FT_CLIENT(s, k, FfPurse)->penya == FT_SERVER(s, k, FfPurse)->penya);
    }
  }
  lane_sync();
}

// spec 04 test 28: PickupGold (MoverEquip.cpp:2304-2398) splits a death's Penya evenly among the members strictly
// inside 32 m of the picker, the remainder to random(k) of them: the CRT stream, never the item stream (xUtil.h:14-28).
// AddGold saturates at INT_MAX and the share is still told (Mover.cpp:576-596, 619); at 32 m the picker keeps it all
void test_ff_party_gold(void) {
  local_shared FtSim *s;
  local_shared FpGold g;
  if (is_main_thread()) s = fp_create(2, 4, 9490);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_gold_split(s, 10.0f, 0, &g);
  if (is_main_thread()) {
    test_check_true(g.gain[0] + g.gain[1] == 7 && g.rng_kept && ecs_resource_get(s->sw, FfTownGround)->crt == g.crt_after);
    test_check_true(g.gain[0] == 3 + (g.lucky == 0) && g.gain[1] == 3 + (g.lucky == 1));
    test_check_true(g.told[0] == g.gain[0] && g.told[1] == g.gain[1]);
  }
  lane_sync();
  fp_gold_split(s, FF_PARTY_LOOT_RANGE, 0, &g);
  if (is_main_thread()) {
    test_check_true(g.gain[0] == 0 && g.gain[1] == 7 && g.told[1] == 7 && ecs_resource_get(s->sw, FfTownGround)->crt == g.crt);
  }
  lane_sync();
  fp_gold_split(s, 10.0f, 1, &g);
  if (is_main_thread()) {
    i32 share = 3 + (g.lucky == 1);
    test_check_true(FT_SERVER(s, 1, FfPurse)->penya == 2147483647 && g.gain[1] == 1 && g.told[1] == share);
    test_check_true(g.gain[0] == 7 - share && g.rng_kept);
    ft_destroy(s);
  }
  lane_sync();
}

// every lane: client 2 picks up a sword a death dropped at its feet, owned by client 0; who of clients 0-2 took it
// (-1: nobody), each other member inside 32 m told TID_GAME_REAPITEM and the party remembering the taker
hz_internal i32 fp_loot(FtSim *s) {
  local_shared u32 serial, sword, seq[3];
  local_shared i32 got, had[3];
  if (is_main_thread()) {
    sword = ff_item_id("II_WEA_SWO_LONG");
    serial = ft_drop(s, (FfGround){.item = sword, .amount = 1, .owner = ft_avatar(s, 0), .mob = true, .pos = fp_pos(s, 2)});
    for (u32 k = 0; k < 3; ++k) had[k] = ft_bag_count(FT_SERVER(s, k, FfPurse), sword), seq[k] = fp_feed_of(s, k)->seq;
  }
  lane_sync();
  ft_ask(s, 2, FF_REQ_PICKUP, serial, 0, 0, 0);
  if (is_main_thread()) {
    got = -1;
    for (u32 k = 0; k < 3; ++k) {
      i32 n = ft_bag_count(FT_SERVER(s, k, FfPurse), sword);
      test_check_true(n == had[k] || (n == had[k] + 1 && got < 0));
      if (n == had[k] + 1) got = (i32)k;
    }
    test_check_true(got >= 0 && !ft_ground(s->sw, serial) && fp_row(s, 1)->last_item == fp_slot(s, (u32)got));
    for (u32 k = 0; k < 3; ++k) {
      b32 near = v3_distancesq(fp_pos(s, k), fp_pos(s, 2)) < FF_PARTY_LOOT_RANGE * FF_PARTY_LOOT_RANGE;
      test_check_true(fp_feed(fp_feed_of(s, k), seq[k], FF_FEED_ITEM, sword, 1) == (k == (u32)got));
      test_check_true(fp_feed(fp_feed_of(s, k), seq[k], FF_FEED_REAP_FROM, sword, (i32)fp_slot(s, (u32)got)) ==
                      (k != (u32)got && near));
    }
  }
  lane_sync();
  return got;
}

// every lane: the taker of the next fp_loot is client k
#define FP_LOOT_IS(s, k)                                \
  do {                                                  \
    i32 got_ = fp_loot(s);                              \
    if (is_main_thread()) test_check_true(got_ == (k)); \
    lane_sync();                                        \
  } while (0)

// spec 04 test 29: SubLootDropMobParty (MoverActEvent.cpp:2320-2487) by the item mode over the members inside 32 m of
// the picker C, in party order [A, B, C]: 1 the one after the last taker, from A as the party began; 0 the picker; 2
// the leader if it is inside, else the picker; 3 list[random(3)] by the picker's stream. A taker whose bag is full is
// told TID_GAME_LACKSPACE, the item stays and the party still remembers it (:2414)
void test_ff_party_items(void) {
  local_shared FtSim *s;
  local_shared u64 filled;
  local_shared u32 serial, seq;
  local_shared i32 expect;
  if (is_main_thread()) s = fp_create(3, 1, 9500);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_form(s, 0, 2);
  if (is_main_thread()) {
    test_check_true(fp_row(s, 1)->last_item == fp_slot(s, 0));
    fp_gather(s, 2, 0, 2);
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_ITEM, 1);
  FP_LOOT_IS(s, 1);
  FP_LOOT_IS(s, 2);
  FP_LOOT_IS(s, 0);
  if (is_main_thread()) {
    FfPurse *p = ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfPurse);
    filled = 0;
    for (u32 i = 0; i < FF_TOWN_BAG; ++i)
      if (!p->item[i]) p->item[i] = ff_item_id("II_WEA_SWO_LONG"), p->count[i] = 1, filled |= 1ull << i;
    serial = ft_drop(s, (FfGround){.item = ff_item_id("II_WEA_SWO_LONG"), .amount = 1, .owner = ft_avatar(s, 0), .mob = true,
                                   .pos = fp_pos(s, 2)});
    seq = fp_feed_of(s, 1)->seq;
  }
  lane_sync();
  ft_ask(s, 2, FF_REQ_PICKUP, serial, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_ground(s->sw, serial) && fp_row(s, 1)->last_item == fp_slot(s, 1) && fp_feed_of(s, 2)->refused == 0);
    test_check_true(FP_REFUSED(s, 1, seq, FF_TID_LACKSPACE, FF_REQ_PICKUP) == 1);
    FfPurse *p = ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfPurse);
    for (u32 i = 0; i < FF_TOWN_BAG; ++i)
      if ((filled >> i) & 1) p->item[i] = 0, p->count[i] = 0;
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_ITEM, 0);
  FP_LOOT_IS(s, 2);
  fp_ask(s, 0, FF_REQ_PARTY_ITEM, 2);
  FP_LOOT_IS(s, 0);
  if (is_main_thread()) fp_put(s, 0, fp_ground_off(fp_pos(s, 2), -1.0f, 40.0f));
  lane_sync();
  FP_LOOT_IS(s, 2);
  if (is_main_thread()) fp_gather(s, 2, 0, 2);
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_ITEM, 3);
  for (u32 round = 0; round < 4; ++round) {
    if (is_main_thread()) {
      u64 rng = ecs_component_get(s->sw, ft_avatar(s, 2), FfAvatar)->rng;
      expect = (i32)fp_xrandom(&rng, 3);
    }
    lane_sync();
    FP_LOOT_IS(s, expect);
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// spec 04 test 2 for a third member: an add goes to every member, the newcomer too, each told JOIN1 of the newcomer and
// nobody PARTYCREATE or JOIN2 (DPCoreClient.cpp:848-868; DPClient.cpp:4377-4395, 4418-4424)
void test_ff_party_third_join(void) {
  local_shared FtSim *s;
  local_shared u32 seq[3], sc;
  if (is_main_thread()) s = fp_create(3, 1, 9500);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  if (is_main_thread()) {
    for (u32 k = 0; k < 3; ++k) seq[k] = fp_feed_of(s, k)->seq;
    sc = fp_slot(s, 2);
  }
  lane_sync();
  fp_form(s, 0, 2);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r && r->size == 3 && r->member[2] == sc && fp_rows(s) == 1);
    for (u32 k = 0; k < 3; ++k) {
      test_check_true(FP_TOLD(s, k, seq[k], FF_PARTY_JOIN1, sc) == 1 && FP_SHOWS(s, k, r));
      test_check_true(fp_feed(fp_feed_of(s, k), seq[k], FF_FEED_PARTY, FF_PARTY_JOIN2, INT32_MIN) == 0);
      test_check_true(fp_feed(fp_feed_of(s, k), seq[k], FF_FEED_PARTY, FF_PARTY_CREATE, INT32_MIN) == 0);
    }
    ft_destroy(s);
  }
  lane_sync();
}

// two leaders invite one character: the first invite stays pending and the second is dropped without a word, so the
// accept joins the first leader (the approved first-pending rule; DPSrvr.cpp:9800-9850)
void test_ff_party_two_inviters(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, sc, seq[2];
  if (is_main_thread()) s = fp_create(3, 1, 9510);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    sa = fp_slot(s, 0), sb = fp_slot(s, 1), sc = fp_slot(s, 2);
    seq[0] = fp_feed_of(s, 0)->seq, seq[1] = fp_feed_of(s, 1)->seq;
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sc);
  fp_ask(s, 1, FF_REQ_PARTY_INVITE, sc);
  if (is_main_thread()) {
    test_check_true(fp_view(s, 2)->invite_from == sa && fp_seen(s, 2)->invite_from == sa);
    test_check_true(fp_feed_of(s, 1)->seq == seq[1] && fp_feed_of(s, 1)->refused == 0);
  }
  lane_sync();
  fp_ask(s, 2, FF_REQ_PARTY_ACCEPT, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r && fp_rows(s) == 1 && r->member[0] == sa && r->member[1] == sc && r->size == 2);
    test_check_true(FP_SHOWS(s, 1, NULL) && FP_SHOWS(s, 2, r) && !fp_view(s, 1)->id);
    test_check_true(FP_TOLD(s, 0, seq[0], FF_PARTY_JOIN1, sc) == 1 && sb != sa);
    ft_destroy(s);
  }
  lane_sync();
}

// the lethal hit clears the killer's attack count (OnDied, AttackArbiter.cpp:813), so InviteParty's battle check
// (DPSrvr.cpp:9828-9831) lets a player who has just killed be invited; a hit that does not kill still refuses
void test_ff_party_kill_invite(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, slot;
  if (is_main_thread()) s = fp_create(3, 2, 9520);
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) sa = fp_slot(s, 0), sb = fp_slot(s, 1);
  lane_sync();
  fp_kill(s, 1);
  if (is_main_thread()) test_check_true(ecs_component_get(s->sw, ft_avatar(s, 1), FfAvatar)->atk_cnt == 0);
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sb);
  if (is_main_thread()) test_check_true(fp_view(s, 1)->invite_from == sa && fp_feed_of(s, 0)->refused == 0);
  lane_sync();
  fp_ask(s, 1, FF_REQ_PARTY_DECLINE, 0);
  if (is_main_thread()) slot = fm_face(s, 1);
  lane_sync();
  fm_anger(s, 1, slot);
  if (is_main_thread()) {
    // setup: the struck mob gone, so nothing else touches the character while the refusal is checked
    fm_mob(s, slot)->state = FF_TOWN_MOB_CORPSE, fm_brain(s, slot)->died_tick = fm_tick(s);
    test_check_true(ecs_component_get(s->sw, ft_avatar(s, 1), FfAvatar)->atk_cnt > 0);
  }
  lane_sync();
  fp_refused(s, 3, 0, FF_REQ_PARTY_INVITE, sb, FF_TID_BATTLE_NOTPARTY);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}


// spec 6 orders a tick's party requests before combat and loot: on the tick a leader kicks the member standing on its
// fresh drop the member is refused it as a stranger, and on the tick an invitee accepts, its pickup of the leader's
// drop is a member's (IsLoot, MoverActEvent.cpp:2197-2217)
void test_ff_party_same_tick(void) {
  local_shared FtSim *s;
  local_shared u32 serial, sb, sc;
  local_shared i32 penya, amount;
  if (is_main_thread()) s = fp_create(3, 4, 9530);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *g = ft_ground_owned(s->sw, ft_avatar(s, 0));
    test_check_true(g && g->mob);
    serial = g->serial, sb = fp_slot(s, 1), sc = fp_slot(s, 2), penya = FT_SERVER(s, 1, FfPurse)->penya;
    fp_put(s, 1, g->pos);
  }
  lane_sync();
  {
    u32 ks[2] = {0, 1}, ops[2] = {FF_REQ_PARTY_KICK, FF_REQ_PICKUP}, as[2] = {sb, serial}, bs[2] = {0, 0};
    fp_ask_together(s, 2, ks, ops, as, bs);
  }
  if (is_main_thread()) {
    test_check_true(fp_rows(s) == 0 && FP_SHOWS(s, 1, NULL));
    test_check_true(fp_feed_of(s, 1)->refused == FF_TID_PRIORITY && ft_ground(s->sw, serial) != NULL);
    test_check_true(FT_SERVER(s, 1, FfPurse)->penya == penya);
  }
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sc);
  fp_kill(s, 2);
  if (is_main_thread()) {
    const FfGround *g = ft_ground_owned(s->sw, ft_avatar(s, 2));
    test_check_true(g && g->mob && fp_view(s, 2)->invite_from == fp_slot(s, 0));
    serial = g->serial, amount = g->amount;
    penya = FT_SERVER(s, 0, FfPurse)->penya + FT_SERVER(s, 2, FfPurse)->penya;
    fp_put(s, 0, g->pos);
  }
  lane_sync();
  {
    // C accepts A's invite on the tick A takes C's fresh drop: A takes it as C's party
    u32 ks[2] = {2, 0}, ops[2] = {FF_REQ_PARTY_ACCEPT, FF_REQ_PICKUP}, as[2] = {0, serial}, bs[2] = {0, 0};
    fp_ask_together(s, 2, ks, ops, as, bs);
  }
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 2);
    test_check_true(r && r->size == 2 && r->member[1] == sc && FP_SHOWS(s, 2, r) && FP_SHOWS(s, 0, r));
    test_check_true(fp_feed_of(s, 0)->refused == 0 && !ft_ground(s->sw, serial));
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya + FT_SERVER(s, 2, FfPurse)->penya == penya + amount);
    ft_destroy(s);
  }
  lane_sync();
}

// __IsBeginQuestCondition and __IsEndQuestCondition's party rules (Mover.cpp:9433-9478, 9741-9784) through the
// production quest host on the server's party: 1 needs no party, 2 a party, the begin leader of 0 passes anyone, the end
// leader 1 a member and 2 the leader, and the size compares to the count. The converter carries QUEST_16's begin rule
// (2, 0, 0, 0) and QUEST_GUILD's end rule (2, 0, 6, 2) when the selection holds them
hz_internal b32 fp_quest_party(FtSim *s, u32 k, i32 cond, i32 comp, i32 num, i32 leader, b32 end) {
  EcsEntity e = ft_avatar(s, k);
  FfTownCtx x = {.p = ff_town_parts(s->sw, e), .world = s->sw, .self = e};
  FfQuestHost h = ff_town_host(&x);
  return ff_quest_party_ok(&h, cond, comp, num, leader, end);
}

void test_ff_party_quest_conditions(void) {
  local_shared FtSim *s;
  if (is_main_thread()) s = fp_create(3, 1, 9540);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(fp_quest_party(s, 0, 0, 0, 0, 0, false) && fp_quest_party(s, 0, 1, 0, 0, 0, false));
    test_check_true(!fp_quest_party(s, 0, 2, 0, 0, 0, false) && !fp_quest_party(s, 0, 2, 0, 0, 0, true));
    const FfQuestProp *q = ff_quest_id("QUEST_16") ? ff_quest_prop(ff_quest_id("QUEST_16")) : NULL;
    if (q) test_check_true(q->party == 2 && q->party_num == 0 && q->party_leader == 0);
  }
  lane_sync();
  fp_form(s, 0, 1);
  if (is_main_thread()) {
    // setup: B's published view emptied; the quest host still answers from the server's party row
    *ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfParty) = (FfParty){0};
    test_check_true(fp_quest_party(s, 1, 2, 0, 0, 0, false) && !fp_quest_party(s, 1, 1, 0, 0, 0, false));
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    for (u32 k = 0; k < 2; ++k) {
      b32 lead = k == 0;
      test_check_true(!fp_quest_party(s, k, 1, 0, 0, 0, false) && !fp_quest_party(s, k, 1, 0, 0, 0, true));
      test_check_true(fp_quest_party(s, k, 2, 0, 0, 0, false) && fp_quest_party(s, k, 2, 0, 0, -1, false));
      test_check_true(!fp_quest_party(s, k, 2, 0, 0, 1, false) && !fp_quest_party(s, k, 2, 0, 0, 2, false));
      test_check_true(fp_quest_party(s, k, 2, 0, 0, 2, true) == lead && fp_quest_party(s, k, 2, 0, 0, 1, true) == !lead);
      test_check_true(fp_quest_party(s, k, 2, 0, 2, 0, true) && !fp_quest_party(s, k, 2, 0, 3, 0, true));
      test_check_true(fp_quest_party(s, k, 2, 1, 2, 0, false) && !fp_quest_party(s, k, 2, 1, 3, 0, false));
      test_check_true(fp_quest_party(s, k, 2, -1, 2, 0, false) && !fp_quest_party(s, k, 2, -1, 1, 0, false));
      test_check_true(!fp_quest_party(s, k, 2, 0, 6, 2, true));
    }
    test_check_true(fp_quest_party(s, 2, 1, 0, 0, 0, false) && !fp_quest_party(s, 2, 2, 0, 0, 0, false));
    const FfQuestProp *g = ff_quest_id("QUEST_GUILD") ? ff_quest_prop(ff_quest_id("QUEST_GUILD")) : NULL;
    if (g) test_check_true(g->end_party == 2 && g->end_party_num == 6 && g->end_party_leader == 2 && g->end_party_comp == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// GetPartyMemberFind counts a dead member inside 64 m (IsValidArea has no life test, Mover.cpp:6029-6083), so it
// shares the level sum and the party EXP, yet AddExperience gives the dead nothing (MoverParam.cpp:1075-1079): the
// killer takes test 16's 1, not the solo 2
void test_ff_party_dead_sharer(void) {
  local_shared FtSim *s;
  if (is_main_thread()) s = fp_create(2, 4, 9550);
  lane_sync();
  ft_run(s, 60);
  fp_form(s, 0, 1);
  if (is_main_thread()) {
    fp_gather(s, 0, 1, 2);
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfCharacter)->hp = 0;  // setup: member 1 lies dead in range
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    test_check_true(fp_xp(s, 0) == 1 && fp_xp(s, 1) == 0 && fp_row(s, 1)->exp == 10);
    test_check_true(fm_feed_count(fp_feed_of(s, 1), 0, FF_FEED_EXP) == 0);
    ft_destroy(s);
  }
  lane_sync();
}

// the client's confirm follows the invite the server's view holds: B declines A, A invites again and the same leader's
// second invite shows and is accepted (DPClient.cpp:4483-4518, 4531-4541). A key on the frame the confirm arrives in is
// not an answer; one on a frame that began with it showing is
void test_ff_party_confirm_reinvite(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, fa;
  local_shared FfPartyConfirm c;
  if (is_main_thread()) s = fp_create(2, 1, 9560);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) sa = fp_slot(s, 0), sb = fp_slot(s, 1), c = (FfPartyConfirm){0};
  lane_sync();
  for (u32 round = 0; round < 2; ++round) {
    if (is_main_thread()) fa = fp_feed_of(s, 0)->seq;
    lane_sync();
    fp_ask(s, 0, FF_REQ_PARTY_INVITE, sb);
    if (is_main_thread()) {
      const FfParty *v = &s->c[1].view.said.party;
      test_check_true(ff_party_confirming(&c, v) && v->invite_from == sa);
      test_check_true(ff_party_confirm_key(&c, v, false, true, false) == 0 && ff_party_confirm_key(&c, v, false, false, true) == 0);
      test_check_true(ff_party_confirm_key(&c, v, true, true, false) == 1 && ff_party_confirm_key(&c, v, true, false, true) == 2);
      ff_party_confirm_answer(&c, v, &s->c[1].asks, round == 1);
      test_check_true(!ff_party_confirming(&c, v) && ff_party_confirm_key(&c, v, true, true, false) == 0);
    }
    lane_sync();
    ft_run(s, 30);
    if (is_main_thread()) {
      test_check_true(!ff_party_confirming(&c, &s->c[1].view.said.party));
      if (round == 0) test_check_true(FP_TOLD(s, 0, fa, FF_PARTY_DECLINED, sb) == 1 && fp_rows(s) == 0);
      else test_check_true(fp_rows(s) == 1 && FP_SHOWS(s, 1, fp_row(s, 1)) && fp_row(s, 1)->member[1] == sb);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// an invite whose notice has left the owner's 16-entry feed, met by a confirm that never saw it (a session's first
// snapshot), still shows from the view and is answered; until then the leader's other invites stay waiting behind it
void test_ff_party_confirm_recovers(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, sc;
  local_shared FfPartyConfirm c;
  if (is_main_thread()) s = fp_create(3, 1, 9590);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) sa = fp_slot(s, 0), sb = fp_slot(s, 1), sc = fp_slot(s, 2), c = (FfPartyConfirm){0};
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sb);
  for (u32 i = 0; i < FF_TOWN_FEED + 2; ++i) fp_ask(s, 1, FF_REQ_PARTY_INVITE, 0);  // each refused: TID_INVALID
  fp_ask(s, 2, FF_REQ_PARTY_INVITE, sb);
  if (is_main_thread()) {
    const FfParty *v = &s->c[1].view.said.party;
    test_check_true(fp_feed(&s->c[1].view.said.feed, 0, FF_FEED_PARTY, FF_PARTY_INVITED, INT32_MIN) == 0);
    test_check_true(v->invite_from == sa && ff_party_confirming(&c, v));
    ff_party_confirm_answer(&c, v, &s->c[1].asks, true);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r && r->member[0] == sa && r->member[1] == sb && FP_SHOWS(s, 1, r));
    test_check_true(!ff_party_confirming(&c, &s->c[1].view.said.party));
    ft_destroy(s);
  }
  lane_sync();
}

// a held attack's chained ATK2 (ActionMoverState.cpp:802-849) is an attack too: the release that starts it sets attack
// mode on its own tick, so an invite taken the next tick is refused (spec 04 §7 case 8)
void test_ff_party_chain_battle(void) {
  local_shared FtSim *s;
  local_shared u32 slot, serial, sb, swings;
  local_shared NetTick release;
  local_shared b32 started;
  if (is_main_thread()) s = fp_create(2, 1, 9600);
  lane_sync();
  ft_run(s, 720);  // past tick 600, so a battle tick of 0 would read as attack mode long over
  if (is_main_thread()) {
    slot = fm_face(s, 1), sb = fp_slot(s, 1);
    // setup: ATK2 chains from level 2 (ff_town_chain), and the mob outlives the test without striking back
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfCharacter)->level = 2;
    FfMob *m = fm_mob(s, slot);
    m->hp = 1000000, serial = m->serial;
    test_check_true(ff_town_gear_hand(FT_SERVER(s, 1, FfGear)));
    s->c[1].keys = FF_KEY_CHAIN;
    swings = FT_SERVER(s, 1, FfStride)->swings, started = false;
    ff_town_ask(&s->c[1].asks, FF_REQ_ATTACK, slot, serial, 0, 0);
  }
  lane_sync();
  // B's ATK1 starting on the server, a second at most
  for (u32 n = 0; n < 90 && !started; ++n) {
    ft_run(s, 1);
    if (is_main_thread()) started = FT_SERVER(s, 1, FfStride)->swings != swings;
    lane_sync();
  }
  if (is_main_thread()) {
    // the tick ATK1 lets go: its clip run forward from this tick's state, two seconds at most
    const FfStride *t = FT_SERVER(s, 1, FfStride);
    test_check_true(started && (t->flags & FF_STRIDE_SWING) && t->combo == 0);
    FfSwing shadow = ff_town_swing_of(t);
    u32 contacts = t->contacts;
    b32 released = false;
    release = ft_tick(s);
    for (u32 n = 0; n < 120 && !released; ++n) {
      ++release;
      released = ff_swing_step(&shadow, ft_count, &contacts) == FF_SWING_RELEASED;
    }
    test_check_true(released);
  }
  lane_sync();
  {
    u32 ks[1] = {0}, ops[1] = {FF_REQ_PARTY_INVITE}, as[1] = {sb}, bs[1] = {0};
    fp_ask_on(s, 1, ks, ops, as, bs, release + 1u);
  }
  if (is_main_thread()) {
    const FfStride *t = FT_SERVER(s, 1, FfStride);
    test_check_true(t->combo >= 1 && t->swings >= swings + 2);
    test_check_true(fp_feed_of(s, 0)->refused == FF_TID_BATTLE_NOTPARTY && !fp_view(s, 1)->invite_from);
    s->c[1].keys = 0;
    ft_destroy(s);
  }
  lane_sync();
}

// main lane: party feed entries of event (b unless INT32_MIN) since from on client k's own replicated feed
hz_internal u32 fp_heard(FtSim *s, u32 k, u32 from, u32 event, i32 b) { return fp_feed(FT_CLIENT(s, k, FfFeed), from, FF_FEED_PARTY, event, b); }

// main lane: the first drop since serial from that avatar k's kill owns
hz_internal const FfGround *fp_fresh(FtSim *s, u32 k, u32 from) {
  const FfTownGround *ground = ecs_resource_get(s->sw, FfTownGround);
  for (u32 serial = from + 1; serial <= ground->next_serial; ++serial) {
    const FfGround *g = ft_ground(s->sw, serial);
    if (g && g->mob && g->owner == ft_avatar(s, k)) return g;
  }
  return NULL;
}

// main lane, setup: a point at height y two places 32 m apart along x share, near the town's revival point
hz_internal b32 fp_flat_pair(v3 *near, v3 *far) {
  for (i32 dz = 0; dz < 64; ++dz)
    for (i32 dx = -64; dx < 64; ++dx) {
      v3 a = {6972.0f + (f32)dx, 0, -3337.0f - (f32)dz}, b = {a.x + 32.0f, 0, a.z};
      if (!flyff_world_height(a.x, a.z, &a.y) || !flyff_world_height(b.x, b.z, &b.y) || a.y != b.y) continue;
      *near = a, *far = b;
      return true;
    }
  return false;
}

// one session of two networked clients, every step a client's request and every result checked on both clients'
// replicated state: A invites, B sees the invite and accepts; a kill with B at hand pays each the party share and
// the party its EXP; B's pick of A's Penya splits at 10 m and, with A exactly 32 m off, not at all
// (MoverEquip.cpp:2327-2365, a literal 32.0f under Mover.cpp:6039-6044's strict <); B takes A's fresh drop inside
// its seven seconds; B leaves, the party of one is gone for both, and A's next fresh drop is B's to wait for again
void test_ff_party_session(void) {
  local_shared FtSim *s;
  local_shared u32 sa, sb, f[2], serial, item, from;
  local_shared i32 penya[2], amount, had;
  local_shared FpGold g;
  if (is_main_thread()) s = fp_create(2, 8, 9530);
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) sa = fp_slot(s, 0), sb = fp_slot(s, 1), f[0] = FT_CLIENT(s, 0, FfFeed)->seq, f[1] = FT_CLIENT(s, 1, FfFeed)->seq;
  lane_sync();
  fp_ask(s, 0, FF_REQ_PARTY_INVITE, sb);
  if (is_main_thread()) test_check_true(fp_seen(s, 1)->invite_from == sa && fp_heard(s, 1, f[1], FF_PARTY_INVITED, (i32)sa) == 1);
  lane_sync();
  fp_ask(s, 1, FF_REQ_PARTY_ACCEPT, 0);
  if (is_main_thread()) {
    const FfPartyRow *r = fp_row(s, 1);
    test_check_true(r && r->size == 2 && r->member[0] == sa && r->member[1] == sb && FP_SHOWS(s, 0, r) && FP_SHOWS(s, 1, r));
    test_check_true(fp_heard(s, 0, f[0], FF_PARTY_JOIN1, (i32)sb) == 1 && fp_heard(s, 1, f[1], FF_PARTY_JOIN2, (i32)sa) == 1);
  }
  lane_sync();
  fp_share(s, 2, 1, 1, 0, 1, 1, 0, 10);
  fp_gold_split(s, 10.0f, 0, &g);
  if (is_main_thread()) {
    test_check_true(g.gain[0] == 3 + (g.lucky == 0) && g.gain[1] == 3 + (g.lucky == 1) && g.told[0] == g.gain[0]);
    test_check_true(g.told[1] == g.gain[1] && g.rng_kept);
    from = ecs_resource_get(s->sw, FfTownGround)->next_serial;
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *d = fp_fresh(s, 0, from);
    test_check_true(d && !d->item);
    serial = d->serial;
    ft_ground_mut(s, serial)->amount = 7;  // setup: the odd pile of the 10 m split
    v3 near, far;
    test_check_true(fp_flat_pair(&near, &far));
    ft_ground_mut(s, serial)->pos = far;
    fp_put(s, 1, far), fp_put(s, 0, near);
    test_check_true(v3_distancesq(fp_pos(s, 0), fp_pos(s, 1)) == 1024.0f);
    for (u32 k = 0; k < 2; ++k) penya[k] = FT_SERVER(s, k, FfPurse)->penya, f[k] = FT_SERVER(s, k, FfFeed)->seq;
  }
  lane_sync();
  ft_ask(s, 1, FF_REQ_PICKUP, serial, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!ft_ground(s->sw, serial) && fp_feed_of(s, 1)->refused == 0);
    test_check_true(v3_distancesq(fp_pos(s, 0), fp_pos(s, 1)) == 1024.0f);
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == penya[0] && FT_SERVER(s, 1, FfPurse)->penya == penya[1] + 7);
    test_check_true(FT_CLIENT(s, 0, FfPurse)->penya == penya[0] && FT_CLIENT(s, 1, FfPurse)->penya == penya[1] + 7);
    test_check_true(fm_feed_sum(fp_feed_of(s, 1), f[1], FF_FEED_PENYA) == 7 &&
                    fm_feed_count(fp_feed_of(s, 0), f[0], FF_FEED_PENYA) == 0);
    fp_put(s, 0, fp_ground_off(fp_pos(s, 1), -1.0f, 2.0f));
    from = ecs_resource_get(s->sw, FfTownGround)->next_serial;
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *d = fp_fresh(s, 0, from);
    test_check_true(d && ft_ground(s->c[1].w, d->serial));
    serial = d->serial, item = d->item, amount = d->amount;
    penya[0] = FT_SERVER(s, 0, FfPurse)->penya, penya[1] = FT_SERVER(s, 1, FfPurse)->penya;
    had = item ? ft_bag_count(FT_SERVER(s, 1, FfPurse), item) : 0;
    fp_put(s, 1, d->pos);
  }
  lane_sync();
  fp_pickup_aged(s, 1, serial, 1);
  if (is_main_thread()) {
    test_check_true(fp_feed_of(s, 1)->refused == 0 && !ft_ground(s->sw, serial) && !ft_ground(s->c[1].w, serial));
    if (item) test_check_true(ft_bag_count(FT_CLIENT(s, 1, FfPurse), item) == had + amount);
    else
      test_check_true(FT_CLIENT(s, 0, FfPurse)->penya + FT_CLIENT(s, 1, FfPurse)->penya ==
                      penya[0] + penya[1] + amount);
    f[0] = FT_CLIENT(s, 0, FfFeed)->seq, f[1] = FT_CLIENT(s, 1, FfFeed)->seq;
  }
  lane_sync();
  fp_ask(s, 1, FF_REQ_PARTY_LEAVE, 0);
  if (is_main_thread()) {
    test_check_true(fp_rows(s) == 0 && FP_SHOWS(s, 0, NULL) && FP_SHOWS(s, 1, NULL));
    test_check_true(fp_heard(s, 0, f[0], FF_PARTY_DESTROY, 0) == 1 && fp_heard(s, 1, f[1], FF_PARTY_EXIT, 0) == 1);
    from = ecs_resource_get(s->sw, FfTownGround)->next_serial;
  }
  lane_sync();
  fp_kill(s, 0);
  if (is_main_thread()) {
    const FfGround *d = fp_fresh(s, 0, from);
    test_check_true(d != NULL);
    serial = d->serial, penya[1] = FT_SERVER(s, 1, FfPurse)->penya;
    fp_put(s, 1, d->pos);
  }
  lane_sync();
  fp_pickup_aged(s, 1, serial, 1);
  if (is_main_thread()) {
    test_check_true(fp_feed_of(s, 1)->refused == FF_TID_PRIORITY && FT_CLIENT(s, 1, FfFeed)->refused == FF_TID_PRIORITY);
    test_check_true(ft_ground(s->sw, serial) && ft_ground(s->c[1].w, serial) &&
                    FT_CLIENT(s, 1, FfPurse)->penya == penya[1]);
    ft_destroy(s);
  }
  lane_sync();
}

// spec 6 runs party requests before swings: an invite and the invitee's first swing on one tick find the invitee idle,
// so the invite is delivered and the swing still starts
void test_ff_party_invite_swing(void) {
  local_shared FtSim *s;
  local_shared u32 slot, serial, sa, sb;
  if (is_main_thread()) s = fp_create(2, 1, 9570);
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) {
    slot = fm_face(s, 1), serial = fm_mob(s, slot)->serial, sa = fp_slot(s, 0), sb = fp_slot(s, 1);
    test_check_true(ecs_component_get(s->sw, ft_avatar(s, 1), FfAvatar)->atk_cnt == 0);
  }
  lane_sync();
  {
    u32 ks[2] = {0, 1}, ops[2] = {FF_REQ_PARTY_INVITE, FF_REQ_ATTACK}, as[2] = {sb, slot}, bs[2] = {0, serial};
    fp_ask_together(s, 2, ks, ops, as, bs);
  }
  if (is_main_thread()) {
    test_check_true(fp_view(s, 1)->invite_from == sa && fp_feed_of(s, 0)->refused == 0);
    test_check_true(fp_feed_of(s, 1)->refused == 0 && ecs_component_get(s->sw, ft_avatar(s, 1), FfAvatar)->atk_cnt > 0);
    ft_destroy(s);
  }
  lane_sync();
}

// ---------- ASA-28: the Town Blinkwing, First Refresher and VitalDrink 100, Tutorial 04-06 ----------

#define FT_WING_TICKS 600u // the Town Blinkwing's dwSkillReadyType, 10,000 ms, at 60 ticks a second

// the ticks of one USE: the server tick when client 0 queued it, the tick its answer was seen, the cast's end (0: none)
typedef struct FtCastTimes {
  u32 input, accept, end;
} FtCastTimes;

// every lane: client 0 asks to use the bag slot, then the server runs a tick at a time until it answers
hz_internal FtCastTimes ft_cast(FtSim *s, i32 slot) {
  local_shared FtCastTimes t;
  local_shared u32 request;
  // the walk's last click is done with, and the avatar stands still before the wing is used
  if (is_main_thread()) s->c[0].going = false;
  lane_sync();
  for (u32 i = 0; i < 300; ++i) {
    local_shared b32 still;
    if (is_main_thread()) {
      FfMotion m = ff_town_motion(FT_SERVER(s, 0, FfBody), FT_SERVER(s, 0, FfStride));
      still = m.move == FF_MOVE_STAND && m.jump == FF_JUMP_NONE && !m.has_dest;
    }
    lane_sync();
    if (still) break;
    ft_run(s, 1);
  }
  if (is_main_thread()) {
    t = (FtCastTimes){.input = (u32)fm_tick(s)};
    request = ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)slot, 0, 0, 0);
  }
  lane_sync();
  for (u32 i = 0; i < 120; ++i) {
    fm_steps(s, 1);
    local_shared b32 taken;
    if (is_main_thread()) {
      const FfCast *c = FT_SERVER(s, 0, FfCast);
      taken = FT_SERVER(s, 0, FfFeed)->ack == request;
      if (taken) t.accept = (u32)fm_tick(s), t.end = c->slot ? c->end : 0;
    }
    lane_sync();
    if (taken) break;
  }
  return t;
}

// main lane: where client 0's newest snapshot puts its avatar
hz_internal v3 ft_said_pos(FtSim *s) {
  FfBody b = {0};
  NetTick at;
  const NetGhost *g = FT_CLIENT(s, 0, NetGhost);
  return g && netcode_client_snapshot_component(s->c[0].cl, g->id, &FfBody_net_desc, &b, &at) ? b.pos : (v3){0};
}

// main lane: no cast on the server, nor in client 0's newest snapshot
hz_internal b32 ft_no_cast(FtSim *s) { return !FT_SERVER(s, 0, FfCast)->slot && !s->c[0].view.said.cast.slot; }

// main lane, setup: a stack of count in the first free bag slot; returns the slot
hz_internal i32 ft_stack(FtSim *s, u32 item, i32 count) {
  FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
  for (u32 i = 0; i < FF_TOWN_BAG; ++i)
    if (!u->item[i]) {
      u->item[i] = item, u->count[i] = count, u->hitpoint[i] = 0;
      return (i32)i;
    }
  return -1;
}

// main lane: the feed entries of a kind and FF_TID_* since seq
hz_internal u32 ft_said(const FfFeed *f, u32 since, u32 kind, u32 a) {
  u32 n = 0;
  for (u32 i = since; i != f->seq; ++i) n += f->kind[i % FF_TOWN_FEED] == kind && f->a[i % FF_TOWN_FEED] == a;
  return n;
}

// oracle §19 (travel.blinkwing.flaris): from the default spawn and from the oracle's own origin by the Small Aibatts
// (6915, 97, 2965 with Z negated), one starter Town Blinkwing. IsItemRedyTime starts its 10,000 ms cast as the server
// takes the USE; CUser::Process completes it at the first process past m_nReadyTime, where DoUseItem spends one and
// REPLACEs the user to the Lodestar (6968.385, 100, 3328.863), debit and move on one tick (Mover.cpp:8577-8622;
// User.cpp:382-411; MoverSkill.cpp:1732-1830). Input, acceptance, debit and move are timed apart: the server's span
// is exactly 600 ticks from acceptance to m_nReadyTime and at most one process more to the debit. Against the oracle's
// samples from the press (5 wings at 10.156 s, 4 at 10.422 s) the harness can only show the client still holding 5 at
// 10.000 s and 4 by 10.422 s: its transport adds no retail round trip, so the 10.156 s sample is not reproduced and no
// delay is added for it. A second use says TID_PK_BLINK_LIMIT. A wing to another world, a firework and a board, timed items too,
// are refused whole: no cast, nothing spent or put on, nobody moves
void test_ff_town_blinkwing(void) {
  local_shared FtSim *s;
  local_shared u32 wing, server_debit, server_moved, client_debit, client_moved;
  local_shared i32 slot;
  local_shared v3 lodestar, origin;
  FtCastTimes t = {0};
  local_shared b32 mirrored;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9601u, 0x9601ull);
    wing = ff_item_id("II_SYS_BLI_TWO_TOWNBLINKWING");
    const FfItemProp *p = ff_item_prop(wing);
    test_check_true(p && p->ready_ms == 10000 && p->kind2 == FF_IK2_BLINKWING && p->kind3 == FF_IK3_TOWNBLINKWING);
    test_check_true(p->ready_ms * 60 / 1000 == FT_WING_TICKS && !ff_item_prop(ff_item_id("II_GEN_REF_REF_FIRST"))->ready_ms);
  }
  lane_sync();
  ft_run(s, 60);
  for (u32 round = 0; round < 2; ++round) {
    if (is_main_thread() && round == 1) {
      f32 y = 97.0f;
      v3 at = {6915.0f, 97.0f, -2965.0f};
      test_check_true(ft_stand(at, &y));
      at.y = y;
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBody)->pos = at;
      ff_town_stand(ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfStride));
    }
    lane_sync();
    ft_run(s, 30);
    if (is_main_thread()) {
      const FfPurse *u = FT_SERVER(s, 0, FfPurse);
      origin = FT_SERVER(s, 0, FfBody)->pos;
      if (round == 1) test_check_true(m_absf(origin.x - 6915.0f) < 0.5f && m_absf(origin.z + 2965.0f) < 0.5f);
      lodestar = ff_town_revival_at(origin);
      test_check_true(m_absf(lodestar.x - 6968.385f) < 0.01f && m_absf(lodestar.y - 100.0f) < 0.01f &&
                      m_absf(lodestar.z + 3328.863f) < 0.01f);
      slot = ft_bag_slot(u, wing);
      test_check_true(slot >= 0 && ft_bag_count(u, wing) == 5 - (i32)round && ft_no_cast(s));
      server_debit = server_moved = client_debit = client_moved = 0, mirrored = false;
    }
    lane_sync();
    t = ft_cast(s, slot);
    if (is_main_thread()) {
      const FfCast *c = FT_SERVER(s, 0, FfCast);
      test_check_true(t.end && c->slot == (u32)slot + 1 && c->item == wing);
      test_check_true(t.end - t.accept + 1 >= FT_WING_TICKS && t.end - t.accept <= FT_WING_TICKS + 1);
      test_check_true(t.accept - t.input < 30);
    }
    lane_sync();
    for (u32 i = 0; i < 720; ++i) {
      fm_steps(s, 1);
      local_shared b32 done;
      if (is_main_thread()) {
        u32 now = (u32)fm_tick(s);
        const FfTownSeen *v = &s->c[0].view;
        mirrored |= v->said.cast.slot == (u32)slot + 1 && v->said.cast.item == wing && v->said.cast.end == t.end;
        if (!server_debit && ft_bag_count(FT_SERVER(s, 0, FfPurse), wing) == 4 - (i32)round) server_debit = now;
        if (!server_moved && v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, lodestar) < 1e-4f) server_moved = now;
        if (!client_debit && ft_bag_count(&v->said.purse, wing) == 4 - (i32)round) client_debit = now;
        if (!client_moved && v3_distancesq(ft_said_pos(s), lodestar) < 1e-4f) client_moved = now;
        if (now - t.input <= FT_WING_TICKS) test_check_true(!server_debit && !server_moved && !client_debit && !client_moved);
        if (!server_debit) test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, origin) < 1e-4f);
        done = client_debit && client_moved;
      }
      lane_sync();
      if (done) break;
    }
    if (is_main_thread()) {
      log_info("blinkwing round %: input %, accepted +%, ready +%, debit and move +%, client debit +% move + % ticks",
               fmt_u32(round), fmt_u32(t.input), fmt_u32(t.accept - t.input), fmt_u32(t.end - t.input),
               fmt_u32(server_debit - t.input), fmt_u32(client_debit - t.input), fmt_u32(client_moved - t.input));
      test_check_true(mirrored && server_debit && server_debit == server_moved);
      test_check_true((i32)(server_debit - t.end) >= 0 && server_debit - t.end <= FF_TOWN_PROCESS);
      // 10.422 s, the oracle's first relocated sample, is 625 ticks
      test_check_true(client_debit >= server_debit && client_debit - t.input <= 625u && client_moved - t.input <= 625u);
      test_check_true(ft_no_cast(s) && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == 0);
    }
    lane_sync();
  }
  // a second use while it runs: TID_PK_BLINK_LIMIT, the first cast runs on; then a cancel request ends it
  t = ft_cast(s, slot);
  if (is_main_thread()) server_debit = FT_SERVER(s, 0, FfFeed)->seq;
  lane_sync();
  ft_ask(s, 0, FF_REQ_USE, (u32)slot, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BLINK_LIMIT && FT_SERVER(s, 0, FfFeed)->seq == server_debit + 1);
    test_check_true(t.end && FT_SERVER(s, 0, FfCast)->end == t.end && s->c[0].view.said.cast.end == t.end);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_CAST_CANCEL, 0, 0, 0, 0);
  if (is_main_thread()) test_check_true(ft_no_cast(s) && ft_bag_count(FT_SERVER(s, 0, FfPurse), wing) == 3);
  lane_sync();
  static const char *const timed[3] = {"II_SYS_BLI_BLI_VOLCANE", "II_GEN_MAG_TRI_NEWYEARBOMB", "II_RID_RID_BOR_HOVER"};
  for (u32 n = 0; n < 3; ++n) {
    local_shared i32 at;
    local_shared u32 item, since;
    local_shared FfGear worn;
    if (is_main_thread()) {
      item = ff_item_id((CString)timed[n]);
      test_check_true(ff_item_prop(item) && ff_item_prop(item)->ready_ms);
      at = ft_stack(s, item, 1);
      origin = FT_SERVER(s, 0, FfBody)->pos, since = FT_SERVER(s, 0, FfFeed)->seq;
    }
    lane_sync();
    if (is_main_thread()) worn = *FT_SERVER(s, 0, FfGear);
    lane_sync();
    ft_ask(s, 0, FF_REQ_USE, (u32)at, 0, 0, 0);
    ft_run(s, FT_WING_TICKS + 60);
    if (is_main_thread()) {
      // each is refused whole: the stack stays where it was and nothing is put on
      const FfPurse *u = FT_SERVER(s, 0, FfPurse);
      const FfGear *gear = FT_SERVER(s, 0, FfGear);
      b32 same = true;
      for (u32 k = 0; k < FF_TOWN_PARTS; ++k) same = same && gear->item[k] == worn.item[k] && gear->count[k] == worn.count[k];
      test_check_true(same && u->item[at] == item && u->count[at] == 1 && ft_no_cast(s) && ft_bag_count(u, wing) == 3);
      test_check_true(ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED, FF_TID_CANNOT_EQUIP) == 1);
      test_check_true(!ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_EQUIP, item));
      test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, origin) < 1e-4f);
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->item[at] = 0;
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// every lane: a cast begun with nothing in the way, then the test's interruption; afterwards no cast on either side
// and the five wings whole
hz_internal void ft_cast_ends(FtSim *s, i32 slot, u32 wing) {
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_no_cast(s) && ft_bag_count(FT_SERVER(s, 0, FfPurse), wing) == 5);
    test_check_true(ft_bag_count(&s->c[0].view.said.purse, wing) == 5 && FT_SERVER(s, 0, FfPurse)->count[slot] == 5);
  }
  lane_sync();
}

// a cast ends with nothing spent on each interruption v15 has, every one through the player's inputs or the server's
// own combat: a step away and a jump (fCastCancel, WndWorldControlPlayer.cpp:330-341, 421-560); an attack request
// (IsAttackAble, Mover.cpp:6480-6489); a skill shortcut with no target and an attack command on a distant target,
// which the client spends on the cancel alone, sending no attack and walking nowhere, the frames after the clearing
// snapshot included (CMD_SetUseSkill, MoverMsg.cpp:182-208); the Action Slot's C with no target and with a distant one,
// dispatched against the frame's snapshot, the same (UseSkillQueue, WndTaskBar.cpp:2211-2252); the avatar's own swing reaching its target, begun before the wing and with no strike back,
// and the same inside an Action Slot chain (the damage message names it as attacker, DPClient.cpp:1811-1818); a mob's
// swing that misses, and one that kills (DoDie, Mover.cpp:5184-5190)
void test_ff_town_blinkwing_cancel(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, wing, said, swings, contacts;
  local_shared i32 slot;
  local_shared v3 at;
  FtCastTimes t = {0};
  local_shared FfPlay p;
  local_shared FfInteraction i;
  local_shared FfTownSeen view;
  local_shared FfPlayMob far;
  local_shared FfDraw drawn;
  local_shared FfPlayHud hud;
  local_shared InputSystem keys;
  ft_skill_open(&s, &mob, &serial, 9611u);
  if (is_main_thread()) {
    wing = ff_item_id("II_SYS_BLI_TWO_TOWNBLINKWING");
    slot = ft_bag_slot(FT_SERVER(s, 0, FfPurse), wing);
    at = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(slot >= 0);
  }
  lane_sync();
  // a step away, then back
  t = ft_cast(s, slot);
  ft_walk(s, 0, v3_add(at, (v3){0.0f, 0.0f, 4.0f}));
  if (is_main_thread()) test_check_true(t.end && v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) > 4.0f);
  lane_sync();
  ft_cast_ends(s, slot, wing);
  ft_walk(s, 0, at);
  // a jump
  t = ft_cast(s, slot);
  if (is_main_thread()) s->c[0].keys = FF_KEY_JUMP;
  lane_sync();
  ft_run(s, 6);
  if (is_main_thread()) s->c[0].keys = 0;
  lane_sync();
  ft_run(s, 120);
  if (is_main_thread()) test_check_true(t.end);
  lane_sync();
  ft_cast_ends(s, slot, wing);
  ft_walk(s, 0, at);
  // an attack request: no swing starts
  t = ft_cast(s, slot);
  if (is_main_thread()) swings = FT_SERVER(s, 0, FfStride)->swings;
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, mob, serial, 0, 0);
  if (is_main_thread()) test_check_true(t.end && FT_SERVER(s, 0, FfStride)->swings == swings);
  lane_sync();
  ft_cast_ends(s, slot, wing);
  // the client's commands while the snapshot says a cast runs: a known skill with no target, then the basic attack on
  // a monster far out of reach; each sends only the cancel
  t = ft_cast(s, slot);
  ft_run(s, 15);
  if (is_main_thread()) {
    test_check_true(t.end);
    view = (FfTownSeen){0}, i = (FfInteraction){0};
    test_check_true(ff_town_read_avatar(s->c[0].cl, FT_CLIENT(s, 0, NetGhost)->id, &view) && view.said.cast.slot);
    p = (FfPlay){.remote = true, .casting = view.said.cast.slot != 0, .level = 15, .clean_hit = true, .hp = 57,
                 .target = -1, .cmd = -1, .cmd_target = -1, .next_action = -1, .request_slot = -1};
    test_check_true(ff_play_use(&p, 1) && p.cast_cancel && p.cmd == -1 && p.request_slot < 0);
    ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
    test_check_true(!p.cast_cancel && !view.attack_request && s->c[0].asks.count == 1);
    swings = FT_SERVER(s, 0, FfStride)->swings;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfStride)->swings == swings && !s->c[0].asks.count);
  lane_sync();
  ft_cast_ends(s, slot, wing);
  t = ft_cast(s, slot);
  ft_run(s, 15);
  if (is_main_thread()) {
    test_check_true(t.end && ff_town_read_avatar(s->c[0].cl, FT_CLIENT(s, 0, NetGhost)->id, &view) && view.said.cast.slot);
    far = (FfPlayMob){.spec = &ff_mob_specs[0], .hp = 120, .serial = serial, .pos = v3_add(at, (v3){30.0f, 0.0f, 0.0f}),
                      .state = FF_MOB_IDLE, .model = {.draws = &drawn, .count = 1}};
    drawn = (FfDraw){0};
    p.casting = true, p.target = 0, p.mobs = &far, p.count = 1;
    // the second click on the selected monster arms auto-attack; its first step spends it on the cancel
    ff_interact_click(&i, &p, (FfPick){.mob = 0});
    test_check_true(i.mode == FF_INTERACT_AUTO);
    FfMotion m = ff_motion_start(at, 0);
    ff_play_step(&p, &i, &m, (FfMotionInput){0}, false, ff_player_spec.speed, &ff_motion_world, s->c[0].w, NULL);
    test_check_true(p.cast_cancel && p.cmd == -1 && p.cmd_target == -1 && i.mode == FF_INTERACT_IDLE);
    ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
    test_check_true(!view.attack_request && s->c[0].asks.count == 1);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1e-2f);
    // the clearing snapshot, then frames with the button up and no input: nothing walks or asks
    test_check_true(ff_town_read_avatar(s->c[0].cl, FT_CLIENT(s, 0, NetGhost)->id, &view) && !view.said.cast.slot);
    p.casting = false;
    FfMotion m = ff_motion_start(at, 0);
    for (u32 frame = 0; frame < 30; ++frame) {
      ff_play_step(&p, &i, &m, (FfMotionInput){0}, false, ff_player_spec.speed, &ff_motion_world, s->c[0].w, NULL);
      ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
    }
    test_check_true(i.mode == FF_INTERACT_IDLE && p.cmd == -1 && p.cmd_target == -1 && !m.has_dest);
    test_check_true(p.request_slot < 0 && !view.attack_request && !s->c[0].asks.count);
  }
  lane_sync();
  ft_cast_ends(s, slot, wing);
  // the Action Slot's C, with no target and then with the distant monster selected: the frame's bar reads the cast
  // from the snapshot, sends the cancel alone and gives up the bar
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->slot[0] = ff_town_job_of_slot(1);
  lane_sync();
  for (u32 n = 0; n < 2; ++n) {
    t = ft_cast(s, slot);
    ft_run(s, 15);
    if (is_main_thread()) {
      test_check_true(t.end && ff_town_read_avatar(s->c[0].cl, FT_CLIENT(s, 0, NetGhost)->id, &view));
      test_check_true(view.said.cast.slot && view.said.skill_bar.slot[0]);
      hud = (FfPlayHud){0}, keys = (InputSystem){0}, i = (FfInteraction){0};
      p = (FfPlay){.remote = true, .level = 15, .clean_hit = true, .hp = 57, .target = n ? 0 : -1, .mobs = &far,
                   .count = n, .cmd = -1, .cmd_target = -1, .next_action = -1, .request_slot = -1};
      ff_town_client_bar(&view, &s->c[0].asks, &hud, &p);
      keys.buttons[KEY_C].released_this_frame = true;
      ff_play_hud_input(&hud, &p, &keys, 1280, 720);
      test_check_true(hud.launch && hud.count == 1);
      // the next frame begins as the client's does, with no cast until the snapshot is read
      p.casting = false;
      ff_town_client_bar(&view, &s->c[0].asks, &hud, &p);
      test_check_true(p.cast_cancel && !hud.launch && !hud.intent && !p.queue_slot && p.cmd == -1 && p.cmd_target == -1);
      ff_town_client_combat(&view, &s->c[0].asks, &p, &i);
      test_check_true(!view.attack_request && s->c[0].asks.count == 1);
      swings = FT_SERVER(s, 0, FfStride)->swings;
    }
    lane_sync();
    ft_run(s, 30);
    if (is_main_thread()) {
      test_check_true(FT_SERVER(s, 0, FfStride)->swings == swings && !s->c[0].asks.count);
      test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1e-2f);
    }
    lane_sync();
    ft_cast_ends(s, slot, wing);
  }
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfSkillBar)->slot[0] = 0;
  lane_sync();
  // the avatar's own swing, begun first, reaches the calm Aibatt after the wing: its hit or miss ends the cast
  if (is_main_thread()) {
    ft_skill_durable(s, mob);
    said = FT_SERVER(s, 0, FfFeed)->seq, swings = FT_SERVER(s, 0, FfStride)->swings;
    contacts = FT_SERVER(s, 0, FfStride)->contacts;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 0, 0);
  }
  lane_sync();
  for (u32 n = 0; n < 60; ++n) {
    local_shared b32 swinging;
    fm_steps(s, 1);
    if (is_main_thread()) swinging = FT_SERVER(s, 0, FfStride)->swings != swings;
    lane_sync();
    if (swinging) break;
  }
  t = ft_cast(s, slot);
  if (is_main_thread()) {
    test_check_true(t.end && FT_SERVER(s, 0, FfStride)->swings == swings + 1 && FT_SERVER(s, 0, FfStride)->contacts == contacts);
    ft_skill_calm(s, mob);
  }
  lane_sync();
  // the tick the cast ends, the swing has reached the Aibatt and nothing has struck the avatar
  for (u32 n = 0; n < 90; ++n) {
    local_shared b32 ended;
    fm_steps(s, 1);
    if (is_main_thread()) {
      ended = !FT_SERVER(s, 0, FfCast)->slot;
      if (ended) test_check_true(FT_SERVER(s, 0, FfStride)->contacts != contacts && !ft_feed_count(FT_SERVER(s, 0, FfFeed), said, FF_FEED_STRUCK));
    }
    lane_sync();
    if (ended) break;
  }
  if (is_main_thread()) ft_skill_calm(s, mob);
  lane_sync();
  ft_cast_ends(s, slot, wing);
  // inside an Action Slot chain of Clean Hit and Brandish
  if (is_main_thread()) ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILL_BAR, 1u | 2u << 6, 0, 0, 0);
  if (is_main_thread()) {
    ft_skill_vagrant(s, mob, 11, 3, 3, 1, 38, 20);
    ft_skill_durable(s, mob);
    swings = FT_SERVER(s, 0, FfStride)->swings, contacts = FT_SERVER(s, 0, FfStride)->contacts;
    ff_town_ask(&s->c[0].asks, FF_REQ_ATTACK, mob, serial, 1, 1);
  }
  lane_sync();
  for (u32 n = 0; n < 60; ++n) {
    local_shared b32 swinging;
    fm_steps(s, 1);
    if (is_main_thread()) swinging = FT_SERVER(s, 0, FfStride)->swings != swings;
    lane_sync();
    if (swinging) break;
  }
  t = ft_cast(s, slot);
  if (is_main_thread()) {
    test_check_true(t.end && FT_SERVER(s, 0, FfSkillBar)->queue >= 0 && FT_SERVER(s, 0, FfStride)->contacts == contacts);
    ft_skill_calm(s, mob);
  }
  lane_sync();
  ft_run(s, 240);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfStride)->contacts != contacts);
    ft_skill_calm(s, mob);
  }
  lane_sync();
  ft_cast_ends(s, slot, wing);
  ft_run(s, 240);
  // a mob's swing that misses, then one that kills
  for (u32 n = 0; n < 2; ++n) {
    t = ft_cast(s, slot);
    if (is_main_thread()) {
      said = FT_SERVER(s, 0, FfFeed)->seq;
      if (n == 1) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
      FfMob *m = fm_mob(s, mob);
      FfMobBrain *b = fm_brain(s, mob);
      m->pos = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){1.0f, 0.0f, 0.0f});
      m->act = FF_TOWN_ACT_IDLE, m->moving = false;
      b->has_dest = b->arrived = b->returning = false, b->tm_move = INT64_MAX / 2, b->damaged = 0, b->target = 0;
      b->striking = true, b->strike_tick = fm_tick(s) + 2, b->strike_target = ft_avatar(s, 0), b->strike_hit = n == 1;
      b->strike_method = 1;
    }
    lane_sync();
    fm_steps(s, 4);
    if (is_main_thread()) {
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      test_check_true(t.end && f->kind[said % FF_TOWN_FEED] == FF_FEED_STRUCK && (n == 1) == (f->b[said % FF_TOWN_FEED] > 0));
      test_check_true((n == 1) == (FT_SERVER(s, 0, FfCharacter)->hp <= 0));
      ft_skill_calm(s, mob);
    }
    lane_sync();
    ft_cast_ends(s, slot, wing);
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// the cast keeps the stack it was begun on (m_dwUseItemId, GetAtId at completion, User.cpp:389-398): the whole stack
// banked and then taken back into the same slot is a new object, so the cast completes with TID_PK_BLINK_LIMIT, nothing
// spent and nobody moved; part of the stack banked or sold leaves the rest, which pays; a second USE while it runs says
// TID_PK_BLINK_LIMIT; the whole stack sold leaves nothing to pay with
void test_ff_town_blinkwing_stack(void) {
  local_shared FtSim *s;
  local_shared u32 wing;
  local_shared i32 slot, banker, lui;
  local_shared v3 at, lodestar;
  FtCastTimes t = {0};
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9621u, 0x9621ull);
    wing = ff_item_id("II_SYS_BLI_TWO_TOWNBLINKWING");
    banker = ft_banker(), lui = ft_npc("MaFl_Lui");
    test_check_true(banker >= 0 && lui >= 0);
  }
  lane_sync();
  ft_run(s, 60);
  ft_walk(s, 0, ft_at_npc(banker));
  ft_ask(s, 0, FF_REQ_BANK_OPEN, (u32)banker, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBank)->open == (u32)banker + 1);
    slot = ft_bag_slot(FT_SERVER(s, 0, FfPurse), wing);
    at = FT_SERVER(s, 0, FfBody)->pos, lodestar = ff_town_revival_at(at);
  }
  lane_sync();
  // all five banked and taken back into the slot they left
  t = ft_cast(s, slot);
  ft_ask(s, 0, FF_REQ_BANK_PUT, (u32)banker, 0, (u32)slot, 5);
  if (is_main_thread()) {
    test_check_true(t.end && !FT_SERVER(s, 0, FfPurse)->item[slot] && FT_SERVER(s, 0, FfCast)->slot == FF_TOWN_CAST_LOST);
    test_check_true(FT_SERVER(s, 0, FfBank)->item[0] == wing && FT_SERVER(s, 0, FfBank)->count[0] == 5);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_BANK_GET, (u32)banker, 0, 0, 5);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfPurse)->item[slot] == wing && FT_SERVER(s, 0, FfPurse)->count[slot] == 5);
  lane_sync();
  ft_run_to(s, t.end + 30);
  if (is_main_thread()) {
    test_check_true(ft_no_cast(s) && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BLINK_LIMIT);
    test_check_true(FT_SERVER(s, 0, FfPurse)->count[slot] == 5 && s->c[0].view.said.purse.count[slot] == 5);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1e-4f);
  }
  lane_sync();
  // one banked: the four left pay
  t = ft_cast(s, slot);
  ft_ask(s, 0, FF_REQ_BANK_PUT, (u32)banker, 0, (u32)slot, 1);
  ft_run_to(s, t.end + 30);
  if (is_main_thread()) {
    test_check_true(t.end && ft_no_cast(s) && FT_SERVER(s, 0, FfPurse)->count[slot] == 3 && FT_SERVER(s, 0, FfBank)->count[0] == 1);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, lodestar) < 1e-4f && s->c[0].view.said.purse.count[slot] == 3);
  }
  lane_sync();
  // at Lui: one sold, a second USE refused, the two left pay one
  ft_walk(s, 0, ft_at_npc(lui));
  if (is_main_thread()) at = FT_SERVER(s, 0, FfBody)->pos;
  lane_sync();
  t = ft_cast(s, slot);
  ft_ask(s, 0, FF_REQ_SELL, (u32)lui, (u32)slot, 1, 0);
  ft_ask(s, 0, FF_REQ_USE, (u32)slot, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(t.end && FT_SERVER(s, 0, FfPurse)->count[slot] == 2 && FT_SERVER(s, 0, FfCast)->slot == (u32)slot + 1);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BLINK_LIMIT && FT_SERVER(s, 0, FfCast)->end == t.end);
  }
  lane_sync();
  ft_run_to(s, t.end + 30);
  if (is_main_thread()) {
    test_check_true(ft_no_cast(s) && FT_SERVER(s, 0, FfPurse)->count[slot] == 1);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, lodestar) < 1e-4f);
  }
  lane_sync();
  // the last one sold
  ft_walk(s, 0, ft_at_npc(lui));
  t = ft_cast(s, slot);
  if (is_main_thread()) at = FT_SERVER(s, 0, FfBody)->pos;
  lane_sync();
  ft_ask(s, 0, FF_REQ_SELL, (u32)lui, (u32)slot, 1, 0);
  ft_run_to(s, t.end + 30);
  if (is_main_thread()) {
    test_check_true(t.end && ft_no_cast(s) && !ft_bag_count(FT_SERVER(s, 0, FfPurse), wing));
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BLINK_LIMIT && v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1e-4f);
    ft_destroy(s);
  }
  lane_sync();
}

// the cast is the session's, never the character's: a new avatar starts with none (Mover.cpp:471-472). Leaving
// mid-cast and rejoining the same live server on the same key, before its end and after it, or after a cast already
// cancelled, shows no cast on either peer, spends nothing and moves nobody
void test_ff_town_blinkwing_rejoin(void) {
  local_shared FtSim *s;
  local_shared u32 wing;
  local_shared i32 slot;
  local_shared v3 at;
  FtCastTimes t = {0};
  const u64 guest = 0x9631963196319631ull;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9631u, guest);
    wing = ff_item_id("II_SYS_BLI_TWO_TOWNBLINKWING");
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) slot = ft_bag_slot(FT_SERVER(s, 0, FfPurse), wing), at = FT_SERVER(s, 0, FfBody)->pos;
  lane_sync();
  for (u32 n = 0; n < 3; ++n) {
    t = ft_cast(s, slot);
    if (n == 2) ft_ask(s, 0, FF_REQ_CAST_CANCEL, 0, 0, 0, 0);
    ft_run(s, 30);
    ft_leave(s, 0);
    if (n == 1) ft_run_to(s, t.end + 60);
    if (is_main_thread()) ft_client_open(s, 0, 9632u + n, guest);
    lane_sync();
    ft_rejoined(s, 0);
    ft_run(s, 30);
    if (is_main_thread()) test_check_true(t.end && ft_no_cast(s));
    lane_sync();
    ft_run_to(s, t.end + 60);
    if (is_main_thread()) {
      const FfPurse *u = FT_SERVER(s, 0, FfPurse);
      test_check_true(ft_no_cast(s) && u->count[slot] == 5 && s->c[0].view.said.purse.count[slot] == 5);
      test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1e-2f && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == 0);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// every lane: client 0 uses the bag slot and the clock runs on about 533 ms, the shortest spacing oracle §20 saw accepted
hz_internal void ft_use(FtSim *s, i32 slot) {
  if (is_main_thread()) ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)slot, 0, 0, 0);
  lane_sync();
  ft_run(s, 32);
}

// every lane: one sale at Lui and the Penya it paid
hz_internal void ft_sale(FtSim *s, i32 lui, i32 slot, i32 count, i32 paid) {
  local_shared i32 penya;
  if (is_main_thread()) penya = FT_SERVER(s, 0, FfPurse)->penya;
  lane_sync();
  ft_ask(s, 0, FF_REQ_SELL, (u32)lui, (u32)slot, (u32)count, 0);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfPurse)->penya == penya + paid && s->c[0].view.said.purse.penya == penya + paid);
  lane_sync();
}

// oracle §20 (consumable.mp-fp.use) at Flaris Lui: a First Refresher for 28 Penya and a VitalDrink 100 for 108; one of
// each sold back for 7 and 27 and nine for 63 and 243 (OnBuyItem; OnSellItem, a quarter of dwCost). The §20 Vagrant,
// level 15 with STR 15, STA 120, DEX 15 and INT 100, holds 301 MP and 261 FP: a Refresher restores 25 MP and a
// VitalDrink 30 FP, one spent each, at 533 ms spacing as neither has a cooltime group (CooltimeMgr.cpp:19-42); a
// VitalDrink at full FP is still spent. From dwAbilityMin (250) on only 30% lands, with TID_GAME_LIMITMP or LIMITFP,
// unless that 30% would reach the maximum, which then fills with no word (MoverSkill.cpp:3091-3111). A dead character's
// use is dropped without a word (MoverSkill.cpp:1275-1279); the pools change only through the server
void test_ff_town_mp_fp_consumables(void) {
  local_shared FtSim *s;
  local_shared u32 refresher, vital, said;
  local_shared i32 lui, ref_slot, vit_slot;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9602u, 0x9602ull);
    refresher = ff_item_id("II_GEN_REF_REF_FIRST"), vital = ff_item_id("II_GEN_POT_DRI_VITAL100");
    const FfItemProp *r = ff_item_prop(refresher), *v = ff_item_prop(vital);
    test_check_true(r && r->kind2 == FF_IK2_REFRESHER && r->dst[0] == FF_DST_MP && r->adj[0] == 25 && r->cost == 28);
    test_check_true(v && v->kind2 == FF_IK2_POTION && v->dst[0] == FF_DST_FP && v->adj[0] == 30 && v->cost == 108);
    test_check_true(!r->cool_ms && !v->cool_ms && r->circle_time == -1 && v->circle_time == -1 && !r->ready_ms && !v->ready_ms);
    test_check_true(r->ability_min == 250 && v->ability_min == 250);
    lui = ft_npc("MaFl_Lui");
    test_check_true(lui >= 0 && ft_stock("MaFl_Lui", "II_GEN_REF_REF_FIRST") >= 0 && ft_stock("MaFl_Lui", "II_GEN_POT_DRI_VITAL100") >= 0);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->penya = 2000;
  lane_sync();
  ft_walk(s, 0, ft_at_npc(lui));
  ft_ask(s, 0, FF_REQ_BUY, (u32)lui, (u32)ft_stock("MaFl_Lui", "II_GEN_REF_REF_FIRST"), 0, 1);
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 2000 - 28 && ft_bag_count(FT_SERVER(s, 0, FfPurse), refresher) == 1);
  lane_sync();
  ft_ask(s, 0, FF_REQ_BUY, (u32)lui, (u32)ft_stock("MaFl_Lui", "II_GEN_POT_DRI_VITAL100"), 0, 1);
  if (is_main_thread()) {
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    test_check_true(u->penya == 2000 - 28 - 108 && ft_bag_count(u, vital) == 1 && s->c[0].view.said.purse.penya == u->penya);
    ref_slot = ft_bag_slot(u, refresher), vit_slot = ft_bag_slot(u, vital);
    u->count[ref_slot] = u->count[vit_slot] = 10;
  }
  lane_sync();
  ft_sale(s, lui, ref_slot, 1, 7);
  ft_sale(s, lui, vit_slot, 1, 27);
  ft_sale(s, lui, ref_slot, 9, 63);
  ft_sale(s, lui, vit_slot, 9, 243);
  if (is_main_thread()) {
    test_check_true(!ft_bag_count(FT_SERVER(s, 0, FfPurse), refresher) && !ft_bag_count(FT_SERVER(s, 0, FfPurse), vital));
    // the §20 fixture, its standing recovery held off so only the items move the pools
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    c->level = 15, g->str = 15, g->sta = 120, g->dex = 15, g->intl = 100;
    ff_town_pools(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    FfFighter f = ff_town_gear_fighter(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    i32 hp, mp, fp;
    ff_combat_max_pools(&f, &hp, &mp, &fp);
    test_check_true(mp == 301 && fp == 261);
    ecs_component_get_mut(s->sw, e, FfAvatar)->recovery_at = 1e9;
    g->mp = 73, g->fp = 129;
    ref_slot = ft_stack(s, refresher, 8), vit_slot = ft_stack(s, vital, 8);
    said = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  // 73 -> 98 -> 123 MP and 129 -> 159 FP, at 533 ms each
  static const i32 mp_after[2] = {98, 123};
  for (u32 n = 0; n < 2; ++n) {
    ft_use(s, ref_slot);
    if (is_main_thread())
      test_check_true(FT_SERVER(s, 0, FfProgress)->mp == mp_after[n] && FT_SERVER(s, 0, FfPurse)->count[ref_slot] == 7 - (i32)n);
    lane_sync();
  }
  ft_use(s, vit_slot);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfProgress)->fp == 159 && FT_SERVER(s, 0, FfPurse)->count[vit_slot] == 7);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 261;
  }
  lane_sync();
  ft_use(s, vit_slot);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfProgress)->fp == 261 && FT_SERVER(s, 0, FfPurse)->count[vit_slot] == 6);
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    test_check_true(!ft_said(f, said, FF_FEED_NOTICE, FF_TID_LIMITMP) && !ft_said(f, said, FF_FEED_NOTICE, FF_TID_LIMITFP));
    FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
    g->mp = 260, g->fp = 250, said = f->seq;
  }
  lane_sync();
  // 260 -> 267 MP and 250 -> 259 FP, each with its notice
  ft_use(s, ref_slot);
  ft_use(s, vit_slot);
  if (is_main_thread()) {
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    test_check_true(FT_SERVER(s, 0, FfProgress)->mp == 267 && FT_SERVER(s, 0, FfProgress)->fp == 259);
    test_check_true(FT_SERVER(s, 0, FfPurse)->count[ref_slot] == 5 && FT_SERVER(s, 0, FfPurse)->count[vit_slot] == 5);
    test_check_true(ft_said(f, said, FF_FEED_NOTICE, FF_TID_LIMITMP) == 1 && ft_said(f, said, FF_FEED_NOTICE, FF_TID_LIMITFP) == 1);
    test_check_true(ft_said(&s->c[0].view.said.feed, said, FF_FEED_NOTICE, FF_TID_LIMITFP) == 1);
    FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
    g->mp = 295, g->fp = 255, said = f->seq;
  }
  lane_sync();
  // 295 + 7 and 255 + 9 reach the maxima: 301 and 261, no notice
  ft_use(s, ref_slot);
  ft_use(s, vit_slot);
  if (is_main_thread()) {
    const FfFeed *f = FT_SERVER(s, 0, FfFeed);
    test_check_true(FT_SERVER(s, 0, FfProgress)->mp == 301 && FT_SERVER(s, 0, FfProgress)->fp == 261);
    test_check_true(FT_SERVER(s, 0, FfPurse)->count[ref_slot] == 4 && FT_SERVER(s, 0, FfPurse)->count[vit_slot] == 4);
    test_check_true(!ft_said(f, said, FF_FEED_NOTICE, FF_TID_LIMITMP) && !ft_said(f, said, FF_FEED_NOTICE, FF_TID_LIMITFP));
    FfProgress *g = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress);
    g->mp = 100;
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 0;
    said = f->seq;
  }
  lane_sync();
  // dead: nothing used, nothing said
  ft_use(s, ref_slot);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfProgress)->mp == 100 && FT_SERVER(s, 0, FfPurse)->count[ref_slot] == 4);
    test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfTownSeen *v = &s->c[0].view;
    test_check_true(v->said.progress.mp == 100 && v->said.progress.fp == 261 && v->said.feed.seq == said);
    test_check_true(v->said.purse.count[ref_slot] == 4 && v->said.purse.count[vit_slot] == 4);
    ft_destroy(s);
  }
  lane_sync();
}

// main lane: every EXP point the character has earned, its levels' included
hz_internal i64 ft_total_xp(FtSim *s, u32 k) {
  const FfCharacter *c = FT_SERVER(s, k, FfCharacter);
  i64 n = FT_SERVER(s, k, FfProgress)->xp;
  for (i32 l = 1; l < c->level; ++l) n += ff_level_specs[l + 1].xp;
  return n;
}

// main lane: one of the quest's two kill counters, -1 when it is not in the log
hz_internal i32 ft_counter(const FfQuestLog *l, u32 quest, u32 which) {
  for (u32 i = 0; i < l->count; ++i)
    if (l->id[i] == quest) return which ? l->kills1[i] : l->kills0[i];
  return -1;
}

hz_internal b32 ft_quest_active(const FfQuestLog *l, u32 quest) { return ft_counter(l, quest, 0) >= 0; }

// the spec index of a mover id
hz_internal u32 ft_spec(u32 id) {
  for (u32 i = 0; i < FF_MOB_SPEC_COUNT; ++i)
    if (ff_mob_specs[i].id == id) return i;
  return FF_MOB_SPEC_COUNT;
}

// main lane: the live mob of the spec nearest the avatar, leaving out those it could not reach
hz_internal i32 ft_mob_near(FtSim *s, u32 spec, const i32 *skip, u32 skips) {
  v3 from = FT_SERVER(s, 0, FfBody)->pos;
  i32 best = -1;
  f32 dist = 0;
  ecs_query_foreach(ecs_query(s->sw, EcsIn(FfMob)), it) {
    const FfMob *m = ecs_iter_get_component(&it, FfMob, 0);
    for (i32 i = 0; i < it.count; i++) {
      b32 skipped = false;
      for (u32 k = 0; k < skips; ++k) skipped |= skip[k] == (i32)m[i].slot;
      f32 d = v3_distancesq(m[i].pos, from);
      if (!skipped && m[i].spec == spec && m[i].state == FF_TOWN_MOB_ALIVE && (best < 0 || d < dist)) best = (i32)m[i].slot, dist = d;
    }
  }
  return best;
}

// every lane: client 0 walks up to the nearest live mob of the spec it can reach and swings until it dies; the mob is
// calmed and left one hit point so the kill is one landed swing, but the walk, the swings, the kill and its credit are
// the server's
hz_internal void ft_kill_one(FtSim *s, u32 spec) {
  local_shared i32 mob, skip[8];
  local_shared u32 serial, skips;
  local_shared v3 at;
  local_shared b32 close, dead;
  if (is_main_thread()) skips = 0, dead = false;
  lane_sync();
  for (u32 attempt = 0; attempt < 8 && !dead; ++attempt) {
    for (u32 wait = 0; wait < 120; ++wait) {
      if (is_main_thread()) mob = ft_mob_near(s, spec, skip, skips);
      lane_sync();
      if (mob >= 0) break;
      ft_run(s, 30);
    }
    if (is_main_thread()) {
      test_check_true(mob >= 0);
      ft_skill_calm(s, (u32)mob);
      serial = fm_mob(s, (u32)mob)->serial, at = fm_mob(s, (u32)mob)->pos;
    }
    lane_sync();
    for (u32 leg = 0; leg < 4; ++leg) {
      ft_walk(s, 0, v3_add(at, (v3){1.0f, 0.0f, 0.0f}));
      if (is_main_thread()) close = v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, at) < 1.6f * 1.6f;
      lane_sync();
      if (close) break;
    }
    if (is_main_thread() && close) ft_skill_calm(s, (u32)mob), fm_mob(s, (u32)mob)->hp = 1;
    lane_sync();
    if (close) ft_kill(s, 0, mob, serial);
    if (is_main_thread()) {
      dead = close && fm_mob(s, (u32)mob)->state != FF_TOWN_MOB_ALIVE;
      if (!dead) skip[skips++ % 8] = mob;
    }
    lane_sync();
  }
  if (is_main_thread()) test_check_true(dead);
  lane_sync();
}

// every lane: client 0 walks to the point, again from where it stopped when a long route fell short
hz_internal void ft_go(FtSim *s, v3 at) {
  for (u32 leg = 0; leg < 4; ++leg) {
    local_shared b32 there;
    ft_walk(s, 0, at);
    if (is_main_thread()) there = ff_town_xz(FT_SERVER(s, 0, FfBody)->pos, at) < 1.0f;
    lane_sync();
    if (there) break;
  }
}

// every lane: client 0 hands the quest in at the npc; checks it was refused, still active and paid nothing on both peers
hz_internal void ft_turn_in_refused(FtSim *s, i32 npc, u32 quest) {
  local_shared i32 penya;
  local_shared i64 xp;
  if (is_main_thread()) penya = FT_SERVER(s, 0, FfPurse)->penya, xp = ft_total_xp(s, 0);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_END, (u32)npc, quest, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_QUEST_CONDITION && ft_quest_active(ft_log(s, 0), quest));
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == penya && ft_total_xp(s, 0) == xp);
    test_check_true(s->c[0].view.said.purse.penya == penya && ft_quest_active(&s->c[0].view.said.quests, quest));
  }
  lane_sync();
}

// every lane: client 0 hands the quest in at the npc; checks it closed and paid exp and penya on both peers
hz_internal void ft_turn_in(FtSim *s, i32 npc, u32 quest, i64 exp, i32 paid) {
  local_shared i32 penya;
  local_shared i64 xp;
  if (is_main_thread()) penya = FT_SERVER(s, 0, FfPurse)->penya, xp = ft_total_xp(s, 0);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_END, (u32)npc, quest, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_quest_done(ft_log(s, 0), quest) && ft_quest_done(&s->c[0].view.said.quests, quest));
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == penya + paid && s->c[0].view.said.purse.penya == penya + paid);
    test_check_true(ft_total_xp(s, 0) == xp + exp);
  }
  lane_sync();
}

// oracle §16 (quest.quest_tutorial04-06), one character from TUTORIAL01 on, every objective earned by its own requests
// and kills (propQuest.inc:19423-19430, 19509-19516, 19595-19603). TUTORIAL04, Luda to Losha with the Long Sword
// carried: 6 EXP, 1,200 Penya and a Green Shield, the sword kept. TUTORIAL05, Losha to Luda, accepted at L1-5: 15
// Small Aibatts, refused at 14, then 20 EXP and 1,500 Penya. TUTORIAL06 at Luda, accepted at L1-5: 15 Small Mushpangs
// and 15 Mushpangs on separate counters, refused at 15/14, then 22 EXP and 10,000 Penya whatever level the kills left
void test_ff_town_tutorial_04_06(void) {
  local_shared FtSim *s;
  local_shared u32 q[3], shield, sword, aibatt, small, mushpang;
  local_shared i32 luda, losha;
  local_shared b32 ready;
  local_shared u32 pre[3];
  local_shared i32 pre_giver[3], pre_ender[3];
  if (is_main_thread()) {
    q[0] = ff_quest_id("QUEST_TUTORIAL04"), q[1] = ff_quest_id("QUEST_TUTORIAL05"), q[2] = ff_quest_id("QUEST_TUTORIAL06");
    shield = ff_item_id("II_ARM_ARM_SHI_GREEN"), sword = ff_item_id("II_WEA_SWO_LONG");
    luda = ft_npc("MaFl_Luda"), losha = ft_npc("MaFl_Losha");
    aibatt = ft_spec(20), small = ft_spec(96), mushpang = ft_spec(97);
    // the private profile must list MI_AIBATT1, MI_MUSHPANG1 and MI_MUSHPANG2
    ready = aibatt < FF_MOB_SPEC_COUNT && small < FF_MOB_SPEC_COUNT && mushpang < FF_MOB_SPEC_COUNT;
    ready = ready && ff_quest_prop(q[0]) && ff_quest_prop(q[1]) && ff_quest_prop(q[2]) && shield && sword;
    // Luda and Losha, and TUTORIAL01-03 before them (ft_tutorial_quests)
    ready = ready && luda >= 0 && losha >= 0 && ft_tutorial_rows(pre, pre_giver, pre_ender);
    test_check_true(ready);
    if (ready) {
      test_check_true(cstr_equal(ff_mob_specs[small].name, "Small Mushpang") && cstr_equal(ff_mob_specs[mushpang].name, "Mushpang"));
      test_check_true(ft_giver(q[0]) == luda && ft_npc(ff_quest_prop(q[0])->end_character) == losha);
      test_check_true(ft_giver(q[1]) == losha && ft_npc(ff_quest_prop(q[1])->end_character) == luda);
      test_check_true(ft_giver(q[2]) == luda && ft_npc(ff_quest_prop(q[2])->end_character) == luda);
      s = ft_create(NULL);
      ft_client_open(s, 0, 9603u, 0x9603ull);
    }
  }
  lane_sync();
  if (!ready) return;
  ft_run(s, 60);
  ft_tutorial_quests(s, 0);
  ft_buy_sword(s, 0);
  // TUTORIAL04
  ft_go(s, ft_at_npc(luda));
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)luda, q[0], 0, 0);
  ft_go(s, ft_at_npc(losha));
  ft_turn_in(s, losha, q[0], 6, 1200);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_bag_count(u, shield) == 1 && ft_bag_count(u, sword) == 1);
    test_check_true(ft_bag_count(&s->c[0].view.said.purse, shield) == 1 && ft_bag_count(&s->c[0].view.said.purse, sword) == 1);
  }
  lane_sync();
  // TUTORIAL05: fourteen Small Aibatts are one short
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfCharacter)->level <= 5);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)losha, q[1], 0, 0);
  if (is_main_thread()) test_check_true(ft_quest_active(ft_log(s, 0), q[1]));
  lane_sync();
  for (u32 n = 0; n < 14; ++n) ft_kill_one(s, aibatt);
  if (is_main_thread()) test_check_true(ft_counter(ft_log(s, 0), q[1], 0) == 14);
  lane_sync();
  ft_go(s, ft_at_npc(luda));
  ft_turn_in_refused(s, luda, q[1]);
  ft_kill_one(s, aibatt);
  if (is_main_thread()) test_check_true(ft_counter(ft_log(s, 0), q[1], 0) == 15);
  lane_sync();
  ft_go(s, ft_at_npc(luda));
  ft_turn_in(s, luda, q[1], 20, 1500);
  // TUTORIAL06: fifteen Small Mushpangs and fourteen Mushpangs are one short
  if (is_main_thread()) test_check_true(FT_SERVER(s, 0, FfCharacter)->level <= 5);
  lane_sync();
  ft_ask(s, 0, FF_REQ_QUEST_BEGIN, (u32)luda, q[2], 0, 0);
  if (is_main_thread()) test_check_true(ft_quest_active(ft_log(s, 0), q[2]));
  lane_sync();
  for (u32 n = 0; n < 15; ++n) ft_kill_one(s, small);
  for (u32 n = 0; n < 14; ++n) ft_kill_one(s, mushpang);
  if (is_main_thread()) test_check_true(ft_counter(ft_log(s, 0), q[2], 0) == 15 && ft_counter(ft_log(s, 0), q[2], 1) == 14);
  lane_sync();
  ft_go(s, ft_at_npc(luda));
  ft_turn_in_refused(s, luda, q[2]);
  ft_kill_one(s, mushpang);
  ft_go(s, ft_at_npc(luda));
  if (is_main_thread()) {
    test_check_true(ft_counter(ft_log(s, 0), q[2], 0) == 15 && ft_counter(ft_log(s, 0), q[2], 1) == 15);
    log_info("tutorial 06 handed in at level %", fmt_i32(FT_SERVER(s, 0, FfCharacter)->level));
  }
  lane_sync();
  ft_turn_in(s, luda, q[2], 22, 10000);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), shield) == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// oracle §16's control for the other counter: TUTORIAL06 seeded at 14 Small Mushpangs and 15 Mushpangs stays active
// and unpaid on both peers; one Small Mushpang killed then completes it
void test_ff_town_tutorial_06_short(void) {
  local_shared FtSim *s;
  local_shared u32 quest;
  local_shared i32 luda;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9604u, 0x9604ull);
    quest = ff_quest_id("QUEST_TUTORIAL06"), luda = ft_npc("MaFl_Luda");
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    ft_give_quest(s, 0, quest, 0);
    FfQuestLog *l = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfQuestLog);
    for (u32 i = 0; i < l->count; ++i)
      if (l->id[i] == quest) l->kills0[i] = 14, l->kills1[i] = 15;
  }
  lane_sync();
  ft_go(s, ft_at_npc(luda));
  ft_turn_in_refused(s, luda, quest);
  ft_kill_one(s, ft_spec(96));
  ft_go(s, ft_at_npc(luda));
  ft_turn_in(s, luda, quest, 22, 10000);
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

#include "ff_stride_tests.inc"
#include "ff_flight_equip_tests.inc"
#include "ff_flight_motion_tests.inc"
#include "ff_flight_action_tests.inc"
#include "ff_ride_tests.inc"

// ---------- ASA-29: the level-15 Mercenary job change (call path 06) ----------

// the ff_mob_specs row of a mover id, -1 without one
hz_internal i32 fj_spec(u32 mover) {
  for (u32 i = 0; i < ARRAY_SIZE(ff_mob_specs); ++i)
    if (ff_mob_specs[i].id == mover) return (i32)i;
  return -1;
}

// every lane: client k kills the nearest live mob of that spec with real attack requests. Setup: the mob rests calm at
// one hit point and the avatar stands a quarter metre off it, close enough on a slope for the zero-reach swing's 3D
// test, so the kill and its quest credit are the server's own
hz_internal void fj_kill(FtSim *s, u32 k, i32 spec) {
  local_shared i32 mob;
  local_shared u32 serial;
  if (is_main_thread()) {
    mob = ft_mob_resting(s, (u32)spec, FT_SERVER(s, k, FfBody)->pos);
    test_check_true(mob >= 0);
  }
  lane_sync();
  if (mob < 0) return;
  if (is_main_thread()) {
    ft_skill_calm(s, (u32)mob);
    FfMob *m = fm_mob(s, (u32)mob);
    m->hp = 1, serial = m->serial;
    fm_place(s, k, v3_add(m->pos, (v3){0.25f, 0.0f, 0.0f}));
  }
  lane_sync();
  ft_run(s, 10);
  ft_kill(s, k, mob, serial);
  if (is_main_thread()) test_check_true(fm_mob(s, (u32)mob)->state != FF_TOWN_MOB_ALIVE || fm_mob(s, (u32)mob)->serial != serial);
  lane_sync();
}

// every lane: a resting mob of that spec, a metre off client k, lands one ATK1 on its xRand from dice two ticks on;
// returns the damage the feed gave, -1 without such a mob
hz_internal i32 fj_strike(FtSim *s, u32 k, i32 spec, u32 dice) {
  local_shared i32 mob, dealt;
  local_shared u32 seq;
  local_shared NetTick due;
  if (is_main_thread()) {
    mob = ft_mob_resting(s, (u32)spec, FT_SERVER(s, k, FfBody)->pos);
    test_check_true(mob >= 0);
  }
  lane_sync();
  if (mob < 0) return -1;
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, k);
    FfMob *m = fm_mob(s, (u32)mob);
    FfMobBrain *b = fm_brain(s, (u32)mob);
    fm_place(s, k, v3_add(m->pos, (v3){1.0f, 0.0f, 0.0f}));
    ecs_component_get_mut(s->sw, e, FfAvatar)->atk_cnt = 1;
    seq = FT_SERVER(s, k, FfFeed)->seq;
    due = fm_tick(s) + 2;
    m->act = FF_TOWN_ACT_IDLE, m->moving = false;
    b->has_dest = b->arrived = b->returning = false, b->tm_move = INT64_MAX / 2, b->damaged = 0, b->target = 0;
    b->striking = true, b->strike_tick = due, b->strike_target = e, b->strike_hit = true;
    b->strike_method = 1, b->dice = dice;
  }
  lane_sync();
  fm_steps(s, 2);
  if (is_main_thread()) {
    const FfFeed *f = FT_SERVER(s, k, FfFeed);
    dealt = 0;
    for (u32 q = seq; q != f->seq; ++q)
      if (f->kind[q % FF_TOWN_FEED] == FF_FEED_STRUCK) dealt = f->b[q % FF_TOWN_FEED];
    test_check_true(fm_brain(s, (u32)mob)->landed_tick == due);
  }
  lane_sync();
  return dealt;
}

// every lane: client k, set down in front of the NPC, asks it to begin or end the quest; returns the refusal, 0 when
// it went ahead. Setup: the walk between Flarine's job NPCs is not under test here
hz_internal u32 fj_quest(FtSim *s, u32 k, u32 op, CString npc, u32 quest) {
  local_shared i32 at;
  local_shared u32 seq, refused;
  if (is_main_thread()) {
    at = ft_npc(npc);
    test_check_true(at >= 0);
    fm_place(s, k, ft_at_npc(at));
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) seq = FT_SERVER(s, k, FfFeed)->seq;
  lane_sync();
  ft_ask(s, k, op, (u32)at, quest, 0, 0);
  if (is_main_thread()) {
    const FfFeed *f = FT_SERVER(s, k, FfFeed);
    refused = 0;
    for (u32 n = seq; n != f->seq; ++n)
      if (f->kind[n % FF_TOWN_FEED] == FF_FEED_REFUSED) refused = f->a[n % FF_TOWN_FEED];
  }
  lane_sync();
  return refused;
}

// main lane: the state of the quest's row in the log, -1 without one
hz_internal i32 fj_state(const FfQuestLog *l, u32 quest) {
  for (u32 i = 0; i < l->count; ++i)
    if (l->id[i] == quest) return l->state[i];
  return -1;
}

// main lane: the maxima the combat formulas give the server's character as it stands
hz_internal void fj_maxima(FtSim *s, u32 k, i32 *hp, i32 *mp, i32 *fp) {
  FfFighter f = ff_town_gear_fighter(FT_SERVER(s, k, FfCharacter), FT_SERVER(s, k, FfProgress), FT_SERVER(s, k, FfGear),
                                     FT_SERVER(s, k, FfBuffs));
  ff_combat_max_pools(&f, hp, mp, fp);
}

// spec 06 §7: a Vagrant refused BFTRN and TRN1 at level 14, then at level 15 BFTRN's ten Small Aibatts at Mustang, TRN1's
// five Twinklestones from Aibatt kills to Andy, TRN2's label from Andy to Langdrong and TRN3's Babari to Hyuit, whose
// #questEndComplete makes it a Mercenary with InitStat's stats and points (propQuest.inc:6322-6760; NpcScript.cpp:
// 7218-7231; ScriptLib.cpp:571-584, 866-905; MoverParam.cpp:1611-1630). The Mercenary helmet is refused before and worn
// after (IsInteriorityJob), a second player sees the job, a repeated hand-in does nothing, and the change survives a
// server restart from the roster file
void test_ff_town_mercenary_job(void) {
  local_shared FtSim *s;
  local_shared u32 bftrn, trn1, trn2, trn3, stone, label, helmet;
  local_shared i32 aibatt, babari, penya, points;
  local_shared i32 learn[FF_TOWN_SKILLS], spare;
  local_shared FfPlay sheet;
  const CString path = "out/ff_town_mercenary_test.hzt";
  // the private profile must list MI_BABARI (spec 06 §5); without it nothing below can run
  local_shared b32 ready;
  if (is_main_thread()) {
    aibatt = fj_spec(ff_quest_prop(ff_quest_id("QUEST_VOCMER_BFTRN"))->kill_npc[0]);
    babari = fj_spec(ff_quest_prop(ff_quest_id("QUEST_VOCMER_TRN3"))->kill_npc[0]);
    ready = aibatt >= 0 && babari >= 0;
    test_check_true(ready);
  }
  lane_sync();
  if (!ready) return;
  if (is_main_thread()) {
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 2901u, 0x2901ull);
    bftrn = ff_quest_id("QUEST_VOCMER_BFTRN"), trn1 = ff_quest_id("QUEST_VOCMER_TRN1");
    trn2 = ff_quest_id("QUEST_VOCMER_TRN2"), trn3 = ff_quest_id("QUEST_VOCMER_TRN3");
    stone = ff_item_id("II_GEN_GEM_GEM_TWINKLESTONE"), label = ff_item_id("II_SYS_SYS_QUE_NTSKILL");
    helmet = ff_item_id("II_ARM_M_MER_HELMET0101");
    test_check_true(bftrn == 151 && trn1 == 152 && trn2 == 153 && trn3 == 154 && stone && label && helmet);
    test_check_true(ff_mob_specs[babari].level == 15);
  }
  lane_sync();
  ft_run(s, 60);
  // setup: a level-14 Vagrant with its points unspent and the helmet in the bag
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 14;
    ecs_component_get_mut(s->sw, e, FfProgress)->stat_points = 26;
    ff_slots_add(ff_town_bag(ecs_component_get_mut(s->sw, e, FfPurse)), helmet, 1, (i32)ff_item_prop(helmet)->endurance);
  }
  lane_sync();
  // level 14: BFTRN, then TRN1 with BFTRN done, both refused with no row (oracle G23-14-BFTRN, G23-14-TRN1)
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Mustang", bftrn) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) {
    test_check_true(fj_state(ft_log(s, 0), bftrn) < 0);
    FfQuestLog *l = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfQuestLog);
    l->done[l->done_count++] = (u16)bftrn;
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Mustang", trn1) == FF_TID_QUEST_CONDITION);
  // setup: level 15 with its two points, BFTRN not done after all, and 5 STA spent so InitStat has something to undo
  if (is_main_thread()) {
    test_check_true(fj_state(ft_log(s, 0), trn1) < 0);
    EcsEntity e = ft_avatar(s, 0);
    FfQuestLog *l = ecs_component_get_mut(s->sw, e, FfQuestLog);
    l->done_count = 0;
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 15;
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    g->sta = 20, g->stat_points = 23;
    ff_town_pools(ecs_component_get_mut(s->sw, e, FfCharacter), g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
  }
  lane_sync();
  // BFTRN: begun at Mustang as [151, 0, 0, 0] (oracle G23-15-BFTRN), refused at 9 kills, paid 1500 Penya at 10
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Mustang", bftrn) == 0);
  if (is_main_thread()) test_check_true(fj_state(ft_log(s, 0), bftrn) == 0 && ft_kills(ft_log(s, 0), bftrn) == 0);
  lane_sync();
  for (u32 n = 0; n < 9; ++n) fj_kill(s, 0, aibatt);
  if (is_main_thread()) test_check_true(ft_kills(ft_log(s, 0), bftrn) == 9);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Mustang", bftrn) == FF_TID_QUEST_CONDITION);
  fj_kill(s, 0, aibatt);
  if (is_main_thread()) penya = FT_SERVER(s, 0, FfPurse)->penya;
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Mustang", bftrn) == 0);
  if (is_main_thread()) {
    test_check_true(ft_quest_done(ft_log(s, 0), bftrn) && FT_SERVER(s, 0, FfPurse)->penya == penya + 1500);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_VAGRANT);
  }
  lane_sync();
  // TRN1: each Aibatt kill drops a Twinklestone into the bag (QuestItem at 3e9 of 3e9); Andy refuses four, takes five
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Mustang", trn1) == 0);
  for (u32 n = 0; n < 4; ++n) fj_kill(s, 0, aibatt);
  if (is_main_thread()) test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), stone) == 4);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Andy", trn1) == FF_TID_QUEST_CONDITION);
  fj_kill(s, 0, aibatt);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), stone) == 5);
    penya = FT_SERVER(s, 0, FfPurse)->penya;
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Andy", trn1) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), trn1) && !ft_bag_count(u, stone) && u->penya == penya + 1500);
    penya = u->penya;
  }
  lane_sync();
  // TRN2: begun at Andy as [153, 0, 0, 0] (oracle G23-15-TRN2); Langdrong hands over the Label of Technique and 1500
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Andy", trn2) == 0);
  if (is_main_thread()) test_check_true(fj_state(ft_log(s, 0), trn2) == 0);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Langdrong", trn2) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), trn2) && ft_bag_count(u, label) == 1 && u->penya == penya + 1500);
    // still a Vagrant: the Mercenary helmet is refused (IsInteriorityJob)
  }
  lane_sync();
  if (is_main_thread()) ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), helmet), 0, 0, 0);
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), helmet) == 1);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_CANNOT_EQUIP);
  }
  lane_sync();
  // TRN3: begun at Langdrong; Hyuit refuses it before Babari falls, and nothing changes
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Langdrong", trn3) == 0);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Hyuit", trn3) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_VAGRANT && ft_bag_count(FT_SERVER(s, 0, FfPurse), label) == 1);
    test_check_true(FT_SERVER(s, 0, FfProgress)->sta == 20);
  }
  lane_sync();
  fj_kill(s, 0, babari);
  if (is_main_thread()) {
    test_check_true(ft_kills(ft_log(s, 0), trn3) == 1);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    points = g->skill_points;
    // setup: the pools full and the recovery clock held, so the hand-in alone moves them; 20 STA gives the Vagrant
    // 317 / 71 / 51 (spec 06 §3)
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *gm = ecs_component_get_mut(s->sw, e, FfProgress);
    ff_town_pools(c, gm, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    ecs_component_get_mut(s->sw, e, FfAvatar)->recovery_at = 1000000;
    test_check_true(c->max_hp == 317 && c->hp == 317 && gm->mp == 71 && gm->fp == 51);
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Hyuit", trn3) == 0);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), trn3) && !ft_bag_count(u, label));
    static const char *const rewards[4] = {"II_SYS_SYS_SCR_RECCURENCE", "II_CHR_FOO_COO_BULLHAMS", "II_CHR_POT_DRI_VITALX",
                                           "II_CHR_SYS_SCR_ACTIVITION"};
    for (u32 n = 0; n < 4; ++n) test_check_true(ft_bag_count(u, ff_item_id((CString)rewards[n])) == 1);
    // ChangeJob(1), InitStat: four stats of 15 and (15 - 1) x 2 points; +40 skill points from TRN3
    test_check_true(c->job == FF_JOB_MERCENARY && c->level == 15 && g->skill_points == points + 40);
    test_check_true(g->str == 15 && g->sta == 15 && g->dex == 15 && g->intl == 15 && g->stat_points == 28);
    // the Mercenary row's maxima (spec 06 §3); the stat setters write no pool, so 317 HP stays over the new 288
    i32 hp, mp, fpm;
    fj_maxima(s, 0, &hp, &mp, &fpm);
    test_check_true(hp == 288 && mp == 104 && fpm == 94 && c->max_hp == 288);
    test_check_true(c->hp == 317 && g->mp == 71 && g->fp == 51);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->job == FF_JOB_MERCENARY && FT_CLIENT(s, 0, FfCharacter)->max_hp == 288);
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->hp == 317);
    test_check_true(FT_CLIENT(s, 0, FfProgress)->stat_points == 28 && FT_CLIENT(s, 0, FfProgress)->sta == 15);
    // the character sheet and the parity trace name the replicated job (GetJobString, MoverParam.cpp:353-359)
    const i32 bonus[4] = {0};
    sheet = (FfPlay){.remote = true};
    ff_town_play_character(&sheet, bonus, &s->c[0].view.said.character, &s->c[0].view.said.progress,
                           &s->c[0].view.said.buffs);
    test_check_true(cstr_equal(ff_play_job(&sheet)->symbol, "JOB_MERCENARY") &&
                    !cstr_equal(ff_play_job(&sheet)->name, ff_job_specs[0].name));
  }
  lane_sync();
  // still before any recovery: a refunded point spent on STR writes stats and GP, no pool (OnModifyStatus,
  // DPSrvr.cpp:10390-10409), so server and owner keep 317 over 288
  ft_ask(s, 0, FF_REQ_STATS, 1, 0, 0, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->str == 16 && g->stat_points == 27 && c->hp == 317 && c->max_hp == 288);
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->hp == 317 && FT_CLIENT(s, 0, FfProgress)->str == 16);
    for (u32 i = 0; i < FF_TOWN_SKILLS; ++i) learn[i] = g->skill[i] + (i == 0);
    spare = g->skill_points;
  }
  lane_sync();
  // a skill point spent the same way writes levels and points only (DPSrvr.cpp:3270-3324)
  ft_ask_skills(s, 0, (u32)learn[0], (u32)learn[1], (u32)learn[2], (u32)learn[3]);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->skill[0] == learn[0] && g->skill_points == spare - ff_job_skills[0].points);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 317 && FT_CLIENT(s, 0, FfCharacter)->hp == 317);
    points -= ff_job_skills[0].points;
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), helmet), 0, 0, 0);
  }
  lane_sync();
  // the Mercenary helmet worn, taken off and worn again: DoUseEquipmentItem's UpdateParam writes no pool
  // (MoverEquip.cpp:2587-2608; MoverParam.cpp:515-528), so 317 stays over 288 through all three
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(!ft_bag_count(FT_SERVER(s, 0, FfPurse), helmet));
    test_check_true(FT_SERVER(s, 0, FfGear)->item[ff_item_prop(helmet)->parts] == helmet);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 317 && FT_SERVER(s, 0, FfCharacter)->max_hp == 288);
    ff_town_ask(&s->c[0].asks, FF_REQ_TAKE_OFF, (u32)ff_item_prop(helmet)->parts, 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), helmet) == 1 && FT_SERVER(s, 0, FfCharacter)->hp == 317);
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), helmet), 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfGear)->item[ff_item_prop(helmet)->parts] == helmet);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 317 && FT_SERVER(s, 0, FfCharacter)->max_hp == 288);
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->hp == 317 && FT_CLIENT(s, 0, FfCharacter)->max_hp == 288);
  }
  lane_sync();
  // a small Aibatt hit lands: MinusHP, then SetPointParam clamps what is left to 288 (AttackArbiter.cpp:212-225,
  // 687-697; MoverParam.cpp:899-908); the feed keeps the hit itself
  i32 hit = fj_strike(s, 0, aibatt, 0x2905u);
  if (is_main_thread()) {
    test_check_true(hit > 0 && hit < 317 - 288 && FT_SERVER(s, 0, FfCharacter)->hp == 288);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->recovery_at = 1000000;
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->hp == 288 && FT_CLIENT(s, 0, FfCharacter)->max_hp == 288);
    // recovery released: MP and FP rise under the Mercenary maxima
    FfAvatar *a = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar);
    a->recovery_at = 0, a->atk_cnt = 0;
  }
  lane_sync();
  ft_run(s, 10);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(c->hp == 288 && g->mp > 71 && g->mp <= 104 && g->fp > 51 && g->fp <= 94);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar)->recovery_at = 1000000;
  }
  lane_sync();
  // the same hand-in again on a fresh input: refused, and InitStat does not rerun over the point spent since
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Hyuit", trn3) != 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_MERCENARY && g->str == 16 && g->stat_points == 27);
    test_check_true(g->skill_points == points + 40 && ft_quest_done(ft_log(s, 0), trn3));
    // a second player beside it sees the public job and HP, not its stats
    ft_client_open(s, 1, 2903u, 0x2903ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) fm_place(s, 1, v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){2.0f, 0.0f, 0.0f}));
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    u32 ghost = ecs_component_get(s->sw, ft_avatar(s, 0), NetGhost)->id;
    EcsEntity other = 0;
    ecs_query_foreach(ecs_query(s->c[1].w, EcsIn(NetGhost), EcsWith(FfBody)), it) {
      const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
      for (i32 i = 0; i < it.count; i++)
        if (g[i].id == ghost) other = it.entities[i];
    }
    test_check_true(other != 0);
    const FfCharacter *seen = other ? ecs_component_get(s->c[1].w, other, FfCharacter) : NULL;
    test_check_true(seen && seen->job == FF_JOB_MERCENARY && seen->max_hp == 288 && seen->level == 15);
    test_check_true(other && FT_HIDDEN(s->c[1].w, other, FfProgress));
  }
  lane_sync();
  ft_leave(s, 1);
  // setup: the pools full, so no recovery after the restart can move them
  local_shared i32 kept[4];
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    ff_town_pools(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    ecs_component_get_mut(s->sw, e, FfAvatar)->save_dirty = true;
    kept[0] = c->hp, kept[1] = g->mp, kept[2] = g->fp, kept[3] = FT_SERVER(s, 0, FfPurse)->penya;
    test_check_true(kept[0] == 288 && kept[1] == 104 && kept[2] == 94 && kept[3] == 4500);
  }
  lane_sync();
  ft_run(s, 10);
  // the server stops and starts again on the roster file: the Mercenary, its stats, points, pools, rewards, helmet and
  // quest log come back on the same guest key
  ft_leave(s, 0);
  if (is_main_thread()) {
    ft_destroy(s);
    s = ft_create(path);
    ft_client_open(s, 0, 2902u, 0x2901ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(c->job == FF_JOB_MERCENARY && c->level == 15 && c->max_hp == 288 && c->hp == 288);
    test_check_true(g->str == 16 && g->sta == 15 && g->stat_points == 27 && g->skill_points == points + 40);
    test_check_true(c->hp == kept[0] && g->mp == kept[1] && g->fp == kept[2] && FT_SERVER(s, 0, FfPurse)->penya == kept[3]);
    static const char *const rewards[4] = {"II_SYS_SYS_SCR_RECCURENCE", "II_CHR_FOO_COO_BULLHAMS", "II_CHR_POT_DRI_VITALX",
                                           "II_CHR_SYS_SCR_ACTIVITION"};
    for (u32 n = 0; n < 4; ++n) test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), ff_item_id((CString)rewards[n])) == 1);
    test_check_true(FT_SERVER(s, 0, FfGear)->item[ff_item_prop(helmet)->parts] == helmet && ft_quest_done(ft_log(s, 0), trn3));
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->job == FF_JOB_MERCENARY);
    const i32 bonus[4] = {0};
    sheet = (FfPlay){.remote = true};
    ff_town_play_character(&sheet, bonus, &s->c[0].view.said.character, &s->c[0].view.said.progress,
                           &s->c[0].view.said.buffs);
    test_check_true(cstr_equal(ff_play_job(&sheet)->symbol, "JOB_MERCENARY"));
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}

// Babari's #battle berserk 10 1.5 (propMoverEx.inc:14314-14317) multiplies its landed damage at 10% HP or under,
// after defense and block (MoverAttack.cpp:903-907; AttackArbiter.cpp:485-498). Two hits on the same xRand at 271 and
// 270 of its 2578 HP, MulDiv 11% and 10%, land d and (i32)(d x 1.5)
void test_ff_town_babari_berserk(void) {
  local_shared FtSim *s;
  local_shared i32 babari, mob;
  local_shared i32 dealt[2];
  local_shared NetTick due;
  local_shared u32 seq;
  local_shared b32 ready;
  if (is_main_thread()) {
    babari = fj_spec(ff_quest_prop(ff_quest_id("QUEST_VOCMER_TRN3"))->kill_npc[0]);
    ready = babari >= 0;
    test_check_true(ready);
  }
  lane_sync();
  if (!ready) return;
  if (is_main_thread()) {
    const FfMobSpec *m = &ff_mob_specs[babari];
    test_check_true(m->berserk_hp == 10 && m->berserk_mul == 1.5f && m->hp == 2578);
    test_check_true(ff_mob_berserk(m, 271, 2578) == 1.0f && ff_mob_berserk(m, 270, 2578) == 1.5f);
    test_check_true(ff_mob_berserk(m, 2578, 2578) == 1.0f && ff_mob_berserk(m, 1, 2578) == 1.5f);
    // a level-20 defender, power 200, 150 past defense: blocked to 15, floored to power / 10 = 20, then 1.5 and the
    // level cosine cos(5 pi / 32) = 0.88192 in one factor, cast once: int(20 x 1.32288) = 26, int(150 x 1.32288) = 198
    FfFighter d = {.level = 20, .strength = 15, .stamina = 15, .dexterity = 15, .intelligence = 15};
    u32 flags = 0;
    test_check_true(ff_mob_dealt_by(m, &d, 200, 150, 75, 1.5f, &flags) == 26 && (flags & FF_AF_BLOCKING));
    flags = 0;
    test_check_true(ff_mob_dealt_by(m, &d, 200, 150, 79, 1.0f, &flags) == 17 && (flags & FF_AF_BLOCKING));
    flags = 0;
    test_check_true(ff_mob_dealt_by(m, &d, 200, 150, 0, 1.5f, &flags) == 198 && !(flags & FF_AF_BLOCKING));
    s = ft_create(NULL);
    ft_client_open(s, 0, 2904u, 0x2904ull);
  }
  lane_sync();
  ft_run(s, 60);
  for (u32 n = 0; n < 2; ++n) {
    if (is_main_thread()) {
      if (n == 0) mob = ft_mob_resting(s, (u32)babari, FT_SERVER(s, 0, FfBody)->pos);
      test_check_true(mob >= 0);
    }
    lane_sync();
    if (mob < 0) break;
    if (is_main_thread()) {
      EcsEntity e = ft_avatar(s, 0);
      FfMob *m = fm_mob(s, (u32)mob);
      FfMobBrain *b = fm_brain(s, (u32)mob);
      fm_place(s, 0, v3_add(m->pos, (v3){1.0f, 0.0f, 0.0f}));
      ft_hardy(s, 0);
      ecs_component_get_mut(s->sw, e, FfAvatar)->atk_cnt = 1;
      seq = FT_SERVER(s, 0, FfFeed)->seq;
      due = fm_tick(s) + 2;
      m->hp = n == 0 ? 271 : 270;
      m->act = FF_TOWN_ACT_IDLE, m->moving = false;
      b->has_dest = b->arrived = b->returning = false, b->tm_move = INT64_MAX / 2, b->damaged = 0, b->target = 0;
      b->striking = true, b->strike_tick = due, b->strike_target = e, b->strike_hit = true;
      b->strike_method = 1, b->dice = 0x2904u;
    }
    lane_sync();
    fm_steps(s, 2);
    if (is_main_thread()) {
      const FfFeed *f = FT_SERVER(s, 0, FfFeed);
      dealt[n] = 0;
      for (u32 q = seq; q != f->seq; ++q)
        if (f->kind[q % FF_TOWN_FEED] == FF_FEED_STRUCK) dealt[n] = f->b[q % FF_TOWN_FEED];
      const FfMobSpec *spec = &ff_mob_specs[babari];
      FfFighter d = ff_town_gear_fighter(FT_SERVER(s, 0, FfCharacter), FT_SERVER(s, 0, FfProgress), FT_SERVER(s, 0, FfGear),
                                         FT_SERVER(s, 0, FfBuffs));
      u32 dice = 0x2904u, flags = 0;
      i32 want = ff_mob_hit_by(spec, spec->atk_min, spec->atk_max, ecs_resource_get(s->sw, FfRates)->monster_hit,
                               n ? 1.5f : 1.0f, &d, &dice, &flags);
      test_check_true(dealt[n] == want && fm_brain(s, (u32)mob)->landed_tick == due);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    log_info("Flaris: Babari lands % at 11 percent HP, % at 10 percent", fmt_i32(dealt[0]), fmt_i32(dealt[1]));
    test_check_true(mob < 0 || (dealt[0] > 1 && dealt[1] == (i32)(dealt[0] * 1.5f)));
    ft_destroy(s);
  }
  lane_sync();
}

// ---------- ASA-30: the level-15 Assist job change ----------

// main lane: client k's character sheet from its own replicated copy, as the client builds it: the gear first
// (ff_town_play_gear), then the character (ff_town_play_character)
hz_internal FfPlay fj_sheet(FtSim *s, u32 k) {
  i32 bonus[4] = {0};
  FfItems items;
  FfPlay p = {.remote = true};
  const FfTownSeen *v = &s->c[k].view;
  ff_town_items_load(&items, &v->said.purse, &v->said.bank, &v->said.gear);
  ff_town_play_gear(&p, bonus, &items);
  ff_town_play_character(&p, bonus, &v->said.character, &v->said.progress, &v->said.buffs);
  return p;
}

// every lane: client k wears the bag's item, or empties its right hand for 0, and lets the snapshot come back
hz_internal void fj_hold(FtSim *s, u32 k, u32 item) {
  if (is_main_thread()) {
    i32 slot = item ? ft_bag_slot(FT_SERVER(s, k, FfPurse), item) : 0;
    test_check_true(slot >= 0);
    if (item) ff_town_ask(&s->c[k].asks, FF_REQ_USE, (u32)slot, 0, 0, 0);
    else ff_town_ask(&s->c[k].asks, FF_REQ_TAKE_OFF, FF_PARTS_RWEAPON, 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
}

// BFTRN's ten Small Aibatts at Elic, TRN1's five Forforms from Small Mushpang kills to Maki, TRN2's label from Maki to
// Goripeg and TRN3's Chaner to Kidmen, whose #questEndComplete (mafl_kidmen_8, NpcScript.cpp:8125-8137) makes a level-15
// Vagrant an Assist with InitStat's stats and points (propQuest.inc:6752-7170). HP over the Assist's lower maximum
// stays until a pool write; the hand it holds, not its job, picks GetWeaponATK's formula (MoverAttack.cpp:371-404) for
// the sheet the client shows and the fighter the server swings and casts with; its defense takes the Assist's factor
// over the worn armor; the Assist helmet is worn and the Mercenary's refused; all of it survives a server restart from
// the roster file
void test_ff_town_assist_job(void) {
  local_shared FtSim *s;
  local_shared u32 bftrn, trn1, trn2, trn3, forform, label, helmet, other, sword, overam, plim;
  local_shared i32 aibatt, mushpang, chaner, points;
  local_shared i32 kept[4];
  local_shared b32 ready;
  const CString path = "out/ff_town_assist_test.hzt";
  if (is_main_thread()) {
    trn3 = ff_quest_id("QUEST_VOCASS_TRN3");
    const FfQuestProp *first = ff_quest_prop(ff_quest_id("QUEST_VOCASS_BFTRN")), *last = ff_quest_prop(trn3);
    aibatt = first ? fj_spec(first->kill_npc[0]) : -1;
    chaner = last ? fj_spec(last->kill_npc[0]) : -1;
    mushpang = (i32)ft_spec(96);
    // the private profile must list MI_CHANER and MI_MUSHPANG1
    ready = aibatt >= 0 && chaner >= 0 && mushpang < FF_MOB_SPEC_COUNT;
    test_check_true(ready);
  }
  lane_sync();
  if (!ready) return;
  if (is_main_thread()) {
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 3001u, 0x3001ull);
    bftrn = ff_quest_id("QUEST_VOCASS_BFTRN"), trn1 = ff_quest_id("QUEST_VOCASS_TRN1");
    trn2 = ff_quest_id("QUEST_VOCASS_TRN2");
    forform = ff_item_id("II_GEN_GEM_GEM_FORFORM"), label = ff_item_id("II_SYS_SYS_QUE_NTSKILL");
    helmet = ff_item_id("II_ARM_M_ASS_HELMET0101"), other = ff_item_id("II_ARM_M_MER_HELMET0101");
    sword = ff_item_id("II_WEA_SWO_WOODEN"), overam = ff_item_id("II_WEA_KNU_OVERAM"), plim = ff_item_id("II_WEA_CHEE_PLIM");
    test_check_true(bftrn == 155 && trn1 == 156 && trn2 == 157 && trn3 == 158 && forform && label && helmet && other);
    test_check_true(sword && overam && plim);
    // TRN3's target is MI_CHANER, Chaner (defineObj.h:1527)
    test_check_true(ff_mob_specs[chaner].id == 750 && ff_mob_specs[chaner].level == 15);
    test_check_true(cstr_equal(ff_mob_specs[mushpang].name, "Small Mushpang"));
  }
  lane_sync();
  ft_run(s, 60);
  // setup: a level-14 Vagrant with its points unspent and both helmets in the bag
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 14;
    ecs_component_get_mut(s->sw, e, FfProgress)->stat_points = 26;
    FfPurse *u = ecs_component_get_mut(s->sw, e, FfPurse);
    ff_slots_add(ff_town_bag(u), helmet, 1, (i32)ff_item_prop(helmet)->endurance);
    ff_slots_add(ff_town_bag(u), other, 1, (i32)ff_item_prop(other)->endurance);
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Elic", bftrn) == FF_TID_QUEST_CONDITION);
  // setup: level 15 with its two points and 5 STA spent, the pools full
  if (is_main_thread()) {
    test_check_true(fj_state(ft_log(s, 0), bftrn) < 0);
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    c->level = 15, g->sta = 20, g->stat_points = 23;
    ff_town_pools(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
  }
  lane_sync();
  // BFTRN: ten Small Aibatts, paid 1500 at Elic
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Elic", bftrn) == 0);
  for (u32 n = 0; n < 9; ++n) fj_kill(s, 0, aibatt);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Elic", bftrn) == FF_TID_QUEST_CONDITION);
  fj_kill(s, 0, aibatt);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Elic", bftrn) == 0);
  if (is_main_thread()) test_check_true(ft_quest_done(ft_log(s, 0), bftrn) && FT_SERVER(s, 0, FfPurse)->penya == 1500);
  lane_sync();
  // TRN1: each Small Mushpang kill drops a Forform into the bag (QuestItem at 3e9 of 3e9); Maki takes five
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Elic", trn1) == 0);
  for (u32 n = 0; n < 4; ++n) fj_kill(s, 0, mushpang);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Maki", trn1) == FF_TID_QUEST_CONDITION);
  fj_kill(s, 0, mushpang);
  if (is_main_thread()) test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), forform) == 5);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Maki", trn1) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), trn1) && !ft_bag_count(u, forform) && u->penya == 3000);
  }
  lane_sync();
  // TRN2: Maki to Goripeg, who hands over the Label of Technique and 1500
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Maki", trn2) == 0);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Goripeg", trn2) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), trn2) && ft_bag_count(u, label) == 1 && u->penya == 4500);
  }
  lane_sync();
  // TRN3: Kidmen refuses before Chaner falls
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_Goripeg", trn3) == 0);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Kidmen", trn3) == FF_TID_QUEST_CONDITION);
  fj_kill(s, 0, chaner);
  if (is_main_thread()) {
    test_check_true(ft_kills(ft_log(s, 0), trn3) == 1 && FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_VAGRANT);
    FfPlay vagrant = fj_sheet(s, 0);
    test_check_true(ff_play_base_job(&vagrant) && !ff_npc_menu_shown(FF_MMI_ARENA_ENTER, ff_play_base_job(&vagrant)));
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    points = g->skill_points;
    // setup: the pools full and the recovery clock held; 20 STA gives the Vagrant 317 / 71 / 51
    ff_town_pools(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    ecs_component_get_mut(s->sw, e, FfAvatar)->recovery_at = 1000000;
    test_check_true(c->max_hp == 317 && c->hp == 317 && g->mp == 71 && g->fp == 51);
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_Kidmen", trn3) == 0);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), trn3) && !ft_bag_count(u, label));
    static const char *const rewards[4] = {"II_SYS_SYS_SCR_RECCURENCE", "II_CHR_FOO_COO_BULLHAMS", "II_CHR_REF_REF_HOLD",
                                           "II_CHR_SYS_SCR_ACTIVITION"};
    for (u32 n = 0; n < 4; ++n) test_check_true(ft_bag_count(u, ff_item_id((CString)rewards[n])) == 1);
    // ChangeJob(3), InitStat: four stats of 15 and 28 points; +60 skill points from TRN3
    test_check_true(c->job == FF_JOB_ASSIST && c->level == 15 && g->skill_points == points + 60);
    test_check_true(g->str == 15 && g->sta == 15 && g->dex == 15 && g->intl == 15 && g->stat_points == 28);
    // propJob's Assist row: HP 1.4, MP 1.3, FP 0.6 give 284 / 236 / 81; the pools stay where they were
    i32 hp, mp, fp;
    fj_maxima(s, 0, &hp, &mp, &fp);
    test_check_true(hp == 284 && mp == 236 && fp == 81 && c->max_hp == 284);
    test_check_true(c->hp == 317 && g->mp == 71 && g->fp == 51);
    // the Wooden Sword it still holds (3-4) swings with SWD 4.5 and the sword's constants: (15 - 12) x 4.5 + 15 x 1.1 = 30
    FfFighter f = ff_town_gear_fighter(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    test_check_true(f.hand.weapon_type == FF_WT_MELEE_SWD && f.weapon_min == 3 && f.weapon_max == 4);
    test_check_true(ff_fighter_weapon_atk(&f) == 30);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->job == FF_JOB_ASSIST && FT_CLIENT(s, 0, FfCharacter)->hp == 317);
    // the status window over the gear it wears: 2 x 3-4 + 30 (GetHitMinMax, MoverAttack.cpp:424-438)
    FfPlay sheet = fj_sheet(s, 0);
    test_check_true(cstr_equal(ff_play_job(&sheet)->symbol, "JOB_ASSIST") && !sheet.assist);
    test_check_true(sheet.weapon_id == sword && sheet.attack_min == 36 && sheet.attack_max == 38);
    // Ray's Arena entry is for a job past the base one, the promoted Assist's (WndWorld.cpp:6671-6676)
    i32 ray = ft_npc("MaFl_Ray");
    b32 arena = false;
    for (u32 m = 0; ray >= 0 && m < ff_npcs[ray].menu_count; ++m)
      arena = arena || ff_npc_menus[ff_npcs[ray].first_menu + m].id == FF_MMI_ARENA_ENTER;
    test_check_true(arena && !ff_play_base_job(&sheet) && ff_npc_menu_shown(FF_MMI_ARENA_ENTER, ff_play_base_job(&sheet)));
  }
  lane_sync();
  // its basic swing starts at the Assist's attack speed 70 with the sword's 0.085, on the wire: A = int(70 + 0.085 x
  // (4 x 15 + 15 / 8) - 3) = 72, 50 / 128 / 2 + 0.64 (GetAttackSpeed, MoverAttack.cpp:156-189)
  fj_kill(s, 0, aibatt);
  if (is_main_thread()) {
    const FfStride *t = &s->c[0].view.said.stride;
    test_check_true(t->swings > 0 && t->started_speed[(t->swings - 1) % FF_TOWN_SWINGS] == 50.0f / 128.0f / 2.0f + .64f);
    // setup: attack mode over and the recovery clock held again, which the swing pushed (Mover.cpp:8384-8405)
    FfAvatar *a = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfAvatar);
    a->atk_cnt = 0, a->recovery_at = 1000000;
  }
  lane_sync();
  if (is_main_thread()) {
    // the Mercenary helmet is refused (IsInteriorityJob), the Assist's worn
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), other), 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), other) == 1);
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_CANNOT_EQUIP);
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), helmet), 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfGear)->item[ff_item_prop(helmet)->parts] == helmet);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 317 && FT_SERVER(s, 0, FfCharacter)->max_hp == 284);
  }
  lane_sync();
  // the same Assist changes only its hand (GetActiveHandItemProp, Mover.cpp:2930-2954; GetWeaponATK,
  // MoverAttack.cpp:371-404; propJob.inc:6; propItem.txt:218,382,518): an Overam knuckle, 2 x 40-42 + (15 - 10) x 5.0 +
  // 15 x 1.2 = 123-127; a Plim cheerstick, 2 x 40-42 + (15 - 10) x 3.0 + 15 x 1.3 = 114-118; nothing, II_WEA_HAN_HAND's
  // 1-2 as a staff, 2 x 1-2 + (15 - 10) x 0.8 + 15 x 1.1 = 22-24; the Wooden Sword again, 36-38
  if (is_main_thread()) {
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    ff_slots_add(ff_town_bag(u), overam, 1, (i32)ff_item_prop(overam)->endurance);
    ff_slots_add(ff_town_bag(u), plim, 1, (i32)ff_item_prop(plim)->endurance);
  }
  lane_sync();
  {
    const struct { u32 item; i32 type, ability_min, lo, hi; } hold[] = {
      {overam, FF_WT_MELEE_KNUCKLE, 40, 123, 127}, {plim, FF_WT_MELEE_STICK, 40, 114, 118},
      {0, FF_WT_MELEE_STAFF, 1, 22, 24}, {sword, FF_WT_MELEE_SWD, 3, 36, 38},
    };
    for (u32 n = 0; n < ARRAY_SIZE(hold); ++n) {
      fj_hold(s, 0, hold[n].item);
      if (is_main_thread()) {
        const FfGear *gear = FT_SERVER(s, 0, FfGear);
        FfFighter f = ff_town_gear_fighter(FT_SERVER(s, 0, FfCharacter), FT_SERVER(s, 0, FfProgress), gear, FT_SERVER(s, 0, FfBuffs));
        FfPlay sheet = fj_sheet(s, 0);
        test_check_true(gear->item[FF_PARTS_RWEAPON] == hold[n].item && FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_ASSIST);
        test_check_true(f.hand.weapon_type == hold[n].type && f.weapon_min == hold[n].ability_min);
        test_check_true(2 * f.weapon_min + ff_fighter_weapon_atk(&f) == hold[n].lo);
        test_check_true(sheet.weapon_id == hold[n].item && sheet.attack_min == hold[n].lo && sheet.attack_max == hold[n].hi);
      }
      lane_sync();
    }
  }
  // the hand's own skill bonus reaches the skill range, an equipped weapon's only (MoverAttack.cpp:1517-1525): a Mile
  // staff's 6 (propItem.txt II_WEA_STA_MILE) lifts Clean Hit's level-1 floor by (5 x 6 x 17) / 13 against the same
  // ability held bare. Setup: the staff is a Magician's, set straight into a copy of the gear for the formula only
  if (is_main_thread()) {
    const FfItemProp *mile = ff_item_prop(ff_item_id("II_WEA_STA_MILE"));
    test_check_true(mile && mile->add_skill_min == 6 && mile->add_skill_max == 6);
    FfGear gear = *FT_SERVER(s, 0, FfGear);
    gear.item[FF_PARTS_RWEAPON] = mile ? mile->id : 0;
    FfFighter staff = ff_town_gear_fighter(FT_SERVER(s, 0, FfCharacter), FT_SERVER(s, 0, FfProgress), &gear, FT_SERVER(s, 0, FfBuffs));
    gear.item[FF_PARTS_RWEAPON] = 0;
    FfFighter bare = ff_town_gear_fighter(FT_SERVER(s, 0, FfCharacter), FT_SERVER(s, 0, FfProgress), &gear, FT_SERVER(s, 0, FfBuffs));
    test_check_true(staff.hand.add_skill_min == 6 && staff.hand.add_skill_max == 6 && !bare.hand.add_skill_min);
    test_check_true(bare.weapon_min == 1 && bare.hand.speed == ff_item_prop(FF_II_WEA_HAN_HAND)->attack_speed);
    FfSkillSpec clean = ff_combat_skill_at(&ff_skill_specs[0], 1);
    i32 lo, hi, plain_lo, plain_hi;
    ff_combat_skill_range(&staff, &clean, &lo, &hi);
    staff.hand.add_skill_min = staff.hand.add_skill_max = 0;
    ff_combat_skill_range(&staff, &clean, &plain_lo, &plain_hi);
    test_check_true(clean.rank == 1 && lo > plain_lo && hi > plain_hi);
    i32 str = ff_fighter_stat(&staff, 0), ref = (i32)(clean.refer / 10.f * str + str / 50.f);
    test_check_true(lo == ((mile->ability_min + 5 * (clean.min + 6) + ref - 20) * 17) / 13);
  }
  lane_sync();
  // five of the refunded points on STA: HP 338 at most, and the Assist's DEF factor 1.2 gives the core
  // (2 x 15 + 20 / 2) / 2.8 - 4 + 6 x 1.2 = 17 where the Vagrant's 1.0 gives 16 (CalcDefenseCore, MoverAttack.cpp:573);
  // the worn boots, gauntlets, suit and Assist helmet add 4-5, 5-7, 8-10 and 51-53 (propItem.txt:40,241,564,878),
  // 17 + (68 + (75 - 68) / 2) / 4 = 34 on the sheet (SumEquipDefenseAbility, MoverParam.cpp:1919-1946)
  ft_ask(s, 0, FF_REQ_STATS, 0, 5, 0, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->sta == 20 && g->stat_points == 23 && c->max_hp == 338 && c->hp == 317);
    FfPlay sheet = fj_sheet(s, 0);
    test_check_true(sheet.max_hp == 338 && sheet.armor_min == 68 && sheet.armor_max == 75 && sheet.defense == 34);
    FfPlay core = sheet;
    core.armor_min = core.armor_max = core.adj_def = 0;
    test_check_true(ff_play_defense(&core) == 17);
    // setup: the pools full, so no recovery after the restart can move them
    EcsEntity e = ft_avatar(s, 0);
    FfCharacter *cm = ecs_component_get_mut(s->sw, e, FfCharacter);
    FfProgress *gm = ecs_component_get_mut(s->sw, e, FfProgress);
    ff_town_pools(cm, gm, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
    ecs_component_get_mut(s->sw, e, FfAvatar)->save_dirty = true;
    kept[0] = cm->hp, kept[1] = gm->mp, kept[2] = gm->fp, kept[3] = FT_SERVER(s, 0, FfPurse)->penya;
    test_check_true(kept[0] == 338 && kept[1] == 236 && kept[2] == 102 && kept[3] == 4500);
  }
  lane_sync();
  ft_run(s, 10);
  // the server stops and starts again on the roster file
  ft_leave(s, 0);
  if (is_main_thread()) {
    ft_destroy(s);
    s = ft_create(path);
    ft_client_open(s, 0, 3002u, 0x3001ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(c->job == FF_JOB_ASSIST && c->level == 15 && c->max_hp == 338);
    test_check_true(g->str == 15 && g->sta == 20 && g->stat_points == 23 && g->skill_points == points + 60);
    test_check_true(c->hp == kept[0] && g->mp == kept[1] && g->fp == kept[2] && u->penya == kept[3]);
    test_check_true(FT_SERVER(s, 0, FfGear)->item[ff_item_prop(helmet)->parts] == helmet && ft_quest_done(ft_log(s, 0), trn3));
    test_check_true(ft_bag_count(u, ff_item_id("II_CHR_REF_REF_HOLD")) == 1 && ft_bag_count(u, other) == 1);
    FfPlay sheet = fj_sheet(s, 0);
    test_check_true(cstr_equal(ff_play_job(&sheet)->symbol, "JOB_ASSIST") && sheet.defense == 34);
    test_check_true(sheet.weapon_id == sword && sheet.attack_min == 36 && sheet.attack_max == 38);
    ft_destroy(s);
    ft_roster_clear(path);
  }
  lane_sync();
}

// ---------- ASA-30: Mikyel's Quest Office (2000, 2003-2007) and Ssotta's Doridori Sushi (128) ----------

void test_ff_town_uphill_drop(void) {
  local_shared FtSim *s;
  local_shared u32 low, high, item;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3501u, 0x3501ull);
    item = ff_item_id("II_GEN_GEM_GEM_POPORAM");
    test_check_true(item != 0);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    FfTownCtx x = {.world = s->sw, .ground = ecs_resource_get_mut(s->sw, FfTownGround), .now = (f32)ft_server_now(s), .tick = fm_tick(s)};
    x.ground->next_serial = 299;
    FfGround drop = {.item = item, .amount = 1, .owner = ft_avatar(s, 0), .mob = true, .pos = {6784, 100, -3700.77f}};
    low = ff_town_drop(&x, drop, true);
    v3 at = ft_ground(s->sw, low)->pos;
    f32 land = 0;
    test_check_true(flyff_world_land_height(at.x, at.z, &land) && land > drop.pos.y + 2 && at.y == land);
    fm_place(s, 0, at);
    drop.pos = (v3){at.x, 110, at.z};
    high = ff_town_drop(&x, drop, false);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfGround *seen = ft_ground(s->c[0].w, low), *raised = ft_ground(s->c[0].w, high);
    test_check_true(seen && seen->pos.y == ft_ground(s->sw, low)->pos.y);
    test_check_true(raised && raised->pos.y == 110 && ft_ground(s->sw, high)->pos.y == 110);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_PICKUP, high, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_ground(s->sw, high) && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), item) == 0);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_PICKUP, low, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!ft_ground(s->sw, low) && !ft_ground(s->c[0].w, low));
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), item) == 1 && ft_bag_count(FT_CLIENT(s, 0, FfPurse), item) == 1);
    ft_destroy(s);
  }
  lane_sync();
}

// main lane: the serial of a drop of the item lying in the world, client k's own if mine, else anyone's; 0 when none
hz_internal u32 fo_ground_of(FtSim *s, u32 k, u32 item, b32 mine) {
  u32 serial = 0;
  EcsEntity avatar = ft_avatar(s, k);
  ecs_query_foreach(ecs_query(s->sw, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].serial && g[i].item == item && (!mine || g[i].owner == avatar)) serial = g[i].serial;
  }
  return serial;
}

// every lane: client k kills one mob of that spec as fj_kill does, its bag count of the item before in *before. Setup:
// the revival guard held over the collector, so the movers its kills and pickups walk it past never land a hit on it
// (m_nDead, DPSrvr.cpp:1086); the drops, not its survival, are under test; every one of the spec's spawns killed, it
// waits out the respawn (rgn_time) for the next
hz_internal void fo_kill(FtSim *s, u32 k, i32 spec, u32 item, i32 *before) {
  if (is_main_thread())
    ecs_component_get_mut(s->sw, ft_avatar(s, k), FfAvatar)->guard_until = (u32)fm_tick(s) + 60u * 60u;
  lane_sync();
  for (u32 t = 0; t < 120; ++t) {
    local_shared b32 alive;
    if (is_main_thread()) alive = ft_mob(s, (u32)spec, FT_SERVER(s, k, FfBody)->pos) >= 0;
    lane_sync();
    if (alive) break;
    ft_run(s, 60);
  }
  if (is_main_thread()) *before = ft_bag_count(FT_SERVER(s, k, FfPurse), item);
  lane_sync();
  fj_kill(s, k, spec);
}

// main lane: the collection reached want exactly, or says which spec and item it never got there with
hz_internal void fo_reached(FtSim *s, u32 k, i32 spec, u32 item, i32 want, u32 kills) {
  i32 have = ft_bag_count(FT_SERVER(s, k, FfPurse), item);
  if (have != want)
    log_error("Flaris office: % of item % held, % wanted, after % kills of spec %", fmt_i32(have), fmt_u32(item),
              fmt_i32(want), fmt_u32(kills), fmt_i32(spec));
  test_check_true(have == want);
}

// every lane: a DropItem's route (Mover.cpp:7740-7747, 7810-7832). Client k kills mobs of that spec until its bag holds
// want of the item; a kill leaves the bag as it was, and each of its own drops of the item lying in the world goes
// into the bag only when it picks that one up, the drop gone and the bag up by its amount. Returns the kills
hz_internal u32 fo_ground(FtSim *s, u32 k, i32 spec, u32 item, i32 want, u32 max) {
  local_shared i32 before;
  local_shared b32 done;
  u32 kills = 0;
  for (; kills < max; ++kills) {
    if (is_main_thread()) done = ft_bag_count(FT_SERVER(s, k, FfPurse), item) >= want;
    lane_sync();
    if (done) break;
    fo_kill(s, k, spec, item, &before);
    if (is_main_thread()) test_check_true(ft_bag_count(FT_SERVER(s, k, FfPurse), item) == before);
    lane_sync();
    for (u32 n = 0; n < 8; ++n) {
      local_shared u32 serial;
      local_shared i32 amount;
      if (is_main_thread()) {
        before = ft_bag_count(FT_SERVER(s, k, FfPurse), item);
        serial = before < want ? fo_ground_of(s, k, item, true) : 0;
        amount = serial ? ft_ground_mut(s, serial)->amount : 0;
        if (serial) fm_place(s, k, ft_ground_mut(s, serial)->pos);
      }
      lane_sync();
      if (!serial) break;
      ft_pickup_at(s, k, serial, 300);
      if (is_main_thread())
        test_check_true(!ft_ground_mut(s, serial) && ft_bag_count(FT_SERVER(s, k, FfPurse), item) == before + amount);
      lane_sync();
    }
  }
  if (is_main_thread()) fo_reached(s, k, spec, item, want, kills);
  lane_sync();
  return kills;
}

// every lane: a solo QuestItem's route with room in the bag (Mover.cpp:7499-7529). Client k kills mobs of that spec,
// picking nothing up, until its bag holds want of the item; each kill puts it straight in the bag and never on the
// ground. Returns the kills
hz_internal u32 fo_granted(FtSim *s, u32 k, i32 spec, u32 item, i32 want, u32 max) {
  local_shared i32 before;
  local_shared b32 done;
  u32 kills = 0;
  for (; kills < max; ++kills) {
    if (is_main_thread()) done = ft_bag_count(FT_SERVER(s, k, FfPurse), item) >= want;
    lane_sync();
    if (done) break;
    fo_kill(s, k, spec, item, &before);
    ft_run(s, 10);
    if (is_main_thread()) {
      i32 have = ft_bag_count(FT_SERVER(s, k, FfPurse), item);
      test_check_true(!fo_ground_of(s, k, item, false) && (have == before || have == before + 1));
    }
    lane_sync();
  }
  if (is_main_thread()) fo_reached(s, k, spec, item, want, kills);
  lane_sync();
  return kills;
}

// main lane, setup: client k's character at that level with no experience toward the next
hz_internal void fo_level(FtSim *s, u32 k, i32 level) {
  EcsEntity e = ft_avatar(s, k);
  FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
  FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
  c->level = level, g->xp = 0;
  ff_town_pools(c, g, FT_SERVER(s, k, FfGear), FT_SERVER(s, k, FfBuffs));
}

// Mikyel's request box (propQuest-RequestBox.inc): each is refused one level under its SetBeginCondLevel floor and,
// where the job's cap reaches it, one over its ceiling; begun at the floor, refused one item short, then turned in for
// its SetEndRewardGold, SetEndRewardExp and SetEndRewardItem with the items removed. Every item is a propMoverEx DropItem
// row lying on the ground after real kills of the mover that drops it until it is picked up. 2007 (levels 15-19, any
// first job; RequestBox.inc:689-698) runs as a level-15 Vagrant, whose experience is held at 0 (MoverParam.cpp:
// 1171-1177) though the Fouth arrive, and as a Mercenary, refused at 20 and paid its 1200 EXP
void test_ff_town_office_quests(void) {
  static const struct {
    u32 quest;
    const char *item;
    u32 mover;
    i32 want, lo, hi, gold, exp;
    const char *reward;
    i32 reward_count, job;
    u32 client;
  } office[] = {
    {2000, "II_GEN_GEM_GEM_CHUPIM", 28, 5, 7, 11, 3500, 70, NULL, 0, FF_JOB_VAGRANT, 0},        // Small Pukepuke, 3e8 of 3e9
    {2003, "II_GEN_GEM_GEM_PEAKYRIND", 524, 7, 8, 11, 4000, 70, NULL, 0, FF_JOB_VAGRANT, 0},    // Small Peakyturtle, 3e8
    {2004, "II_GEN_GEM_GEM_MOP", 88, 7, 9, 11, 4500, 202, NULL, 0, FF_JOB_VAGRANT, 0},          // Urchin Demian, 3e8
    {2005, "II_GEN_GEM_GEM_POPORAM", 32, 10, 11, 13, 5500, 194, NULL, 0, FF_JOB_VAGRANT, 0},    // Small Doridoma, 3e8
    {2006, "II_GEN_GEM_GEM_SLAIN", 36, 10, 13, 15, 0, 1064, "II_GEN_POT_DRI_VITAL400", 20, FF_JOB_VAGRANT, 0}, // Young Lawolf, 3e8
    {2007, "II_GEN_GEM_GEM_TARINROOT", 60, 12, 15, 19, 0, 1200, "II_GEN_REF_REF_FOUTH", 20, FF_JOB_MERCENARY, 0}, // 1st Class Fefern, 3e8
    {2007, "II_GEN_GEM_GEM_TARINROOT", 60, 12, 15, 19, 0, 0, "II_GEN_REF_REF_FOUTH", 20, FF_JOB_VAGRANT, 1},
  };
  local_shared FtSim *s;
  local_shared b32 ready;
  local_shared i32 penya, reward_before;
  local_shared u32 item;
  local_shared i32 spec;
  if (is_main_thread()) {
    // the private profile's level table must reach level 20 before any row of it is read
    ready = FF_LEVEL_SPEC_COUNT > 20;
    for (u32 i = 0; ready && i < ARRAY_SIZE(office); ++i) {
      ready = ready && ft_spec(office[i].mover) < FF_MOB_SPEC_COUNT && ff_quest_prop(office[i].quest) &&
              ff_item_id((CString)office[i].item);
      // the reward EXP alone never reaches the next level, so it lands whole
      ready = ready && ff_level_specs[office[i].lo + 1].xp > office[i].exp;
      // the level table reaches one over the ceiling wherever the job's cap does (the Mercenary's 20 for 2007)
      i32 cap = office[i].job == FF_JOB_VAGRANT ? 15 : 60;
      ready = ready && (office[i].hi + 1 > cap || office[i].hi + 1 < FF_LEVEL_SPEC_COUNT);
    }
    // the private profile must list every mover above and its level table reach level 20
    test_check_true(ready);
    if (ready) {
      s = ft_create(NULL);
      ft_client_open(s, 0, 3003u, 0x3003ull);
      ft_client_open(s, 1, 3005u, 0x3005ull);
    }
  }
  lane_sync();
  if (!ready) return;
  ft_run(s, 60);
  for (u32 i = 0; i < ARRAY_SIZE(office); ++i) {
    u32 k = office[i].client;
    i32 cap = office[i].job == FF_JOB_VAGRANT ? 15 : 60;
    if (is_main_thread()) {
      item = ff_item_id((CString)office[i].item), spec = (i32)ft_spec(office[i].mover);
      ecs_component_get_mut(s->sw, ft_avatar(s, k), FfCharacter)->job = office[i].job;
      fo_level(s, k, office[i].lo - 1);
    }
    lane_sync();
    test_check_true(fj_quest(s, k, FF_REQ_QUEST_BEGIN, "MaFl_Mikyel", office[i].quest) == FF_TID_QUEST_CONDITION);
    if (office[i].hi + 1 <= cap) {
      if (is_main_thread()) fo_level(s, k, office[i].hi + 1);
      lane_sync();
      test_check_true(fj_quest(s, k, FF_REQ_QUEST_BEGIN, "MaFl_Mikyel", office[i].quest) == FF_TID_QUEST_CONDITION);
    }
    if (is_main_thread()) {
      test_check_true(fj_state(ft_log(s, k), office[i].quest) < 0);
      fo_level(s, k, office[i].lo);
    }
    lane_sync();
    test_check_true(fj_quest(s, k, FF_REQ_QUEST_BEGIN, "MaFl_Mikyel", office[i].quest) == 0);
    u32 kills = fo_ground(s, k, spec, item, office[i].want - 1, 400);
    test_check_true(fj_quest(s, k, FF_REQ_QUEST_END, "MaFl_Mikyel", office[i].quest) == FF_TID_QUEST_CONDITION);
    kills += fo_ground(s, k, spec, item, office[i].want, 400);
    if (is_main_thread()) {
      const FfPurse *u = FT_SERVER(s, k, FfPurse);
      log_info("Flaris office %: % of % after % kills", fmt_u32(office[i].quest), fmt_i32(office[i].want),
               fmt_cstr(office[i].item), fmt_u32(kills));
      // setup: the turn-in level and no experience, so the reward is the only EXP and never levels
      EcsEntity e = ft_avatar(s, k);
      ecs_component_get_mut(s->sw, e, FfCharacter)->level = office[i].lo;
      ecs_component_get_mut(s->sw, e, FfProgress)->xp = 0;
      penya = u->penya;
      reward_before = office[i].reward ? ft_bag_count(u, ff_item_id((CString)office[i].reward)) : 0;
    }
    lane_sync();
    test_check_true(fj_quest(s, k, FF_REQ_QUEST_END, "MaFl_Mikyel", office[i].quest) == 0);
    if (is_main_thread()) {
      const FfPurse *u = FT_SERVER(s, k, FfPurse);
      const FfProgress *g = FT_SERVER(s, k, FfProgress);
      test_check_true(ft_quest_done(ft_log(s, k), office[i].quest) && !ft_bag_count(u, item));
      test_check_true(u->penya == penya + office[i].gold && g->xp == office[i].exp);
      test_check_true(FT_SERVER(s, k, FfCharacter)->level == office[i].lo);
      if (office[i].reward)
        test_check_true(ft_bag_count(u, ff_item_id((CString)office[i].reward)) == reward_before + office[i].reward_count);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// main lane: the quest's kill counter in that slot, -1 when it is not in the log
hz_internal i32 fo_kills(const FfQuestLog *l, u32 quest, u32 slot) {
  for (u32 i = 0; i < l->count; ++i)
    if (l->id[i] == quest) return slot ? l->kills1[i] : l->kills0[i];
  return -1;
}

// QUEST_DORIVINIG (propQuest.inc:11940-11953): Ssotta's level-10-to-15 collect, refused at level 9; each Small Doridoma
// kill puts a Dorirind straight into the bag at 1e9 of 3e9 and each Captain Mushpang a Liquid Mush at 8.5e8 while it
// runs (QuestItem, Mover.cpp:7499-7529), and Ssotta takes 12 and 5 only once each mover's own kill counter reached its
// one, for five Doridori Sushi
void test_ff_town_dorivinig(void) {
  local_shared FtSim *s;
  local_shared u32 quest, rind, mush, sushi;
  local_shared i32 doridoma, captain;
  local_shared b32 ready;
  if (is_main_thread()) {
    quest = ff_quest_id("QUEST_DORIVINIG");
    const FfQuestProp *q = quest ? ff_quest_prop(quest) : NULL;
    // MI_DORIDOMA1 and MI_MUSHPANG3 (defineObj.h), which the private profile must list
    doridoma = fj_spec(32), captain = fj_spec(98);
    rind = ff_item_id("II_SYS_SYS_QUE_DORIRIND"), mush = ff_item_id("II_SYS_SYS_QUE_LIQMUSH");
    sushi = ff_item_id("II_GEN_FOO_COO_DORIVINIG");
    ready = quest == 128 && q && doridoma >= 0 && captain >= 0 && rind && mush && sushi;
    test_check_true(ready);
    ready = ready && q->kill_npc[0] == 32 && q->kill_num[0] == 1 && q->kill_npc[1] == 98 && q->kill_num[1] == 1;
    test_check_true(ready);
    if (ready) {
      s = ft_create(NULL);
      ft_client_open(s, 0, 3004u, 0x3004ull);
    }
  }
  lane_sync();
  if (!ready) return;
  ft_run(s, 60);
  if (is_main_thread()) fo_level(s, 0, 9);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_SsoTta", quest) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) fo_level(s, 0, 10);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, "MaFl_SsoTta", quest) == 0);
  u32 kills = fo_granted(s, 0, doridoma, rind, 12, 400);
  if (is_main_thread()) {
    test_check_true(fo_kills(ft_log(s, 0), quest, 0) == 1 && fo_kills(ft_log(s, 0), quest, 1) == 0);
    // setup: five mushes set into the bag, so only the Captain Mushpang counter stands short
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    ff_slots_add(ff_town_bag(u), mush, 5, (i32)ff_item_prop(mush)->endurance);
    test_check_true(ft_bag_count(u, mush) == 5);
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_SsoTta", quest) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) {
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    test_check_true(ft_bag_count(u, rind) == 12 && ft_bag_count(u, mush) == 5);
    // setup: those five taken back out, so the kills below bring every mush
    ff_slots_take(ff_town_bag(u), (u32)ft_bag_slot(u, mush), 5);
    test_check_true(!ft_bag_count(u, mush));
  }
  lane_sync();
  kills += fo_granted(s, 0, captain, mush, 5, 400);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_bag_count(u, rind) == 12 && ft_bag_count(u, mush) == 5);
    test_check_true(fo_kills(ft_log(s, 0), quest, 0) == 1 && fo_kills(ft_log(s, 0), quest, 1) == 1);
    log_info("Flaris Doridori Sushi: 12 rinds and 5 mushes after % kills", fmt_u32(kills));
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, "MaFl_SsoTta", quest) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), quest) && !ft_bag_count(u, rind) && !ft_bag_count(u, mush));
    test_check_true(ft_bag_count(u, sushi) == 5);
    ft_destroy(s);
  }
  lane_sync();
}

#define FW_SLOTS 32 // more than the items of one row that ever lie at once here

// main lane: the server's OT_ITEM respawn row of the item, -1 without one
hz_internal i32 fw_row(FtSim *s, u32 item) {
  const FfTownItems *ts = ecs_resource_get(s->sw, FfTownItems);
  for (u32 k = 0; k < ts->row_count; ++k)
    if (ts->rows[k].item == item) return (i32)k;
  return -1;
}

// main lane: up to max serials of the item lying in world w, as that world's FfGround ghosts show them
hz_internal u32 fw_lying(EcsWorld *w, u32 item, u32 *out, u32 max) {
  u32 n = 0;
  ecs_query_foreach(ecs_query(w, EcsIn(FfGround)), it) {
    const FfGround *g = ecs_iter_get_component(&it, FfGround, 0);
    for (i32 i = 0; i < it.count; i++)
      if (g[i].serial && g[i].item == item && n < max) out[n++] = g[i].serial;
  }
  return n;
}

// main lane: the row's GenResPoint pool lies in its rect, left/top inclusive, on cells neither NOWALK nor NOMOVE; and
// every one of its items on the server's ground is the client's ghost too, one of the item, unheld, unowned and no
// death's, at a pool point at the height GetUnderHeight and AddObj give it
hz_internal void fw_check_row(FtSim *s, u32 k, u32 item) {
  local_shared u32 serial[FW_SLOTS];
  const FfTownItems *ts = ecs_resource_get(s->sw, FfTownItems);
  const FfItemSpawnSpec *g = &ts->rows[k];
  const i32 *pool = ts->point + 2 * FF_TOWN_RESPOINTS * k;
  test_check_true(g->item == item && ts->loaded[k]);
  for (u32 p = 0; p < FF_TOWN_RESPOINTS; ++p) {
    i32 x = pool[2 * p], z = pool[2 * p + 1];
    test_check_true(x >= (i32)g->xmin && x < (i32)g->xmax && z >= (i32)-g->zmax && z < (i32)-g->zmin);
    u32 attr = flyff_world_attribute((f32)x, -(f32)z);
    test_check_true(attr != FF_ATTR_NOWALK && attr != FF_ATTR_NOMOVE);
  }
  u32 n = fw_lying(s->sw, item, serial, FW_SLOTS);
  for (u32 i = 0; i < n; ++i) {
    const FfGround *on = ft_ground(s->sw, serial[i]), *seen = ft_ground(s->c[0].w, serial[i]);
    test_check_true(on && seen && seen->item == item && seen->amount == 1 && v3_distancesq(seen->pos, on->pos) < 1e-6f);
    test_check_true(on && on->amount == 1 && !on->holder && !on->owner && !on->mob);
    b32 pooled = false;
    for (u32 p = 0; on && p < FF_TOWN_RESPOINTS && !pooled; ++p) {
      v3 rest = ff_town_item_rest(g, pool + 2 * p);
      pooled = on->pos.x == (f32)pool[2 * p] && on->pos.z == -(f32)pool[2 * p + 1] && on->pos.y == rest.y;
    }
    test_check_true(pooled);
  }
}

// every lane: one respawn call of row k forced (setup: m_cbTime run out and m_bHalf as given); returns how many new
// items of it the server laid down, and checks the next wait is m_uTime * [50, 150) / 100 at the unit rebirth rate
hz_internal i32 fw_fire(FtSim *s, u32 k, b32 half) {
  local_shared u32 serial[FW_SLOTS];
  local_shared i32 before, after;
  if (is_main_thread()) {
    FfTownItems *ts = ecs_resource_get_mut(s->sw, FfTownItems);
    before = (i32)fw_lying(s->sw, ts->rows[k].item, serial, FW_SLOTS);
    ts->countdown[k] = 0, ts->half[k] = half;
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfTownItems *ts = ecs_resource_get(s->sw, FfTownItems);
    after = (i32)fw_lying(s->sw, ts->rows[k].item, serial, FW_SLOTS);
    test_check_true(ts->half[k] == !half);
    test_check_true(ts->countdown[k] >= ts->rows[k].seconds * 50 / 100 && ts->countdown[k] <= ts->rows[k].seconds * 149 / 100);
  }
  lane_sync();
  ft_run(s, 30);
  return after - before;
}

// every lane: client k walks to an item it sees on the ground, or is set where it lies (setup), and asks for it; checks
// it left both grounds and is one more in both bags
hz_internal void fw_pick(FtSim *s, u32 k, u32 serial, u32 item, b32 walk) {
  local_shared v3 at;
  local_shared i32 had;
  if (is_main_thread()) {
    const FfGround *seen = ft_ground(s->c[k].w, serial);
    test_check_true(seen != NULL);
    at = seen ? seen->pos : (v3){0};
    had = ft_bag_count(FT_SERVER(s, k, FfPurse), item);
  }
  lane_sync();
  if (walk) {
    ft_walk(s, k, at);
  } else {
    if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, k), FfBody)->pos = at;
    lane_sync();
    ft_run(s, 10);
  }
  ft_ask(s, k, FF_REQ_PICKUP, serial, 0, 0, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(!ft_ground(s->sw, serial) && !ft_ground(s->c[k].w, serial));
    test_check_true(ft_bag_count(FT_SERVER(s, k, FfPurse), item) == had + 1);
    test_check_true(ft_bag_count(FT_CLIENT(s, k, FfPurse), item) == had + 1);
  }
  lane_sync();
}

// every lane: client k, set down at row k's spot (setup: the walk out from town is not under test), takes items it sees
// until its bag holds want, walking to the first of each round that rests on the land; a fire with the row empty first
// lays the whole row. Returns the walks
hz_internal u32 fw_gather(FtSim *s, u32 k, u32 row, u32 item, i32 count, i32 want) {
  local_shared u32 serial[FW_SLOTS], n, walk, walks;
  local_shared i32 have;
  if (is_main_thread()) walks = 0;
  if (is_main_thread()) {
    const FfItemSpawnSpec *g = &ecs_resource_get(s->sw, FfTownItems)->rows[row];
    fm_place(s, k, (v3){g->x, g->y, g->z});
  }
  lane_sync();
  ft_run(s, 60);
  for (u32 round = 0; round < 4; ++round) {
    if (is_main_thread()) {
      n = fw_lying(s->c[k].w, item, serial, FW_SLOTS), have = ft_bag_count(FT_SERVER(s, k, FfPurse), item), walk = n;
      for (u32 i = 0; i < n && walk == n; ++i) {
        const FfGround *seen = ft_ground(s->c[k].w, serial[i]);
        f32 land;
        if (seen && flyff_world_land_height(seen->pos.x, seen->pos.z, &land) && seen->pos.y == land) walk = i;
      }
    }
    lane_sync();
    if (have >= want) break;
    if (!n) {
      test_check_true(fw_fire(s, row, false) == count);
      continue;
    }
    if (is_main_thread()) fw_check_row(s, row, item);
    lane_sync();
    for (u32 i = 0; i < n && have < want; ++i) {
      fw_pick(s, k, serial[i], item, i == walk);
      if (is_main_thread()) have = ft_bag_count(FT_SERVER(s, k, FfPurse), item), walks += i == walk;
      lane_sync();
    }
  }
  if (is_main_thread()) test_check_true(ft_bag_count(FT_SERVER(s, k, FfPurse), item) == want);
  lane_sync();
  return walks;
}

typedef struct {
  u32 quest, item;
  CString npc;
  i32 lo, hi, accept, need, count, gold;
  i64 exp;
} FwQuest;

// every lane: a quest refused begin requests that change nothing
hz_internal void fw_refused(FtSim *s, u32 k, const FwQuest *q, u32 op, i32 level) {
  local_shared i32 penya, bag, count;
  local_shared i64 xp;
  if (is_main_thread()) {
    if (level) ecs_component_get_mut(s->sw, ft_avatar(s, k), FfCharacter)->level = level;
    penya = FT_SERVER(s, k, FfPurse)->penya, bag = ft_bag_count(FT_SERVER(s, k, FfPurse), q->item);
    xp = FT_SERVER(s, k, FfProgress)->xp, count = ft_log(s, k)->count;
  }
  lane_sync();
  test_check_true(fj_quest(s, k, op, q->npc, q->quest) == FF_TID_QUEST_CONDITION);
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, k, FfPurse)->penya == penya && ft_bag_count(FT_SERVER(s, k, FfPurse), q->item) == bag);
    test_check_true(FT_SERVER(s, k, FfProgress)->xp == xp && (i32)ft_log(s, k)->count == count &&
                    !ft_quest_done(ft_log(s, k), q->quest));
    test_check_true(op == FF_REQ_QUEST_END ? fj_state(ft_log(s, k), q->quest) >= 0 : fj_state(ft_log(s, k), q->quest) < 0);
    test_check_true(ft_bag_count(FT_CLIENT(s, k, FfPurse), q->item) == bag && FT_CLIENT(s, k, FfPurse)->penya == penya);
  }
  lane_sync();
}

// every lane: refused one level under and one over, begun at q->accept, refused one item short, ended with exactly the
// quest's Penya and EXP and the items gone from both bags and the quest in both logs
hz_internal u32 fw_world_quest(FtSim *s, u32 k, const FwQuest *q) {
  local_shared i32 penya, row;
  u32 walks;
  if (is_main_thread()) {
    row = fw_row(s, q->item);
    test_check_true(row >= 0 && ecs_resource_get(s->sw, FfTownItems)->rows[row].count == q->count);
    ecs_component_get_mut(s->sw, ft_avatar(s, k), FfProgress)->xp = 0;
  }
  lane_sync();
  fw_refused(s, k, q, FF_REQ_QUEST_BEGIN, q->lo - 1);
  fw_refused(s, k, q, FF_REQ_QUEST_BEGIN, q->hi + 1);
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, k), FfCharacter)->level = q->accept;
  lane_sync();
  test_check_true(fj_quest(s, k, FF_REQ_QUEST_BEGIN, q->npc, q->quest) == 0);
  ft_run(s, 30);
  if (is_main_thread()) test_check_true(fj_state(ft_log(s, k), q->quest) >= 0 && fj_state(FT_CLIENT(s, k, FfQuestLog), q->quest) >= 0);
  lane_sync();
  walks = fw_gather(s, k, (u32)row, q->item, q->count, q->need - 1);
  fw_refused(s, k, q, FF_REQ_QUEST_END, 0);
  walks += fw_gather(s, k, (u32)row, q->item, q->count, q->need);
  if (is_main_thread()) penya = FT_SERVER(s, k, FfPurse)->penya;
  lane_sync();
  test_check_true(fj_quest(s, k, FF_REQ_QUEST_END, q->npc, q->quest) == 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_quest_done(ft_log(s, k), q->quest) && fj_state(ft_log(s, k), q->quest) < 0);
    test_check_true(ft_quest_done(FT_CLIENT(s, k, FfQuestLog), q->quest) && fj_state(FT_CLIENT(s, k, FfQuestLog), q->quest) < 0);
    test_check_true(!ft_bag_count(FT_SERVER(s, k, FfPurse), q->item) && !ft_bag_count(FT_CLIENT(s, k, FfPurse), q->item));
    test_check_true(FT_SERVER(s, k, FfPurse)->penya == penya + q->gold && FT_SERVER(s, k, FfProgress)->xp == q->exp);
    test_check_true(FT_CLIENT(s, k, FfPurse)->penya == penya + q->gold && FT_CLIENT(s, k, FfProgress)->xp == q->exp);
    test_check_true(FT_SERVER(s, k, FfCharacter)->level == q->accept);
  }
  lane_sync();
  return walks;
}

// ASA-31: Mikyel's Unknown Situation 1 and 2 (propQuest-RequestBox.inc:183-205, 265-287: Vagrants of levels 7-11, ten
// Unknown Letters or ten Unknown IDs, 3,500 Penya and 70 EXP) and Loyah's QUEST_NEWPETYORN (definequest.h:138,
// propQuest.inc:11745-11763: levels 5-15, one Yorn, 15,000 Penya). No code names their items: each is one OT_ITEM
// respawn row of Madrigal's region file (Respawn.cpp:512-528), halved on load (:241): eight Letters and eight IDs
// every 300 / 2 seconds, one Yorn every 60 / 2. Every item is found from the client's ghosts and walked to
void test_ff_town_world_quest_items(void) {
  local_shared FtSim *s;
  local_shared u32 letter, id, yorn;
  local_shared b32 ready;
  if (is_main_thread()) {
    letter = ff_item_id("II_SYS_SYS_QUE_UNKLETTER"), id = ff_item_id("II_SYS_SYS_QUE_UNKID");
    yorn = ff_item_id("II_SYS_SYS_QUE_YORN");
    test_check_true(letter == 6070 && id == 6071 && yorn == 18164 && ff_quest_id("QUEST_NEWPETYORN") == 126);
    s = ft_create(NULL);
    ecs_resource_get_mut(s->sw, FfTownItems)->row_count = FF_ITEMSPAWN_SPEC_COUNT;
    ft_client_open(s, 0, 3101u, 0x3101ull);
    // the private profile must list the three items, in a window that holds their rows
    ready = fw_row(s, letter) >= 0 && fw_row(s, id) >= 0 && fw_row(s, yorn) >= 0;
    test_check_true(ready);
  }
  lane_sync();
  if (!ready) {
    if (is_main_thread()) ft_destroy(s);
    lane_sync();
    return;
  }
  ft_run(s, 60);
  local_shared u32 wave[FW_SLOTS];
  if (is_main_thread()) {
    const FfTownItems *ts = ecs_resource_get(s->sw, FfTownItems);
    static const u32 rows[3][3] = {{6070, 8, 150}, {6071, 8, 150}, {18164, 1, 30}};
    for (u32 n = 0; n < 3; ++n) {
      const FfItemSpawnSpec *g = &ts->rows[fw_row(s, rows[n][0])];
      test_check_true(g->count == (i32)rows[n][1] && g->seconds == (i32)rows[n][2] && g->item_min == 1 && g->item_max == 1);
      test_check_true(!g->rated && ts->loaded[fw_row(s, rows[n][0])]);
      // the first call fills the whole row
      test_check_true(fw_lying(s->sw, g->item, wave, FW_SLOTS) == rows[n][1]);
    }
  }
  lane_sync();
  local_shared FwQuest q[3];
  if (is_main_thread()) {
    q[0] = (FwQuest){2001, letter, "MaFl_Mikyel", 7, 11, 7, 10, 8, 3500, 70};
    q[1] = (FwQuest){2002, id, "MaFl_Mikyel", 7, 11, 11, 10, 8, 3500, 70};
    q[2] = (FwQuest){126, yorn, "MaFl_Loyah", 5, 15, 15, 1, 1, 15000, 0};
  }
  lane_sync();
  local_shared u32 row, serial[FW_SLOTS], first, at, drop_tick, other, next, n;
  u32 walks = fw_world_quest(s, 0, &q[0]);
  // six Letters of the second wave lie unpicked, and the half call that follows refills to four, so lays none
  if (is_main_thread()) row = (u32)fw_row(s, letter);
  lane_sync();
  test_check_true(fw_fire(s, row, true) == 0);
  walks += fw_world_quest(s, 0, &q[1]);
  walks += fw_world_quest(s, 0, &q[2]);
  // at least one item of every Letter and ID round on the land was walked to
  test_check_true(walks >= 4);
  // the Yorn row, emptied, refills to one, then to its half of none, then to one
  if (is_main_thread()) row = (u32)fw_row(s, yorn);
  lane_sync();
  fw_gather(s, 0, row, yorn, 1, 0);
  if (is_main_thread()) n = fw_lying(s->c[0].w, yorn, serial, FW_SLOTS);
  lane_sync();
  for (u32 i = 0; i < n; ++i) fw_pick(s, 0, serial[i], yorn, false);
  test_check_true(fw_fire(s, row, false) == 1);
  if (is_main_thread()) {
    test_check_true(fw_lying(s->c[0].w, yorn, serial, FW_SLOTS) == 1);
    first = serial[0];
  }
  lane_sync();
  fw_pick(s, 0, first, yorn, false);
  test_check_true(fw_fire(s, row, true) == 0);
  test_check_true(fw_fire(s, row, false) == 1);
  // a Yorn left lying is still on the server ground at exactly its 180th second and gone the tick after
  // (CItem::Process's strict >, Item.cpp:550-555); the row's clock held off meanwhile (setup)
  if (is_main_thread()) {
    test_check_true(fw_lying(s->c[0].w, yorn, serial, FW_SLOTS) == 1);
    first = serial[0];
    FfTownItems *ts = ecs_resource_get_mut(s->sw, FfTownItems);
    ts->countdown[row] = 1000000;
    u32 slot = 0;
    for (u32 k = 0; k < row; ++k) slot += (u32)ts->rows[k].count;
    at = ts->at[slot];
    drop_tick = ft_ground(s->sw, first)->drop_tick;
  }
  lane_sync();
  ft_run_to(s, drop_tick + 180 * 60);
  if (is_main_thread()) test_check_true(ft_tick(s) == drop_tick + 180 * 60 && ft_ground(s->sw, first) && ft_ground(s->c[0].w, first));
  lane_sync();
  ft_run_to(s, drop_tick + 180 * 60 + 1);
  if (is_main_thread()) test_check_true(ft_tick(s) == drop_tick + 180 * 60 + 1 && !ft_ground(s->sw, first));
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(!ft_ground(s->c[0].w, first) && !fw_lying(s->sw, yorn, serial, FW_SLOTS));
    // an unrelated Yorn drop takes the freed registry entry (setup: Penya fills every free entry below it); it is not
    // the row's, so the row's slot stays free
    const FfItemSpawnSpec *g = &ecs_resource_get(s->sw, FfTownItems)->rows[row];
    const FfTownGround *ground = ecs_resource_get(s->sw, FfTownGround);
    u32 below = 0;
    for (u32 i = 0; i < at; ++i) below += !ground->entity.items[i];
    for (u32 i = 0; i < below; ++i) ft_drop(s, (FfGround){.amount = 1, .pos = {g->x, g->y, g->z}});
    other = ft_drop(s, (FfGround){.item = yorn, .amount = 1, .pos = {g->x, g->y, g->z}});
    test_check_true(ecs_component_get(s->sw, ecs_resource_get(s->sw, FfTownGround)->entity.items[at], FfGround)->serial == other);
  }
  lane_sync();
  test_check_true(fw_fire(s, row, false) == 1);
  if (is_main_thread()) {
    test_check_true(fw_lying(s->c[0].w, yorn, serial, FW_SLOTS) == 2 && ft_ground(s->c[0].w, other));
    next = serial[0] == other ? serial[1] : serial[0];
    test_check_true(next != first && next != other && ft_ground(s->sw, next));
    ft_destroy(s);
  }
  lane_sync();
}

// Respawn.cpp:452-486: only region index 0 takes Madrigal's m_fMonsterRebirthRate and m_fMonsterRespawnRate. A copy of
// the Letter row at rebirth 2 and respawn 0.5 lays all eight and waits 75-149 s unrated; rated, it lays 8 x 0.5 and
// waits twice as long, and its half call after gives max / 2 - (max - missing) = 4 - 8, none
void test_ff_town_item_row_rates(void) {
  local_shared FtSim *s;
  local_shared FfItemSpawnSpec copy;
  local_shared b32 ready;
  local_shared u32 serial[FW_SLOTS];
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3102u, 0x3102ull);
    FfTownItems *ts = ecs_resource_get_mut(s->sw, FfTownItems);
    i32 k = -1;
    for (u32 n = 0; n < FF_ITEMSPAWN_SPEC_COUNT; ++n)
      if (ff_itemspawn_specs[n].item == 6070) k = (i32)n;
    ready = k >= 0;
    test_check_true(ready);
    if (ready) {
      copy = ff_itemspawn_specs[k];
      ts->rows = &copy, ts->row_count = 1;
      ts->loaded[0] = ff_town_item_points(&copy, &ts->rng, ts->point);
      *ecs_resource_get_mut(s->sw, FfRates) = (FfRates){.monster_hit = 1, .hitpoint = 1, .aggressive = 0.2f, .respawn = 0.5f, .rebirth = 2};
    }
  }
  lane_sync();
  if (ready) {
    // the server's first call fills the unrated row, unscaled, and waits without the rebirth rate
    ft_run(s, 60);
    if (is_main_thread()) {
      const FfTownItems *ts = ecs_resource_get(s->sw, FfTownItems);
      test_check_true(fw_lying(s->sw, 6070, serial, FW_SLOTS) == 8);
      test_check_true(ts->countdown[0] >= 150 * 50 / 100 - 1 && ts->countdown[0] <= 150 * 149 / 100);
    }
    lane_sync();
    if (is_main_thread()) {
      // setup: the eight cleared off the ground, and the row made index 0
      FfTownGround *g = ecs_resource_get_mut(s->sw, FfTownGround);
      for (u32 i = 0; i < g->entity.len; ++i)
        if (g->entity.items[i]) ecs_entity_destroy(s->sw, g->entity.items[i]), g->entity.items[i] = 0;
      copy.rated = 1;
      FfTownItems *ts = ecs_resource_get_mut(s->sw, FfTownItems);
      ts->countdown[0] = 0, ts->half[0] = false;
    }
    lane_sync();
    ft_run(s, 60);
    if (is_main_thread()) {
      const FfTownItems *ts = ecs_resource_get(s->sw, FfTownItems);
      test_check_true(fw_lying(s->sw, 6070, serial, FW_SLOTS) == 4);
      test_check_true(ts->countdown[0] >= 2 * (150 * 50 / 100) && ts->countdown[0] <= 2 * (150 * 149 / 100));
      ecs_resource_get_mut(s->sw, FfTownItems)->countdown[0] = 0;
    }
    lane_sync();
    ft_run(s, 60);
    if (is_main_thread()) test_check_true(fw_lying(s->sw, 6070, serial, FW_SLOTS) == 4);
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// GetLandHeight written out for the fixture alone (World.cpp:1033-1042; lod.cpp:1205-1224): the four corners of the
// native cell under (x, -z), blended bilinearly
hz_internal f32 fw_land(f32 x, f32 z) {
  f32 u = x / (f32)ff_world_mpu, v = -z / (f32)ff_world_mpu;
  for (u32 n = 0; n < ARRAY_SIZE(ff_world_tiles); ++n) {
    const FlyffTile *t = &ff_world_tiles[n];
    i32 i = (i32)u - t->x * 128, j = (i32)v - t->z * 128;
    if (i < 0 || i >= 128 || j < 0 || j >= 128) continue;
    f32 fx = u - (f32)(i32)u, fz = v - (f32)(i32)v;
    const f32 *h = t->height + j * 129 + i;
    return h[0] * (1 - fx) * (1 - fz) + h[1] * fx * (1 - fz) + h[129] * (1 - fx) * fz + h[130] * fx * fz;
  }
  test_check_true(false);
  return 0;
}

// a respawned item's height at three Flaris points, each against a value that does not come from ff_town_item_rest,
// from a row height metres off it: the row's y is only the drop's origin, one above (Respawn.cpp:597-601), then
// GetUnderHeight and AddObj's land clamp (WorldIntersect.cpp:283-320, World.cpp:405-438). An empty land cell where the
// bilinear land and the cell's walking triangle differ by over a metre takes the bilinear land; the river bridge's deck
// over the 95 m bed holds it at the deck the stride tests stand on; a model face buried under the land is met first and
// clamped up to the land
void test_ff_town_item_rest_heights(void) {
  if (is_main_thread()) {
    f32 land = fw_land(5747, -3189), tri = 0, y = 0;
    test_check_true(flyff_world_height(5747, -3189, &tri) && m_absf(land - tri) > 1);
    FfItemSpawnSpec g = {.y = land + 6};
    test_check_true(!ff_collision_under((v3){5747, g.y + 1, -3189}, FF_COLL_SERVER, &y));
    i32 open[2] = {5747, 3189}, deck[2] = {7066, 3244}, buried[2] = {5803, 3201};
    v3 rest = ff_town_item_rest(&g, open);
    test_check_true(rest.x == 5747 && rest.z == -3189 && m_absf(rest.y - land) < 1e-4f);
    g.y = 104;
    test_check_true(m_absf(fw_land(7066, -3244) - 95) < .5f);
    rest = ff_town_item_rest(&g, deck);
    test_check_true(m_absf(rest.y - 101.0558f) < .01f);
    land = fw_land(5803, -3201);
    g.y = land + 3;
    test_check_true(ff_collision_under((v3){5803, g.y + 1, -3201}, FF_COLL_SERVER, &y) && y < land - 1);
    rest = ff_town_item_rest(&g, buried);
    test_check_true(m_absf(rest.y - land) < 1e-4f);
  }
  lane_sync();
}

// Obj_MaFlPrMarseTorch01.o3d's header box is reversed on X and Z. Both worlds run ff_town_stride on the same keys:
// the authority's sorted box lets the torch's mesh turn the avatar aside, while the client predicting it meets the box
// as Neuz's IsTouchOBB_Line does, never, and walks straight through. Snapshots are held back so each keeps its own walk;
// released, the server's position wins
void test_ff_town_reversed_box_prediction(void) {
  local_shared FtSim *s;
  local_shared v3 start, torch;
  local_shared b32 ready;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3102u, 0x3102ull);
    ready = false;
    // the first such torch with walkable ground three metres either side (the private window holds the Unknown ID
    // row's tile and its torches)
    for (u32 i = 0; i < FF_COLL_INSTANCES && !ready; ++i) {
      const FfCollModel *m = ff_coll_models + ff_coll_instances[i].model;
      torch = ff_coll_instances[i].transform.position;
      ready = m->bound_lo.x > m->bound_hi.x && m->bound_lo.y <= m->bound_hi.y && m->bound_lo.z > m->bound_hi.z;
      for (i32 k = -6; k <= 6 && ready; ++k) ready = flyff_world_attribute(torch.x, torch.z + .5f * (f32)k) == FF_ATTR_NONE;
    }
    start = (v3){torch.x - .1f, 0, torch.z - 3};
    ready = ready && flyff_world_height(start.x, start.z, &start.y);
    test_check_true(ready);
  }
  lane_sync();
  if (!ready) {
    if (is_main_thread()) ft_destroy(s);
    lane_sync();
    return;
  }
  ft_run(s, 60);
  if (is_main_thread()) {
    ft_place(s, 0, start);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfStride)->angle = 0;
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    test_check_true(v3_length(v3_sub(FT_CLIENT(s, 0, FfBody)->pos, start)) < .05f);
    test_check_true(ecs_component_get(s->c[0].w, ft_own(s, 0), NetPredicted) != NULL);
    s->drop_snapshots = true;
    s->c[0].keys = FF_KEY_AHEAD;
  }
  lane_sync();
  ft_run(s, (u32)(6.0f / FT_STEP) + 1);
  if (is_main_thread()) {
    v3 client = FT_CLIENT(s, 0, FfBody)->pos, server = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(client.z > torch.z + 2 && m_absf(client.x - start.x) < .001f);
    test_check_true(server.z < torch.z || m_absf(server.x - start.x) > .05f);
    s->c[0].keys = 0;
    s->drop_snapshots = false;
  }
  lane_sync();
  ft_run(s, 65);
  if (is_main_thread()) {
    v3 server = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(v3_length(v3_sub(FT_CLIENT(s, 0, FfBody)->pos, server)) < .01f);
    ft_destroy(s);
  }
  lane_sync();
}

// Bank requests take any NPC CNpcChecker files under MMI_BANKING within 32 m (IsCloseNpc, npchecker.cpp:56-71; DPSrvr.cpp
// 3198-3227, 3428-3445, 3846-3866), and it files every NPC mover the world adds, a spawned one too, under its
// character's character.inc menus (World.cpp:1443; npchecker.cpp:18-34). So an event NPC is a banker only as
// MaFl_InstantBank is, the one v15 spawns (MoverSkill.cpp:2663-2673); a MaFl_Helper beside the avatar, a slot no NPC
// fills and an invented character are refused, and nothing changes
void test_ff_town_bank_event_npc(void) {
  local_shared FtSim *s;
  local_shared u32 helper, bank, plain;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3103u, 0x3103ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    for (u32 i = 0; i < FF_NPC_COUNT; ++i) test_check_true(!ff_town_npc_close(s->sw, i, FF_MMI_BANKING, at));
    test_check_true(!ff_town_event_npc(s->sw, "MaFl_Bank_Event", at) &&
                    ecs_resource_get(s->sw, FfTownEventNpcs)->count == 0);
    helper = FF_NPC_COUNT, bank = FF_NPC_COUNT + 1, plain = FF_NPC_COUNT + 2;
    test_check_true(ff_town_event_npc(s->sw, "MaFl_Helper", v3_add(at, (v3){2, 0, 0})));
    test_check_true(ff_town_event_npc(s->sw, "MaFl_InstantBank", v3_add(at, (v3){0, 0, 2})));
    // a character.inc character with no menu at all (MaFl_Karin, character.inc:7493-7509) is still one
    test_check_true(ff_town_event_npc(s->sw, "MaFl_Karin", v3_add(at, (v3){-2, 0, 0})));
    test_check_true(!ff_town_npc_close(s->sw, plain, FF_MMI_BANKING, at) &&
                    !ff_town_npc_close(s->sw, plain, FF_MMI_TRADE, at));
    test_check_true(!ff_town_event_npc(s->sw, "MaFl_Bank_Event", at) &&
                    ecs_resource_get(s->sw, FfTownEventNpcs)->count == 3);
    test_check_true(ff_town_npc_close(s->sw, helper, FF_MMI_NPC_BUFF, at) && !ff_town_npc_close(s->sw, helper, FF_MMI_BANKING, at));
    test_check_true(ff_town_npc_close(s->sw, bank, FF_MMI_BANKING, at) && !ff_town_npc_close(s->sw, bank, FF_MMI_NPC_BUFF, at));
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse)->penya = 100;
  }
  lane_sync();
  ft_run(s, 10);
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, helper, 0, FF_TID_RANGE);
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, plain, 0, FF_TID_RANGE);
  ft_pin_refused(s, 0, FF_REQ_BANK_OPEN, plain + 1, 0, FF_TID_RANGE);
  ft_bank_refused(s, 0, FF_REQ_BANK_PENYA, helper, 0, 1, 0, FF_TID_BANK_CLOSED);
  ft_pin_ask(s, 0, FF_REQ_BANK_OPEN, bank, 0);
  if (is_main_thread()) ft_bank_open_is(s, 0, bank + 1);
  lane_sync();
  ft_ask(s, 0, FF_REQ_BANK_PENYA, bank, 0, 1, 0);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(s, 0, FfBank)->penya[0] == 1 && FT_CLIENT(s, 0, FfBank)->penya[0] == 1);
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 99 && FT_CLIENT(s, 0, FfPurse)->penya == 99);
    ft_destroy(s);
  }
  lane_sync();
}

// the client's own pickup gate counts a replicated drop's age as the server does, whole ticks since its drop_tick,
// unsigned: a pile that fell 256 ticks before the tick counter wrapped is live at age 0, through the wrap and at
// exactly 10,800, and gone at 10,801 (CItem::Process's strict >, Item.cpp:550-555); the server keeps it meanwhile
void test_ff_town_client_expiry_wrap(void) {
  local_shared FtSim *s;
  local_shared u32 serial;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3104u, 0x3104ull);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    serial = ft_drop(s, (FfGround){.amount = 5, .pos = FT_SERVER(s, 0, FfBody)->pos});
    ft_ground_mut(s, serial)->drop_tick = 0xffffff00u;  // setup: it fell 256 ticks before the wrap
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfGround *seen = ft_ground(s->c[0].w, serial);
    test_check_true(ft_ground(s->sw, serial) && seen && seen->drop_tick == 0xffffff00u);
    static const u32 ages[5] = {0, 256, 10800, 10801, 20000};
    for (u32 n = 0; n < 5; ++n) {
      TempAllocator ta = tctx_temp_allocator_begin(NULL);
      FfPlay *p = ALLOC(&ta.allocator, FfPlay);
      *p = (FfPlay){.hp = 1, .remote = true, .allocator = &ta.allocator, .server_tick = 0xffffff00u + ages[n]};
      p->position = seen->pos;
      ff_town_client_ground(s->c[0].w, p, &s->c[0].view.said.feed);
      FfPlayCoin *c = p->coins;
      b32 live = ages[n] <= 10800;
      test_check_true(c && c->serial == serial && ff_play_coin_live(p, c) == live && ff_play_pickup(p) == live);
      tctx_temp_allocator_end(ta);
    }
    ft_destroy(s);
  }
  lane_sync();
}

#include "ff_click_wire_tests.inc"
#include "ff_flight_input_tests.inc"

// ---------- ASA-39: Saint Morning's Blinkwing, Lodestar and town, and the Magician and Acrobat job changes ----------

// main lane: the safety rect the region file gives as v15's left, top, right, bottom is in the table, z negated
hz_internal b32 fv_safety_row(i32 l, i32 t, i32 r, i32 b) {
  for (u32 i = 0; i < FF_SAFETY_RECT_COUNT; ++i) {
    const FfSafetyRect *x = &ff_safety_rects[i];
    if (x->xmin == (f32)l && x->xmax == (f32)r && x->zmin == (f32)-b && x->zmax == (f32)-t) return true;
  }
  return false;
}

// oracle §25 (post15.saint-morning.blinkwing): a level-15 Vagrant at (6915, 97, 2965) uses one of two Saint Morning
// Blinkwings (propItem.txt:2519: IK3_BLINKWING, dwSkillReadyType 10,000 ms, WI_WORLD_MADRIGAL, dwItemAtkOrder1-4 8321,
// 100, 3720, 207). IsItemRedyTime starts the cast; the first process past m_nReadyTime spends one and REPLACEs the user
// to (8321, 100, 3720) facing SetAngle(207), debit and move on one tick, inside the oracle's 10.390 s from the press
// (Mover.cpp:8577-8622; User.cpp:382-411; MoverSkill.cpp:1732-1875). A second use while one runs says
// TID_PK_BLINK_LIMIT and a cancel ends it with nothing spent; the Flaris wing lands at its own (7161, 100, 3264) facing
// 143; the Volcane wing, whose dwWeaponType is another world, keeps the earlier refusal; the last wing empties its slot
void test_ff_town_saint_morning_wing(void) {
  local_shared FtSim *s;
  local_shared u32 wing, flaris, volcane, debit, since;
  local_shared i32 slot, other;
  local_shared v3 origin;
  FtCastTimes t = {0};
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3901u, 0x3901ull);
    wing = ff_item_id("II_SYS_BLI_BLI_SAINTMORNING"), flaris = ff_item_id("II_SYS_BLI_BLI_FLARIS");
    volcane = ff_item_id("II_SYS_BLI_BLI_VOLCANE");
    const FfItemProp *p = ff_item_prop(wing), *f = ff_item_prop(flaris), *v = ff_item_prop(volcane);
    test_check_true(p && p->kind2 == FF_IK2_BLINKWING && p->kind3 == FF_IK3_BLINKWING && p->ready_ms == 10000);
    test_check_true(p->weapon_type == FF_WI_WORLD_MADRIGAL && p->order[0] == 8321 && p->order[1] == 100 &&
                    p->order[2] == 3720 && p->order[3] == 207);
    // propItem.txt:2518 and the Volcane wing's WI_DUNGEON_VOLCANE
    test_check_true(f && f->weapon_type == FF_WI_WORLD_MADRIGAL && f->order[0] == 7161 && f->order[2] == 3264 && f->order[3] == 143);
    test_check_true(v && v->kind3 == FF_IK3_BLINKWING && v->ready_ms && v->weapon_type != FF_WI_WORLD_MADRIGAL);
  }
  lane_sync();
  ft_run(s, 60);
  // setup: level 15 at the oracle's origin with two Saint Morning wings, taking any stray hit
  if (is_main_thread()) {
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 15;
    ft_hardy(s, 0);
    fm_place(s, 0, (v3){6915.0f, 97.0f, -2965.0f});
    slot = ft_stack(s, wing, 2);
    test_check_true(slot >= 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    since = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  t = ft_cast(s, slot);
  if (is_main_thread()) {
    test_check_true(t.end && FT_SERVER(s, 0, FfCast)->item == wing);
    origin = FT_SERVER(s, 0, FfBody)->pos, debit = 0;
  }
  lane_sync();
  for (u32 n = 0; n < FT_WING_TICKS + 4 * FF_TOWN_PROCESS && !debit; ++n) {
    fm_steps(s, 1);
    if (is_main_thread()) {
      const FfPurse *u = FT_SERVER(s, 0, FfPurse);
      const FfBody *b = FT_SERVER(s, 0, FfBody);
      if (u->count[slot] == 1) {
        debit = (u32)fm_tick(s);
        test_check_true(b->pos.x == 8321.0f && b->pos.y == 100.0f && b->pos.z == -3720.0f);
        test_check_true(FT_SERVER(s, 0, FfStride)->angle == ff_motion_angle(207.0f));
        test_check_true(m_absf(b->yaw - ff_motion_angle(207.0f) * (M_PI / 180.0f)) < 1e-5f);
      } else test_check_true(u->count[slot] == 2 && v3_distancesq(b->pos, origin) < 1e-4f);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    log_info("Saint Morning wing: input %, ready +%, debit and move +% ticks", fmt_u32(t.input), fmt_u32(t.end - t.input),
             fmt_u32(debit - t.input));
    // 10.390 s, the end of the oracle's effect window, is 623 ticks
    test_check_true(debit && (i32)(debit - t.end) >= 0 && debit - t.end <= FF_TOWN_PROCESS && debit - t.input <= 623u);
    test_check_true(!FT_SERVER(s, 0, FfCast)->slot && fm_feed_count(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED) == 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfTownSeen *v = &s->c[0].view;
    test_check_true(ft_no_cast(s));
    test_check_true(ft_bag_count(&v->said.purse, wing) == 1 && m_absf(ft_said_pos(s).x - 8321.0f) < 1e-3f);
    test_check_true(m_absf(ft_said_pos(s).z + 3720.0f) < 1e-3f);
  }
  lane_sync();
  // a second use while one runs: TID_PK_BLINK_LIMIT; then the cancel request, and nothing is spent
  t = ft_cast(s, slot);
  ft_ask(s, 0, FF_REQ_USE, (u32)slot, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(t.end && ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_BLINK_LIMIT && FT_SERVER(s, 0, FfCast)->end == t.end);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_CAST_CANCEL, 0, 0, 0, 0);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    test_check_true(ft_no_cast(s) && FT_SERVER(s, 0, FfPurse)->count[slot] == 1);
    test_check_true(m_absf(FT_SERVER(s, 0, FfBody)->pos.x - 8321.0f) < 1e-3f);
    other = ft_stack(s, flaris, 1);
  }
  lane_sync();
  // the Flaris wing's own place and angle
  t = ft_cast(s, other);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    const FfBody *b = FT_SERVER(s, 0, FfBody);
    test_check_true(t.end && !FT_SERVER(s, 0, FfPurse)->item[other] && ft_bag_count(FT_SERVER(s, 0, FfPurse), flaris) == 0);
    test_check_true(b->pos.x == 7161.0f && b->pos.z == -3264.0f && FT_SERVER(s, 0, FfStride)->angle == ff_motion_angle(143.0f));
    other = ft_stack(s, volcane, 1);
    origin = b->pos, debit = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  // another world's wing: refused whole, no cast, nothing spent, nobody moves
  ft_ask(s, 0, FF_REQ_USE, (u32)other, 0, 0, 0);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_no_cast(s) && u->item[other] == volcane && u->count[other] == 1);
    test_check_true(ft_said(FT_SERVER(s, 0, FfFeed), debit, FF_FEED_REFUSED, FF_TID_CANNOT_EQUIP) == 1);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, origin) < 1e-4f);
  }
  lane_sync();
  // the last Saint Morning wing empties its slot
  t = ft_cast(s, slot);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    test_check_true(t.end && !FT_SERVER(s, 0, FfPurse)->item[slot] && ft_bag_count(FT_SERVER(s, 0, FfPurse), wing) == 0);
    test_check_true(FT_SERVER(s, 0, FfBody)->pos.x == 8321.0f && FT_SERVER(s, 0, FfBody)->pos.z == -3720.0f);
    ft_destroy(s);
  }
  lane_sync();
}

// DoUseItemBlinkWing's limit level (MoverSkill.cpp:1783-1788): the Darkon wing MaFl_Marche sells (propItem.txt:2521,
// dwLimitLevel1 15) runs its cast at level 14, then says TID_GAME_USINGNOTLEVEL with nothing spent and nobody moved;
// at 15 it lands at (3896, 59, 4378) facing 67. A Madrigal wing to a tile this build did not prepare (Darkon3's, 3221,
// 3416) keeps the unported wing's refusal: no cast, nothing spent, no position saved over the void
void test_ff_town_darkon_wing(void) {
  local_shared FtSim *s;
  local_shared u32 wing, far, since;
  local_shared i32 slot, other;
  local_shared v3 origin;
  FtCastTimes t = {0};
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 3903u, 0x3903ull);
    wing = ff_item_id("II_SYS_BLI_BLI_DARKON"), far = ff_item_id("II_SYS_BLI_BLI_DARKON3");
    const FfItemProp *p = ff_item_prop(wing), *f = ff_item_prop(far);
    test_check_true(p && p->kind3 == FF_IK3_BLINKWING && p->weapon_type == FF_WI_WORLD_MADRIGAL && p->limit_level == 15);
    test_check_true(p->order[0] == 3896 && p->order[1] == 59 && p->order[2] == 4378 && p->order[3] == 67);
    f32 y;
    test_check_true(f && f->weapon_type == FF_WI_WORLD_MADRIGAL && f->limit_level < 0 && f->ready_ms);
    test_check_true(!flyff_world_height((f32)f->order[0], -(f32)f->order[2], &y));
    test_check_true(flyff_world_height(3896.0f, -4378.0f, &y));
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 14;
    ft_hardy(s, 0);
    fm_place(s, 0, (v3){6915.0f, 97.0f, -2965.0f});
    slot = ft_stack(s, wing, 1);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) since = FT_SERVER(s, 0, FfFeed)->seq;
  lane_sync();
  t = ft_cast(s, slot);
  if (is_main_thread()) {
    test_check_true(t.end && FT_SERVER(s, 0, FfCast)->item == wing);
    origin = FT_SERVER(s, 0, FfBody)->pos;
  }
  lane_sync();
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_no_cast(s) && u->item[slot] == wing && u->count[slot] == 1);
    test_check_true(ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED, FF_TID_USINGNOTLEVEL) == 1);
    test_check_true(fm_feed_count(FT_SERVER(s, 0, FfFeed), since, FF_FEED_USED) == 0);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, origin) < 1e-4f);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 15;
  }
  lane_sync();
  t = ft_cast(s, slot);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    const FfBody *b = FT_SERVER(s, 0, FfBody);
    test_check_true(t.end && !FT_SERVER(s, 0, FfPurse)->item[slot] && ft_bag_count(FT_SERVER(s, 0, FfPurse), wing) == 0);
    test_check_true(b->pos.x == 3896.0f && b->pos.y == 59.0f && b->pos.z == -4378.0f);
    test_check_true(FT_SERVER(s, 0, FfStride)->angle == ff_motion_angle(67.0f));
    fm_place(s, 0, (v3){6915.0f, 97.0f, -2965.0f});
    other = ft_stack(s, far, 1);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) since = FT_SERVER(s, 0, FfFeed)->seq, origin = FT_SERVER(s, 0, FfBody)->pos;
  lane_sync();
  ft_ask(s, 0, FF_REQ_USE, (u32)other, 0, 0, 0);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_no_cast(s) && u->item[other] == far && u->count[other] == 1);
    test_check_true(ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED, FF_TID_CANNOT_EQUIP) == 1);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, origin) < 1e-4f);
    ft_destroy(s);
  }
  lane_sync();
}

// oracle §25 (post15.saint-morning.lodestar, .regions): a level-15 Vagrant (265 / 71 / 40) dies, and OnRevivalLodestar
// puts it at GetNearRevivalPos with truncated 20% pools, 53 / 14 / 8, and its EXP as it was (DPSrvr.cpp:1059-1184;
// worldmng.cpp:627-657). Dead at the oracle's (8616.557, 100, 3553.701) it stands at Saint Morning's Lodestar (8470.578,
// 100, 3635.788); dead by the Flaris Aibatts at (6925, 96.45, 2960), at Flaris's (6968.385, 100, 3328.863); dead at
// (7900, 100, 2300), nearer Flaris's Lodestar but inside a revival rect keyed "saintmorning", at Saint Morning's.
// Each death is one landed Small Aibatt ATK1 at one hit point.
// WdMadrigal.rgn's five RA_SAFETY rects around the town are ff_town_safe's, CRect's left and top inside
void test_ff_town_saint_morning_lodestar(void) {
  local_shared FtSim *s;
  local_shared u32 seq;
  local_shared i64 xp;
  static const struct { v3 at, lodestar; } deaths[3] = {
    {{8616.557f, 100.0f, -3553.701f}, {8470.578f, 100.0f, -3635.788f}},
    {{6925.0f, 96.45f, -2960.0f}, {6968.385f, 100.0f, -3328.863f}},
    {{7900.0f, 100.0f, -2300.0f}, {8470.578f, 100.0f, -3635.788f}},
  };
  if (is_main_thread()) {
    static const i32 rects[5][4] = {
      {8444, 3561, 8485, 3609}, {8229, 3534, 8604, 3941}, {8323, 3938, 8533, 4109}, {8523, 3597, 8544, 3620}, {8344, 3972, 8360, 3988},
    };
    for (u32 n = 0; n < 5; ++n) {
      const i32 *r = rects[n];
      test_check_true(fv_safety_row(r[0], r[1], r[2], r[3]));
      test_check_true(ff_town_safe((v3){(f32)r[0], 100.0f, (f32)-r[1]}));
      test_check_true(ff_town_safe((v3){(r[0] + r[2]) * 0.5f, 100.0f, -(r[1] + r[3]) * 0.5f}));
    }
    // the main rect's right and bottom edges are outside, and so is Seido's spawn by the Saint Tree
    test_check_true(ff_town_safe((v3){8603.5f, 100.0f, -3700.0f}) && !ff_town_safe((v3){8604.0f, 100.0f, -3700.0f}));
    test_check_true(ff_town_safe((v3){8300.0f, 100.0f, -3940.5f}) && !ff_town_safe((v3){8300.0f, 100.0f, -3941.0f}));
    test_check_true(!ff_town_safe((v3){8229.0f, 100.0f, -3533.5f}) && !ff_town_safe((v3){8622.0f, 100.0f, -3558.0f}));
    for (u32 n = 0; n < 3; ++n) {
      v3 p = ff_town_revival_at(deaths[n].at);
      test_check_true(m_absf(p.x - deaths[n].lodestar.x) < 0.01f && m_absf(p.z - deaths[n].lodestar.z) < 0.01f);
    }
    s = ft_create(NULL);
    ft_client_open(s, 0, 3911u, 0x3911ull);
  }
  lane_sync();
  ft_run(s, 120);
  for (u32 n = 0; n < 3; ++n) {
    // setup: level 15 with full pools, then one hit point by the Aibatts
    if (is_main_thread()) {
      EcsEntity e = ft_avatar(s, 0);
      FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
      FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
      c->level = 15;
      ff_town_pools(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
      test_check_true(c->max_hp == 265 && g->mp == 71 && g->fp == 40);
      ecs_component_get_mut(s->sw, e, FfAvatar)->guard_until = 0;
      c->hp = 1;
    }
    lane_sync();
    test_check_true(fj_strike(s, 0, 0, 0x2904u) >= 1);
    // setup: the body where the oracle died, and the recovery clock held so the revival's own pools are read
    if (is_main_thread()) {
      test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 0 && FT_SERVER(s, 0, FfAvatar)->deaths == n + 1);
      EcsEntity e = ft_avatar(s, 0);
      ecs_component_get_mut(s->sw, e, FfBody)->pos = deaths[n].at;
      ecs_component_get_mut(s->sw, e, FfAvatar)->recovery_at = 1000000;
      seq = FT_SERVER(s, 0, FfFeed)->seq, xp = FT_SERVER(s, 0, FfProgress)->xp;
    }
    lane_sync();
    ft_ask(s, 0, FF_REQ_REVIVE, 0, 0, 0, 0);
    if (is_main_thread()) {
      const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
      const FfProgress *g = FT_SERVER(s, 0, FfProgress);
      v3 p = FT_SERVER(s, 0, FfBody)->pos;
      test_check_true(c->hp == 53 && g->mp == 14 && g->fp == 8 && g->xp == xp && c->level == 15);
      test_check_true(m_absf(p.x - deaths[n].lodestar.x) < 0.01f && m_absf(p.z - deaths[n].lodestar.z) < 0.01f);
      test_check_true(fm_feed_count(FT_SERVER(s, 0, FfFeed), seq, FF_FEED_REVIVED) == 1);
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// one first-job chain as propQuest.inc and the instructor's #questEndComplete give it (oracle §25, post15.job.*)
typedef struct FvChain {
  CString quest[4]; // BFTRN, TRN1, TRN2, TRN3
  u32 first_id;
  CString npc[4];   // BFTRN's begin and end, then each later stage's end; a stage begins where the one before ended
  CString wing;     // TRN2's named wing, used from TRN3's begin NPC
  v3 land;
  i32 job;
  CString symbol;
  i32 sp, penya, max_mp, max_fp, fp_sta20, core; // core: CalcDefenseCore at STA 20, level 15
  CString rewards[4], absent;
  CString helmet, weapon;
  i32 weapon_atk; // GetWeaponATK at stats of 15
  CString roster;
  u32 guest;
} FvChain;

// main lane, setup: the oracle's level-15 Vagrant before the final hand-in: 19 / 21 / 20 / 28 with no GP, full pools of
// 328 / 106 / 53, attack mode over and the recovery clock held
hz_internal void fv_oracle_pools(FtSim *s) {
  EcsEntity e = ft_avatar(s, 0);
  FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
  FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
  ff_town_pools(c, g, FT_SERVER(s, 0, FfGear), FT_SERVER(s, 0, FfBuffs));
  FfAvatar *a = ecs_component_get_mut(s->sw, e, FfAvatar);
  a->atk_cnt = 0, a->recovery_at = 1000000;
  test_check_true(c->hp == 328 && g->mp == 106 && g->fp == 53);
}

// every lane: client 0 uses the bag's wing where it stands and waits out the cast; one is spent and it stands at land
hz_internal void fv_wing(FtSim *s, u32 item, v3 land) {
  local_shared i32 slot, before;
  if (is_main_thread()) {
    slot = ft_bag_slot(FT_SERVER(s, 0, FfPurse), item);
    before = ft_bag_count(FT_SERVER(s, 0, FfPurse), item);
    test_check_true(slot >= 0);
  }
  lane_sync();
  if (slot < 0) return;
  FtCastTimes t = ft_cast(s, slot);
  ft_run(s, FT_WING_TICKS + 30);
  if (is_main_thread()) {
    const FfBody *b = FT_SERVER(s, 0, FfBody);
    test_check_true(t.end && ft_bag_count(FT_SERVER(s, 0, FfPurse), item) == before - 1);
    test_check_true(m_absf(b->pos.x - land.x) < 1e-3f && m_absf(b->pos.z - land.z) < 1e-3f);
  }
  lane_sync();
}

// the chain's gates (level 15, job Vagrant, the stage before), each stage's objective and reward, the instructor's
// ChangeJob + InitStat after the TRN3 hand-in, what the job changes, a refused repeat, and a server restart. Kills go
// through fo_kill: no mob lands a hit on the collector, and a group killed out waits for its respawn
hz_internal void fv_first_job(const FvChain *v) {
  local_shared FtSim *s;
  local_shared u32 q[4], helmet, other, weapon, label, blink;
  local_shared i32 kill, stone, last, points, before;
  local_shared i32 kept[4];
  local_shared b32 ready;
  if (is_main_thread()) {
    for (u32 n = 0; n < 4; ++n) q[n] = ff_quest_id(v->quest[n]);
    const FfQuestProp *first = ff_quest_prop(q[0]), *final = ff_quest_prop(q[3]);
    kill = first ? fj_spec(first->kill_npc[0]) : -1;
    last = final ? fj_spec(final->kill_npc[0]) : -1;
    stone = cstr_equal(ff_mob_specs[0].name, "Small Aibatt") ? 0 : -1;
    // the profile must hold BFTRN's target, the Small Aibatt, TRN3's target, and the four NPCs' tiles
    ready = kill >= 0 && stone >= 0 && last >= 0;
    for (u32 n = 0; n < 4; ++n) ready = ready && ft_npc(v->npc[n]) >= 0;
    test_check_true(ready);
  }
  lane_sync();
  if (!ready) return;
  if (is_main_thread()) {
    ft_roster_clear(v->roster);
    s = ft_create(v->roster);
    ft_client_open(s, 0, v->guest, (u64)v->guest);
    helmet = ff_item_id(v->helmet), other = ff_item_id("II_ARM_M_MER_HELMET0101"), weapon = ff_item_id(v->weapon);
    label = ff_item_id("II_SYS_SYS_QUE_NTSKILL"), blink = ff_item_id("II_SYS_BLI_BLI_FLARIS");
    for (u32 n = 0; n < 4; ++n) test_check_true(q[n] == v->first_id + n);
    test_check_true(helmet && other && weapon && label && blink && ff_item_id(v->wing));
    test_check_true(ff_item_prop(helmet)->job == v->job && ff_item_prop(weapon)->job == v->job);
  }
  lane_sync();
  ft_run(s, 60);
  // setup: a level-14 Vagrant with its points unspent and the two helmets and the job's weapon in the bag
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 14;
    ecs_component_get_mut(s->sw, e, FfProgress)->stat_points = 26;
    FfPurse *u = ecs_component_get_mut(s->sw, e, FfPurse);
    ff_slots_add(ff_town_bag(u), helmet, 1, (i32)ff_item_prop(helmet)->endurance);
    ff_slots_add(ff_town_bag(u), other, 1, (i32)ff_item_prop(other)->endurance);
    ff_slots_add(ff_town_bag(u), weapon, 1, (i32)ff_item_prop(weapon)->endurance);
  }
  lane_sync();
  // SetBeginCondLevel(15, 15)
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[0], q[0]) == FF_TID_QUEST_CONDITION);
  // setup: level 15 with the oracle's allocation, but a Mercenary
  if (is_main_thread()) {
    test_check_true(fj_state(ft_log(s, 0), q[0]) < 0);
    EcsEntity e = ft_avatar(s, 0);
    FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 15;
    ecs_component_get_mut(s->sw, e, FfCharacter)->job = FF_JOB_MERCENARY;
    g->str = 19, g->sta = 21, g->dex = 20, g->intl = 28, g->stat_points = 0;
  }
  lane_sync();
  // SetBeginCondJob(JOB_VAGRANT)
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[0], q[0]) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) {
    test_check_true(fj_state(ft_log(s, 0), q[0]) < 0);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->job = FF_JOB_VAGRANT;
    fv_oracle_pools(s);
  }
  lane_sync();
  // SetBeginCondPreviousQuest(1, BFTRN)
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[0], q[1]) == FF_TID_QUEST_CONDITION);
  // BFTRN: ten kills of its target, 1500 Penya and a Flaris Blinkwing
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[0], q[0]) == 0);
  if (is_main_thread()) test_check_true(fj_state(ft_log(s, 0), q[0]) == 0);
  lane_sync();
  for (u32 n = 0; n < 9; ++n) fo_kill(s, 0, kill, blink, &before);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[0], q[0]) == FF_TID_QUEST_CONDITION);
  fo_kill(s, 0, kill, blink, &before);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[0], q[0]) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), q[0]) && u->penya == 1500 && ft_bag_count(u, blink) == 1);
  }
  lane_sync();
  // TRN1: each Small Aibatt kill drops a Twinklestone (QuestItem at 3e9 of 3e9); the end NPC takes ten
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[0], q[1]) == 0);
  for (u32 n = 0; n < 9; ++n) fo_kill(s, 0, stone, blink, &before);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[1], q[1]) == FF_TID_QUEST_CONDITION);
  fo_kill(s, 0, stone, blink, &before);
  if (is_main_thread()) test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), ff_item_id("II_GEN_GEM_GEM_TWINKLESTONE")) == 10);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[1], q[1]) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), q[1]) && u->penya == 3000 && ft_bag_count(u, blink) == 2);
    test_check_true(ft_bag_count(u, ff_item_id("II_GEN_GEM_GEM_TWINKLESTONE")) == 0);
  }
  lane_sync();
  // TRN2: a label of technique, the named wing and 1500 Penya at the next instructor
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[1], q[2]) == 0);
  if (is_main_thread()) test_check_true(fj_state(ft_log(s, 0), q[2]) == 0);
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[2], q[2]) == 0);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), q[2]) && u->penya == 4500);
    test_check_true(ft_bag_count(u, label) == 1 && ft_bag_count(u, ff_item_id(v->wing)) == 1);
    // the job's helmet is refused to a Vagrant (IsInteriorityJob, MoverParam.cpp:408)
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(u, helmet), 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_CANNOT_EQUIP);
    test_check_true(ft_bag_count(FT_SERVER(s, 0, FfPurse), helmet) == 1);
  }
  lane_sync();
  // TRN3, begun where TRN2 ended; the named wing carries it to the last instructor's town
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_BEGIN, v->npc[2], q[3]) == 0);
  fv_wing(s, ff_item_id(v->wing), v->land);
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[3], q[3]) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) test_check_true(fo_kills(ft_log(s, 0), q[3], 0) == 0);
  lane_sync();
  // TRN3's one kill of its spawned target, counted from the server's own death of it
  fo_kill(s, 0, last, label, &before);
  if (is_main_thread()) test_check_true(fo_kills(ft_log(s, 0), q[3], 0) == 1);
  lane_sync();
  // setup: the label taken out, which SetEndCondItem needs
  if (is_main_thread()) {
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    ff_slots_take(ff_town_bag(u), (u32)ft_bag_slot(u, label), 1);
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[3], q[3]) == FF_TID_QUEST_CONDITION);
  if (is_main_thread()) {
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_VAGRANT && !ft_quest_done(ft_log(s, 0), q[3]));
    ff_slots_add(ff_town_bag(u), label, 1, (i32)ff_item_prop(label)->endurance);
    fv_oracle_pools(s);
    points = FT_SERVER(s, 0, FfProgress)->skill_points;
  }
  lane_sync();
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[3], q[3]) == 0);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(ft_quest_done(ft_log(s, 0), q[3]) && u->penya == 4500 + v->penya && ft_bag_count(u, label) == 0);
    for (u32 n = 0; n < 4; ++n) test_check_true(ft_bag_count(u, ff_item_id(v->rewards[n])) == 1);
    test_check_true(ft_bag_count(u, ff_item_id(v->absent)) == 0);
    // ChangeJob, InitStat: four stats of 15 and 28 GP, TRN3's skill points
    test_check_true(c->job == v->job && c->level == 15 && g->skill_points == points + v->sp);
    test_check_true(g->str == 15 && g->sta == 15 && g->dex == 15 && g->intl == 15 && g->stat_points == 28);
    // the job's propJob row gives the maxima; the stat setters write no pool, so HP and FP stay over a lower maximum
    i32 hp, mp, fp;
    fj_maxima(s, 0, &hp, &mp, &fp);
    test_check_true(hp == 284 && mp == v->max_mp && fp == v->max_fp && c->max_hp == 284);
    test_check_true(c->hp == 328 && g->mp == 106 && g->fp == 53);
  }
  lane_sync();
  ft_run(s, 30);
  if (is_main_thread()) {
    test_check_true(FT_CLIENT(s, 0, FfCharacter)->job == v->job && FT_CLIENT(s, 0, FfProgress)->stat_points == 28);
    // the character sheet and the parity trace name the replicated job (GetJobString, MoverParam.cpp:353-359)
    FfPlay sheet = fj_sheet(s, 0);
    test_check_true(cstr_equal(ff_play_job(&sheet)->symbol, v->symbol) &&
                    !cstr_equal(ff_play_job(&sheet)->name, ff_job_specs[0].name));
    test_check_true(sheet.max_hp == 284 && sheet.max_mp == v->max_mp && sheet.max_fp == v->max_fp);
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), other), 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  // the Mercenary helmet is refused, the job's own helmet and weapon worn
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_CANNOT_EQUIP && ft_bag_count(FT_SERVER(s, 0, FfPurse), other) == 1);
    ff_town_ask(&s->c[0].asks, FF_REQ_USE, (u32)ft_bag_slot(FT_SERVER(s, 0, FfPurse), helmet), 0, 0, 0);
  }
  lane_sync();
  ft_run(s, 30);
  fj_hold(s, 0, weapon);
  if (is_main_thread()) {
    const FfGear *gear = FT_SERVER(s, 0, FfGear);
    const FfItemProp *w = ff_item_prop(weapon);
    test_check_true(gear->item[ff_item_prop(helmet)->parts] == helmet && gear->item[FF_PARTS_RWEAPON] == weapon);
    // GetHitMinMax: 2 x the weapon's ability plus GetWeaponATK for its type (MoverAttack.cpp:371-438)
    FfPlay sheet = fj_sheet(s, 0);
    test_check_true(sheet.weapon_id == weapon && sheet.attack_min == 2 * w->ability_min + v->weapon_atk);
    test_check_true(sheet.attack_max == 2 * w->ability_max + v->weapon_atk);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->hp == 328);
  }
  lane_sync();
  // the server stops and starts again on the roster file, with the pools InitStat left over the new maximum and the
  // recovery clock still held: what it saved is what it restores, nothing refilled or clamped
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    kept[0] = c->hp, kept[1] = g->mp, kept[2] = g->fp, kept[3] = FT_SERVER(s, 0, FfPurse)->penya;
    test_check_true(kept[0] == 328 && kept[0] > c->max_hp && kept[1] == 106 && kept[2] == 53);
    test_check_true(kept[1] > v->max_mp || kept[2] > v->max_fp);
  }
  lane_sync();
  ft_run(s, 10);
  ft_leave(s, 0);
  if (is_main_thread()) {
    ft_destroy(s);
    s = ft_create(v->roster);
    ft_client_open(s, 0, v->guest + 1u, (u64)v->guest);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    const FfCharacter *c = FT_SERVER(s, 0, FfCharacter);
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    i32 hp, mp, fp;
    fj_maxima(s, 0, &hp, &mp, &fp);
    test_check_true(c->job == v->job && c->level == 15 && c->max_hp == 284 && hp == 284 && mp == v->max_mp && fp == v->max_fp);
    test_check_true(g->str == 15 && g->sta == 15 && g->stat_points == 28 && g->skill_points == points + v->sp);
    test_check_true(c->hp == kept[0] && g->mp == kept[1] && g->fp == kept[2] && u->penya == kept[3]);
    test_check_true(FT_SERVER(s, 0, FfGear)->item[ff_item_prop(helmet)->parts] == helmet && ft_quest_done(ft_log(s, 0), q[3]));
    test_check_true(FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RWEAPON] == weapon);
    test_check_true(v3_distancesq(FT_SERVER(s, 0, FfBody)->pos, ff_npcs[ft_npc(v->npc[3])].position) < 25.0f);
    FfPlay sheet = fj_sheet(s, 0);
    test_check_true(cstr_equal(ff_play_job(&sheet)->symbol, v->symbol) && sheet.weapon_id == weapon);
  }
  lane_sync();
  // five refunded points on STA: CalcDefenseCore takes the job's DEF factor, (2 x 15 + 20 / 2) / 2.8 - 4 + 6 x factor
  // (MoverAttack.cpp:573; propJob.inc:5,7)
  ft_ask(s, 0, FF_REQ_STATS, 0, 5, 0, 0);
  ft_run(s, 30);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->sta == 20 && g->stat_points == 23);
    i32 hp, mp, fp;
    fj_maxima(s, 0, &hp, &mp, &fp);
    test_check_true(hp == 338 && fp == v->fp_sta20);
    FfPlay core = fj_sheet(s, 0);
    core.armor_min = core.armor_max = core.adj_def = 0;
    test_check_true(ff_play_defense(&core) == v->core);
  }
  lane_sync();
  // a repeated hand-in is refused, and InitStat does not run again
  test_check_true(fj_quest(s, 0, FF_REQ_QUEST_END, v->npc[3], q[3]) != 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->sta == 20 && g->stat_points == 23 && FT_SERVER(s, 0, FfCharacter)->job == v->job);
    ft_destroy(s);
    ft_roster_clear(v->roster);
  }
  lane_sync();
}

// QUEST_VOCMAG_BFTRN-TRN3 (propQuest.inc:7153-7552): Wingyei's ten Aibatts, Hee's ten Twinklestones, Hastan's label and
// Saint Morning Blinkwing, and Seido before Lopaze, whose masa_lopaze_8 (NpcScript.cpp:11784-11796) is ChangeJob(4) +
// InitStat: +90 SP, +1500 Penya, RECCURENCE, BULLHAMS, REF_HOLD and ACTIVITION; the Magician row (propJob.inc:7: HP 1.4,
// MP 1.7, FP 0.3, DEF 1.2) gives 284 / 302 / 40, and a Seal wand (Magician, INT) (15 - 10) x 6.0 + 15 x 1.2 = 48
// (oracle post15.job.magician.final-handoff). Seido spawns on tile [16, 6] at the pack's region (8622, 100, 3558),
// where the oracle's SetEndCondKillNPC names (8622, 3549)
void test_ff_town_magician_job(void) {
  static const FvChain v = {
    .quest = {"QUEST_VOCMAG_BFTRN", "QUEST_VOCMAG_TRN1", "QUEST_VOCMAG_TRN2", "QUEST_VOCMAG_TRN3"}, .first_id = 159,
    .npc = {"MaSa_Wingyei", "MaSa_Hee", "MaFl_Hastan", "MaSa_Lopaze"},
    .wing = "II_SYS_BLI_BLI_SAINTMORNING", .land = {8321.0f, 100.0f, -3720.0f},
    .job = FF_JOB_MAGICIAN, .symbol = "JOB_MAGICIAN", .sp = 90, .penya = 1500, .max_mp = 302, .max_fp = 40,
    .fp_sta20 = 51, .core = 17,
    .rewards = {"II_SYS_SYS_SCR_RECCURENCE", "II_CHR_FOO_COO_BULLHAMS", "II_CHR_REF_REF_HOLD", "II_CHR_SYS_SCR_ACTIVITION"},
    .absent = "II_CHR_POT_DRI_VITALX", .helmet = "II_ARM_M_MAG_HELMET0101", .weapon = "II_WEA_WAN_SEAL", .weapon_atk = 48,
    .roster = "out/ff_town_magician_test.hzt", .guest = 3921u,
  };
  fv_first_job(&v);
}

// QUEST_VOCACR_BFTRN-TRN3 (propQuest.inc:4363-4757): Hent's ten Small Aibatts, Pyre's ten Twinklestones, Tucani's label
// and Darkon Blinkwing, and Shuraiture before Tailer, whose mada_tailer_8 (NpcScript.cpp:4733-4746) is ChangeJob(2) +
// InitStat: +50 SP, no Penya, RECCURENCE, BULLHAMS, VITALX and ACTIVITION; the Acrobat row (propJob.inc:5: HP 1.4, MP
// 0.5, FP 0.5, DEF 1.4) gives 284 / 104 / 67, and an Itun yo-yo (15 - 12) x 4.2 + 15 x 1.1 = 29 (oracle
// post15.job.acrobat.final-handoff)
void test_ff_town_acrobat_job(void) {
  static const FvChain v = {
    .quest = {"QUEST_VOCACR_BFTRN", "QUEST_VOCACR_TRN1", "QUEST_VOCACR_TRN2", "QUEST_VOCACR_TRN3"}, .first_id = 53,
    .npc = {"MaDa_Hent", "MaDa_Pyre", "MaFl_Tucani", "MaDa_Tailer"},
    .wing = "II_SYS_BLI_BLI_DARKON", .land = {3896.0f, 59.0f, -4378.0f},
    .job = FF_JOB_ACROBAT, .symbol = "JOB_ACROBAT", .sp = 50, .penya = 0, .max_mp = 104, .max_fp = 67,
    .fp_sta20 = 85, .core = 18,
    .rewards = {"II_SYS_SYS_SCR_RECCURENCE", "II_CHR_FOO_COO_BULLHAMS", "II_CHR_POT_DRI_VITALX", "II_CHR_SYS_SCR_ACTIVITION"},
    .absent = "II_CHR_REF_REF_HOLD", .helmet = "II_ARM_M_ACR_HELMET0101", .weapon = "II_WEA_YOY_ITUN", .weapon_atk = 29,
    .roster = "out/ff_town_acrobat_test.hzt", .guest = 3931u,
  };
  fv_first_job(&v);
}

// every lane: one frame of client 0's ordered key messages (a key, | FT_UI_UP for its release; FT_UI_CHAR | cp a
// typed character) through ff_play_frame, run until a client frame takes them, then the FfInput that frame's new
// input tick carries
#define FT_UI_UP 0x80000000u
#define FT_UI_CHAR 0x40000000u
hz_internal u32 ft_enter_frame(FtSim *sim, const u32 *msg, u32 n) {
  local_shared u32 keys;
  local_shared NetTick tick;
  if (is_main_thread()) {
    tick = sim->c[0].player->seen.input_tick;
    AppInputEvents *ev = &sim->c[0].frame->input_events;
    for (u32 i = 0; i < n; ++i)
      ev->events[i] = (msg[i] & FT_UI_CHAR) ? (AppInputEvent){.type = INPUT_EVENT_CHAR, .character.codepoint = msg[i] & 0xffffu}
                      : (AppInputEvent){.type = (msg[i] & FT_UI_UP) ? INPUT_EVENT_KEYUP : INPUT_EVENT_KEYDOWN,
                                        .key.type = (App_InputButtonType)(msg[i] & 0xffffu)};
    ev->len = n;
    sim->c[0].frame->dt = FF_STEP_SECONDS;
  }
  lane_sync();
  for (u32 t = 0; t < 8; ++t) {
    local_shared b32 taken;
    if (is_main_thread()) taken = !sim->c[0].frame->input_events.len;
    lane_sync();
    if (taken) break;
    ft_run(sim, 1);
  }
  if (is_main_thread()) {
    test_check_true(!sim->c[0].frame->input_events.len && sim->c[0].player->seen.input_tick != tick);
    keys = FT_CLIENT(sim, 0, FfInput)->keys;
  }
  lane_sync();
  return keys;
}

// One keyboard owner per message (ff_ui_key_message, Neuz.cpp:1301-1390). An Enter that opens chat while the avatar
// steps away from the open bank takes the C let go, W and Space after it from the world, though the step closes the bank
// before the windows run (CWndWorld::Process, WndWorld.cpp:8313-8337): the FfInput carries no move or jump and the
// server's avatar stays. Text and an Escape after the opening Enter in the same batch are chat's: the line gets the
// text, or the Escape closes it. An Enter held after submitting a line opens no new one on the host's auto-repeat, only
// on a new press
void test_ff_ui_enter_wire(void) {
  FtSim *sim = ft_walk_join();
  local_shared v3 start;
  u32 keys;
  const u32 c_down[] = {KEY_C}, batch[] = {KEY_ENTER, KEY_ENTER | FT_UI_UP, KEY_C | FT_UI_UP, KEY_W, KEY_SPACE};
  const u32 esc[] = {KEY_ESCAPE, KEY_ESCAPE | FT_UI_UP}, release[] = {KEY_W | FT_UI_UP, KEY_SPACE | FT_UI_UP};
  const u32 typed[] = {KEY_ENTER, KEY_ENTER | FT_UI_UP, KEY_W, FT_UI_CHAR | 'w', KEY_W | FT_UI_UP};
  const u32 closed[] = {KEY_ENTER, KEY_ENTER | FT_UI_UP, KEY_W, FT_UI_CHAR | 'w', KEY_ESCAPE, KEY_ESCAPE | FT_UI_UP,
                        KEY_W | FT_UI_UP};
  const u32 submit[] = {KEY_ENTER}, repeat[] = {KEY_ENTER}, press[] = {KEY_ENTER | FT_UI_UP, KEY_ENTER};
  ft_enter_frame(sim, c_down, ARRAY_SIZE(c_down));
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    ff_applets_open(&s->applets, FF_APP_INVENTORY);
    ff_applets_open(&s->applets, FF_APP_BANK);
    ff_applet_focus(&s->applets, FF_APP_BANK);
    s->seen.bank_at = (v3){0, 0, 0};
    start = FT_SERVER(sim, 0, FfBody)->pos;
  }
  lane_sync();
  keys = ft_enter_frame(sim, batch, ARRAY_SIZE(batch));
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->applets.typing && ff_applet_find_open(&s->applets, FF_APP_BANK, NULL) < 0);
    test_check_true(!(keys & (FF_KEY_AHEAD | FF_KEY_JUMP)) && !s->keys.down[KEY_W] && !s->keys.released[KEY_C]);
  }
  lane_sync();
  ft_run(sim, 20);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    v3 at = FT_SERVER(sim, 0, FfBody)->pos;
    test_check_true(s->applets.typing && at.x == start.x && at.z == start.z && at.y == start.y);
    test_check_true(!(FT_CLIENT(sim, 0, FfInput)->keys & (FF_KEY_AHEAD | FF_KEY_JUMP)));
  }
  lane_sync();
  ft_enter_frame(sim, esc, ARRAY_SIZE(esc));
  ft_enter_frame(sim, release, ARRAY_SIZE(release));
  keys = ft_enter_frame(sim, typed, ARRAY_SIZE(typed));
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->applets.typing && cstr_equal(s->applets.chat, "w") && !(keys & FF_KEY_AHEAD));
  }
  lane_sync();
  ft_enter_frame(sim, esc, ARRAY_SIZE(esc));
  keys = ft_enter_frame(sim, closed, ARRAY_SIZE(closed));
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(!s->applets.typing && !s->applets.chat[0] && !s->applets.history_count && !(keys & FF_KEY_AHEAD));
  }
  lane_sync();
  ft_enter_frame(sim, typed, ARRAY_SIZE(typed));
  ft_enter_frame(sim, submit, ARRAY_SIZE(submit));
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(!s->applets.typing && s->applets.history_count == 1 && cstr_equal(s->applets.submitted, "w"));
  }
  lane_sync();
  for (u32 n = 0; n < 3; ++n) ft_enter_frame(sim, repeat, ARRAY_SIZE(repeat));
  if (is_main_thread()) test_check_true(!sim->c[0].player->applets.typing && sim->c[0].player->applets.history_count == 1);
  lane_sync();
  ft_enter_frame(sim, press, ARRAY_SIZE(press));
  if (is_main_thread()) {
    test_check_true(sim->c[0].player->applets.typing);
    ft_destroy(sim);
  }
  lane_sync();
}
#include "ff_first_job_tests.inc"
