#ifndef FLYFF_BROWSER_READY_MESSAGE
#define FLYFF_BROWSER_READY_MESSAGE

#include "host/host.h"

// Sent once the avatar, the terrain under it and the shaders that draw them are actually resident.
// The web page holds its loading state until this arrives; no distant tile gates it.
HZ_HOST_MESSAGE(TO_HOST)
typedef struct {
  u32 frame;        // renderer frames drawn when the world became drawable
  u32 player_parts; // draw parts of the avatar that are resident
  u32 terrain;      // 1: the ground tile under the player is resident
} BrowserReady;
#endif

// The generator's header declares the sender after including this file, so the tick helpers are
// only compiled by the app's own second include, once HZ_HOST_TAG_BROWSER_READY exists.
#if defined(HZ_HOST_TAG_BROWSER_READY) && !defined(FLYFF_BROWSER_READY_TICK) && __has_include("private/models.inc")
#define FLYFF_BROWSER_READY_TICK

#include "assets/assets.h"
#include "ecs/ecs.h"
#include "ecs/ecs_assets/ecs_assets.h"
#include "ecs/renderer/ecs_renderer.h"
#include "ecs/transform/ecs_transform.h"
#include "lib/hzmath.h"
#include "rendering/renderer.h"
#include "models.h"
#include "world.h"

// a spawned instance whose every part is uploaded to the renderer and linked into the ECS render graph
static b32 ff_browser_drawable(EcsWorld *w, const AssetSystem *assets, const RendererState *r,
                               const FfModelInstance *instance) {
  if (!instance || !instance->count) return false;
  for (u32 i = 0; i < instance->count; ++i) {
    const FfDraw *draw = &instance->draws[i];
    if (!draw->entity || !handle_is_valid(draw->model)) return false;
    if (!asset_is_ready(assets, draw->model)) return false;
    if (!handle_is_valid(renderer_model_for_model_asset(r, draw->model))) return false;
    if (!ecs_component_get(w, draw->entity, EcsModelInstance) &&
        !ecs_component_get(w, draw->entity, EcsSubMeshInstance))
      return false;
  }
  return true;
}

// the tile whose ground the player stands on, or NULL while streaming has not placed it
static const FlyffTileSlot *ff_browser_center_tile(const FlyffWorldState *field, v3 focus) {
  f32 span = 128 * ff_world_mpu;
  i32 x = (i32)m_floorf(focus.x / span), z = (i32)m_floorf(-focus.z / span);
  for (u32 i = 0; i < ARRAY_SIZE(field->slots); ++i) {
    const FlyffTileSlot *slot = &field->slots[i];
    if (slot->tile && slot->tile->x == x && slot->tile->z == z) return slot;
  }
  return NULL;
}

// main lane, after renderer_update: reports the first frame the avatar and its own tile are drawable
static void ff_browser_ready_tick(EcsWorld *w, AssetSystem *assets, RendererState *r, FlyffWorldState *field,
                                  const FfModelInstance *player, v3 focus, b32 player_live, b32 guide_ready,
                                  b32 *sent) {
  if (*sent) return;
  b32 player_ok = !FF_HAS_PLAYER ||
                  (player_live && ff_browser_drawable(w, assets, r, player) &&
                   (player->sampled || !player->draws[0].def || !player->draws[0].def->motion_count));
  const FlyffTileSlot *center = ff_browser_center_tile(field, focus);
  if (!player_ok || !guide_ready || !center || !ff_browser_drawable(w, assets, r, &center->ground)) return;
  // the engine uploads a model with its textures; an empty queue means nothing the world draws is still arriving
  if (!renderer_pipelines_ready(r) || renderer_texture_prewarm_pending(r) != 0 || renderer_frames_drawn(r) < 2) return;
  BrowserReady ready = {.frame = (u32)renderer_frames_drawn(r), .player_parts = player->count, .terrain = 1};
  if (!hz_host_send_browser_ready(&ready, HZ_HOST_NO_TAIL)) return;
  *sent = true;
  log_info("FlyFF browser ready: avatar and centre ground drawable at frame %", fmt_u32(ready.frame));
}
#endif
