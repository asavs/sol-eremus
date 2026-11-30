#ifndef FF_MEDIA_H
#define FF_MEDIA_H

#include "engine/audio.h"
#include "engine/rendering/material.h"
#include "engine/ui/ui.h"

typedef struct {
  u32 texture;
  i32 x, y, width, height;
  HzUIFloatingAttachPointType anchor;
  u32 hover_plus_one, pressed_plus_one;
} FfHudPlacement;

typedef struct {
  u32 id;
  b32 music;
  const char *asset;
} FfCue;

#include "private/media.inc"

typedef struct {
  AssetSystem *assets;
  AudioSystem audio;
  HzHandleT(AudioSource) sources[FF_CUES_COUNT + 1];
  HzHandleT(AudioVoice) music;
  HzHandleT(TextureBlobAsset) images[FF_TEXTURES_COUNT + 1];
  GpuTexture textures[FF_TEXTURES_COUNT + 1];
  b32 image_finished[FF_TEXTURES_COUNT + 1];
} FfMedia;

hz_internal void ff_media_init(FfMedia *m, Allocator *allocator, AssetSystem *assets) {
  m->assets = assets;
  for (u32 i = 0; i < FF_TEXTURES_COUNT; i++)
    m->images[i] = asset_load(TextureBlobAsset, assets, .path = ff_textures[i]);
  if (FF_CUES_COUNT) {
    m->audio = audio_system_init(allocator, &(AudioSystemDesc){
        .voice_pool = 128, .max_active = 32, .source_pool = FF_CUES_COUNT + 1});
    for (u32 i = 0; i < FF_CUES_COUNT; i++)
      if (ff_cues[i].asset) {
        m->sources[i] = audio_source_from_asset(&m->audio, assets, ff_cues[i].asset);
        if (ff_cues[i].music)
          audio_bus_set_tap(&m->audio, AUDIO_BUS_MUSIC, true);
      }
  }
}

hz_internal void ff_media_tick(FfMedia *m, f32 dt) {
  for (u32 i = 0; i < FF_TEXTURES_COUNT; i++) {
    if (m->image_finished[i] || !asset_is_ready(m->assets, m->images[i]))
      continue;
    TextureBlobAsset *image = asset_get(m->assets, m->images[i], TextureBlobAsset);
    u32 size = 0;
    u8 *pixels = image ? blob_asset_ref_resolve_raw(m->assets, &image->image, &size) : NULL;
    if (pixels && size)
      m->textures[i] = gpu_make_texture(&(GpuTextureDesc){
          .data = pixels, .size = size, .data_type = GPU_TEXTURE_DATA_FILE, .is_srgb = image->is_srgb});
    if (!handle_is_valid(m->textures[i]))
      log_error("Could not upload FlyFF HUD texture %", fmt_cstr(ff_textures[i]));
    m->image_finished[i] = true;
  }
  if (!FF_CUES_COUNT)
    return;
  audio_system_resolve_pending(&m->audio, m->assets);
  if (!handle_is_valid(m->music))
    for (u32 i = 0; i < FF_CUES_COUNT; i++)
      if (ff_cues[i].music && handle_is_valid(m->sources[i]) &&
          audio_source_sample_rate(&m->audio, m->sources[i])) {
        m->music = audio_play(&m->audio, m->sources[i], &(AudioPlayDesc){
            .volume = 1.0f, .pitch = 1.0f, .loop = true, .bus = AUDIO_BUS_MUSIC});
        break;
      }
  audio_system_update(&m->audio, dt);
}

hz_internal b32 ff_media_sfx(FfMedia *m, u32 id) {
  for (u32 i = 0; i < FF_CUES_COUNT; i++)
    if (!ff_cues[i].music && ff_cues[i].id == id) {
      if (!ff_cues[i].asset)
        return true;
      if (!handle_is_valid(m->sources[i]) || !audio_source_sample_rate(&m->audio, m->sources[i]))
        return false;
      HzHandleT(AudioVoice) voice = audio_play(&m->audio, m->sources[i], &(AudioPlayDesc){
          .volume = 1.0f, .pitch = 1.0f, .bus = AUDIO_BUS_SFX});
      return handle_is_valid(voice);
    }
  return false;
}

hz_internal void ff_media_draw(FfMedia *m, const InputSystem *input) {
  for (u32 i = 0; i < FF_PLACEMENTS_COUNT; i++) {
    const FfHudPlacement *p = ff_placements + i;
    HzUIElementId id = ui_idi("FlyffHud", i);
    u32 texture = p->texture;
    if (p->hover_plus_one && ui_pointer_over(id)) {
      texture = p->hover_plus_one - 1;
      if (p->pressed_plus_one && input->buttons[MOUSE_LEFT].is_pressed)
        texture = p->pressed_plus_one - 1;
    }
    if (!handle_is_valid(m->textures[texture]))
      continue;
    ui_element({
        .id = id,
        .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                     .attach_points = {.parent = p->anchor, .element = UI_ATTACH_POINT_LEFT_TOP},
                     .offset = {(f32)p->x, (f32)p->y},
                     .z_index = (i16)(i + 1),
                     .pointer_capture_mode = p->hover_plus_one ? UI_POINTER_CAPTURE_MODE_CAPTURE : UI_POINTER_CAPTURE_MODE_PASSTHROUGH},
        .pointer_capture_mode = p->hover_plus_one ? UI_POINTER_CAPTURE_MODE_CAPTURE : UI_POINTER_CAPTURE_MODE_PASSTHROUGH,
        .layout = {.sizing = {.width = ui_sizing_fixed((f32)p->width),
                              .height = ui_sizing_fixed((f32)p->height)}},
        .image = {.texture = m->textures[texture]},
    }) {}
  }
}

hz_internal void ff_media_shutdown(FfMedia *m) {
  for (u32 i = 0; i < FF_TEXTURES_COUNT; i++) {
    if (handle_is_valid(m->textures[i]))
      gpu_destroy_texture(m->textures[i]);
    if (handle_is_valid(m->images[i]))
      asset_unload(m->assets, HANDLE_CAST(AssetHandle, m->images[i]));
  }
  if (FF_CUES_COUNT) {
    for (u32 i = 0; i < FF_CUES_COUNT; i++)
      if (handle_is_valid(m->sources[i]))
        audio_source_release(&m->audio, m->sources[i]);
    audio_system_shutdown(&m->audio);
  }
}

#endif
