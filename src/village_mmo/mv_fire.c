// The inn's hearth: a procedural fire. Two sprites baked once at load (a flame tongue, a smoke puff), an emitter script of five
// elements over time (embers' bed, body, hot core, sparks, smoke) and a flickering point light.
#include "gameplay/vfx/vfx.h"
#include "rendering/particle_system.h"

#define MV_FIRE_SPRITE 64
#define MV_FIRE_AT_X 39.0f
#define MV_FIRE_AT_Y 0.62f
#define MV_FIRE_AT_Z -11.3f

#define MV_FX_ASSETS 9u
#define MV_FX_CHIMNEYS 16u

typedef struct MvFire {
  ParticleSystem *ps;
  HzHandleT(VfxAsset) asset;
  HzHandleT(VfxLoop) loop;
  HzHandleT(VfxLoop) forge[3]; // the smithy hearth's fire, three beds across its wide opening
  HzHandleT(VfxAsset) fx[MV_FX_ASSETS];
  HzHandleT(VfxLoop) chimney[MV_FX_CHIMNEYS];
  f32 corpse_next;
  GpuTexture flame, smoke;
  EcsEntity light;
  f32 light_cd;
  b32 ready;
} MvFire;

hz_internal f32 mv_fire_lattice(i32 ix, i32 iy, u32 seed) {
  f32 u, v, w;
  mv_hash_pos(seed + (u32)ix * 73856093u + (u32)iy * 19349663u, &u, &v, &w);
  return u;
}

// value noise on an integer lattice, smooth between
hz_internal f32 mv_fire_noise(f32 x, f32 y, u32 seed) {
  i32 ix = (i32)m_floorf(x), iy = (i32)m_floorf(y);
  f32 fx = x - (f32)ix, fy = y - (f32)iy;
  fx = fx * fx * (3.0f - 2.0f * fx);
  fy = fy * fy * (3.0f - 2.0f * fy);
  return m_lerpf(m_lerpf(mv_fire_lattice(ix, iy, seed), mv_fire_lattice(ix + 1, iy, seed), fx),
                 m_lerpf(mv_fire_lattice(ix, iy + 1, seed), mv_fire_lattice(ix + 1, iy + 1, seed), fx), fy);
}

hz_internal f32 mv_fire_fbm(f32 x, f32 y, u32 octaves, u32 seed) {
  f32 sum = 0.0f, amp = 0.5f, norm = 0.0f;
  for (u32 o = 0; o < octaves; o++) {
    sum += amp * mv_fire_noise(x, y, seed + o * 101u);
    norm += amp;
    x *= 2.03f;
    y *= 2.03f;
    amp *= 0.5f;
  }
  return sum / norm;
}

// RGB is the detail field the ramp tints, A the coverage; the shape and its rim erosion are separate fields
hz_internal GpuTexture mv_fire_bake(Allocator *al, b32 smoke) {
  u32 n = MV_FIRE_SPRITE;
  u8 *px = ALLOC_ARRAY(al, u8, n * n * 4);
  for (u32 j = 0; j < n; j++) {
    for (u32 i = 0; i < n; i++) {
      f32 x = ((f32)i + 0.5f) / (f32)n * 2.0f - 1.0f, y = 1.0f - ((f32)j + 0.5f) / (f32)n, a, det;
      if (smoke) {
        f32 r = m_sqrtf(x * x + (y * 2.0f - 1.0f) * (y * 2.0f - 1.0f));
        f32 warp = mv_fire_fbm(x * 2.05f + 3.7f, y * 2.05f - 1.4f, 4, 11u);
        f32 lump = mv_fire_noise(x * 2.4f + 7.1f, y * 2.4f + 2.3f, 23u);
        f32 tear = mv_fire_fbm(x * 7.4f - 6.2f, y * 7.4f + 3.9f, 3, 31u);
        a = m_smoothstepf(0.0f, 0.58f, 1.0f - r + (warp - 0.5f) * 0.8f + (lump - 0.45f) * 0.26f);
        a *= 1.0f - m_smoothstepf(0.35f, 0.95f, r) * (1.0f - tear) * 0.85f;
        a *= m_smoothstepf(1.02f, 0.66f, r);
        det = 0.55f + 0.45f * mv_fire_fbm(x * 4.6f - 2.1f, y * 4.6f + 8.4f, 4, 41u);
      } else {
        f32 shift = (mv_fire_fbm(y * 2.2f, 0.7f, 3, 5u) - 0.5f) * 0.7f * y;
        f32 width = m_powf(1.0f - y, 0.9f) * (0.35f + 0.65f * m_smoothstepf(0.0f, 0.25f, y));
        f32 warp = mv_fire_fbm(x * 2.0f + 3.7f, y * 1.6f - 1.4f, 4, 13u);
        f32 r = m_absf(x - shift) / m_maxf(width, 0.02f) + (warp - 0.5f) * 0.55f;
        f32 tear = mv_fire_fbm(x * 7.0f + 9.0f, y * 7.0f + 2.0f, 3, 17u);
        a = m_smoothstepf(1.0f, 0.4f, r);
        a *= 1.0f - m_smoothstepf(0.35f, 0.95f, r) * (1.0f - tear) * 0.85f;
        a *= m_smoothstepf(0.0f, 0.07f, y) * m_smoothstepf(1.0f, 0.82f, y);
        det = (0.65f + 0.35f * mv_fire_fbm(x * 4.6f - 2.1f, y * 5.5f + 8.4f, 4, 43u)) * (0.75f + 0.25f * (1.0f - m_minf(r, 1.0f)));
      }
      u8 *p = px + (j * n + i) * 4;
      u8 d = (u8)(255.0f * m_clampf(det, 0.0f, 1.0f));
      p[0] = p[1] = p[2] = d;
      p[3] = (u8)(255.0f * m_clampf(a, 0.0f, 1.0f));
    }
  }
  GpuTextureDesc td = {.data = px, .size = n * n * 4, .data_type = GPU_TEXTURE_DATA_RGBA8, .width = n, .height = n, .is_srgb = false};
  return gpu_make_texture(&td);
}

// the emitter script: what the fire is made of and when each part lives
hz_internal void mv_fire_describe(VfxDesc *d, const MvFire *f) {
  d->name = "hearth_fire";
  d->loops = 1;
  d->count = 5;
  // 0-1.3 s: the bed of embers, a soft halo that never moves and warms the stone around it
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .rate = 3.0f, .life = {1.0f, 1.4f}, .size = {0.7f, 0.5f}, .emissive = 1.0f, .stops = 3,
                             .color = {{0.0f, {1.6f, 0.72f, 0.16f, 0.0f}}, {0.3f, {1.2f, 0.52f, 0.1f, 0.3f}}, {1.0f, {0.8f, 0.28f, 0.05f, 0.0f}}},
                             .radius = 0.7f};
  // 0-0.8 s: the body, tongues rising and thinning, white-yellow at the root to orange at the tip
  d->elem[1] = (VfxElemDesc){.tex = f->flame, .additive = 0.15f, .rate = 26.0f, .life = {0.6f, 1.0f}, .speed = {1.1f, 1.9f}, .size = {0.5f, 0.28f}, .size_max = {0.65f, 0.36f},
                             .size_linked = true, .spread_deg = {10.0f, 10.0f}, .radius = 0.62f, .velocity_align = 0.4f, .rotation = {-0.12f, 0.12f}, .stops = 4,
                             .color = {{0.0f, {2.2f, 1.45f, 0.3f, 0.0f}}, {0.12f, {2.4f, 1.3f, 0.2f, 0.95f}}, {0.55f, {2.0f, 0.75f, 0.08f, 0.9f}}, {1.0f, {1.0f, 0.24f, 0.02f, 0.0f}}},
                             .emissive = 1.0f};
  // 0-0.4 s: the hot core, short and white, only at the root
  d->elem[2] = (VfxElemDesc){.tex = f->flame, .additive = 1.0f, .rate = 14.0f, .life = {0.25f, 0.45f}, .speed = {0.4f, 0.8f}, .size = {0.22f, 0.07f}, .radius = 0.35f,
                             .spread_deg = {6.0f, 6.0f}, .stops = 3,
                             .color = {{0.0f, {2.0f, 1.8f, 1.0f, 0.0f}}, {0.2f, {2.2f, 1.7f, 0.7f, 0.95f}}, {1.0f, {1.4f, 0.6f, 0.12f, 0.0f}}}, .emissive = 1.0f};
  // 0.2-2 s: sparks thrown off the logs, stretched along their travel, cooling from white to red
  d->elem[3] = (VfxElemDesc){.render = VFX_RENDER_SPARK, .additive = 1.0f, .rate = 8.0f, .life = {1.0f, 2.0f}, .speed = {0.8f, 2.0f}, .size = {0.014f, 0.006f},
                             .spread_deg = {35.0f, 35.0f}, .scatter = 0.4f, .gravity = {0.0f, 0.25f, 0.0f}, .velocity_stretch = 0.06f, .radius = 0.5f, .stops = 3,
                             .color = {{0.0f, {3.2f, 1.5f, 0.4f, 1.0f}}, {0.6f, {2.0f, 0.5f, 0.08f, 0.9f}}, {1.0f, {0.8f, 0.1f, 0.0f, 0.0f}}}, .emissive = 1.0f};
  // 0.3-2.6 s: smoke, a dim grey puff growing as it climbs the chimney breast, long after the flame is gone
  d->elem[4] = (VfxElemDesc){.tex = f->smoke, .additive = 0.0f, .rate = 3.5f, .life = {1.8f, 2.8f}, .speed = {0.5f, 0.9f}, .size = {0.16f, 0.6f}, .spread_deg = {12.0f, 12.0f},
                             .radius = 0.4f, .height = {0.9f, 1.3f}, .rotation = {0.0f, 6.28f}, .spin = {-0.3f, 0.3f}, .soft_fade = 0.3f, .stops = 3,
                             .color = {{0.0f, {0.16f, 0.14f, 0.13f, 0.0f}}, {0.25f, {0.16f, 0.14f, 0.13f, 0.2f}}, {1.0f, {0.12f, 0.11f, 0.1f, 0.0f}}}};
}

hz_internal void mv_fx_register(MvFire *f, Allocator *al, EcsWorld *w);

// main lane, once, after the renderer: the particle system, the effect, its loop at the hearth
hz_internal void mv_fire_init(MvFire *f, EcsWorld *w, RendererState *r, Allocator *al, EcsEntity light, v3 forge) {
  f->ps = particle_system_create(&(ParticleSystemInitDesc){.renderer = r, .sample_count = renderer_sample_count(r), .max_total_particles = 32768, .max_emitters = 96,
                                                           .max_materials = 8, .max_emitters_per_material = 96});
  vfx_init(w, &(VfxWorldDesc){.particles = f->ps, .renderer = r, .max_lights = 4, .max_loops = 24, .particles_per_material = 16384});
  particle_system_attach_to_renderer(f->ps, r);
  f->flame = mv_fire_bake(al, false);
  f->smoke = mv_fire_bake(al, true);
  VfxDesc *d = ALLOC(al, VfxDesc);
  mv_fire_describe(d, f);
  f->asset = vfx_register(vfx_world(w), d);
  f->loop = vfx_loop_start(vfx_world(w), f->asset, (v3){MV_FIRE_AT_X, MV_FIRE_AT_Y, MV_FIRE_AT_Z});
  for (u32 i = 0; i < 3u; i++)
    f->forge[i] = vfx_loop_start(vfx_world(w), f->asset, v3_add(forge, (v3){0.0f, 0.0f, ((f32)i - 1.0f) * 1.4f}));
  f->light = light;
  const EcsPointLight *pl = ecs_component_get(w, light, EcsPointLight);
  f->light_cd = pl ? pl->intensity : 0.0f;
  mv_fx_register(f, al, w);
  f->ready = true;
}

// the light wavers like the flame: two incommensurate sines and a fast hash-free shimmer, never below 0.7 of its base
hz_internal f32 mv_fire_flicker(f32 t) {
  f32 slow = 0.5f + 0.5f * m_sinf(t * 5.3f + 1.7f * m_sinf(t * 2.1f));
  f32 fast = 0.5f + 0.5f * m_sinf(t * 17.9f + 2.3f * m_sinf(t * 7.3f));
  return 0.72f + 0.2f * slow + 0.13f * fast;
}

// main lane, every frame before renderer_update: the flame's light and the particles
hz_internal void mv_fire_frame(MvFire *f, EcsWorld *w, Camera *cam, f32 dt, f32 time) {
  if (!f->ready)
    return;
  EcsPointLight *pl = ecs_component_get_mut(w, f->light, EcsPointLight);
  if (pl)
    pl->intensity = f->light_cd * mv_fire_flicker(time);
  vfx_frame(w, cam, dt);
  particle_system_update(f->ps, &(ParticleSystemFlushDesc){.delta_time = dt, .camera = cam});
}
