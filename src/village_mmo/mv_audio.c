// Recorded sound (CC0 clips): one-shots in 3D with a fresh variant, pitch and level jitter, falloff and occlusion;
// footsteps from each near body's heel strikes on the surface under it; the village's ambience by day and night. Main lane only.
#include "audio.h"
#include "mv_snd_bank.h"
#include "mv_sound_events.h"

typedef struct MvSndDef {
  f32 vol, d_full, d_gone, pitch_j; // linear gain, the distance it is full and the one it is gone, the pitch spread either way
} MvSndDef;

hz_global const MvSndDef mv_snd_defs[MVS_COUNT] = {
    [MVS_STEP_GRASS] = {0.42f, 1.5f, 24.0f, 0.07f}, [MVS_STEP_DIRT] = {0.36f, 1.5f, 24.0f, 0.07f},
    [MVS_STEP_COBBLE] = {0.40f, 1.5f, 26.0f, 0.06f}, [MVS_STEP_WOOD] = {0.45f, 1.5f, 24.0f, 0.06f},
    [MVS_SWING] = {0.55f, 2.5f, 35.0f, 0.08f}, [MVS_HIT_FLESH] = {0.70f, 3.0f, 40.0f, 0.06f}, [MVS_HIT_CRIT] = {0.45f, 3.0f, 40.0f, 0.05f},
    [MVS_BITE] = {0.55f, 3.0f, 40.0f, 0.08f}, [MVS_PARRY] = {0.55f, 3.0f, 40.0f, 0.06f},
    [MVS_FIRE_CAST] = {0.45f, 3.0f, 40.0f, 0.04f}, [MVS_FIRE_RELEASE] = {0.65f, 3.0f, 45.0f, 0.05f}, [MVS_FIRE_HIT] = {0.75f, 4.0f, 50.0f, 0.05f},
    [MVS_FROST_CAST] = {0.45f, 3.0f, 40.0f, 0.04f}, [MVS_FROST_RELEASE] = {0.60f, 3.0f, 45.0f, 0.05f}, [MVS_FROST_HIT] = {0.70f, 4.0f, 50.0f, 0.05f},
    [MVS_WOLF_VOICE] = {0.55f, 3.0f, 45.0f, 0.08f}, [MVS_WOLF_DIE] = {0.65f, 3.0f, 45.0f, 0.06f},
    [MVS_BOAR_VOICE] = {0.55f, 3.0f, 45.0f, 0.08f}, [MVS_BOAR_DIE] = {0.65f, 3.0f, 45.0f, 0.06f},
    [MVS_SPIDER_VOICE] = {0.45f, 2.5f, 35.0f, 0.10f}, [MVS_SPIDER_DIE] = {0.55f, 2.5f, 35.0f, 0.08f},
    [MVS_KOBOLD_VOICE] = {0.55f, 3.0f, 40.0f, 0.10f}, [MVS_KOBOLD_DIE] = {0.60f, 3.0f, 40.0f, 0.08f},
    [MVS_FISH_VOICE] = {0.55f, 3.0f, 40.0f, 0.10f}, [MVS_FISH_DIE] = {0.60f, 3.0f, 40.0f, 0.08f},
    [MVS_RABBIT_VOICE] = {0.35f, 2.0f, 25.0f, 0.10f}, [MVS_CHICKEN_VOICE] = {0.38f, 2.0f, 30.0f, 0.10f}, [MVS_CHICKEN_DIE] = {0.50f, 2.0f, 30.0f, 0.06f},
    [MVS_DEER_VOICE] = {0.45f, 3.0f, 45.0f, 0.06f}, [MVS_SHEEP_VOICE] = {0.42f, 3.0f, 40.0f, 0.08f}, [MVS_COW_VOICE] = {0.50f, 4.0f, 55.0f, 0.05f},
    [MVS_CAT_VOICE] = {0.38f, 2.0f, 25.0f, 0.08f}, [MVS_CAT_DIE] = {0.45f, 2.0f, 25.0f, 0.06f}, [MVS_HUMAN_HURT] = {0.55f, 2.5f, 35.0f, 0.06f},
    [MVS_OWL] = {0.45f, 12.0f, 120.0f, 0.04f}, [MVS_HOWL] = {0.40f, 30.0f, 260.0f, 0.04f}, [MVS_ANVIL] = {0.50f, 4.0f, 60.0f, 0.04f},
    [MVS_COINS] = {0.55f, 1.0f, 1.0f, 0.05f}, [MVS_BAG] = {0.50f, 1.0f, 1.0f, 0.05f}, [MVS_BOOK] = {0.50f, 1.0f, 1.0f, 0.04f},
    [MVS_UI_CLICK] = {0.40f, 1.0f, 1.0f, 0.03f}, [MVS_UI_OPEN] = {0.40f, 1.0f, 1.0f, 0.03f}, [MVS_UI_CLOSE] = {0.40f, 1.0f, 1.0f, 0.03f},
    [MVS_UI_ERROR] = {0.40f, 1.0f, 1.0f, 0.02f}, [MVS_UI_CONFIRM] = {0.45f, 1.0f, 1.0f, 0.02f},
    [MVS_AMB_DAY] = {1.0f, 1.0f, 1.0f, 0.0f}, [MVS_AMB_WIND] = {1.0f, 1.0f, 1.0f, 0.0f}, [MVS_AMB_NIGHT] = {1.0f, 1.0f, 1.0f, 0.0f},
    [MVS_FORGE_FIRE] = {1.0f, 3.0f, 26.0f, 0.0f}, [MVS_PLAZA_MURMUR] = {1.0f, 8.0f, 55.0f, 0.0f}, [MVS_POND] = {1.0f, 10.0f, 75.0f, 0.0f},
};

// a creature family's call and its death (MvFamily order)
hz_global const u8 mv_family_voice[MV_FAMILIES][2] = {
    {MVS_WOLF_VOICE, MVS_WOLF_DIE}, {MVS_WOLF_VOICE, MVS_WOLF_DIE}, {MVS_BOAR_VOICE, MVS_BOAR_DIE}, {MVS_SPIDER_VOICE, MVS_SPIDER_DIE},
    {MVS_KOBOLD_VOICE, MVS_KOBOLD_DIE}, {MVS_KOBOLD_VOICE, MVS_KOBOLD_DIE}, {MVS_FISH_VOICE, MVS_FISH_DIE}, {MVS_RABBIT_VOICE, MVS_RABBIT_VOICE},
    {MVS_CHICKEN_VOICE, MVS_CHICKEN_DIE}, {MVS_DEER_VOICE, MVS_DEER_VOICE}, {MVS_SHEEP_VOICE, MVS_SHEEP_VOICE}, {MVS_COW_VOICE, MVS_COW_VOICE},
    {MVS_CAT_VOICE, MVS_CAT_DIE},
};

typedef enum MvLoopId { MVL_DAY, MVL_WIND, MVL_NIGHT, MVL_FORGE, MVL_INN, MVL_PLAZA, MVL_POND, MVL_COUNT } MvLoopId;
hz_global const u8 mv_loop_snd[MVL_COUNT] = {MVS_AMB_DAY, MVS_AMB_WIND, MVS_AMB_NIGHT, MVS_FORGE_FIRE, MVS_FORGE_FIRE, MVS_PLAZA_MURMUR, MVS_POND};

typedef enum MvSurface { MV_SURF_GRASS, MV_SURF_DIRT, MV_SURF_COBBLE, MV_SURF_WOOD } MvSurface;

#define MV_STEPS_PER_FRAME 10u
#define MV_OWN_STEP_M 2.5f       // a step this near the ear is the hero's own
#define MV_CROWD_STEP_GAIN 0.55f
#define MV_CROWD_STEP_HEAR_M 18.0f // the nearest steps a frame plays; a crowd's farther feet are under them
#define MV_SHOTS_PER_FRAME 16u
#define MV_SPARS_PER_FRAME 3u // the mob edge's sparring walkers: a few heard a frame, under the real fights
#define MV_SPAR_GAIN 0.3f
#define MV_OCCLUDED_GAIN 0.4f  // a wall or a roof between the ear and the sound

typedef struct MvAudio {
  AudioSystem sys;
  HzHandleT(AudioSource) src[MV_SND_CLIPS];
  HzHandleT(AudioVoice) loop[MVL_COUNT];
  f32 loop_gain[MVL_COUNT], loop_occ[MVL_COUNT];
  v3 loop_at[MVL_COUNT];
  u8 last[MVS_COUNT]; // 1 + the variant each group played last: never the same one twice running
  f32 last_t[MVS_COUNT]; // when each group last played, and where: one sound raised twice at once plays once
  v3 last_at[MVS_COUNT];
  f32 hurt_next, error_next;
  Mulberry32_State rng;
  MvSoundEvents sev;
  b32 loaded;
  const EcsPhysicsWorld *pw; // last frame's: the feed's sounds are played before the frame's flush
  EcsPhysicsQuery occl;
  v3 ear;
  f32 now, occl_next, anvil_next, owl_next, howl_next;
  u32 ui_prev;      // last frame's open windows (MvUiOpen bits)
  u64 target_prev;  // last frame's target
} MvAudio;

// what the frame tells the mixer: where the ear is, how light it is, what stands where
typedef struct MvAudioFrame {
  AssetSystem *assets;
  const EcsPhysicsWorld *pw;
  EcsPhysicsQuery occl;
  v3 ear, fwd;
  f32 dt, now, day, indoor, forest;
  const MvTerrain *terrain;
  const u8 *mask;   // the terrain paint mask (mv_paint.c), NULL before it is baked
  const u8 *ground; // the grass density mask (mv_density_rows): g is 1 - the bare plaza; NULL before it is built
  v3 forge, inn, plaza, pond, anvil;
  v4 smithy_box, inn_box; // x0 z0 x1 z1 of the floors walked on: the smithy's stone, the inn's boards
} MvAudioFrame;

force_inline b32 mv_in_box(v4 b, v3 p) { return p.x > b.x && p.x < b.z && p.z > b.y && p.z < b.w; }

hz_internal void mv_audio_init(MvAudio *s, Allocator *alloc) {
  s->sys = audio_system_init(alloc, &(AudioSystemDesc){.voice_pool = 256, .max_active = 64, .source_pool = 256});
  s->sev.ev = ALLOC_ARRAY(alloc, MvSoundEvent, MV_SEV_CAP);
  mulberry32_seed(&s->rng, 0x4d56u);
}

force_inline f32 mv_rand01(MvAudio *s) { return (f32)(mulberry32_next(&s->rng) >> 8) * (1.0f / 16777216.0f); }

// main lane, once the assets exist: every clip's source, resolved as the cook's blobs land
hz_internal void mv_audio_load(MvAudio *s, AssetSystem *assets) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (u32 g = 0; g < MVS_COUNT; g++)
    for (u32 k = 0; k < mv_snd_count[g]; k++) {
      String path = str_format(&ta.allocator, "village_mmo/audio/%_%.hzt", fmt_cstr(mv_snd_names[g]), fmt_u32(k));
      s->src[mv_snd_first[g] + k] = audio_source_from_asset(&s->sys, assets, str_to_cstr(path, &ta.allocator));
    }
  tctx_temp_allocator_end(ta);
  s->loaded = true;
  for (u32 g = 0; g < MVS_COUNT; g++)
    s->last_t[g] = -100.0f;
  s->anvil_next = s->now + 2.0f;
  s->owl_next = s->now + 10.0f; // the light is known by then
  s->howl_next = s->now + 25.0f;
}

// a wall or roof between the ear and the point
hz_internal b32 mv_audio_occluded(const MvAudio *s, v3 p) {
  if (!s->pw)
    return false;
  EcsPhysicsHit hit;
  return ecs_physics_raycast(s->pw, s->ear, (v3){p.x, p.y + 0.4f, p.z}, &s->occl, &hit);
}

// a group's clip at a point (spatial) or in the head: a variant other than the last, its pitch and level spread, quieter behind a wall
hz_internal void mv_snd_play(MvAudio *s, u32 g, v3 pos, f32 gain, b32 spatial) {
  if (!s->loaded || g >= MVS_COUNT)
    return;
  if (g > MVS_STEP_WOOD && s->now - s->last_t[g] < 0.12f && v3_length(v3_sub(pos, s->last_at[g])) < 2.0f)
    return; // the same call raised twice for one moment (a hit's cry and the bite's snarl)
  if (g == MVS_HUMAN_HURT && s->now < s->hurt_next)
    return;
  if (g == MVS_UI_ERROR && s->now < s->error_next)
    return;
  s->hurt_next = g == MVS_HUMAN_HURT ? s->now + 2.5f : s->hurt_next;
  s->error_next = g == MVS_UI_ERROR ? s->now + 1.5f : s->error_next;
  s->last_t[g] = s->now;
  s->last_at[g] = pos;
  const MvSndDef *d = &mv_snd_defs[g];
  f32 dist = 0.0f;
  b32 occluded = false;
  if (spatial) {
    dist = v3_length(v3_sub(pos, s->ear));
    if (dist > d->d_gone)
      return;
    occluded = mv_audio_occluded(s, pos);
    gain *= occluded ? MV_OCCLUDED_GAIN : 1.0f;
  }
  u32 n = mv_snd_count[g], k = n > 1u ? (u32)(mv_rand01(s) * (f32)(n - 1u)) : 0u;
  if (n > 1u && s->last[g] && k >= (u32)s->last[g] - 1u)
    k++; // skips the one just played
  s->last[g] = (u8)(k + 1u);
  f32 pitch = 1.0f + d->pitch_j * (2.0f * mv_rand01(s) - 1.0f), vol = d->vol * gain * (0.84f + 0.32f * mv_rand01(s)); // about 1.5 dB either way
  AudioPlayDesc pd = {.volume = vol, .pitch = pitch, .bus = g >= MVS_UI_CLICK && g <= MVS_UI_CONFIRM ? AUDIO_BUS_UI : AUDIO_BUS_SFX, .spatial = spatial, .position = pos,
                      .atten = AUDIO_ATTEN_INVERSE, .min_distance = d->d_full, .max_distance = d->d_gone};
  audio_play(&s->sys, s->src[mv_snd_first[g] + k], &pd);
}

// CPU mirrors of shaders/hz_noise.glsl (hash, value noise, fBm): the footsteps hear the ground mv_ground.glsl draws
force_inline f32 mv_gl_fract(f32 x) { return x - m_floorf(x); }

hz_internal f32 mv_gl_hash12(f32 x, f32 y) {
  f32 a = mv_gl_fract(x * 0.1031f), b = mv_gl_fract(y * 0.1031f), c = mv_gl_fract(x * 0.1031f);
  f32 d = a * (b + 33.33f) + b * (c + 33.33f) + c * (a + 33.33f);
  a += d, b += d, c += d;
  return mv_gl_fract((a + b) * c);
}

hz_internal v2 mv_gl_hash22(f32 x, f32 y) {
  f32 a = mv_gl_fract(x * 0.1031f), b = mv_gl_fract(y * 0.1030f), c = mv_gl_fract(x * 0.0973f);
  f32 d = a * (b + 33.33f) + b * (c + 33.33f) + c * (a + 33.33f);
  a += d, b += d, c += d;
  return (v2){mv_gl_fract((a + b) * c), mv_gl_fract((a + c) * b)};
}

hz_internal f32 mv_gl_vnoise(f32 x, f32 y) {
  f32 ix = m_floorf(x), iy = m_floorf(y), fx = x - ix, fy = y - iy, ux = fx * fx * (3.0f - 2.0f * fx), uy = fy * fy * (3.0f - 2.0f * fy);
  f32 a = m_lerpf(mv_gl_hash12(ix, iy), mv_gl_hash12(ix + 1.0f, iy), ux), b = m_lerpf(mv_gl_hash12(ix, iy + 1.0f), mv_gl_hash12(ix + 1.0f, iy + 1.0f), ux);
  return m_lerpf(a, b, uy);
}

hz_internal f32 mv_gl_fbm(f32 x, f32 y, u32 octaves) {
  f32 sum = 0.0f, norm = 0.0f, amp = 0.5f;
  for (u32 i = 0; i < octaves; i++) {
    sum += amp * mv_gl_vnoise(x, y);
    norm += amp;
    x = x * 2.03f + 17.1f, y = y * 2.03f + 9.7f;
    amp *= 0.5f;
  }
  return sum / norm;
}

// mv_ground_cells: whether the point lies on one of the packed earth's half-buried flat stones (a cell of `cell` m kept by its hash, inside its joint)
hz_internal b32 mv_gl_on_slab(f32 x, f32 z, f32 cell) {
  f32 px = x / cell, pz = z / cell, ix = m_floorf(px), iz = m_floorf(pz), fx = px - ix, fz = pz - iz, d1 = 8.0f, d2 = 8.0f, id = 0.0f;
  for (i32 gy = -1; gy <= 1; gy++)
    for (i32 gx = -1; gx <= 1; gx++) {
      v2 h = mv_gl_hash22(ix + (f32)gx, iz + (f32)gy);
      f32 ox = (f32)gx + 0.15f + 0.7f * h.x - fx, oz = (f32)gy + 0.15f + 0.7f * h.y - fz, d = ox * ox + oz * oz;
      if (d < d1) {
        d2 = d1, d1 = d;
        id = mv_gl_hash12(ix + (f32)gx + 3.1f, iz + (f32)gy + 3.1f);
      } else if (d < d2) {
        d2 = d;
      }
    }
  return id <= 0.17f && m_sqrtf(d2) - m_sqrtf(d1) > 0.1f;
}

force_inline const u8 *mv_mask_at(const u8 *px, f32 x, f32 z) {
  f32 cell = MV_MASK_SPAN / (f32)MV_MASK_RES;
  i32 i = (i32)m_clampf((x + MV_PLAY_HALF) / cell, 0.0f, (f32)(MV_MASK_RES - 1)), j = (i32)m_clampf((z + MV_PLAY_HALF) / cell, 0.0f, (f32)(MV_MASK_RES - 1));
  return px + ((u32)j * MV_MASK_RES + (u32)i) * 4u;
}

// the ground a foot lands on: the smithy's stone, the inn's and any raised boards, then as mv_ground.glsl draws it: meadow, packed earth and road, cobbles and flat stones
hz_internal u32 mv_audio_surface(const MvAudioFrame *f, v3 p) {
  if (mv_in_box(f->smithy_box, p))
    return MV_SURF_COBBLE;
  if (mv_in_box(f->inn_box, p) || (f->terrain && p.y > mv_terrain_y(f->terrain, p.x, p.z) + 0.25f)) // the inn, or boards raised over the ground
    return MV_SURF_WOOD;
  if (!f->mask)
    return MV_SURF_GRASS;
  const u8 *m = mv_mask_at(f->mask, p.x, p.z);
  f32 plaza = f->ground ? 1.0f - (f32)mv_mask_at(f->ground, p.x, p.z)[1] / 255.0f : 0.0f;
  f32 er = m_maxf((f32)m[0] / 255.0f + (mv_gl_fbm(p.x * 0.31f, p.z * 0.31f, 4) - 0.5f) * 0.9f, plaza);
  if (1.0f - m_smoothstepf(0.12f, 0.8f, er) > 0.5f)
    return MV_SURF_GRASS;
  f32 cobble = (f32)m[3] / 255.0f * m_smoothstepf(0.52f, 0.66f, mv_gl_fbm(p.x * 0.09f + 3.1f, p.z * 0.09f + 3.1f, 3));
  f32 inset = m_smoothstepf(0.54f, 0.68f, mv_gl_fbm(p.x * 0.13f + 9.0f, p.z * 0.13f + 9.0f, 3)) * m_smoothstepf(0.3f, 0.8f, er);
  if (cobble > 0.5f || (inset > 0.6f && mv_gl_on_slab(p.x, p.z, 0.55f)))
    return MV_SURF_COBBLE;
  return MV_SURF_DIRT;
}

// the frame's heard events: the nearest steps on their surfaces, then the swings, casts and calls
hz_internal void mv_audio_events(MvAudio *s, const MvAudioFrame *f) {
  u32 n = s->sev.n < MV_SEV_CAP ? s->sev.n : MV_SEV_CAP;
  s->sev.n = 0;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  u32 *near_k = ALLOC_ARRAY_NO_ZERO(&ta.allocator, u32, MV_STEPS_PER_FRAME);
  f32 *near_d = ALLOC_ARRAY_NO_ZERO(&ta.allocator, f32, MV_STEPS_PER_FRAME);
  u32 near_n = 0, shots = 0, spars = 0;
  for (u32 i = 0; i < n; i++) {
    const MvSoundEvent *e = &s->sev.ev[i];
    v3 dv = v3_sub(e->pos, f->ear);
    f32 d2 = v3_dot(dv, dv);
    if (e->kind == MV_SEV_STEP || e->kind == MV_SEV_LAND) {
      if (d2 > MV_CROWD_STEP_HEAR_M * MV_CROWD_STEP_HEAR_M)
        continue;
      u32 at = near_n < MV_STEPS_PER_FRAME ? near_n++ : MV_STEPS_PER_FRAME;
      if (at == MV_STEPS_PER_FRAME) { // full: it replaces the farthest kept, if nearer
        u32 worst = 0;
        for (u32 k = 1; k < MV_STEPS_PER_FRAME; k++)
          worst = near_d[k] > near_d[worst] ? k : worst;
        if (d2 >= near_d[worst])
          continue;
        at = worst;
      }
      near_k[at] = i;
      near_d[at] = d2;
      continue;
    }
    if (shots >= MV_SHOTS_PER_FRAME)
      continue;
    shots++;
    switch (e->kind) {
    case MV_SEV_SWING: {
      u32 kind = e->arg & 3u;
      b32 spar = (e->arg & MV_SEV_SPAR) != 0u;
      if (spar && spars++ >= MV_SPARS_PER_FRAME)
        break;
      mv_snd_play(s, kind == 0u ? MVS_SWING : kind == 2u ? MVS_FROST_RELEASE : MVS_FIRE_RELEASE, v3_add(e->pos, (v3){0.0f, 1.2f, 0.0f}), spar ? MV_SPAR_GAIN : 1.0f, true);
    } break;
    case MV_SEV_CAST: mv_snd_play(s, e->arg == 2u ? MVS_FROST_CAST : MVS_FIRE_CAST, v3_add(e->pos, (v3){0.0f, 1.4f, 0.0f}), 1.0f, true); break;
    case MV_SEV_MOB_VOICE: mv_snd_play(s, mv_family_voice[e->arg % MV_FAMILIES][0], v3_add(e->pos, (v3){0.0f, 0.5f, 0.0f}), 1.0f, true); break;
    case MV_SEV_MOB_DIE: mv_snd_play(s, mv_family_voice[e->arg % MV_FAMILIES][1], v3_add(e->pos, (v3){0.0f, 0.4f, 0.0f}), 1.0f, true); break;
    default: break;
    }
  }
  for (u32 k = 0; k < near_n; k++) {
    const MvSoundEvent *e = &s->sev.ev[near_k[k]];
    u32 surf = mv_audio_surface(f, e->pos);
    f32 gain = e->kind == MV_SEV_LAND ? 1.3f : e->arg ? 1.0f : 0.7f; // a run lands harder than a walk, a jump hardest
    gain *= near_d[k] < MV_OWN_STEP_M * MV_OWN_STEP_M ? 1.0f : MV_CROWD_STEP_GAIN; // the hero's own feet over the crowd's
    mv_snd_play(s, MVS_STEP_GRASS + surf, e->pos, gain, true);
  }
  tctx_temp_allocator_end(ta);
}

// the beds and the placed loops: started once, their levels followed every frame; a positioned one dips behind a wall
hz_internal void mv_audio_ambience(MvAudio *s, const MvAudioFrame *f) {
  f32 night = 1.0f - f->day, out = 1.0f - 0.7f * f->indoor;
  b32 recheck = f->now >= s->occl_next;
  if (recheck)
    s->occl_next = f->now + 0.25f;
  for (u32 l = 0; l < MVL_COUNT; l++) {
    b32 spatial = l >= MVL_FORGE;
    f32 want = l == MVL_DAY ? 0.55f * f->day * out : l == MVL_WIND ? (0.16f + 0.22f * f->forest) * out : l == MVL_NIGHT ? 0.5f * night * out
             : l == MVL_FORGE ? 0.8f : l == MVL_INN ? 0.5f : l == MVL_PLAZA ? 0.55f * (0.25f + 0.75f * f->day) : 0.7f * (0.35f + 0.65f * night);
    v3 at = l == MVL_FORGE ? f->forge : l == MVL_INN ? f->inn : l == MVL_PLAZA ? f->plaza : l == MVL_POND ? f->pond : V3_ZERO;
    if (!handle_is_valid(s->loop[l])) {
      const MvSndDef *d = &mv_snd_defs[mv_loop_snd[l]];
      s->loop_at[l] = at;
      s->loop_occ[l] = 1.0f;
      s->loop[l] = audio_play(&s->sys, s->src[mv_snd_first[mv_loop_snd[l]]], &(AudioPlayDesc){.volume = 1.0f, .loop = true, .bus = AUDIO_BUS_SFX, .fade_in_s = 2.0f, .spatial = spatial, .position = at,
                                                                                          .atten = AUDIO_ATTEN_INVERSE, .min_distance = d->d_full, .max_distance = d->d_gone, .start_offset_s = 3.7f * (f32)l});
      s->loop_gain[l] = 0.0f;
    }
    if (spatial && recheck)
      s->loop_occ[l] = mv_audio_occluded(s, at) ? MV_OCCLUDED_GAIN : 1.0f;
    f32 target = want * (spatial ? s->loop_occ[l] : 1.0f);
    s->loop_gain[l] = m_damp(s->loop_gain[l], target, 3.0f, f->dt);
    audio_voice_set_volume(&s->sys, s->loop[l], m_maxf(s->loop_gain[l], 1.0e-4f));
  }
  if (f->day > 0.3f && f->now >= s->anvil_next) { // the smith works by day: a hammer on the anvil every two or three seconds
    s->anvil_next = f->now + 1.6f + 2.2f * mv_rand01(s);
    mv_snd_play(s, MVS_ANVIL, f->anvil, 1.0f, true);
  }
  if (night > 0.5f && f->now >= s->owl_next) { // an owl in the trees around
    s->owl_next = f->now + 14.0f + 18.0f * mv_rand01(s);
    f32 a = 6.2831853f * mv_rand01(s);
    mv_snd_play(s, MVS_OWL, (v3){f->ear.x + 32.0f * m_cosf(a), f->ear.y + 8.0f, f->ear.z + 32.0f * m_sinf(a)}, 1.0f, true);
  }
  if (night > 0.6f && f->now >= s->howl_next) { // wolves far out in the forest
    s->howl_next = f->now + 45.0f + 45.0f * mv_rand01(s);
    f32 a = 6.2831853f * mv_rand01(s);
    mv_snd_play(s, MVS_HOWL, (v3){f->ear.x + 130.0f * m_cosf(a), f->ear.y + 5.0f, f->ear.z + 130.0f * m_sinf(a)}, 1.0f, true);
  }
}

enum { MV_UI_GOSSIP = 1u, MV_UI_VENDOR = 2u, MV_UI_BAGS = 4u, MV_UI_MENU = 8u, MV_UI_WINDOW = 16u };

// main lane: a window opening or closing and a new target are heard: a book for a gossip, the bag's leather, a click
hz_internal void mv_audio_ui(MvAudio *s, u32 open, u64 target) {
  u32 up = open & ~s->ui_prev, down = s->ui_prev & ~open;
  if (up & MV_UI_GOSSIP)
    mv_snd_play(s, MVS_BOOK, V3_ZERO, 1.0f, false);
  if (up & (MV_UI_VENDOR | MV_UI_MENU | MV_UI_WINDOW))
    mv_snd_play(s, MVS_UI_OPEN, V3_ZERO, 1.0f, false);
  if ((up | down) & MV_UI_BAGS)
    mv_snd_play(s, MVS_BAG, V3_ZERO, 0.8f, false);
  if (down & (MV_UI_GOSSIP | MV_UI_VENDOR | MV_UI_MENU | MV_UI_WINDOW))
    mv_snd_play(s, MVS_UI_CLOSE, V3_ZERO, 1.0f, false);
  if (target && target != s->target_prev)
    mv_snd_play(s, MVS_UI_CLICK, V3_ZERO, 1.0f, false);
  s->ui_prev = open;
  s->target_prev = target;
}

// main lane, after the frame's flush: the ear, the events the trackers raised, the ambience, then the mix
hz_internal void mv_audio_frame(MvAudio *s, const MvAudioFrame *f) {
  s->pw = f->pw;
  s->occl = f->occl;
  s->ear = f->ear;
  s->now = f->now;
  if (!s->loaded && f->assets)
    mv_audio_load(s, f->assets);
  audio_set_listener(&s->sys, f->ear, f->fwd, V3_UP);
  if (s->loaded) {
    mv_audio_events(s, f);
    mv_audio_ambience(s, f);
  } else {
    s->sev.n = 0;
  }
  if (f->assets)
    audio_system_resolve_pending(&s->sys, f->assets);
  audio_system_update(&s->sys, f->dt);
}
