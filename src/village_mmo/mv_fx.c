// Combat, level-up, loot and chimney effects: engine particle effects (the vfx block), each an emitter script of elements over time.
// They share the particle system and the two baked sprites of the hearth fire.

enum { MV_FX_HIT, MV_FX_FIRE, MV_FX_ICE, MV_FX_BOLT_FIRE, MV_FX_BOLT_ICE, MV_FX_LEVEL, MV_FX_LOOT, MV_FX_SMOKE, MV_FX_DUST, MV_FX_COUNT };

#define MV_FX_BOLT_LIFE 0.2f
#define MV_FX_BOLT_SPEED 10.0f

// white-hot flash, a spray of sparks and a fleck of dust: a blade or a bite landing
hz_internal void mv_fx_hit(VfxDesc *d) {
  d->name = "hit";
  d->count = 4;
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .count = 1.0f, .life = {0.1f, 0.14f}, .size = {0.35f, 0.12f}, .emissive = 1.0f, .stops = 2, // a pinpoint: it must never hide the one who was hit
                             .color = {{0.0f, {2.0f, 1.6f, 1.0f, 1.0f}}, {1.0f, {1.6f, 0.7f, 0.2f, 0.0f}}}};
  d->elem[1] = (VfxElemDesc){.render = VFX_RENDER_SPARK, .additive = 1.0f, .count = 24.0f, .life = {0.25f, 0.55f}, .speed = {2.5f, 6.5f}, .size = {0.075f, 0.03f},
                             .spread_deg = {80.0f, 80.0f}, .gravity = {0.0f, -7.0f, 0.0f}, .velocity_stretch = 0.07f, .stops = 3, .emissive = 1.0f,
                             .color = {{0.0f, {3.4f, 2.6f, 1.4f, 1.0f}}, {0.5f, {2.4f, 1.1f, 0.3f, 1.0f}}, {1.0f, {1.0f, 0.25f, 0.05f, 0.0f}}}};
  d->elem[2] = (VfxElemDesc){.render = VFX_RENDER_SPRITE, .additive = 0.0f, .count = 5.0f, .life = {0.4f, 0.7f}, .speed = {0.5f, 1.3f}, .size = {0.12f, 0.4f},
                             .spread_deg = {75.0f, 75.0f}, .stops = 3,
                             .color = {{0.0f, {0.55f, 0.46f, 0.34f, 0.0f}}, {0.2f, {0.55f, 0.46f, 0.34f, 0.7f}}, {1.0f, {0.5f, 0.42f, 0.32f, 0.0f}}}};
  d->elem[3] = (VfxElemDesc){.render = VFX_RENDER_RING, .additive = 1.0f, .count = 1.0f, .life = {0.18f, 0.18f}, .size = {0.1f, 0.75f}, .size_ease = 3.0f, .stops = 2, .emissive = 1.0f,
                             .color = {{0.0f, {2.6f, 1.8f, 1.0f, 0.9f}}, {1.0f, {1.2f, 0.5f, 0.15f, 0.0f}}}};
}

// a fireball landing: a flash, tongues of flame climbing, embers thrown, a puff of smoke after
hz_internal void mv_fx_fire(VfxDesc *d, GpuTexture flame, GpuTexture smoke) {
  d->name = "fire_impact";
  d->count = 5;
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .count = 1.0f, .life = {0.28f, 0.36f}, .size = {1.0f, 0.2f}, .emissive = 1.0f, .stops = 3,
                             .color = {{0.0f, {2.6f, 1.5f, 0.5f, 0.95f}}, {0.4f, {2.0f, 0.7f, 0.15f, 0.5f}}, {1.0f, {0.8f, 0.2f, 0.04f, 0.0f}}}};
  d->elem[1] = (VfxElemDesc){.tex = flame, .additive = 0.2f, .count = 9.0f, .life = {0.35f, 0.65f}, .speed = {0.8f, 2.0f}, .size = {0.4f, 0.16f}, .size_max = {0.55f, 0.22f}, .size_linked = true,
                             .spread_deg = {45.0f, 45.0f}, .radius = 0.25f, .velocity_align = 0.4f, .rotation = {-0.2f, 0.2f}, .stops = 4, .emissive = 1.0f,
                             .color = {{0.0f, {2.4f, 1.3f, 0.3f, 0.0f}}, {0.12f, {2.4f, 1.1f, 0.15f, 0.95f}}, {0.55f, {1.9f, 0.45f, 0.04f, 0.8f}}, {1.0f, {0.8f, 0.07f, 0.01f, 0.0f}}}};
  d->elem[2] = (VfxElemDesc){.render = VFX_RENDER_SPARK, .additive = 1.0f, .count = 16.0f, .life = {0.5f, 1.0f}, .speed = {2.0f, 5.0f}, .size = {0.02f, 0.008f},
                             .spread_deg = {110.0f, 110.0f}, .gravity = {0.0f, -5.0f, 0.0f}, .velocity_stretch = 0.06f, .stops = 3, .emissive = 1.0f,
                             .color = {{0.0f, {3.2f, 1.5f, 0.4f, 1.0f}}, {0.6f, {2.0f, 0.5f, 0.08f, 0.9f}}, {1.0f, {0.8f, 0.1f, 0.0f, 0.0f}}}};
  d->elem[3] = (VfxElemDesc){.tex = smoke, .additive = 0.0f, .count = 3.0f, .delay = 0.12f, .life = {0.9f, 1.4f}, .speed = {0.4f, 0.9f}, .size = {0.18f, 0.55f}, .spread_deg = {30.0f, 30.0f},
                             .rotation = {0.0f, 6.28f}, .spin = {-0.4f, 0.4f}, .soft_fade = 0.3f, .stops = 3,
                             .color = {{0.0f, {0.14f, 0.12f, 0.11f, 0.0f}}, {0.2f, {0.14f, 0.12f, 0.11f, 0.3f}}, {1.0f, {0.1f, 0.09f, 0.08f, 0.0f}}}};
  d->elem[4] = (VfxElemDesc){.render = VFX_RENDER_RING, .additive = 1.0f, .count = 1.0f, .life = {0.3f, 0.3f}, .size = {0.15f, 1.3f}, .size_ease = 3.0f, .stops = 2, .emissive = 1.0f,
                             .color = {{0.0f, {2.0f, 0.8f, 0.2f, 0.8f}}, {1.0f, {1.0f, 0.3f, 0.05f, 0.0f}}}};
}

// an ice shard shattering: a cold flash, a ring of frost, pale shards falling, a mist
hz_internal void mv_fx_ice(VfxDesc *d, GpuTexture smoke) {
  d->name = "ice_impact";
  d->count = 4;
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .count = 1.0f, .life = {0.2f, 0.3f}, .size = {0.8f, 0.2f}, .emissive = 1.0f, .stops = 2,
                             .color = {{0.0f, {0.9f, 1.7f, 2.6f, 0.95f}}, {1.0f, {0.3f, 0.7f, 1.4f, 0.0f}}}};
  d->elem[1] = (VfxElemDesc){.render = VFX_RENDER_RING, .additive = 1.0f, .count = 1.0f, .life = {0.35f, 0.35f}, .size = {0.15f, 1.1f}, .size_ease = 3.0f, .stops = 2, .emissive = 1.0f,
                             .color = {{0.0f, {0.8f, 1.6f, 2.4f, 0.8f}}, {1.0f, {0.3f, 0.8f, 1.5f, 0.0f}}}};
  d->elem[2] = (VfxElemDesc){.render = VFX_RENDER_SPARK, .additive = 1.0f, .count = 18.0f, .life = {0.4f, 0.9f}, .speed = {1.5f, 4.5f}, .size = {0.026f, 0.01f},
                             .spread_deg = {100.0f, 100.0f}, .gravity = {0.0f, -4.0f, 0.0f}, .velocity_stretch = 0.05f, .stops = 3, .emissive = 1.0f,
                             .color = {{0.0f, {1.6f, 2.4f, 3.0f, 1.0f}}, {0.6f, {0.7f, 1.4f, 2.4f, 0.8f}}, {1.0f, {0.3f, 0.7f, 1.4f, 0.0f}}}};
  d->elem[3] = (VfxElemDesc){.tex = smoke, .additive = 0.3f, .count = 4.0f, .life = {0.6f, 1.0f}, .speed = {0.3f, 0.8f}, .size = {0.15f, 0.5f}, .spread_deg = {60.0f, 60.0f},
                             .rotation = {0.0f, 6.28f}, .soft_fade = 0.3f, .stops = 3, .emissive = 0.6f,
                             .color = {{0.0f, {0.5f, 0.8f, 1.1f, 0.0f}}, {0.2f, {0.5f, 0.8f, 1.1f, 0.35f}}, {1.0f, {0.4f, 0.7f, 1.0f, 0.0f}}}};
}

// a streak from the caster to the target: particles of every speed along the heading make the comet, the play's speed_scale fits its length
hz_internal void mv_fx_bolt(VfxDesc *d, b32 ice, GpuTexture flame) {
  d->name = ice ? "ice_bolt" : "fire_bolt";
  d->count = 2;
  VfxStop head[3] = {{0.0f, {2.8f, 1.6f, 0.5f, 0.0f}}, {0.15f, {2.8f, 1.5f, 0.4f, 0.95f}}, {1.0f, {1.2f, 0.3f, 0.05f, 0.0f}}};
  VfxStop cold[3] = {{0.0f, {1.4f, 2.2f, 3.0f, 0.0f}}, {0.15f, {1.4f, 2.2f, 3.0f, 0.95f}}, {1.0f, {0.3f, 0.7f, 1.4f, 0.0f}}};
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .count = 16.0f, .life = {MV_FX_BOLT_LIFE, MV_FX_BOLT_LIFE}, .speed = {MV_FX_BOLT_SPEED * 0.35f, MV_FX_BOLT_SPEED},
                             .size = {0.2f, 0.05f}, .stops = 3, .emissive = 1.0f, .scale_mask = VFX_SCALE_SPEED};
  d->elem[1] = (VfxElemDesc){.tex = flame, .additive = 0.3f, .count = 10.0f, .life = {MV_FX_BOLT_LIFE, MV_FX_BOLT_LIFE}, .speed = {MV_FX_BOLT_SPEED * 0.5f, MV_FX_BOLT_SPEED},
                             .size = {0.22f, 0.08f}, .velocity_align = 1.0f, .stops = 3, .emissive = 1.0f, .scale_mask = VFX_SCALE_SPEED};
  for (u32 e = 0; e < 2; e++)
    for (u32 s = 0; s < 3; s++)
      d->elem[e].color[s] = ice ? cold[s] : head[s];
}

// the level-up: a gold ring on the ground, a halo, and sparks rising round the character
hz_internal void mv_fx_level(VfxDesc *d) {
  d->name = "level_up";
  d->count = 3;
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_RING, .additive = 1.0f, .count = 1.0f, .life = {0.9f, 0.9f}, .size = {0.3f, 2.0f}, .size_ease = 3.0f, .stops = 3, .emissive = 1.0f,
                             .color = {{0.0f, {2.4f, 1.8f, 0.5f, 0.0f}}, {0.2f, {2.4f, 1.8f, 0.5f, 0.9f}}, {1.0f, {1.6f, 1.1f, 0.2f, 0.0f}}}};
  d->elem[1] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .count = 1.0f, .life = {0.7f, 0.9f}, .size = {0.9f, 1.4f}, .height = {0.9f, 0.9f}, .emissive = 1.0f, .stops = 3,
                             .color = {{0.0f, {2.2f, 1.7f, 0.5f, 0.0f}}, {0.25f, {2.2f, 1.7f, 0.5f, 0.55f}}, {1.0f, {1.4f, 1.0f, 0.2f, 0.0f}}}};
  d->elem[2] = (VfxElemDesc){.render = VFX_RENDER_SPARK, .additive = 1.0f, .count = 28.0f, .life = {0.9f, 1.6f}, .speed = {1.4f, 3.2f}, .size = {0.03f, 0.01f}, .radius = 0.7f,
                             .spread_deg = {18.0f, 18.0f}, .gravity = {0.0f, -0.6f, 0.0f}, .velocity_stretch = 0.08f, .stops = 3, .emissive = 1.0f,
                             .color = {{0.0f, {3.0f, 2.4f, 0.9f, 1.0f}}, {0.6f, {2.2f, 1.5f, 0.3f, 0.9f}}, {1.0f, {1.2f, 0.8f, 0.1f, 0.0f}}}};
}

// a corpse with something on it: a few gold motes drifting up from it
hz_internal void mv_fx_loot(VfxDesc *d) {
  d->name = "loot_sparkle";
  d->count = 2;
  d->elem[0] = (VfxElemDesc){.render = VFX_RENDER_GLOW, .additive = 1.0f, .count = 1.0f, .life = {0.9f, 1.1f}, .size = {0.18f, 0.3f}, .height = {0.25f, 0.25f}, .emissive = 1.0f, .stops = 3,
                             .color = {{0.0f, {1.8f, 1.4f, 0.4f, 0.0f}}, {0.3f, {1.8f, 1.4f, 0.4f, 0.5f}}, {1.0f, {1.2f, 0.9f, 0.2f, 0.0f}}}};
  d->elem[1] = (VfxElemDesc){.render = VFX_RENDER_SPARK, .additive = 1.0f, .count = 8.0f, .life = {0.9f, 1.5f}, .speed = {0.4f, 0.9f}, .size = {0.06f, 0.02f}, .radius = 0.35f,
                             .spread_deg = {25.0f, 25.0f}, .velocity_stretch = 0.2f, .stops = 3, .emissive = 1.0f,
                             .color = {{0.0f, {2.6f, 2.0f, 0.7f, 1.0f}}, {0.6f, {2.0f, 1.4f, 0.3f, 0.8f}}, {1.0f, {1.2f, 0.8f, 0.1f, 0.0f}}}};
}

// a chimney's smoke: grey puffs climbing and thinning, a loop
hz_internal void mv_fx_smoke(VfxDesc *d, GpuTexture smoke) {
  d->name = "chimney_smoke";
  d->loops = MV_FX_CHIMNEYS;
  d->count = 1;
  d->elem[0] = (VfxElemDesc){.tex = smoke, .additive = 0.0f, .rate = 3.0f, .life = {4.0f, 6.0f}, .speed = {0.7f, 1.2f}, .size = {0.6f, 2.8f}, .spread_deg = {9.0f, 9.0f}, .radius = 0.3f,
                             .vspeed = {0.0f, 0.0f}, .scatter = 0.12f, .rotation = {0.0f, 6.28f}, .spin = {-0.2f, 0.2f}, .soft_fade = 0.4f, .lit = 1.0f, .stops = 3,
                             .color = {{0.0f, {0.62f, 0.6f, 0.58f, 0.0f}}, {0.2f, {0.62f, 0.6f, 0.58f, 0.55f}}, {1.0f, {0.55f, 0.54f, 0.53f, 0.0f}}}};
}

// a rush or a hard landing at the feet: a ring of dust
hz_internal void mv_fx_dust(VfxDesc *d, GpuTexture smoke) {
  d->name = "dust";
  d->count = 1;
  d->elem[0] = (VfxElemDesc){.tex = smoke, .additive = 0.0f, .count = 12.0f, .life = {0.7f, 1.2f}, .speed = {1.0f, 2.2f}, .size = {0.3f, 1.1f}, .spread_deg = {90.0f, 90.0f}, .scatter = 0.6f,
                             .rotation = {0.0f, 6.28f}, .soft_fade = 0.3f, .stops = 3,
                             .color = {{0.0f, {0.5f, 0.42f, 0.32f, 0.0f}}, {0.15f, {0.5f, 0.42f, 0.32f, 0.75f}}, {1.0f, {0.45f, 0.38f, 0.29f, 0.0f}}}};
}

// main lane, once: every effect registered on the hearth's vfx world
hz_internal void mv_fx_register(MvFire *f, Allocator *al, EcsWorld *w) {
  VfxDesc *d = ALLOC_ARRAY(al, VfxDesc, MV_FX_COUNT);
  mv_fx_hit(&d[MV_FX_HIT]);
  mv_fx_fire(&d[MV_FX_FIRE], f->flame, f->smoke);
  mv_fx_ice(&d[MV_FX_ICE], f->smoke);
  mv_fx_bolt(&d[MV_FX_BOLT_FIRE], false, f->flame);
  mv_fx_bolt(&d[MV_FX_BOLT_ICE], true, f->flame);
  mv_fx_level(&d[MV_FX_LEVEL]);
  mv_fx_loot(&d[MV_FX_LOOT]);
  mv_fx_smoke(&d[MV_FX_SMOKE], f->smoke);
  mv_fx_dust(&d[MV_FX_DUST], f->smoke);
  for (u32 id = MV_FX_FIRE; id <= MV_FX_ICE; id++)
    for (u32 e = 0; e < d[id].count; e++)
      d[id].elem[e].delay += MV_FX_BOLT_LIFE; // the burst lands as the bolt arrives
  for (u32 k = 0; k < MV_FX_COUNT; k++)
    f->fx[k] = vfx_register(vfx_world(w), &d[k]);
}

hz_internal void mv_fx_play(MvFire *f, EcsWorld *w, u32 id, v3 at, f32 scale) {
  if (f->ready)
    vfx_play_ex(vfx_world(w), f->fx[id], &(VfxPlayDesc){.at = at, .scale = scale});
}

// a streak from `from` to `to`: the authored +Y is turned along it and the speed fitted so the head arrives as the bolt dies
hz_internal void mv_fx_bolt_play(MvFire *f, EcsWorld *w, u32 id, v3 from, v3 to) {
  if (!f->ready)
    return;
  v3 d = v3_sub(to, from);
  f32 len = v3_length(d);
  if (len < 0.2f)
    return;
  vfx_play_ex(vfx_world(w), f->fx[id], &(VfxPlayDesc){.at = from, .dir = v3_scale(d, 1.0f / len), .speed_scale = len / (MV_FX_BOLT_SPEED * MV_FX_BOLT_LIFE)});
}

// the chimneys' smoke loops, started once the scene knows where its chimneys are
hz_internal void mv_fx_chimneys(MvFire *f, EcsWorld *w, const v3 *tops, u32 n) {
  if (!f->ready)
    return;
  for (u32 k = 0; k < n && k < MV_FX_CHIMNEYS; k++)
    f->chimney[k] = vfx_loop_start(vfx_world(w), f->fx[MV_FX_SMOKE], tops[k]);
}
