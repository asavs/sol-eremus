// Hearthvale grass blades: a GrassSystem raw mesh kind, a tapered blade bent on a Bezier, lit with the sun's shadow
#include "renderer.glsl"

@vs
#define HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_TERRAIN
#define HZ_RENDERER_LIGHTING_CLUSTERS
#define HZ_RENDERER_VS_MATERIAL
#define HZ_RENDERER_VS_MATERIAL_TEXTURES
#include "renderer_shaders.glsl"
#include "hz_noise.glsl"
@material
struct MaterialFS {
    // placement fields the grass kind binds by name (grass_terrain_pull.glsl)
    @texture2D @white @vs_sample
    uint heightmap;
    vec3 pos_min;
    vec3 pos_extent;
    vec2 height_world_origin;
    vec2 height_world_size;
    float height_scale;
    float height_base;
    float wind_response;
};
#define HZ_GRASS_PAYLOAD
#include "grass_terrain_pull.glsl"
// the kind's survivors, one MvGrassBlade per instance (mv_grass_stage.glsl)
#define MV_GRASS_PAYLOAD(i) grass_payload_word(i)
#include "mv_grass_payload.glsl"

layout(binding = 1) uniform _DrawParams {
    uint material_offset;
    uint _dp_pad0;
    uint _dp_pad1;
    uint _dp_pad2;
} hz_draw_params;

out vec3 v_world;
out vec3 v_normal;
out vec3 v_ground_n;
out vec3 v_color;
out float v_t;
out float v_view_depth;

void main() {
    MaterialFS mat = MaterialFS_unpack(hz_draw_params.material_offset);
    vec3 vpos = grass_unpack_pos_rgb10a2(hz_grass_vertices.data[uint(gl_VertexIndex) * 2u], mat.pos_min, mat.pos_extent);
    MvGrassBlade b = mv_grass_blade_load(HZ_INSTANCE_INDEX);
    vec2 root = b.root.xz;
    float r1 = hz_hash12(root * 5.17 + 9.1);
    float r2 = hz_hash12(root * 7.31 + 3.7);
    vec3 across = vec3(-b.facing.y, 0.0, b.facing.x);

    // the tip leans outward from the tuft and sways with a gust rolling along the wind
    float t_now = hz_scene.time;
    float gust = hz_value_noise(root * 0.12 - vec2(0.85, 0.5) * t_now * 0.6);
    float flutter = sin(t_now * (1.3 + r1 * 0.9) + r2 * 40.0);
    vec2 bend = b.facing * (0.22 * (0.6 + 0.8 * r2)) + vec2(0.85, 0.5) * mat.wind_response * (0.1 + 0.3 * gust + 0.05 * flutter);
    float tilt = min(length(bend), 1.3);
    vec2 bend_dir = bend / max(length(bend), 1e-4);
    vec3 tip = vec3(bend_dir.x * sin(tilt), cos(tilt), bend_dir.y * sin(tilt)) * b.h;

    // quadratic Bezier root -> tilted tip keeps the blade length stable
    float t = clamp(vpos.y, 0.0, 1.0);
    vec3 ctrl = vec3(0.0, b.h * 0.6, 0.0);
    vec3 p = 2.0 * t * (1.0 - t) * ctrl + t * t * tip;
    vec3 tangent = normalize(2.0 * (1.0 - t) * ctrl + 2.0 * t * (tip - ctrl) + 1e-5);
    float half_w = b.half_w * (1.0 - t * t);
    p += across * vpos.x * half_w;
    vec3 world = b.root + p;
    // view-space thickening (Ghost of Tsushima, GDC 2021): an edge-on blade keeps its width on screen
    vec3 face = normalize(cross(across, tangent));
    vec3 cam = hz_scene.camera_pos;
    vec3 camera_right = vec3(hz_scene.view[0][0], hz_scene.view[1][0], hz_scene.view[2][0]);
    float edge = 1.0 - abs(dot(face, normalize(world - cam)));
    world += camera_right * (sign(dot(across * vpos.x, camera_right) * 1.0e6) * edge * edge * edge * edge * half_w);

    vec3 blade_color = mix(b.root_color, b.tip_color, smoothstep(0.0, 0.9, t)) * (1.0 + gust * t * 0.3);
    // the base melts into the ground; with distance whole blades become it
    v_color = mix(b.ground, blade_color, smoothstep(0.0, 0.35, t) * b.far_own);
    // the terrain's normal at the root: it shades exactly like the earth around it, the blade's face toward the tip
    vec3 ground_n = vec3(b.ground_n.x, sqrt(max(1.0 - dot(b.ground_n, b.ground_n), 0.0)), b.ground_n.y);
    v_ground_n = ground_n;
    v_normal = normalize(mix(ground_n, face, 0.35 * t));
    v_world = world;
    v_t = t;
    vec4 view_pos = hz_scene.view * vec4(world, 1.0);
    v_view_depth = -view_pos.z;
    gl_Position = hz_scene.view_proj * vec4(world, 1.0);
}
@end

@fs
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#define HZ_RENDERER_LIGHTING_CLUSTERS
#define HZ_RENDERER_SHADOWS
#define HZ_RENDERER_IBL
#define HZ_RENDERER_FOG
#define HZ_RENDERER_GTAO
#define HZ_RENDERER_OUTPUT
#include "renderer_shaders.glsl"
in vec3 v_world;
in vec3 v_normal;
in vec3 v_ground_n;
in vec3 v_color;
in float v_t;
in float v_view_depth;

void main() {
    vec3 n = normalize(v_normal);
    vec3 v = normalize(hz_scene.camera_pos - v_world);
    if (dot(n, v) < 0.0)
        n = -n;
    vec3 albedo = v_color;
    float shadow = hz_shadow(v_world);
    float ao = hz_ao(gl_FragCoord.xy);
    // the root: mv_terrain.glsl's terms exactly (its normal, PBR sun, point lights, ambient and AO); the blade's own toward the tip
    float own = smoothstep(0.0, 0.5, v_t);
    vec3 ng = normalize(v_ground_n);
    SurfaceInput gs = SurfaceInput(albedo, 0.0, 0.1);
    LightingInput gli = LightingInput(v_world, ng, hz_scene.camera_pos);
    LightParams direct_only = hz_scene.lights;
    direct_only.ambient_intensity = 0.0;
    vec3 ground = pbr_directional_lighting(gs, gli, direct_only, shadow, hz_shadow_input.shadow_color);
    ground += (hz_scene.lights.ambient * hz_scene.lights.ambient_intensity * albedo + hz_ambient(gs, gli)) * ao;
    // the blade: wrapped diffuse and a backlit glow through it toward the tip
    DirectionalLight sun = hz_scene.lights.directional[0];
    vec3 l = -sun.direction;
    float k = 0.4 * v_t;
    float wrap = clamp((dot(n, l) + k) / (1.0 + k), 0.0, 1.0);
    float through = pow(clamp(dot(-v, l), 0.0, 1.0), 4.0) * 0.6 * v_t;
    vec3 direct = albedo * (1.0 / 3.14159265) * sun.color * sun.intensity * (wrap + through) * float(min(hz_scene.lights.directional_count, 1u));
    vec3 blade = mix(hz_shadow_input.shadow_color * direct, direct, shadow);
    SurfaceInput bs = SurfaceInput(albedo, 0.0, 0.15);
    LightingInput bli = LightingInput(v_world, vec3(0.0, 1.0, 0.0), hz_scene.camera_pos);
    blade += (hz_scene.lights.ambient * hz_scene.lights.ambient_intensity * albedo + hz_ambient_diffuse(bs, bli)) * ao;
    vec3 lit = mix(ground, blade, own);
    SurfaceInput ps = SurfaceInput(albedo, 0.0, mix(0.1, 0.15, own));
    LightingInput pli = LightingInput(v_world, normalize(mix(ng, n, own)), hz_scene.camera_pos);
    HZ_CLUSTER_LOOP_BEGIN(v_view_depth)
        lit += pbr_point_light(ps, pli, light);
    HZ_CLUSTER_LOOP_END
    lit = hz_fog_apply(lit, v_view_depth);
    HzSurface hs = hz_surface_default();
    hs.normal = n;
    hs.geo_normal = n;
    hz_output_lit(vec4(lit, 1.0), hs, HZ_VELOCITY(vec4(0.0), vec4(0.0)));
}
@end
