// Hearthvale: a village MMO on the netcode, a third-person game; the host is a server plus its own player
#include "app/app.h"
#include "hz_engine.h"
#include "hz_command_registry.h"
#include "entrypoint/hz_commands.h"
#include "assets/assets.h"
#include "ecs/ecs.h"
#include "ecs/ecs.gen.h"
#include "ecs/camera/ecs_camera.h"
#include "ecs/ecs_assets/ecs_assets.h"
#include "ecs/ecs_netcode/ecs_netcode.h"
#include "online/online_game.h"
#include "gameplay/multiplayer/multiplayer.h"
#include "ecs/ecs_physics/ecs_physics.h"
#include "ecs/input/ecs_input.h"
#include "ecs/renderer/ecs_renderer.h"
#include "ecs/renderer/ecs_renderer.gen.h"
#include "ecs/terrain/ecs_terrain.h"
#include "ecs/grass/ecs_grass.h"
#include "gameplay/day_night/day_night.h"
#include "ecs/transform/ecs_transform.h"
#include "ecs/transform/ecs_transform.gen.h"
#include "scene/scene.h"
#include "gameplay/character/character.h"
#include "gameplay/touch_controls/touch_controls.h"
#include "input.h"
#include "lib/allocator_tlsf.h"
#include "lib/hzmath.h"
#include "lib/radix_sort.h"
#include "lib/net/net.h"
#include "lib/string.h"
#include "lib/thread_context.h"
#include "os/os.h"
#include "procgen/pg_geo.h"
#include "rendering/camera.h"
#include "rendering/gizmos.h"
#include "rendering/renderer.h"
#include "ui/ui.h"
#include "generated/types_app.gen.h"
#include "village_mmo/mv_net_types.h"
#include "village_mmo/mv_net_types.gen.h"
#include "village_mmo/mv_data.h"
#include "generated/netcode_app.gen.h"

#include "mv_terrain.c"
#include "ff_catalog.c"
#include "ff_math.c"

// how far the camera is inside the inn (0..1): the ambient light is dimmed by it so the point lights make the pools
typedef struct MvIndoor {
  f32 amount;
  f32 daylight; // 0 night .. 1 day: pushes the fog out so a clear day reads to the far treeline
  f32 forest;   // 0 open ground .. 1 deep woodland: the light dims and the fog closes in a little
} MvIndoor;
ECS_COMPONENT_TYPEDEF(MvIndoor);

ecs_system(mv_indoor_light, EcsInOut(EcsSceneSettings), EcsResIn(MvIndoor)) {
  const MvIndoor *in = ecs_sys_get_resource(MvIndoor);
  for (i32 i = 0; i < it->count; i++) {
    EcsSceneSettings next = *ecs_sys_get_component(EcsSceneSettings, i);
    next.ambient_intensity *= (1.0f - 0.85f * in->amount) * (1.0f - 0.3f * in->forest);
    next.fog_start = m_lerpf(60.0f, 50.0f, in->forest); // the targets' aerial haze: only the far treeline goes blue, the mid-ground oaks stay crisp
    next.fog_end = m_lerpf(480.0f + 120.0f * in->daylight, 420.0f, in->forest);
    *ecs_sys_get_component_mut(EcsSceneSettings, i) = next;
  }
}
#include "mv_paint.c"
#include "mv_hud_art.c"
#include "mv_build.c"
#include "mv_props.c"
#include "mv_view.c"
#include "mv_fire.c"
#include "mv_fx.c"
#include "mv_families.c"
#include "mv_look.c"
#include "mv_audio.c"

#define MV_FIGHT_CAP 2048
#define MV_PIVOT_HEIGHT (1.7f * MV_YD) // the camera orbits a point this far above the feet
#define MV_ZOOM_DEFAULT 8.2f
#define MV_FOV_DEFAULT 46.0f    // degrees: the targets' longer lens, the village larger behind the hero
#define MV_PITCH_DEFAULT 0.13f
#define MV_ZOOM_MIN 2.0f
#define MV_ZOOM_MAX 24.0f
#define MV_ZOOM_STEP 1.1f
#define MV_DRESS_SENSITIVITY 0.0035f
#define MV_APPROACH_STOP 2.5f
// touch: action buttons, the stick push under which the avatar walks (Left Control), and the pinch spread one zoom step takes
#define MV_TOUCH_ATTACK 0
#define MV_TOUCH_INTERACT 1
#define MV_TOUCH_TARGET 2
#define MV_TOUCH_MENU 3
#define MV_TOUCH_WALK_TRAVEL 0.6f
#define MV_TOUCH_PINCH_STEP 24.0f

typedef struct MvCamera {
  f32 yaw, pitch, dist; // yaw 0 looks along +Z; pitch positive looks down
  f32 eff;              // the distance the camera really sits at after the wall pull-in
  f32 ease;             // the boom length the camera eases out to after a pull-in
  f32 relief;           // radians the boom tilts while something cuts it short: + flatter under an eave, - higher over a fence
  f32 char_yaw;         // the facing the client sends
  b32 locked;           // the right button's pointer lock is on
  f32 rmb_travel;
  f32 lmb_travel;       // pixels the left button moved while down: a click moves almost none
  b32 lmb_ui, rmb_ui;   // the button went down over a window: it is the window's, never a camera drag
} MvCamera;

// one combat text rising from a unit
typedef struct MvFloater {
  v3 pos;
  f32 born;
  i32 amount;
  u32 result;
  u32 flags; // 1: dealt by me, 2: taken by me, 4: a progression line
} MvFloater;


// one fresh feed entry with the server's resolution order: batch tick, mobs before avatars, ghost id, then the ring slot
typedef struct MvPlayEntry {
  u64 key;
  EcsEntity dst, src;
  v3 pos;
  b32 has_pos;
  u32 res, ab;
  i32 amt;
} MvPlayEntry;

#define MV_PLAY_CAP 256u

#define MV_FLOATERS 40
#define MV_SEEN_CAP 512

// what the HUD's buttons ask the next input to carry
typedef struct MvCommands {
  u32 ability, trade_op, trade_arg, use_slot, emote;
  u32 quickslot, action_slot, allocate, job_change;
} MvCommands;

typedef struct MvClickMove {
  v3 goal, progress_pos;
  f32 stalled_s, last_press;
  EcsEntity last_pick, chase;
  v2 last_pixel;
  b32 ground, walking;
} MvClickMove;

#define MV_CHAT_LINES 128 // the scrollback, both tabs together
#define MV_CHAT_COMBAT_BASE 100u // a chat entry kind at or above this is a combat line of MvResult kind - base

#define MV_BUBBLES 12

// a say or yell over its speaker's head for a few seconds: its text is the tail of its chat log entry
typedef struct MvBubble {
  EcsEntity speaker;
  f32 born;
  b32 yell;
  u32 entry; // the chat_head the entry was written at
  u32 text_at;
} MvBubble;

typedef struct MvChatEntry {
  f32 born;
  u32 kind; // MV_CHAT_*, 0 for the client's own notes
  u32 len;
  char text[120];
} MvChatEntry;


typedef struct MvCrowdDraw MvCrowdDraw;
typedef struct MvBodyDress MvBodyDress;
typedef struct MvBodyPool MvBodyPool;
typedef struct MvBodies MvBodies;
typedef struct MvPortraits MvPortraits;

typedef struct MvBots MvBots;

// the micro-menu's windows (mv_windows.c)
typedef enum MvWindow {
  MV_WIN_NONE = 0,
  MV_WIN_CHARACTER,
  MV_WIN_SPELLBOOK,
  MV_WIN_QUESTS,
  MV_WIN_HELP,
} MvWindow;

typedef struct AppState {
  EcsWorld *world;        // the local player's, or a dedicated server's
  EcsWorld *server_world; // the authoritative world: a host's own, NULL on a client
  ArenaAllocator *arena;
  TLSFAllocator *tlsf;
  Allocator net_alloc;
  Multiplayer *ng;  // the session (multiplayer.h): the role and worlds, Kaigen Online, the netcode's start, the bots process, the session's end
  Netcode *net; // multiplayer's netcode once it started
  MvBots *bots; // the NETCODE_BOTS role: the bot players' plans, nothing else of the app exists
  u32 role;
  MvTerrain *terrain;
  EcsEntity camera_entity;
  HzHandleT(MaterialBlobAsset) terrain_material_asset;
  HzHandleT(RendererMaterial) ground_material;
  MvArt *art;
  MvScene *scene;
  MvFire *fire;
  MvCrowdDraw *crowd;
  MvBodies *bodies; // the skinned bodies of the near tier
  MvBodyDress *dress;   // their seeded colours
  MvBodyPool *pool;     // the bodies themselves, lent to the ghosts near the hero
  MvPortraits *portraits; // the unit frames' faces, drawn from the bodies (mv_portrait.c)
  MvProps *props;       // the houses and oaks
  MvAudio *snd;
  EcsEntity terrain_entity, grass_entity;
  GpuTexture grass_ground; // the density mask the terrain and the blade stage read
  b32 grass_bound;
  u32 visual_stage; // the world build runs one stage a frame: terrain, props, fire, grass density rows (all lanes), grass
  MvDensityJob density;
  u32 density_state; // 1 the job is set up, 2 every lane has done its rows
  EcsEntity sun, settings;
  f32 indoor;
  f32 forest; // smoothed woodland amount at the player, 0..1
  MvHudArt *hud_art; // the painted HUD pieces, over the baked ones once loaded
  EcsQuery *camera_query;
  UISystem *ui;
  GizmoSystem *gizmos;
  MvCamera cam;
  MvClickMove click_move;
  v3 own_last;
  u32 own_ghost;
  EcsEntity own_entity;
  EcsEntity *mob_ents, *npc_ents;
  b32 mobs_bound;
  EcsEntity target;
  MvCommands cmd;
  v4 plate_rect[96]; // this frame's name plates (x0 y0 x1 y1) and the entity of each, for plate clicks
  EcsEntity plate_ent[96];
  u32 plate_n;
  MvChatEntry chat[MV_CHAT_LINES];
  u32 chat_head;
  f32 chat_fade; // the chat frame's backing, 0..1
  b32 bags_open;  // the backpack window (B, the bag button)
  u32 window;     // MvWindow: the micro-menu's open window (C, P, L, H and its buttons)
  b32 tracker_folded; // the quest tracker's objectives hidden (its - button)
  u32 menu;       // 0 none, 1 the game menu (Esc), 2 its settings
  f32 volume;     // master volume, 0..1
  f32 look_speed; // the mouse look's speed factor
  b32 plates_off; // name plates hidden
  b32 rclicked;   // a right button release that did not turn the camera
  u32 mini_zoom;  // the minimap's zoom step: 0 the whole map, 1 and 2 twice as close each
  b32 typing;
  Allocator chat_alloc;        // the chat line's editor keeps a pointer to it
  UITextEditorState chat_edit; // the chat line: the engine's text field, so a phone raises its keyboard
  b32 chat_focus;              // the line was opened this frame: focus it, and the opening Enter is not a send
  TouchControls touch;         // the phone's stick, jump and action buttons (MV_TOUCH_*)
  b32 touch_jump_held;
  u32 chat_tab;        // the chat frame's tab: 0 General, 1 Trade
  u32 chat_scroll;     // the shown tab's lines scrolled back from its newest
  u32 chat_unread;     // bit t: a line arrived on tab t while it was not shown
  MvBubble bubbles[MV_BUBBLES]; // the newest says and yells, drawn over their speakers
  u32 bubble_head;
  u32 last_emote_seq;
  b32 vendor_open, clicked;
  b32 vendor_was_open, bags_auto; // the vendor's open edge; the bags it opened, shut with it
  u32 vendor_page, vendor_tab;    // the merchant page shown; tab 0 the stock, 1 buy back
  MvPurse vendor_seen;            // the purse as last shown while trading: each change becomes a chat line
  EcsEntity gossip; // the NPC whose gossip window is open
  u32 gossip_page, gossip_dest, err_local;
  u32 gossip_quest;                          // the quest the gossip's quest page shows
  u8 quest_seen_state[MV_QUEST_COUNT];       // the purse's quests as last shown: a change is a chat note
  u8 quest_seen_kills[MV_QUEST_COUNT];
  f32 clock;
  b32 cursor_hand;
  MvPlayEntry *queue; // entries waiting for the interpolation clock to reach their tick
  MvPlayEntry *feed_new; // the frame's fresh entries, gathered by the feed system
  u32 queue_n;
  MvFloater floaters[MV_FLOATERS];
  u32 floater_head;
  u32 draw_tick;
  f32 draw_frac;
  u32 err_seq;
  f32 err_time;
  u32 err_code;
} AppState;
typedef struct AppState MvApp;
#include "mv_env.c"

hz_internal void mv_schedule_tick(EcsWorld *w, b32 server);

hz_internal HzUIString mv_text(String s) { return (HzUIString){.chars = s.value, .length = (i32)s.len}; }

hz_internal void mv_line(String s, u16 size, HzUIColor color) {
  ui_text(mv_text(s), ui_text_config({.fontSize = size, .textColor = color, .wrapMode = UI_TEXT_WRAP_NONE}));
}

#include "mv_rules.c"
#include "mv_sim.c"
#include "mv_crowd.c"
#include "mv_mobs.c"
#include "mv_npcs.c"
#include "mv_trade.c"
#include "mv_bots.c"
#include "mv_combat.c"
#include "mv_chat.c"
#include "mv_schedule.c"
#include "mv_client.c"
#include "mv_social_client.c"
#include "mv_assets.c"
#include "mv_crowd_draw.c"
#include "mv_crowd_track.c"
#include "mv_gesture.c"
#include "mv_crowd_frame.c"
#include "mv_portrait.c"
#include "mv_gossip.c"
#include "mv_online.c"
#include "mv_menus.c"
#include "mv_windows.c"
#include "mv_hud.c"

// the phone's controls: a stick bottom left, jump, attack (X), use (F), next target (Tab) above the micro menu, the menu (Esc)
hz_internal void mv_touch_init(MvApp *a) {
  TouchControlsLayout l = touch_controls_layout_default(TOUCH_ORIENTATION_LANDSCAPE);
  l.region_pos_pct = (v2){0.0f, 0.3f};
  l.region_size_pct = (v2){0.4f, 0.7f};
  l.jump_corner_offset_px = (v2){120.0f, 120.0f};
  l.buttons[MV_TOUCH_ATTACK] = (TouchButtonPlacement){TOUCH_ANCHOR_BOTTOM_RIGHT, {50.0f, 200.0f}, 76.0f};
  l.buttons[MV_TOUCH_INTERACT] = (TouchButtonPlacement){TOUCH_ANCHOR_BOTTOM_RIGHT, {210.0f, 110.0f}, 56.0f};
  l.buttons[MV_TOUCH_TARGET] = (TouchButtonPlacement){TOUCH_ANCHOR_BOTTOM_RIGHT, {140.0f, 225.0f}, 52.0f};
  l.buttons[MV_TOUCH_MENU] = (TouchButtonPlacement){TOUCH_ANCHOR_TOP_LEFT, {30.0f, 120.0f}, 44.0f};
  TouchControlsConfig cfg = {.ui = a->ui, .landscape = l, .portrait = l};
  cfg.buttons[MV_TOUCH_ATTACK] = (TouchButtonDesc){.enabled = true, .label = "ATTACK"};
  cfg.buttons[MV_TOUCH_INTERACT] = (TouchButtonDesc){.enabled = true, .label = "USE"};
  cfg.buttons[MV_TOUCH_TARGET] = (TouchButtonDesc){.enabled = true, .label = "TARGET"};
  cfg.buttons[MV_TOUCH_MENU] = (TouchButtonDesc){.enabled = true, .label = "MENU"};
  a->touch = touch_controls_init(cfg);
}

// Escape, and the touch menu button: each press closes one thing (the line, a window, the bags, the target), then opens the game menu
hz_internal void mv_escape(MvApp *a) {
  if (a->menu)
    a->menu = a->menu == 2u ? 1u : 0u;
  else if (a->gossip || a->vendor_open)
    mv_gossip_close(a);
  else if (a->window)
    a->window = MV_WIN_NONE;
  else if (a->bags_open)
    a->bags_open = false;
  else if (a->target)
    a->target = 0;
  else
    a->menu = 1u;
}

hz_internal void mv_simulate(void *user, EcsWorld *w) {
  MvApp *a = user;
  mv_schedule_tick(w, w == a->server_world);
}

// both worlds: the ground's collider and the controller block, the same on the server and the predicting client
hz_internal void mv_world_init(MvApp *a, EcsWorld *w, b32 server) {
  Allocator al = make_arena_allocator(a->arena);
  ecs_resource_set_zero(w, MvIndoor);
  ecs_resource_set_zero(w, MvCrowdView);
  ecs_resource_set_zero(w, MvFeedGather);
  ecs_resource_set(w, MvSide, {.client = !server, .flyff = true, .terrain = a->terrain});
  if (server) {
    ecs_resource_set_zero(w, MvPlayers);
    ecs_resource_set_zero(w, MvCrowd);
    ecs_resource_get_mut(w, MvCrowd)->target = MV_CROWD_DEFAULT;
    ecs_resource_set_zero(w, MvCallers);
    ecs_resource_set_zero(w, MvChat);
    mv_chat_gms_parse(ecs_resource_get_mut(w, MvChat), hz_arg_value("--gm"), &al);
    ecs_resource_set(w, MvFight, {.hits = ALLOC_ARRAY(&al, MvHit, MV_FIGHT_CAP), .cap = MV_FIGHT_CAP, .field = ALLOC(&al, MvFfField)});
  }
  ecs_physics_init(w);
  mv_terrain_collider(w, a->terrain);
  mv_build_colliders(w, a->arena, a->terrain);
  CharacterTuning tuning = mv_tuning();
  character_net_init(w, &tuning);
  character_water_set(w, mv_water_at, a->terrain);
  if (server)
    mv_crowd_nav_init(w, a->terrain, &al, mv_crowd_agent());
}

// main lane, app_init: the local world's wolves and NPCs, bound to the server's by stable id once the client exists
hz_internal void mv_mobs_init(MvApp *a, Allocator *al) {
  a->mob_ents = ALLOC_ARRAY(al, EcsEntity, MV_SPAWN_COUNT);
  mv_mobs_spawn(a->world, a->terrain, false, a->mob_ents);
  a->npc_ents = ALLOC_ARRAY(al, EcsEntity, MV_NPC_COUNT);
  mv_npcs_spawn(a->world, a->terrain, false, a->npc_ents);
}

// main lane, once a host's netcode exists: the server's wolves and NPCs, registered as its scenes
hz_internal void mv_mobs_init_server(MvApp *a, Allocator *al) {
  EcsEntity *ents = ALLOC_ARRAY(al, EcsEntity, MV_SPAWN_COUNT);
  mv_mobs_spawn(a->server_world, a->terrain, true, ents);
  netcode_server_scene_add(netcode_server(a->net), MV_SCENE_MOBS, ents, MV_SPAWN_COUNT);
  EcsEntity *npcs = ALLOC_ARRAY(al, EcsEntity, MV_NPC_COUNT);
  mv_npcs_spawn(a->server_world, a->terrain, true, npcs);
  netcode_server_scene_add(netcode_server(a->net), MV_SCENE_NPCS, npcs, MV_NPC_COUNT);
}

// main lane, each frame until it holds: the client exists only after the first simulate, and snapshots naming the scene wait for it
hz_internal void mv_mobs_bind(MvApp *a) {
  NetcodeClient *c = a->net ? netcode_client(a->net) : NULL;
  if (a->mobs_bound || !c)
    return;
  netcode_client_scene_add(c, MV_SCENE_MOBS, a->mob_ents, MV_SPAWN_COUNT);
  netcode_client_scene_add(c, MV_SCENE_NPCS, a->npc_ents, MV_NPC_COUNT);
  a->mobs_bound = true;
}

// the game's part of the netcode: the link cap, the tiled field and the village's play space; the server takes bots beyond Kaigen Online's players
hz_internal void mv_net_fill(void *user, NetcodeDesc *d) {
  UNUSED(user);
  d->server.replication.max_ghosts = MV_MAX_GHOSTS;
  d->server.replication.tile_size = MV_TILE_M;
  d->server.replication.field.on = true;
  d->server.replication.max_connections = MV_MAX_CONNECTIONS;
  d->server.replication.max_relevant = MV_NEAR_SET;
  d->server.replication.play_space = (aabb){{-MV_PLAY_HALF, -40.0f, -MV_PLAY_HALF}, {MV_PLAY_HALF, 80.0f, MV_PLAY_HALF}};
}

// main lane, the frame multiplayer started the netcode: a host's wolves and NPCs
hz_internal void mv_net_up(MvApp *a) {
  a->net = multiplayer_net(a->ng);
  if (a->server_world) {
    ecs_resource_get_mut(a->server_world, MvSide)->srv = netcode_server(a->net);
    Allocator al = make_arena_allocator(a->arena);
    mv_mobs_init_server(a, &al);
  }
}


HZ_APP_API void app_init(AppMemory *memory) {
  if (!is_main_thread())
    return;
  MvApp *a = memory->state;
  a->arena = arena_create(MB(256), MB(8));
  Allocator al = make_arena_allocator(a->arena);
  a->art = ALLOC(&al, MvArt);
  a->scene = ALLOC(&al, MvScene);
  a->fire = ALLOC(&al, MvFire);
  a->crowd = ALLOC(&al, MvCrowdDraw);
  a->bodies = ALLOC(&al, MvBodies);
  a->dress = ALLOC(&al, MvBodyDress);
  a->pool = mv_body_pool_create(&al);
  a->props = ALLOC(&al, MvProps);
  a->props->inst = ALLOC_ARRAY(&al, MvPropInst, MV_INST_MAX);
  a->props->fol = ALLOC_ARRAY(&al, EcsEntity, MV_TREE_MAX * 3u);
  a->props->fol_kind = ALLOC_ARRAY(&al, u8, MV_TREE_MAX * 3u);
  a->snd = ALLOC(&al, MvAudio);
  a->tlsf = tlsf_allocator_create(GB(1), MB(8));
  a->net_alloc = make_tlsf_allocator(a->tlsf);
  a->ng = multiplayer_create(&(MultiplayerDesc){.max_players = MV_ONLINE_PLAYERS,
                                         .registry = &app_netcode_registry,
                                         .protocol_id = MV_PROTOCOL,
                                         .port = MV_PORT,
                                         .policy = ONLINE_POLICY_PUBLIC,
                                         .simulate = mv_simulate,
                                         .user = a,
                                         .rich_host = "Hosting Flaris",
                                         .rich_play = "Exploring Flaris",
                                         .bot_input = mv_bot_input,
                                         .bot_sight = MV_BOT_SIGHT,
                                         .fill = mv_net_fill});
  a->role = multiplayer_role(a->ng);
  a->net = multiplayer_net(a->ng);
  if (a->role == NETCODE_BOTS) { // --bots launched this process: bot players and the village's colliders and navmesh, no renderer or UI
    a->bots = mv_bots_create(a, &al);
    return;
  }
  mv_audio_init(a->snd, &a->net_alloc);

  EcsWorld *w = multiplayer_world(a->ng);
  a->world = w;
  ecs_resource_set_ref(w, AppMemory, memory);
  ecs_input_init(w);
  ecs_assets_init(w, NULL);
  GodRaysParams god_rays = mv_env_god_rays();
  RendererInitDesc render_desc = mv_env_renderer_desc(&god_rays);
  ecs_renderer_init(w, &render_desc);
  ecs_transform_init(w, NULL);
  ecs_terrain_init(w);
  AssetSystem *assets = ecs_resource_get_mut(w, AssetSystem);
  RendererState *r = ecs_resource_get_mut(w, RendererState);
  mv_props_init(a->props, assets);
  mv_bodies_init(a->bodies, assets);
  mv_dress_init(a->dress, assets, &al);
  a->portraits = mv_portraits_create(&al, r, assets, a->bodies, a->dress);

  a->server_world = a->role == NETCODE_HOST ? multiplayer_server_world(a->ng) : NULL;
  a->terrain = mv_terrain_create(&al);
  mv_world_init(a, w, false);
  if (a->server_world) {
    ecs_resource_set_ref(a->server_world, AppMemory, memory);
    mv_world_init(a, a->server_world, true);
  }

  mv_mobs_init(a, &al);
  a->terrain_material_asset = asset_load(MaterialBlobAsset, assets, .path = "village_mmo/materials/mv_terrain_mat.hzt");

  day_night_init(w, r, &al, DAY_NIGHT_SKY_STYLIZED);
  EcsEntity sun = ecs_entity_create(w);
  DayNightCycle cycle = day_night_cycle_default();
  EcsDirectionalLight sun_light = {.color = {1.0f, 0.95f, 0.85f, 1.0f}, .intensity = 70000.0f};
  mv_env_init(w, &cycle, &sun_light);
  cycle.palette.handle = HANDLE_CAST(HzHandle, asset_load(DayNightPalette, assets, .path = "village_mmo/day_night/hearthvale.hzt"));
  cycle.palette.type_size = sizeof(DayNightPalette);
  cycle.palette.typehash = TYPE_HASH(DayNightPalette);
  cycle.day_length = 0.0f;
  ecs_component_set(w, sun, LocalTransform, {.rotation = quat_look(v3_normalize((v3){-0.4f, -1.0f, -0.55f}), V3_UP), .scale = V3_ONE});
  ecs_component_set(w, sun, EcsDirectionalLight, sun_light);
  ecs_component_set(w, sun, DayNightCycle, cycle);
  a->sun = sun;
  EcsEntity settings = ecs_entity_create(w);
  a->settings = settings;
  ecs_component_set(w, settings, EcsSceneSettings,
                    {.ambient_color = {0.62f, 0.68f, 0.80f, 1.0f}, .ambient_intensity = 18000.0f, .fog_mode = RENDERER_FOG_LINEAR, .fog_start = 40.0f, .fog_end = 520.0f});
  ecs_component_set(w, settings, EcsPostProcessing,
                    {.exposure = 1.0f, .saturation = 1.0f, .tonemap_mode = TONEMAP_AGX, .color_filter = {1.0f, 1.0f, 1.0f, 1.0f},
                     .vignette_color = {0.0f, 0.0f, 0.0f, 1.0f}, .vignette_center = {0.5f, 0.5f}, .vignette_smoothness = 0.2f,
                     .bloom_intensity = 0.35f, .bloom_threshold = 0.9f, .bloom_scatter = 0.7f, .bloom_clamp = 65472.0f,
                     .bloom_tint = {1.0f, 1.0f, 1.0f, 1.0f}, .dither = 1.0f});

  a->camera_entity = ecs_entity_create(w);
  Camera cam = camera_create(&(CameraInitDesc){.pos = {0, 5, -5}, .target = V3_ZERO, .fov_degrees = MV_FOV_DEFAULT});
  cam.near_plane = 0.1f;
  cam.far_plane = 1500.0f;
  ecs_component_set(w, a->camera_entity, Camera, cam);
  a->camera_query = ecs_query_cached(w, EcsIn(Camera));
  a->feed_new = ALLOC_ARRAY(&al, MvPlayEntry, MV_PLAY_CAP);
  a->queue = ALLOC_ARRAY(&al, MvPlayEntry, MV_PLAY_CAP);
  a->cam = (MvCamera){.pitch = MV_PITCH_DEFAULT, .dist = MV_ZOOM_DEFAULT, .ease = MV_ZOOM_DEFAULT};
  a->volume = 1.0f;
  a->look_speed = 1.0f;
  a->chat_alloc = al;
  ui_text_editor_init(&a->chat_edit, &a->chat_alloc, 208);

  mv_crowd_draw_init(a->crowd, a->arena);
  a->ui = ui_create(&(UIInitDesc){.max_glyphs = 8192}, assets);
  mv_touch_init(a);
  a->hud_art = ALLOC(&al, MvHudArt);
  mv_hud_art_init(a->hud_art, assets);
  ui_system_attach_to_renderer(a->ui, r);
  a->gizmos = gizmos_create(&(GizmoInitDesc){.assets = assets, .renderer = r, .sample_count = render_desc.sample_count});
  gizmos_attach_to_renderer(a->gizmos, r);
  log_info("mv: % ready", fmt_cstr(a->role == NETCODE_CLIENT ? "client" : "host"));
}

// main lane, once the material has loaded: the visual ground from the same heightmap the colliders use
hz_internal void mv_terrain_visual(MvApp *a) {
  EcsWorld *w = a->world;
  AssetSystem *assets = ecs_resource_get_mut(w, AssetSystem);
  if (a->visual_stage >= 5u || !asset_is_ready(assets, a->terrain_material_asset))
    return;
  RendererState *r = ecs_resource_get_mut(w, RendererState);
  Allocator art_alloc = make_arena_allocator(a->arena);
  b32 art_done = mv_art_update(a->art, r, &art_alloc);
  if (a->visual_stage == 1u) {
    if (!art_done)
      return;
    material_set_texture(r, a->ground_material, "stone_tex", a->art->baked[MV_TEX_STONE].albedo);
    mv_build_visual(w, a->scene, a->art, r, a->arena, a->terrain);
    a->visual_stage++;
    return;
  }
  if (a->visual_stage == 2u) {
    mv_fire_init(a->fire, w, r, &art_alloc, a->scene->hearth_light, mv_smithy_hearth(a->terrain));
    mv_fx_chimneys(a->fire, w, a->scene->chimney, a->scene->chimney_n);
    a->visual_stage++;
    return;
  }
  if (a->visual_stage == 3u) {
    a->density = mv_density_begin(&art_alloc, a->terrain);
    a->density_state = 1u;
    a->visual_stage++;
    return;
  }
  if (a->visual_stage == 4u) {
    if (a->density_state < 2u)
      return;
    mv_env_grass_create(a, w);
    a->visual_stage++;
    return;
  }
  if (a->art->next <= MV_TEX_GRASS)
    return;
  HzHandleT(RendererMaterial) m = renderer_create_material_from_asset(r, assets, asset_get(assets, a->terrain_material_asset, MaterialBlobAsset));
  a->ground_material = m;
  material_set_color4(r, m, "rock", (ColorF32){mv_terrain_rock_srgb.x, mv_terrain_rock_srgb.y, mv_terrain_rock_srgb.z, 1.0f});
  material_set_color4(r, m, "grass_root", (ColorF32){mv_grass_root_srgb.x, mv_grass_root_srgb.y, mv_grass_root_srgb.z, 1.0f});
  material_set_color4(r, m, "grass_tip", (ColorF32){mv_grass_tip_srgb.x, mv_grass_tip_srgb.y, mv_grass_tip_srgb.z, 1.0f});
  material_set_texture(r, m, "mask", a->art->mask);
  material_set_texture(r, m, "grass_tex", a->art->baked[MV_TEX_GRASS].albedo);
  material_set_texture(r, m, "road_tex", a->art->baked[MV_TEX_ROAD].albedo);
  material_set_texture(r, m, "stone_tex", a->art->baked[MV_TEX_ROAD].albedo);
  a->terrain_entity = ecs_terrain_create_heightfield(
      w, &(EcsTerrainHeightfieldDesc){.origin = {a->terrain->origin, a->terrain->origin},
                                      .size = {a->terrain->size, a->terrain->size},
                                      .resolution = a->terrain->res,
                                      .height_min = a->terrain->min_y,
                                      .height_max = a->terrain->max_y,
                                      .material = m,
                                      .generate = mv_terrain_generate,
                                      .ctx = a->terrain,
                                      .name = "Ground"});
  a->visual_stage = 1u;
}

// the avatar this client owns (ghost owner 1), or none: the entity found last time is checked first, a scan only runs while there is none
hz_internal b32 mv_own(EcsWorld *w, MvBody *body, u32 *ghost, EcsEntity *entity) {
  if (*entity && ecs_entity_is_alive(w, *entity)) {
    const NetGhost *cg = ecs_component_get(w, *entity, NetGhost);
    const MvBody *cb = ecs_component_get(w, *entity, MvBody);
    if (cg && cb && cg->owner == 1 && cg->id && ecs_component_exists(w, *entity, MvInput)) {
      *body = *cb;
      *ghost = cg->id;
      return true;
    }
  }
  b32 found = false;
  ecs_query_foreach(ecs_query(w, EcsIn(NetGhost), EcsIn(MvBody), EcsWith(MvInput)), it) {
    const NetGhost *g = ecs_iter_get_component(&it, NetGhost, 0);
    const MvBody *b = ecs_iter_get_component(&it, MvBody, 1);
    for (i32 k = 0; k < it.count; k++)
      if (g[k].owner == 1 && g[k].id) {
        *body = b[k];
        *ghost = g[k].id;
        *entity = it.entities[k];
        found = true;
      }
  }
  return found;
}

// main lane: mouse and keys to the camera and the facing, and the frame's MvInput into the owned avatar
hz_internal void mv_controls(MvApp *a, InputSystem *in, f32 dt, f32 now, Camera *cam, v3 me, f32 cw, f32 ch) {
  MvCamera *c = &a->cam;
  MvClickMove *nav = &a->click_move;
  // touch claims its stick and button fingers first, so they never read as mouse clicks; the rest stay taps and drags
  b32 play = !a->typing && !a->menu;
  for (u32 b = 0; b < MV_TOUCH_MENU; b++)
    touch_controls_set_button(&a->touch, b, play, false);
  touch_controls_set_button(&a->touch, MV_TOUCH_MENU, !a->typing, a->menu != 0u);
  TouchControlsFrame tf = touch_controls_update(&a->touch, in, now);
  b32 touch = tf.active;
  b32 over_window = mv_pointer_on_window(); // a click on a window is the window's
  if (in->buttons[MOUSE_LEFT].pressed_this_frame) {
    c->lmb_travel = 0.0f;
    c->lmb_ui = over_window;
  }
  if (in->buttons[MOUSE_RIGHT].pressed_this_frame)
    c->rmb_ui = over_window;
  b32 rmb = play && in->buttons[MOUSE_RIGHT].is_pressed && !c->rmb_ui;
  b32 chord = rmb && in->buttons[MOUSE_LEFT].is_pressed && !c->lmb_ui && !touch;
  b32 chord_jump = chord && (in->buttons[MOUSE_LEFT].pressed_this_frame || in->buttons[MOUSE_RIGHT].pressed_this_frame);
  if ((in->buttons[MOUSE_LEFT].is_pressed || in->buttons[MOUSE_LEFT].released_this_frame) && !in->buttons[MOUSE_LEFT].pressed_this_frame)
    c->lmb_travel += m_absf(in->mouse_delta.x) + m_absf(in->mouse_delta.y);
  if (in->buttons[MOUSE_RIGHT].pressed_this_frame)
    c->rmb_travel = 0.0f;
  if (in->buttons[MOUSE_RIGHT].is_pressed && !in->buttons[MOUSE_RIGHT].pressed_this_frame)
    c->rmb_travel += m_absf(in->mouse_delta.x) + m_absf(in->mouse_delta.y);
  if (chord)
    c->lmb_travel = c->rmb_travel = 6.0f;
  a->clicked = in->buttons[MOUSE_LEFT].released_this_frame && c->lmb_travel < 6.0f;
  a->rclicked = in->buttons[MOUSE_RIGHT].released_this_frame && c->rmb_travel < 6.0f;
  b32 loot_click = false;
  if (a->clicked && play && !c->lmb_ui && !over_window && cam && a->own_entity) {
    EcsEntity pick = mv_target_pick(a, cam, in->mouse_pos, cw, ch);
    b32 twice = pick && pick == nav->last_pick && now - nav->last_press <= 0.40f && v2_length(v2_sub(in->mouse_pos, nav->last_pixel)) <= 12.0f;
    nav->last_pick = twice ? 0 : pick;
    nav->last_pixel = in->mouse_pos;
    nav->last_press = now;
    nav->progress_pos = me;
    nav->stalled_s = 0.0f;
    nav->ground = !pick && mv_ground_pick(a, cam, in->mouse_pos, cw, ch, &nav->goal);
    if (pick || nav->ground) {
      if (pick != a->target)
        a->vendor_open = false;
      a->target = pick;
      nav->chase = 0;
      const MvMobUnit *mob = pick ? ecs_component_get(a->world, pick, MvMobUnit) : NULL;
      if (mob) {
        nav->chase = twice && mob->state < MV_MOB_DEAD ? pick : 0;
        loot_click = mv_mob_lootable(mob);
      } else if (pick && ecs_component_get(a->world, pick, MvNpcUnit)) {
        mv_npc_talk(a, pick, me);
      }
    }
  }
  if (cam && !rmb) { // the hand over an NPC you can talk to
    b32 over = !a->gossip && mv_pick_npc(a, cam, in->mouse_pos, cw, ch) != 0;
    if (over != a->cursor_hand) {
      os_set_cursor(over ? OS_CURSOR_HAND : OS_CURSOR_ARROW);
      a->cursor_hand = over;
    }
  }
  mv_gossip_update(a, me);
  if (play && (in->buttons[KEY_TAB].pressed_this_frame || tf.buttons[MV_TOUCH_TARGET].pressed))
    mv_target_cycle(a, me, c->yaw);
  if (!a->typing && (in->buttons[KEY_ESCAPE].pressed_this_frame || tf.buttons[MV_TOUCH_MENU].pressed)) {
    nav->ground = false;
    nav->chase = nav->last_pick = 0;
    mv_escape(a);
  }
  const MvMobUnit *tu = a->target && ecs_entity_is_alive(a->world, a->target) ? ecs_component_get(a->world, a->target, MvMobUnit) : NULL;
  if (tu && tu->state >= MV_MOB_DEAD && !mv_mob_lootable(tu))
    a->target = 0; // the target stays on a corpse only while it holds loot
  if (play && in->buttons[KEY_I].pressed_this_frame)
    a->bags_open = !a->bags_open;
  if (play) {
    if (in->buttons[KEY_H].pressed_this_frame)
      mv_window_toggle(a, MV_WIN_CHARACTER);
    if (in->buttons[KEY_K].pressed_this_frame)
      mv_window_toggle(a, MV_WIN_SPELLBOOK);
    if (in->buttons[KEY_Q].pressed_this_frame)
      mv_window_toggle(a, MV_WIN_QUESTS);
    if (in->buttons[KEY_X].pressed_this_frame)
      nav->walking = !nav->walking;
  }
  os_lock_mouse(rmb);
  if (rmb && c->locked && !in->buttons[MOUSE_RIGHT].pressed_this_frame) {
    f32 dx = in->mouse_delta.x * MV_DRESS_SENSITIVITY * a->look_speed, dy = in->mouse_delta.y * MV_DRESS_SENSITIVITY * a->look_speed;
    c->yaw -= dx;
    c->pitch = m_clampf(c->pitch + dy, -0.30f, 1.38f);
  }
  c->locked = rmb;
  if (play && touch && (tf.camera_pan_px.x != 0.0f || tf.camera_pan_px.y != 0.0f)) {
    c->yaw -= tf.camera_pan_px.x * MV_DRESS_SENSITIVITY * a->look_speed;
    c->pitch = m_clampf(c->pitch + tf.camera_pan_px.y * MV_DRESS_SENSITIVITY * a->look_speed, -0.30f, 1.38f);
  }
  f32 zoom = (touch ? tf.camera_pinch_px / MV_TOUCH_PINCH_STEP : 0.0f) + (!over_window ? in->scroll_delta.y : 0.0f);
  if (play && zoom != 0.0f)
    c->dist = m_clampf(c->dist * m_powf(MV_ZOOM_STEP, -m_clampf(zoom, -20.0f, 20.0f)), MV_ZOOM_MIN, MV_ZOOM_MAX);
  if (in->scroll_delta.y != 0.0f && mv_pointer_on_chat()) // a wheel notch over the chat scrolls it by three lines, up is older
    a->chat_scroll = (u32)m_maxf(0.0f, (f32)a->chat_scroll + 3.0f * m_roundf(in->scroll_delta.y));
  mv_chat_typing(a, in);
  const MvUnit *own_u = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvUnit) : NULL;
  const MvBody *own_b = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvBody) : NULL;
  b32 dead = own_u && (own_u->flags & MV_UNIT_DEAD) && own_b;
  if (dead)
    c->char_yaw = own_b->yaw; // a corpse neither turns nor walks; the camera still orbits it, and F releases the spirit
  b32 kb = !a->typing && !a->menu;
  b32 moves = kb && own_b && !dead;
  u32 quick = moves ? a->cmd.quickslot : 0;
  for (u32 k = 0; moves && k < 9; k++)
    if (in->buttons[KEY_F1 + k].pressed_this_frame)
      quick = k + 1u;
  b32 attack = moves && (quick == 1u || tf.buttons[MV_TOUCH_ATTACK].pressed);
  u32 slot = quick >= 2u && quick <= 4u ? quick - 1u : a->cmd.ability;
  b32 chain = moves && (in->buttons[KEY_C].pressed_this_frame || a->cmd.action_slot);
  f32 turn = moves ? ((f32)in->buttons[KEY_A].is_pressed - (f32)in->buttons[KEY_D].is_pressed) * MV_TURN_RATE * dt : 0.0f;
  c->char_yaw += turn;
  if (!rmb)
    c->yaw += turn;
  v2 move = {0.0f, moves ? (f32)in->buttons[KEY_W].is_pressed - (f32)in->buttons[KEY_S].is_pressed : 0.0f};
  b32 stick = moves && touch && (tf.move.x != 0.0f || tf.move.y != 0.0f);
  if (stick) { // the stick steers as the right mouse button does: the avatar faces the camera, the stick walks and strafes
    c->char_yaw = c->yaw;
    move = (v2){m_clampf(move.x + tf.move.x, -1.0f, 1.0f), m_clampf(move.y + tf.move.y, -1.0f, 1.0f)};
  }
  b32 manual = move.x != 0.0f || move.y != 0.0f || turn != 0.0f;
  b32 approach = attack && !manual && !nav->chase && tu && tu->state < MV_MOB_EVADE && own_u && !(own_u->flags & MV_UNIT_AUTOATTACK);
  b32 stop_held = attack && nav->chase && own_u && !(own_u->flags & MV_UNIT_AUTOATTACK);
  if (!moves || manual || attack || slot || chain) {
    nav->ground = false;
    nav->chase = 0;
  }
  if (stop_held)
    attack = false;
  if (approach && mv_unit_pos(a, a->target, &nav->goal) && mv_flat_dist(me, nav->goal) > MV_APPROACH_STOP) {
    nav->chase = a->target;
    nav->progress_pos = me;
    nav->stalled_s = 0.0f;
    attack = false;
  }
  if (nav->chase && (nav->chase != a->target || !tu || tu->state >= MV_MOB_EVADE || !mv_unit_pos(a, nav->chase, &nav->goal)))
    nav->chase = 0;
  b32 held = false;
  if (nav->ground || nav->chase) {
    f32 distance = mv_flat_dist(me, nav->goal);
    f32 stop = nav->chase ? MV_APPROACH_STOP : 0.38f;
    if (distance > 0.02f)
      c->char_yaw = m_atan2f(nav->goal.x - me.x, nav->goal.z - me.z);
    b32 passed_goal = nav->ground && mv_seg_dist(nav->goal.x, nav->goal.z, nav->progress_pos.x, nav->progress_pos.z, me.x, me.z) <= stop;
    if (distance <= stop || passed_goal) {
      nav->ground = false;
      held = nav->chase != 0;
      nav->stalled_s = 0.0f;
    } else {
      if (mv_flat_dist(me, nav->progress_pos) > 0.20f) {
        nav->progress_pos = me;
        nav->stalled_s = 0.0f;
      } else {
        nav->stalled_s += dt;
      }
      if (nav->stalled_s < 1.0f)
        move.y = 1.0f;
      else {
        nav->ground = false;
        nav->chase = 0;
      }
    }
  }
  v3 foe;
  b32 fighting = own_u && (own_u->flags & MV_UNIT_AUTOATTACK) && move.x == 0.0f && move.y == 0.0f && turn == 0.0f;
  if (moves && (attack || fighting || slot || chain) && tu && tu->state < MV_MOB_DEAD && mv_unit_pos(a, a->target, &foe))
    c->char_yaw = m_atan2f(foe.x - me.x, foe.z - me.z);
  MvInput *mi = a->own_entity && ecs_entity_is_alive(a->world, a->own_entity) ? ecs_component_get_mut(a->world, a->own_entity, MvInput) : NULL; // the owned avatar, cached by mv_own
  if (mi) {
    mi->move = move;
    mi->yaw = c->char_yaw;
    b32 walk = nav->walking || (stick && tf.stick_travel < MV_TOUCH_WALK_TRAVEL);
    mi->buttons = (walk ? MV_BTN_WALK : 0u) | (held ? MV_BTN_ATTACK_HELD : 0u) | ((a->gossip || a->vendor_open) ? MV_BTN_TALK : 0u);
    b32 touch_jump = touch && tf.jump_held && !a->touch_jump_held;
    if (moves && (in->buttons[KEY_SPACE].pressed_this_frame || touch_jump || chord_jump))
      net_input_event_set(&mi->jump);
    mi->target = mv_target_ok(a) ? a->target : 0;
    if (moves && slot) {
      mi->ability_slot = slot;
      net_input_event_set(&mi->ability);
    }
    if (attack)
      net_input_event_set(&mi->attack);
    if (chain)
      net_input_event_set(&mi->action_slot);
    if (moves && quick == 9u)
      net_input_event_set(&mi->practice);
    if (moves && a->cmd.allocate && a->cmd.allocate <= 4u) {
      mi->stat_index = a->cmd.allocate - 1u;
      net_input_event_set(&mi->allocate);
    }
    if (moves && a->cmd.job_change)
      net_input_event_set(&mi->job_change);
    b32 f_press = kb && (quick == 5u || in->buttons[KEY_F].pressed_this_frame || tf.buttons[MV_TOUCH_INTERACT].pressed);
    if ((loot_click && moves) || (f_press && (dead || !mv_interact_press(a, a->own_last, a->cam.char_yaw))))
      net_input_event_set(&mi->interact); // dead: the release; not an NPC: the server loots
    if (quick >= 6u && quick <= 8u)
      a->cmd.emote = (quick == 6u ? MV_EMOTE_SIT : quick == 7u ? MV_EMOTE_WAVE : MV_EMOTE_CHEER) + 1u;
    if (a->cmd.trade_op) {
      mi->trade_op = a->cmd.trade_op;
      mi->trade_arg = a->cmd.trade_arg;
      net_input_event_set(&mi->trade);
    }
    if (a->cmd.use_slot) {
      mi->use_slot = a->cmd.use_slot - 1u;
      net_input_event_set(&mi->use);
    }
    if (a->cmd.emote) {
      mi->emote_id = a->cmd.emote - 1u;
      net_input_event_set(&mi->emote);
    }
  }
  a->touch_jump_held = tf.jump_held;
  a->cmd = (MvCommands){0};
}

// the tick wolves are drawn at: the interpolation tick of the snapshots (the predicted tick when nothing interpolates yet)
hz_internal u32 mv_draw_tick(MvApp *a) {
  NetcodeClient *c = netcode_client(a->net);
  a->draw_frac = 0.0f;
  if (!c)
    return netcode_stats(a->net).tick;
  NetTick t = netcode_client_interpolation_tick(c, &a->draw_frac);
  if (!t)
    a->draw_frac = 0.0f;
  return t ? t : netcode_stats(a->net).tick;
}

// the eye of a boom from `pivot` along -fwd, pulled in by the world: a 0.4 m ball clears the near plane; a surface already touching it (the hero against a wall) retries thinner, last a ray, so the lens is never folded into the head
hz_internal v3 mv_boom_eye(MvApp *a, const EcsPhysicsWorld *pw, v3 pivot, v3 fwd, f32 dist) {
  v3 eye = v3_sub(pivot, v3_scale(fwd, dist));
  EcsPhysicsHit hit;
  EcsPhysicsQuery cq = mv_camera_query(a->world);
  for (u32 k = 0; k < 3u; k++) {
    Collider ball = collider_sphere(V3_ZERO, k == 0 ? 0.4f : 0.2f);
    b32 hot = k < 2u ? ecs_physics_cast(pw, &ball, pivot, quat_identity(), eye, &cq, &hit) : ecs_physics_raycast(pw, pivot, eye, &cq, &hit);
    if (!hot)
      break;
    if (hit.hit.fraction * dist > 0.05f || k == 2u)
      return v3_add(pivot, v3_scale(v3_sub(eye, pivot), hit.hit.fraction));
  }
  return eye;
}

#define MV_EYE_PITCH 0.12f // a first-person view looks a little down, into the room, not at the floor by the feet

// the boom's forward at a pitch
force_inline v3 mv_boom_fwd(f32 yaw, f32 pitch) { return (v3){m_sinf(yaw) * m_cosf(pitch), -m_sinf(pitch), m_cosf(yaw) * m_cosf(pitch)}; }

// the hero's head and chest seen from `eye` past what is drawn
hz_internal b32 mv_hero_seen(MvApp *a, const EcsPhysicsWorld *pw, v3 eye, v3 feet) {
  EcsPhysicsQuery cq = mv_camera_query(a->world);
  EcsPhysicsHit hit;
  return !ecs_physics_raycast(pw, eye, (v3){feet.x, feet.y + 1.7f, feet.z}, &cq, &hit) && !ecs_physics_raycast(pw, eye, (v3){feet.x, feet.y + 1.1f, feet.z}, &cq, &hit);
}

// main lane: orbit the camera around the avatar, pulled in along the boom by what is drawn (the view layer and the ground), and further in while a root, a beam or a wall stands between the lens and the hero; it eases back out
hz_internal void mv_camera_update(MvApp *a, const AppMemory *memory, v3 feet, b32 has_own, b32 swimming) {
  MvCamera *c = &a->cam;
  v3 pivot = v3_add(feet, (v3){0.0f, MV_PIVOT_HEIGHT, 0.0f});
  if (!has_own)
    pivot = (v3){0.0f, 30.0f, 0.0f};
  f32 dist = has_own ? c->dist : 60.0f;
  const EcsPhysicsWorld *pw = ecs_resource_get(a->world, EcsPhysicsWorld);
  // a boom cut short (a ceiling, an eave, a fence or a wall behind) or one that loses the hero tilts by the nearest pitch, at most 0.6 rad either way, that has room and a view: flatter under a roof, higher over a fence
  f32 relief = 0.0f;
  if (pw && has_own && dist > 0.05f) {
    f32 room = m_minf(dist, 2.5f), best = -1.0f;
    for (u32 k = 0; k <= 12u; k++) {
      f32 off = 0.1f * (f32)((k + 1u) / 2u) * (k & 1u ? 1.0f : -1.0f), p = c->pitch - off;
      if (k > 0u && (p < -0.05f || p > 1.48f))
        continue;
      v3 f = mv_boom_fwd(c->yaw, p);
      v3 e = mv_boom_eye(a, pw, pivot, f, dist);
      f32 r = v3_length(v3_sub(e, pivot));
      if (!mv_hero_seen(a, pw, e, feet))
        continue;
      if (r >= room) {
        relief = off;
        break;
      }
      if (r > best + 0.25f) {
        best = r;
        relief = off;
      }
    }
  }
  c->relief = m_absf(relief) > m_absf(c->relief) || relief * c->relief < 0.0f ? relief : m_damp(c->relief, relief, 3.0f, memory->dt); // tilts at once, returns slowly
  v3 fwd = mv_boom_fwd(c->yaw, c->pitch - c->relief);
  v3 eye = v3_sub(pivot, v3_scale(fwd, dist));
  if (pw && dist > 0.05f)
    eye = mv_boom_eye(a, pw, pivot, fwd, dist);
  f32 reach = v3_length(v3_sub(eye, pivot)), want = reach;
  if (pw && has_own && dist > 0.05f && !mv_hero_seen(a, pw, eye, feet)) {
    for (u32 k = 1; k < 12u; k++) { // no clear spot keeps the boom; never closer than a metre
      f32 d = reach * (1.0f - (f32)k / 12.0f);
      if (d < 1.0f)
        break;
      if (mv_hero_seen(a, pw, v3_sub(pivot, v3_scale(fwd, d)), feet)) {
        want = d;
        break;
      }
    }
  }
  c->ease = want < c->ease ? want : m_damp(c->ease, want, 2.5f, memory->dt); // in at once, out slowly
  if (dist > 0.05f && c->ease < reach)
    eye = v3_sub(pivot, v3_scale(fwd, c->ease));
  c->eff = dist > 0.05f ? v3_length(v3_sub(eye, pivot)) : 0.0f;
  if (swimming)
    eye.y = m_maxf(eye.y, pivot.y + 0.1f); // the pivot is above the surface, and so is the camera
  Camera *cam = ecs_component_get_mut(a->world, a->camera_entity, Camera);
  cam->pos = dist > 0.05f ? eye : pivot;
  f32 head = dist > 0.05f ? m_clampf((1.0f - c->eff) / 0.6f, 0.0f, 1.0f) : 0.0f; // a boom folded into the head (the hero's back to a wall) is a first-person view
  v3 look = head > 0.0f ? mv_boom_fwd(c->yaw, m_lerpf(c->pitch - c->relief, m_minf(c->pitch - c->relief, MV_EYE_PITCH), head)) : fwd;
  cam->rot = quat_look(v3_scale(look, -1.0f), V3_UP); // the engine looks along its z axis backwards
  cam->lod_origin = cam->pos;
  cam->fov = MV_FOV_DEFAULT;
}

// the mobs without a skinned body from their splines at the interpolation tick, as their level-of-detail mesh; a corpse lies down
hz_internal void mv_draw_wolves(MvApp *a) {
  if (a->click_move.ground)
    gizmos_draw_circle(a->gizmos, v3_add(a->click_move.goal, (v3){0,0.07f,0}),
                       quat_rotate_x(-M_PI * 0.5f), 0.42f, 32, (ColorF32){0.30f,0.95f,0.80f,1}, 2.0f, true);
  MvPut put = {.d = a->crowd};
  for (u32 k = 0; k < put.d->wolf_n && k < MV_SPAWN_COUNT; k++) {
    const MvMobEntry *m = &put.d->wolves[k];
    if (!m->skinned && m->kind < MV_FAMILIES)
      mv_crowd_lod_mob(&put, m->kind, m->pos, m->yaw, mv_families[m->kind].size * (m->kind == MV_FAM_CAT ? 10.0f / 3.0f : 1.0f), m->dead, m->moving, m->phase);
  }
  if (mv_target_ok(a)) {
    v3 p;
    const MvMobUnit *tu = ecs_component_get(a->world, a->target, MvMobUnit);
    if (tu && tu->state < MV_MOB_DEAD && mv_unit_pos(a, a->target, &p)) // no ring on a corpse
      gizmos_draw_circle(a->gizmos, v3_add(p, (v3){0.0f, 0.06f, 0.0f}), quat_from_euler((v3){-0.5f * M_PI, 0.0f, 0.0f}), 0.25f + 0.6f * mv_families[tu->family % MV_FAMILIES].size, 40,
                         (ColorF32){1.0f, 0.85f, 0.15f, 1.0f}, 3.0f, true);
  }
}

// one near ghost without a skinned body yet, as its level-of-detail mesh
hz_internal void mv_draw_near(MvApp *a, const MvNearEntry *n) {
  MvPut put = {.d = a->crowd};
  u32 class_id = n->class_id;
  MvAppearance ap = n->slot >= MV_HERO_SLOT ? mv_player_appearance(&(MvLook){.v = n->look}, &class_id) : mv_appearance(&(MvLook){.v = n->look});
  v4 trig = {m_sinf(n->yaw), m_cosf(n->yaw), m_sinf(0.5f * n->yaw), m_cosf(0.5f * n->yaw)};
  mv_crowd_lod(&put, n->feet, trig, &ap, class_id, MV_STATE_NONE, n->moving ? 2.0f : 0.0f, n->phase, 1.0f);
}

hz_internal void mv_draw_world(MvApp *a, RendererState *r, const AppMemory *memory) {
  if (a->scene->built) {
    mv_scene_draw(a->scene, r);
    const DayNightState *dn = ecs_resource_get(a->world, DayNightState);
    mv_art_daylight(a->art, r, dn ? dn->daylight : 1.0f);
  }
  const MvCrowdDraw *cd = a->crowd;
  for (u32 k = 0; k < cd->near_n && k < MV_NEAR_MAX; k++)
    if (!cd->listed[k].skinned)
      mv_draw_near(a, &cd->listed[k]);
  mv_draw_wolves(a);
  mv_draw_npcs(a);
  mv_draw_weapons(a);
  mv_crowd_submit(a, r);
}

hz_internal void mv_ui(MvApp *a, const InputSystem *in, const AppMemory *memory, const MvBody *own, b32 has_own) {
  Allocator ta = tctx_temp_allocator(NULL);
  a->clock = (f32)memory->total_time;
  if (a->err_local) {
    a->err_code = a->err_local;
    a->err_time = a->clock;
    a->err_local = 0;
  }
  ui_begin_frame(a->ui, in, memory->dt);
  MvHudView view = {.has_own = has_own, .pos = own->pos, .tick = a->net ? netcode_stats(a->net).tick : 0u};
  if (has_own) {
    const MvUnit *u = ecs_component_get(a->world, a->own_entity, MvUnit);
    const MvCaster *cs = ecs_component_get(a->world, a->own_entity, MvCaster);
    const MvPurse *pu = ecs_component_get(a->world, a->own_entity, MvPurse);
    if (u && cs && pu) {
      view.unit = *u;
      view.caster = *cs;
      view.purse = *pu;
      if (cs->error_seq != a->err_seq) {
        a->err_seq = cs->error_seq;
        a->err_code = cs->error_code;
        a->err_time = (f32)memory->total_time;
        mv_snd_play(a->snd, MVS_UI_ERROR, V3_ZERO, 1.0f, false);
      }
    } else {
      view.has_own = false;
    }
  }
  mv_hud(a, &ta, &view, ecs_query_get_singleton(Camera, a->camera_query), (f32)memory->canvas_width, (f32)memory->canvas_height,
         (f32)memory->total_time, memory);
  touch_controls_draw(&a->touch, a->ui);
  ui_finish_layout(a->ui);
}

HZ_APP_API void app_update_and_render(AppMemory *memory) {
  MvApp *a = memory->state;
  if (a->role == NETCODE_BOTS) {
    mv_bots_frame(a->bots, m_minf(memory->dt, 1.0f / 20.0f));
    lane_sync(); // the paths answered this frame are published before any bot reads them
    multiplayer_frame(a->ng, memory->dt, true);
    return;
  }
  EcsWorld *w = a->world;
  ui_font_update(a->ui);
  f32 dt = m_minf(memory->dt, 1.0f / 20.0f);
  InputSystem *in = ecs_resource_get_mut(w, InputSystem);
  if (is_main_thread()) {
    input_update(in, &memory->input_events, memory->total_time);
    multiplayer_frame(a->ng, memory->dt, true); // Kaigen Online, and the netcode's start
    if (!a->net && multiplayer_net(a->ng))
      mv_net_up(a);
    if (a->net) {
      ecs_netcode_schedule_receive(w);
      ecs_schedule(w, mv_body_pose);
    }
  }
  lane_sync();
  ecs_assets_schedule(w);
  ecs_flush(w, memory->dt);
  if (is_main_thread() && a->net) {
    a->draw_tick = mv_draw_tick(a);
    mv_controls(a, in, dt, (f32)memory->total_time, ecs_query_get_singleton(Camera, a->camera_query), a->own_last, (f32)memory->canvas_width, (f32)memory->canvas_height);
  }
  lane_sync();
  if (a->net) {
    ecs_netcode_simulate(w);
    if (is_main_thread())
      ecs_netcode_schedule_send(w);
  }
  MvBody own = {0};
  b32 has_own = false;
  if (is_main_thread()) {
    mv_terrain_visual(a);
    mv_mobs_bind(a);
    has_own = a->net && mv_own(w, &own, &a->own_ghost, &a->own_entity);
    if (has_own) {
      a->own_last = own.pos;
      mv_clock_frame(a);
    }
    mv_feed_play(a, (f32)memory->total_time, has_own ? a->own_entity : 0);
    if (has_own)
      mv_fx_corpses(a, (f32)memory->total_time, own.pos);
    mv_camera_update(a, memory, own.pos, has_own, has_own && (own.flags & MV_BODY_SWIM) != 0u);
    mv_foliage_hero(a->props, ecs_resource_get_mut(w, RendererState), w, v3_add(own.pos, (v3){0.0f, 1.0f, 0.0f}), has_own);
    {
      f32 ix = m_minf(own.pos.x - 19.7f, 52.6f - own.pos.x), iz = 13.0f - m_absf(own.pos.z);
      a->indoor = has_own ? m_smoothstepf(-0.5f, 1.5f, m_minf(ix, iz)) : 0.0f;
      const DayNightState *dn_fog = ecs_resource_get(w, DayNightState);
      a->forest += (m_clampf(mv_tree_density(own.pos.x, own.pos.z) / 0.45f, 0.0f, 1.0f) - a->forest) * m_minf(1.0f, memory->dt * 4.0f);
      ecs_resource_set(w, MvIndoor, {.amount = a->indoor, .forest = a->forest, .daylight = m_smoothstepf(0.0f, 25.0f, dn_fog ? dn_fog->sun_elevation_deg : 70.0f)});
    }
    day_night_schedule(w);
    ecs_schedule_single(w, mv_indoor_light); // after the palette writes the ambient, before the renderer reads it
    mv_crowd_begin(a, (f32)memory->total_time, memory->dt, has_own && a->cam.eff < 0.9f, memory->canvas_width, memory->canvas_height);
    ecs_schedule(w, mv_track_attach);
    ecs_schedule(w, mv_npc_attach);
    ecs_schedule(w, mv_mob_attach);
    ecs_schedule_unsafe_resource_access(w, mv_crowd_track); // lanes reserve instance slots with atomic adds
    ecs_schedule_unsafe_resource_access(w, mv_npc_collect); // before the drive: a body never draws a frame behind its NPC's pose
    ecs_schedule_unsafe_resource_access(w, mv_wolf_collect);
    ecs_schedule_unsafe_resource_access(w, mv_body_drive); // after every lending: lanes append footsteps and parked bodies with atomic adds
    mv_feed_begin(a);
    ecs_schedule(w, mv_feed_attach);
    ecs_schedule_unsafe_resource_access(w, mv_feed_gather); // lanes reserve list entries with an atomic add
    ecs_transform_schedule(w);
    ecs_camera_schedule(w, &(EcsCameraScheduleDesc){.transform_sync_off = true});
    ecs_terrain_schedule(w);
    ecs_renderer_schedule_pose(w);
    ecs_schedule(w, mv_body_gesture); // between the sampled clip and the skin
    ecs_renderer_schedule_skin(w);
  }
  lane_sync();
  ecs_flush(w, memory->dt);
  if (a->density_state == 1u) { // the grass density mask's rows, split over every lane
    Range(u32) rows = lane_range(MV_MASK_RES);
    mv_density_rows(&a->density, rows.min, rows.max);
    lane_sync();
    if (is_main_thread())
      a->density_state = 2u;
  }
  if (is_main_thread()) {
    RendererState *r = ecs_resource_get_mut(w, RendererState);
    mv_env_frame(w, a->settings, a->indoor);
    mv_env_grass_bind(a, w);
    day_night_sync(w, r);
    mv_props_update(a->props, w, ecs_resource_get_mut(w, AssetSystem), a->terrain, a->scene, a->arena);
    mv_body_pool_update(a->pool, w, a->bodies);
    mv_dress_update(a->dress, a->crowd, a->pool, r, w, ecs_resource_get(w, AssetSystem));
    mv_portraits_update(a->portraits);
    mv_draw_world(a, r, memory);
    Camera *cam = ecs_query_get_singleton(Camera, a->camera_query);
    if (cam)
      mv_fire_frame(a->fire, w, cam, memory->dt, memory->total_time);
    mv_audio_ui(a->snd, (a->gossip ? MV_UI_GOSSIP : 0u) | (a->vendor_open ? MV_UI_VENDOR : 0u) | (a->bags_open ? MV_UI_BAGS : 0u) | (a->menu ? MV_UI_MENU : 0u) | (a->window ? MV_UI_WINDOW : 0u), (u64)a->target);
    if (cam) { // the ear at the hero's head, turned the way the camera looks; the village's sources where they stand
      const MvIndoor *ind = ecs_resource_get(w, MvIndoor);
      v3 forge = mv_smithy_hearth(a->terrain);
      mv_audio_frame(a->snd, &(MvAudioFrame){.assets = ecs_resource_get_mut(w, AssetSystem), .pw = ecs_resource_get(w, EcsPhysicsWorld), .occl = mv_camera_query(w),
                                             .ear = has_own ? v3_add(own.pos, (v3){0.0f, MV_PIVOT_HEIGHT, 0.0f}) : cam->pos, .fwd = camera_forward(cam), .dt = memory->dt, .now = (f32)memory->total_time,
                                             .day = ind ? ind->daylight : 1.0f, .indoor = ind ? ind->amount : 0.0f, .forest = ind ? ind->forest : 0.0f, .terrain = a->terrain, .mask = a->art->mask_px, .ground = a->density_state >= 2u ? a->density.px : NULL,
                                             .forge = v3_add(forge, (v3){1.3f, 0.6f, 0.0f}), .anvil = v3_add(forge, (v3){3.2f, 0.9f, 2.6f}), .inn = (v3){39.0f, 1.2f, -10.6f},
                                             .plaza = (v3){MV_PLAZA_X, mv_terrain_y(a->terrain, MV_PLAZA_X, MV_PLAZA_Z) + 1.6f, MV_PLAZA_Z}, .pond = (v3){-84.7f, mv_terrain_y(a->terrain, -84.7f, -22.7f) + 0.5f, -22.7f},
                                             .smithy_box = (v4){mv_smithy_def.x0, mv_smithy_def.z0, mv_smithy_def.x1, mv_smithy_def.z1}, .inn_box = (v4){mv_inn_def.x0, mv_inn_def.z0, mv_inn_def.x1, mv_inn_def.z1}});
    }
    if (cam)
      gizmos_prepare(a->gizmos, &(GizmoFlushDesc){.camera = cam, .line_width = 2.0f, .screen_width = memory->canvas_width,
                                                   .screen_height = memory->canvas_height});
    mv_ui(a, in, memory, &own, has_own);
  }
  lane_sync();
  Camera *cam = ecs_query_get_singleton(Camera, a->camera_query);
  if (cam)
    renderer_update(ecs_resource_get_mut(w, RendererState),
                    &(RendererBeginFrameDesc){.camera = cam, .clear_color = (ColorF32){0.53f, 0.68f, 0.76f, 1.0f},
                                              .time = memory->total_time});
}

// main lane, after the last frame: a hosted Kaigen Online session ends, the netcode closes its connections
void app_shutdown(AppMemory *memory) {
  MvApp *a = memory->state;
  if (a->ng)
    multiplayer_destroy(a->ng);
}

HZ_APP_API size_t app_state_size(void) { return sizeof(AppState); }
