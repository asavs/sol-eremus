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

typedef struct { i32 left, top, right, bottom; u32 cue; b32 loop; } FfAudioZone;
typedef struct { u32 mover; CString motion; f32 seconds; u32 cue; } FfMotionSound;
typedef struct { u32 id, value; } FfAudioPair;
typedef struct { u32 cue; CString path; u64 bytes; } FfMusicStream;
typedef struct { f32 remaining; u32 cue; } FfPendingSound;
DYN_ARRAY_TYPEDEF(FfPendingSound);

#include "private/media.inc"

typedef struct {
  AssetSystem *assets;
  AudioSystem audio;
  HzHandleT(AudioSource) sources[FF_CUES_COUNT + 1];
  HzHandleT(AudioVoice) music;
  HzHandleT(AudioVoice) level_music;
  DynArray(FfPendingSound) pending;
  u32 region_cue;
  b32 unlocked, music_requested, region_loop, entered[FF_ZONES_COUNT + 1];
  HzHandleT(TextureBlobAsset) images[FF_TEXTURES_COUNT + 1];
  GpuTexture textures[FF_TEXTURES_COUNT + 1];
  b32 image_finished[FF_TEXTURES_COUNT + 1];
} FfMedia;

hz_internal void ff_media_init(FfMedia *m, Allocator *allocator, AssetSystem *assets) {
  m->assets = assets;
#if !defined(WASM)
  m->unlocked = true;
#endif
  for (u32 i = 0; i < FF_TEXTURES_COUNT; i++)
    m->images[i] = asset_load(TextureBlobAsset, assets, .path = ff_textures[i]);
  if (FF_CUES_COUNT) {
    m->audio = audio_system_init(allocator, &(AudioSystemDesc){
        .voice_pool = 128, .max_active = 32, .source_pool = FF_CUES_COUNT + 1});
    m->pending.allocator = allocator;
    for (u32 i = 0; i < FF_CUES_COUNT; i++)
      if (ff_cues[i].asset) {
        const FfMusicStream *stream = NULL;
        for (u32 j = 0; ff_cues[i].music && j < FF_STREAMS_COUNT; j++)
          if (ff_streams[j].cue == ff_cues[i].id)
            stream = &ff_streams[j];
        m->sources[i] = stream ? audio_source_from_qoa_file(&m->audio, &(AudioQoaFileDesc){
            .path = stream->path, .size = stream->bytes}) :
            audio_source_from_asset(&m->audio, assets, ff_cues[i].asset);
        if (!handle_is_valid(m->sources[i]))
          log_error("FlyFF audio: source failed for cue %", fmt_u32(ff_cues[i].id));
        if (ff_cues[i].music && !FF_ZONES_COUNT) {
          m->region_cue = ff_cues[i].id;
          m->region_loop = m->music_requested = true;
        }
        if (ff_cues[i].music)
          audio_bus_set_tap(&m->audio, AUDIO_BUS_MUSIC, true);
      }
  }
}

hz_internal void ff_media_audio_gesture(FfMedia *m) { m->unlocked = true; }

hz_internal void ff_media_location(FfMedia *m, v3 position) {
  i32 x = (i32)position.x, z = (i32)-position.z;
  for (u32 i = 0; i < FF_ZONES_COUNT; i++) {
    const FfAudioZone *r = &ff_zones[i];
    b32 inside = x >= r->left && x < r->right && z >= r->top && z < r->bottom;
    if (inside && !m->entered[i]) {
      m->region_cue = r->cue;
      m->region_loop = r->loop;
      m->music_requested = true;
      log_info("FlyFF RGN music cue % selected", fmt_u32(r->cue));
    }
    m->entered[i] = inside;
  }
}

hz_internal HzHandleT(AudioVoice) ff_media_play(FfMedia *m, u32 id, b32 music, b32 loop) {
  if (m->unlocked)
    for (u32 i = 0; i < FF_CUES_COUNT; i++)
      if (ff_cues[i].music == music && ff_cues[i].id == id &&
          handle_is_valid(m->sources[i]) && audio_source_sample_rate(&m->audio, m->sources[i]))
        return audio_play(&m->audio, m->sources[i], &(AudioPlayDesc){
            .volume = 1.0f, .pitch = 1.0f, .loop = loop, .bus = music ? AUDIO_BUS_MUSIC : AUDIO_BUS_SFX});
  return INVALID_HANDLE_T(HzHandleT(AudioVoice));
}

hz_internal void ff_media_level(FfMedia *m) {
  if (!FF_LEVEL_MUSIC || !m->unlocked) return;
  HzHandleT(AudioVoice) next = ff_media_play(m, FF_LEVEL_MUSIC, true, false);
  if (!handle_is_valid(next)) return;
  if (audio_voice_playing(&m->audio, m->level_music))
    audio_voice_stop(&m->audio, m->level_music, 0);
  if (audio_voice_playing(&m->audio, m->music))
    audio_voice_stop(&m->audio, m->music, 0);
  m->music = INVALID_HANDLE_T(HzHandleT(AudioVoice));
  m->level_music = next;
  m->music_requested = m->region_loop;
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
  if (m->unlocked && m->music_requested && !audio_voice_playing(&m->audio, m->level_music)) {
    HzHandleT(AudioVoice) next = ff_media_play(m, m->region_cue, true, m->region_loop);
    if (handle_is_valid(next)) {
      if (audio_voice_playing(&m->audio, m->music))
        audio_voice_stop(&m->audio, m->music, 0);
      m->music = next;
      m->music_requested = false;
    }
  }
  u32 keep = 0;
  for (u32 i = 0; i < m->pending.len; i++) {
    FfPendingSound sound = m->pending.items[i];
    sound.remaining -= dt;
    if (sound.remaining <= 0)
      ff_media_play(m, sound.cue, false, false);
    else
      m->pending.items[keep++] = sound;
  }
  m->pending.len = keep;
  audio_system_update(&m->audio, dt);
}

hz_internal b32 ff_media_sfx(FfMedia *m, u32 id) {
  for (u32 i = 0; i < FF_CUES_COUNT; i++)
    if (!ff_cues[i].music && ff_cues[i].id == id && !ff_cues[i].asset) return true;
  HzHandleT(AudioVoice) voice = ff_media_play(m, id, false, false);
  return handle_is_valid(voice);
}

hz_internal void ff_media_combat_timed(FfMedia *m, u32 mover, CString motion, f32 speed, f32 windup) {
  if (!m->unlocked || !motion || speed <= 0 || windup < 0) return;
  for (u32 i = 0; i < FF_SOUNDS_COUNT; i++) {
    const FfMotionSound *s = &ff_sounds[i];
    if (s->mover != mover || !cstr_equal(s->motion, motion)) continue;
    f32 delay = windup + s->seconds / speed;
    if (delay == 0)
      ff_media_sfx(m, s->cue);
    else
      dyn_arr_append(m->pending, ((FfPendingSound){delay,s->cue}));
  }
}

hz_internal void ff_media_combat(FfMedia *m, u32 mover, CString motion) {
  ff_media_combat_timed(m, mover, motion, 1, 0);
}

hz_internal void ff_media_impact(FfMedia *m, u32 item) {
  for (u32 i = 0; i < FF_IMPACTS_COUNT; i++)
    if (ff_impacts[i].id == item) ff_media_sfx(m, ff_impacts[i].value);
}

hz_internal void ff_media_mob_impact(FfMedia *m, u32 mover) {
  for (u32 i = 0; i < FF_MOB_ITEMS_COUNT; i++)
    if (ff_mob_items[i].id == mover) ff_media_impact(m, ff_mob_items[i].value);
}

hz_internal void ff_media_draw(FfMedia *m, const InputSystem *input, u32 hidden) {
  for (u32 i = 0; i < FF_PLACEMENTS_COUNT; i++) {
    if (hidden & (1u << i)) continue;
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
    if (m->pending.items) ALLOC_FREE(m->pending.allocator, m->pending.items);
    for (u32 i = 0; i < FF_CUES_COUNT; i++)
      if (handle_is_valid(m->sources[i]))
        audio_source_release(&m->audio, m->sources[i]);
    audio_system_shutdown(&m->audio);
  }
}

#endif
