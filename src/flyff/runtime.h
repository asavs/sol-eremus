#ifndef FLYFF_RUNTIME_H
#define FLYFF_RUNTIME_H

#include "app/app.h"
#include "hz_engine.h"
#include "lib/thread_context.h"
#include "os/os.h"
#include "private/ready.h"
#include "assets/assets.h"
#include "ecs/ecs.h"
#include "ecs/ecs_assets/ecs_assets.h"
#include "ecs/renderer/ecs_renderer.h"
#include "ecs/transform/ecs_transform.h"
#include "input.h"
#include "lib/allocator_tlsf.h"
#include "lib/hzmath.h"
#include "rendering/camera.h"
#include "rendering/renderer.h"
#include "ui/ui.h"
#include "models.h"
#include "world.h"
#include "media.h"
#include "browser_ready.h"
#if FF_PLAYABLE
#include "town.h"
#include "navigation.h"
#include "collision.h"
#include "player_motion.h"
#include "motion_world.h"
#include "effects.h"
#include "play_equipment.h"
#include "play_ride.h"
#include "play_sim.h"
#include "play_interact.h"
#include "surface_pick.h"
#include "click_dispatch.h"
#include "play_hud.h"
#include "play_input.h"
#include "world_messages.h"
#include "guide.h"
#include <string.h>
#include "guide_applets.h"
#include "guide_npcs.h"
#include "tutorial.h"
#include "npcs.h"
#include "items.h"
#include "play_items.h"
#include "play_party.h"
#include "build_ui.h"
#endif


typedef struct {
  EcsWorld *ecs;
  AssetSystem *assets;
  RendererState *renderer;
  UISystem *ui;
  TLSFAllocator *heap;
  Allocator allocator;
  InputSystem input;
  FlyffWorldState field;
  FfMedia media;
  FfModelInstance player;
  u32 inspector;
  b32 player_live, music_reported, world_reported, browser_ready_sent;
  u32 tut_report;
  HzHandleT(UIFontFamily) font_family;
  b32 font_reported;
  Camera camera;
  v3 focus;
  f32 heading, yaw, pitch, distance, jump_y;
#if FF_PLAYABLE
  FfPlay play;
  FfInteraction interact;
  FfTutorial tutorial;
  FfGuide guide;
  FfApplets applets;
  FfNpcs town;
  FfQuests quests;
  u32 quest_rng;
  i64 quest_exp;
  FfPlayHud hud;
  FfEquipment equipped;
  FfRide ride;
  FfItemUi items;
  FfPartyUi party;
  // a click or ClearDest waiting for the next step's ControlGround
  FfMotionInput queued;
  b32 navigating;
  FfMotion motion;
  FfCamera cam;
  FfKeys keys;
  u32 world_touch_id;
  b32 world_touch;
  v3 eye;
  f32 motion_clock;
  u32 player_seq;
  i32 landing;
  f32 report_clock, parity_clock;
  v3 parity_last;
  FfEffects effects;
  FfBuild build;
  EcsWorld *server; // the authoritative world: a host's second one, a dedicated server's own
  b32 dedicated;    // --server: no player in this process
  Netcode *net;
  NetcodeClient *client;
  OsStoreOp *guest_op; // reading or writing this machine's guest key
  u64 guest;           // the key, once read or made
  b32 guest_ready;     // the key is read, or made and kept
  b32 guest_failed;    // the store or the random source failed: no key this run
  FfTownAsks asks;
  FfTownSeen seen;
#endif
} FlyffRuntime;

#if FF_PLAYABLE
void ff_world_frame_inputs(FlyffRuntime *s, AppMemory *memory, b32 over_ui);
void ff_play_frame(FlyffRuntime *s, AppMemory *memory);
#endif

#endif
