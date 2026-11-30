// Hearthvale wildflowers: a GrassSystem raw mesh kind, a stem ribbon (z = 0) and a five-petal head (z = 1)
#include "renderer.glsl"

@vs
#define HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_TERRAIN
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
#include "grass_terrain_pull.glsl"

layout(binding = 1) uniform _DrawParams {
    uint material_offset;
    uint _dp_pad0;
    uint _dp_pad1;
    uint _dp_pad2;
} hz_draw_params;

out vec4 v_pos_h; // world position, height along the flower (0 the root, 1 the head)
out vec3 v_normal;
out vec3 v_color;

void main() {
    MaterialFS mat = MaterialFS_unpack(hz_draw_params.material_offset);
    vec3 vpos = grass_unpack_pos_rgb10a2(hz_grass_vertices.data[uint(gl_VertexIndex) * 2u], mat.pos_min, mat.pos_extent);
    GrassInstance inst = grass_pull_instance(HZ_INSTANCE_INDEX);
    vec2 root = inst.world_xz;
    float r0 = hz_hash12(root * 3.91 + 1.7), r1 = hz_hash12(root * 6.13 + 4.2);
    vec3 cam = hz_scene.camera_pos;
    float fade = 1.0 - smoothstep(24.0, 34.0, distance(root, cam.xz));
    float height = mix(0.22, 0.42, r1) * inst.scale * mix(0.3, 1.0, fade);
    float head_size = mix(0.045, 0.075, fract(r1 * 7.3)) * mix(0.3, 1.0, fade);
    // the stem's tip sways with a gust rolling along the wind
    float t_now = hz_scene.time;
    float gust = hz_value_noise(root * 0.12 - vec2(0.85, 0.5) * t_now * 0.6);
    vec2 bend = vec2(0.85, 0.5) * mat.wind_response * (0.08 + gust * 0.35) + vec2(sin(t_now * 1.7 + r1 * 30.0), cos(t_now * 1.3 + r0 * 20.0)) * 0.04;
    vec3 tip = vec3(bend.x * height, height * (1.0 - 0.3 * dot(bend, bend)), bend.y * height);
    vec3 base = vec3(root.x, inst.y, root.y);
    vec3 to_camera = normalize(cam - (base + tip));
    vec3 up = vec3(0.0, 1.0, 0.0);
    vec3 p, n, color;
    float h;
    if (vpos.z < 0.5) { // the stem: a thin ribbon facing the camera along a quadratic curve
        float t = step(0.5, vpos.y);
        vec3 ctrl = vec3(0.0, height * 0.6, 0.0);
        p = 2.0 * t * (1.0 - t) * ctrl + t * t * tip;
        p += normalize(cross(up, to_camera) + 1e-4) * vpos.x * 0.006;
        n = normalize(mix(to_camera, up, 0.5));
        color = vec3(0.10, 0.17, 0.04);
        h = t * 0.8;
    } else { // the head: a five-petal star facing up and a little toward the viewer, its heart golden
        n = normalize(mix(up, to_camera, 0.45) + vec3(bend.x, 0.0, bend.y) * 0.5);
        vec3 axis_u = normalize(cross(n, vec3(0.0, 0.0, 1.0)) + 1e-4);
        vec3 axis_v = cross(n, axis_u);
        float spin = r0 * 40.0;
        vec2 local = mat2(cos(spin), sin(spin), -sin(spin), cos(spin)) * vpos.xy;
        p = tip + (axis_u * local.x + axis_v * local.y) * head_size + n * 0.005;
        // white daisies and buttercup yellow, violet in clumps
        float clump = smoothstep(0.58, 0.7, hz_value_noise(root * 0.55 + 21.0)); // violet flowers grow in clumps, daisies everywhere else
        vec3 petal = r0 < clump * 0.9 ? vec3(0.44, 0.25, 0.70) : (r0 < 0.55 ? vec3(0.86, 0.85, 0.80) : vec3(0.92, 0.74, 0.12));
        color = mix(vec3(0.95, 0.66, 0.10), petal, smoothstep(0.15, 0.35, length(vpos.xy)));
        h = 1.0;
    }
    vec3 world = base + p;
    v_pos_h = vec4(world, h);
    v_normal = n;
    v_color = color;
    gl_Position = hz_scene.view_proj * vec4(world, 1.0);
}
@end

@fs
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#define HZ_RENDERER_LIGHTING_BASIC
#define HZ_RENDERER_SHADOWS
#define HZ_RENDERER_IBL
#define HZ_RENDERER_FOG
#define HZ_RENDERER_GTAO
#define HZ_RENDERER_OUTPUT
#include "renderer_shaders.glsl"
in vec4 v_pos_h;
in vec3 v_normal;
in vec3 v_color;

void main() {
    vec3 world = v_pos_h.xyz;
    vec3 n = normalize(v_normal);
    vec3 v = normalize(hz_scene.camera_pos - world);
    DirectionalLight sun = hz_scene.lights.directional[0];
    vec3 l = -sun.direction;
    vec3 radiance = sun.color * sun.intensity * float(min(hz_scene.lights.directional_count, 1u));
    // well wrapped, light through the petals, darker low in the grass
    float wrapped = clamp((dot(n, l) + 0.6) / 1.6, 0.0, 1.0);
    float through = pow(clamp(dot(-v, l), 0.0, 1.0), 4.0) * 0.5;
    float occ = mix(0.5, 1.0, v_pos_h.w) * hz_ao(gl_FragCoord.xy);
    vec3 lit = v_color * (1.0 / 3.14159265) * radiance * (wrapped * wrapped * (3.0 - 2.0 * wrapped) + through) * hz_shadow(world);
    lit += (hz_scene.lights.ambient * hz_scene.lights.ambient_intensity * v_color
            + hz_ambient_diffuse(SurfaceInput(v_color, 0.0, 0.6), LightingInput(world, n, hz_scene.camera_pos))) * occ;
    lit = hz_fog_apply(lit, -(hz_scene.view * vec4(world, 1.0)).z);
    HzSurface hs = hz_surface_default();
    hs.normal = n;
    hs.geo_normal = n;
    hz_output_lit(vec4(lit, 1.0), hs, HZ_VELOCITY(vec4(0.0), vec4(0.0)));
}
@end
