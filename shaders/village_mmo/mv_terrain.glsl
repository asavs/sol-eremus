// Hearthvale terrain: the CDLOD terrain VS of terrain_static.glsl, a painted grass/dirt/rock surface
#include "renderer.glsl"
#include "terrain_types.glsl"

@vs

#define HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_TERRAIN
#define HZ_RENDERER_LIGHTING_CLUSTERS
#define HZ_RENDERER_VS_MATERIAL
#define HZ_RENDERER_VS_MATERIAL_TEXTURES
#include "renderer_shaders.glsl"
@material
struct MaterialFS {
    // the canonical terrain prefix the engine's depth and shadow passes read (terrain_static_depth.glsl); no splat layers
    @texture2D @white @vs_sample
    uint heightmap;
    vec2  chunk_world_size;
    vec2  chunk_world_origin;
    float height_scale;
    float height_base;
    float texel_size;
    // surface
    @color vec4 rock;
    // the grass blades' base and tip (mv_grass_stage.glsl): the earth under dense grass takes their field tone
    @color vec4 grass_root;
    @color vec4 grass_tip;
    // painted layers baked at load (mv_paint.glsl) and the road/forest mask (r road, g forest floor, b worn dirt), one texel per 0.74 m
    @texture2D @white
    uint mask;
    @texture2D @white
    uint grass_tex;
    @texture2D @white
    uint road_tex;
    @texture2D @white
    uint stone_tex;
    // the grass density mask (mv_density_rows): g is 1 - the bare village plaza, white before it is built
    @texture2D @white
    uint ground_mask;
};
#include "terrain_common.glsl"

layout(binding = 2) uniform _DrawParams {
    uint material_offset;
    uint _dp_pad0;
    uint _dp_pad1;
    uint _dp_pad2;
} hz_draw_params;

invariant gl_Position; // the engine's terrain depth pre-pass must match it bit for bit
out vec3 v_world_pos;
out vec3 v_normal;
flat out uint v_material_offset;
out float v_view_depth;
out float v_coarse;
#ifdef HZ_RENDERER_GBUFFER
out vec4 v_clip_cur;
out vec4 v_clip_prev;
#endif

void main() {
    TerrainDrawData dd = hz_terrain_draws.draws[HZ_INSTANCE_INDEX];
    MaterialFS mat = MaterialFS_unpack(hz_draw_params.material_offset);
    TerrainVertex v = terrain_unpack_vertex(mat, dd);
    gl_Position = hz_scene.view_proj * vec4(v.world_pos, 1.0);
    v_world_pos = v.world_pos;
    v_normal = v.normal;
    v_material_offset = hz_draw_params.material_offset;
    v_view_depth = v.view_depth;
    v_coarse = v.coarse;
#ifdef HZ_RENDERER_GBUFFER
    HzVelocity vel = hz_velocity(vec4(v.world_pos, 1.0), vec4(v.world_pos, 1.0));
    v_clip_cur = vel.clip_cur;
    v_clip_prev = vel.clip_prev;
#endif
}
@end

@fs
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#define HZ_RENDERER_SHADOWS
#define HZ_RENDERER_IBL
#define HZ_RENDERER_LIGHTING_CLUSTERS
#define HZ_RENDERER_FOG
#define HZ_RENDERER_GTAO
#define HZ_RENDERER_OUTPUT
#include "renderer_shaders.glsl"
#include "hz_noise.glsl"
in vec3 v_world_pos;
in vec3 v_normal;
flat in uint v_material_offset;
in float v_view_depth;
in float v_coarse;
#ifdef HZ_RENDERER_GBUFFER
in vec4 v_clip_cur;
in vec4 v_clip_prev;
#endif
#include "terrain_receiver.glsl"
#define MV_GROUND_TEX(name, idx, uv, per_m) texture_sample(name, idx, uv)
#include "mv_ground.glsl"

void main() {
    MaterialFS mat = MaterialFS_unpack(v_material_offset);
    vec3 N = normalize(v_normal);
    float slope = 1.0 - N.y;
    MvGround g = mv_ground(v_world_pos.xz, slope, mat.rock.rgb, mat.grass_root.rgb, mat.grass_tip.rgb, mat.mask, mat.grass_tex, mat.road_tex, mat.stone_tex, mat.ground_mask, 0.0);
    vec3 albedo = g.albedo;

    float shadow_factor = hz_shadow(terrain_shadow_position(mat, v_world_pos, v_coarse));
    float ao = hz_ao(gl_FragCoord.xy);
    SurfaceInput surface = SurfaceInput(albedo, 0.0, 0.1);
    LightingInput li = LightingInput(v_world_pos, N, hz_scene.camera_pos);
    LightParams direct_only = hz_scene.lights;
    direct_only.ambient_intensity = 0.0;
    vec3 lit = pbr_directional_lighting(surface, li, direct_only, shadow_factor, hz_shadow_input.shadow_color);
    HZ_CLUSTER_LOOP_BEGIN(v_view_depth)
        lit += pbr_point_light(surface, li, light);
    HZ_CLUSTER_LOOP_END
    lit += (hz_scene.lights.ambient * hz_scene.lights.ambient_intensity * albedo + hz_ambient(surface, li)) * ao;
    lit = hz_fog_apply(lit, v_view_depth);
    HzSurface s = hz_surface_default();
    s.normal = N;
    hz_output_lit(vec4(lit, 1.0), s, HZ_VELOCITY(v_clip_cur, v_clip_prev));
}
@end
