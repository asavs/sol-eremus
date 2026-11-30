// Hearthvale's environment look: the renderer's features, the sun's path, the sky's base and the grade, matched to the golden-afternoon targets

#include "shaders/mv_grass_stage.h"

#define MV_DAY_START_HOUR 14.0f
#define MV_SUN_REF_HOUR 16.5f
// the targets' sun, toward it on the ground plane: from camera-right and a little behind the plaza view (replay 1 looks down -X)
#define MV_SUN_TOWARD_XZ ((v2){0.35f, -0.94f})
#define MV_SHADOW_DISTANCE 140.0f

// shafts through the canopy toward the low sun
hz_internal GodRaysParams mv_env_god_rays(void) {
  GodRaysParams g = god_rays_default_params();
  g.intensity = 0.55f;
  g.density = 0.9f;
  g.decay = 0.965f;
  g.samples = 36;
  g.sky_distance = 1200.0f;
  return g;
}

#define MV_MAX_MODEL_INSTANCES (1024u + 3u * MV_BODY_MAX) // the props' ~800 multi-mesh instances, and every body with up to two held items
#define MV_MAX_BONES (2u * MV_BODY_MAX * MV_BODY_JOINTS) // every body's palette, twice over for the palette allocator's bins and the frame a leaving body still holds its palette

hz_internal RendererInitDesc mv_env_renderer_desc(const GodRaysParams *god_rays) {
  b32 software = gpu_adapter_info().type == GPU_ADAPTER_SOFTWARE;
  return (RendererInitDesc){.sample_count = software ? 1u : 4u, .max_batch_instances = 524288, .max_lights = 64, .max_instance_batches = 192, .max_bones = MV_MAX_BONES, .max_model_instances = MV_MAX_MODEL_INSTANCES,
                            .shadows_enabled = true,
                            .shadow = {.cascade_count = software ? 2u : 4u, .cascade_size = software ? 512u : 2048u, .max_distance = software ? 42.0f : MV_SHADOW_DISTANCE, .filter_quality = software ? SHADOW_FILTER_LOW : SHADOW_FILTER_HIGH, .depth_format = SHADOW_DEPTH_D32},
                            .bloom_enabled = true,
                            .scene_color_copy_enabled = true, // the pond's screen-space reflection (half resolution)
                            .god_rays_enabled = !software,
                            .god_rays = god_rays,
                            .gtao_enabled = !software,
                            .gtao = {.radius = 1.2f, .thickness = 0.5f, .resolution = GTAO_RESOLUTION_FULL, .quality = GTAO_QUALITY_HIGH}};
}

// the compass turn that puts the afternoon sun where the targets light from, solved from the block's own astronomy
hz_internal f32 mv_env_north_yaw(DayNightCycle c) {
  c.north_yaw_deg = 0.0f;
  c.time_of_day = MV_SUN_REF_HOUR;
  v3 d = day_night_astronomy(&c).sun_dir;
  return m_degrees(m_atan2f(d.z, d.x) - m_atan2f(MV_SUN_TOWARD_XZ.y, MV_SUN_TOWARD_XZ.x));
}

hz_internal void mv_env_init(EcsWorld *w, DayNightCycle *cycle, EcsDirectionalLight *sun) {
  cycle->time_of_day = MV_DAY_START_HOUR;
  cycle->north_yaw_deg = mv_env_north_yaw(*cycle);
  cycle->no_shadows = false;
  sun->cast_shadow = true;
  sun->shadow_strength = 1.0f;
  sun->source_angle_deg = 0.53f;
  StylizedSkyParams *sky = day_night_stylized_base(w);
  sky->haze = 0.45f;
  sky->cumulus_coverage = 0.46f;
  sky->cumulus_scale = 1.0f / 1700.0f;
  sky->cumulus_altitude = 1400.0f;
  sky->cumulus_softness = 0.16f;
  sky->cumulus_edge_glow = 0.9f;
  sky->cirrus_alpha = 0.12f;
  sky->cloud_shadow = 0.35f;
  sky->wind_dir = v2_normalize((v2){0.85f, 0.5f});
  sky->wind_speed = 9.0f;
}

// main lane, before day_night_sync: the sky cube lights the world by day, the grade turns moonlit at night
hz_internal void mv_env_frame(EcsWorld *w, EcsEntity settings, f32 indoor) {
  const DayNightState *dn = ecs_resource_get(w, DayNightState);
  f32 elev = dn ? dn->sun_elevation_deg : 70.0f;
  day_night_stylized_base(w)->env_intensity = (0.22f + 0.3f * m_smoothstepf(2.0f, 30.0f, elev)) * (1.0f - 0.85f * indoor); // a little sky in the shade, the warm bounce of the palette ambient the rest
  f32 night = 1.0f - m_smoothstepf(-12.0f, -2.0f, elev);
  EcsPostProcessing pp = *ecs_component_get(w, settings, EcsPostProcessing);
  pp.tonemap_mode = TONEMAP_AGX;
  pp.saturation = 1.0f - 0.45f * night;
  pp.display_saturation = 0.21f * (1.0f - night);
  pp.bloom_intensity = 0.09f * 6.0f;
  pp.bloom_threshold = m_powf(1.1f, 1.0f / 2.2f);
  pp.bloom_scatter = 0.79f;
  pp.bloom_clamp = 64.0f;
  pp.dither = 1.0f;
  pp.color_filter = (ColorF32){1.0f - 0.25f * night, 1.0f - 0.08f * night, 1.0f + 0.12f * night, 1.0f};
  pp.contrast = 0.16f;
  pp.display_shadow_tint = (v3){-0.012f, -0.004f, 0.012f}; // the targets' shade is cool and neutral, not the earth's red
  pp.display_shadow_range = 0.27f;
  pp.display_lift = (v3){0.004f, 0.004f, 0.007f}; // the targets' painted darks never fall to black
  pp.display_highlight_tint = (v3){0.012f, 0.004f, -0.006f};
  pp.display_highlight_start = 0.173f;
  pp.vignette_mode = VIGNETTE_POST_TONEMAP;
  pp.vignette_color = (ColorF32){0.0f, 0.0f, 0.0f, 1.0f};
  pp.vignette_intensity = 0.15f;
  pp.vignette_rounded = false;
  pp.vignette_inner = m_sqrtf(0.15f / 2.2f);
  pp.vignette_outer = m_sqrtf(0.85f / 2.2f);
  if (mem_cmp(&pp, ecs_component_get(w, settings, EcsPostProcessing), sizeof(pp)) != 0)
    ecs_component_set(w, settings, EcsPostProcessing, pp);
}

#define MV_GRASS_SEGMENTS 5u

// `segments` rows of (+-1, i / segments, 0) and the tip (0, 1, 0): one tapered blade
hz_internal void mv_env_blade_geometry(Allocator *al, u32 segments, GrassMeshKindRawDesc *raw) {
  u32 vc = segments * 2u + 1u, ic = (2u * (segments - 1u) + 1u) * 3u;
  v3 *pos = ALLOC_ARRAY(al, v3, vc);
  v2 *uv = ALLOC_ARRAY(al, v2, vc);
  u16 *idx = ALLOC_ARRAY(al, u16, ic);
  for (u32 i = 0; i < segments; i++) {
    f32 y = (f32)i / (f32)segments;
    pos[i * 2u] = (v3){-1.0f, y, 0.0f};
    pos[i * 2u + 1u] = (v3){1.0f, y, 0.0f};
    uv[i * 2u] = (v2){0.0f, y};
    uv[i * 2u + 1u] = (v2){1.0f, y};
  }
  u32 tip = segments * 2u, n = 0;
  pos[tip] = (v3){0.0f, 1.0f, 0.0f};
  uv[tip] = (v2){0.5f, 1.0f};
  for (u32 i = 0; i + 1u < segments; i++) {
    u16 a0 = (u16)(i * 2u), b0 = (u16)(i * 2u + 1u), a1 = (u16)(i * 2u + 2u), b1 = (u16)(i * 2u + 3u);
    idx[n++] = a0, idx[n++] = b0, idx[n++] = a1;
    idx[n++] = b0, idx[n++] = b1, idx[n++] = a1;
  }
  idx[n++] = (u16)(tip - 2u), idx[n++] = (u16)(tip - 1u), idx[n++] = (u16)tip;
  raw->positions = pos, raw->uvs = uv, raw->indices = idx, raw->vertex_count = vc, raw->index_count = ic;
}

#define MV_FLOWER_RIM 20u
// one petal's rim: notch, shoulder, tip, shoulder
hz_global const f32 mv_petal_angle[4] = {-0.63f, -0.36f, 0.0f, 0.36f};
hz_global const f32 mv_petal_radius[4] = {0.3f, 0.86f, 1.0f, 0.86f};

// the stem quad (z = 0) and the head fan (z = 1): centre + 5 petals of notch, shoulder, tip, shoulder
hz_internal void mv_env_flower_geometry(Allocator *al, GrassMeshKindRawDesc *raw) {
  u32 vc = 4u + 1u + MV_FLOWER_RIM, ic = 6u + MV_FLOWER_RIM * 3u;
  v3 *pos = ALLOC_ARRAY(al, v3, vc);
  v2 *uv = ALLOC_ARRAY(al, v2, vc);
  u16 *idx = ALLOC_ARRAY(al, u16, ic);
  pos[0] = (v3){-1.0f, 0.0f, 0.0f}, pos[1] = (v3){1.0f, 0.0f, 0.0f}, pos[2] = (v3){-1.0f, 1.0f, 0.0f}, pos[3] = (v3){1.0f, 1.0f, 0.0f};
  pos[4] = (v3){0.0f, 0.0f, 1.0f};
  for (u32 p = 0; p < 5u; p++)
    for (u32 j = 0; j < 4u; j++) {
      f32 ang = (f32)p * (2.0f * M_PI / 5.0f) + mv_petal_angle[j];
      pos[5u + p * 4u + j] = (v3){m_cosf(ang) * mv_petal_radius[j], m_sinf(ang) * mv_petal_radius[j], 1.0f};
    }
  for (u32 v = 0; v < vc; v++)
    uv[v] = (v2){pos[v].x * 0.5f + 0.5f, pos[v].y * 0.5f + 0.5f};
  u32 n = 0;
  idx[n++] = 0, idx[n++] = 1, idx[n++] = 2;
  idx[n++] = 1, idx[n++] = 3, idx[n++] = 2;
  for (u32 i = 0; i < MV_FLOWER_RIM; i++)
    idx[n++] = 4, idx[n++] = (u16)(5u + i), idx[n++] = (u16)(5u + (i + 1u) % MV_FLOWER_RIM);
  raw->positions = pos, raw->uvs = uv, raw->indices = idx, raw->vertex_count = vc, raw->index_count = ic;
}

// the blades' base and tip (sRGB): the blade stage colours them, and the terrain paints the earth under dense grass their field tone
hz_global const v4 mv_grass_root_srgb = {0.21f, 0.34f, 0.16f, 1.0f};
hz_global const v4 mv_grass_tip_srgb = {0.56f, 0.68f, 0.31f, 1.0f};
hz_global const v4 mv_terrain_rock_srgb = {0.36f, 0.33f, 0.28f, 1.0f};

// main lane, once the density mask is built: the one grass kind, blades gathered into tufts where the mask lets them grow
hz_internal void mv_env_grass_create(MvApp *a, EcsWorld *w) {
  AssetSystem *assets = ecs_resource_get_mut(w, AssetSystem);
  GpuTexture ground = mv_mask_texture(a->density.px); // R grass density, G 1 - plaza
  a->grass_ground = ground;
  const EcsTerrain *terrain = ecs_component_get(w, a->terrain_entity, EcsTerrain);
  if (terrain)
    material_set_texture(ecs_resource_get_mut(w, RendererState), terrain->material, "ground_mask", ground);
  b32 software = gpu_adapter_info().type == GPU_ADAPTER_SOFTWARE;
  EcsGrassDesc d = {.terrain = a->terrain_entity, .field = {.rings = {{.tile_size = 8.0f, .outer_radius = software ? 24.0f : 72.0f}}, .ring_count = 1, .mesh_kind_capacity = 2}};
  tctx_temp_allocator_scope(ta, NULL) {
    EcsGrassKind k = {.material = asset_load(MaterialBlobAsset, assets, .path = "village_mmo/materials/mv_grass_mat.hzt"),
                      .raw = {.pos_min = {-1.0f, 0.0f, 0.0f}, .pos_extent = {2.0f, 1.0f, 1.0f}, .wind_response = 1.0f,
                              .instances_per_tile_max = software ? 880u : 22000u, .instances_per_tile_min = software ? 56u : 1400u, .scale_min = 0.7f, .scale_max = 1.1f,
                              .min_view_distance = 0.0f, .max_view_distance = software ? 24.0f : 70.0f, .density_falloff_exp = 1.0f,
                              .density_tex = ground, .density_channel = 0,
                              .density_region = {{-MV_PLAY_HALF, 0.0f, -MV_PLAY_HALF}, {MV_PLAY_HALF, 0.0f, MV_PLAY_HALF}},
                              .clump_scale = 0.55f, .clump_facing = 0.3f, .clump_pull = 0.55f, .clump_scale_var = 0.35f, .cull_margin = 0.5f,
                              .blade_stage = {.pipeline = shader_mv_grass_stage_compute_pipeline_desc()}}};
    mv_env_blade_geometry(&ta.allocator, MV_GRASS_SEGMENTS, &k.raw);
    d.kinds[d.kind_count++] = k;
    EcsGrassKind f = {.material = asset_load(MaterialBlobAsset, assets, .path = "village_mmo/materials/mv_flower_mat.hzt"), // the wildflowers where the mask's blue gathers them
                      .raw = {.pos_min = {-1.0f, -1.0f, 0.0f}, .pos_extent = {2.0f, 2.0f, 1.0f}, .wind_response = 1.0f,
                              .instances_per_tile_max = software ? 60u : 700u, .instances_per_tile_min = software ? 12u : 120u, .scale_min = 0.85f, .scale_max = 1.2f,
                              .min_view_distance = 0.0f, .max_view_distance = 40.0f, .density_falloff_exp = 1.0f,
                              .density_tex = ground, .density_channel = 2,
                              .density_region = k.raw.density_region, .cull_margin = 0.3f}};
    mv_env_flower_geometry(&ta.allocator, &f.raw);
    d.kinds[d.kind_count++] = f;
    a->grass_entity = ecs_grass_create(w, &d);
  }
}

// main lane, every frame before renderer_update: binds the blade stage's maps once the field is built, then its look every frame (the
// pixel footprint follows the camera's fov and the render size)
hz_internal void mv_env_grass_bind(MvApp *a, EcsWorld *w) {
  if (!a->grass_entity || !a->terrain_entity)
    return;
  const EcsGrass *grass = ecs_component_get(w, a->grass_entity, EcsGrass);
  const EcsTerrain *terrain = ecs_component_get(w, a->terrain_entity, EcsTerrain);
  if (!grass || !grass->built || grass->field == ~0u || !terrain || !terrain->ready || terrain->chunk_idx == ~0u)
    return;
  GrassSystem *gs = ecs_resource_get_mut(w, GrassSystem);
  TerrainSystem *ts = ecs_resource_get_mut(w, TerrainSystem);
  u32 chunk = terrain->chunk_idx;
  if (!a->grass_bound) {
    grass_kind_set_blade_texture(gs, grass->field, 0, "mask", a->art->mask);
    grass_kind_set_blade_texture(gs, grass->field, 0, "grass_tex", a->art->baked[MV_TEX_GRASS].albedo);
    grass_kind_set_blade_texture(gs, grass->field, 0, "road_tex", a->art->baked[MV_TEX_ROAD].albedo);
    grass_kind_set_blade_texture(gs, grass->field, 0, "stone_tex", a->art->baked[MV_TEX_STONE].albedo);
    grass_kind_set_blade_texture(gs, grass->field, 0, "ground_mask", a->grass_ground);
    grass_kind_set_blade_texture(gs, grass->field, 0, "heightmap", terrain_system_chunk_heightmap(ts, chunk));
    a->grass_bound = true;
  }
  u32 rw = 0, rh = 0;
  renderer_render_size(ecs_resource_get_mut(w, RendererState), &rw, &rh);
  const Camera *cam = ecs_component_get(w, a->camera_entity, Camera);
  f32 fov = cam && cam->fov > 0.0f ? cam->fov : MV_FOV_DEFAULT;
  v2 origin = terrain_system_chunk_world_origin(ts, chunk);
  ShaderMvGrassStageMvGrassLook look = {.root = vec4_srgb_to_linear(mv_grass_root_srgb),
                                        .tip = vec4_srgb_to_linear(mv_grass_tip_srgb),
                                        .dry = vec4_srgb_to_linear((v4){0.62f, 0.6f, 0.34f, 1.0f}),
                                        .blade = {0.05f, 0.36f, 0.7f, 60.0f},
                                        .rock = vec4_srgb_to_linear(mv_terrain_rock_srgb),
                                        .view = {2.0f * m_sinf(fov * (M_PI / 360.0f)) / m_cosf(fov * (M_PI / 360.0f)) / (f32)MAX(rh, 1u), 0.0f, 0.0f, 0.0f},
                                        .height_rect = {origin.x, origin.y, terrain_system_chunk_world_width(ts, chunk),
                                                        terrain_system_chunk_world_depth(ts, chunk)},
                                        .height = {terrain->hf.base_y, terrain_system_chunk_height_scale(ts, chunk),
                                                   1.0f / (f32)terrain_system_chunk_hm_res(ts, chunk), 0.0f}};
  grass_kind_set_blade_uniforms(gs, grass->field, 0, "_MvGrassLook", &look, sizeof(look));
}
