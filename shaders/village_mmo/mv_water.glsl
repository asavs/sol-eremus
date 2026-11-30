// Hearthvale water: a still pond surface. Slow ripples tilt the normal; fresnel mixes the deep body with the sky and the far shore's
// treeline it reflects (traced in screen space where it is on screen); a shallow band at the shore lets the mud bed through; the scene fog is applied.
#include "renderer.glsl"
#include "hz_noise.glsl"

@vs
#define HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_LIGHTING_CLUSTERS
#include "renderer_shaders.glsl"
out vec3 v_world_pos;
flat out uint v_material_offset;
out float v_view_depth;
out float v_shore;

void main() {
    VertexInstanceData v = unpack_instance_data();
    vec4 world_pos = v.model * vec4(v.pos, 1.0);
    gl_Position = hz_instance_clip(v, world_pos);
    v_world_pos = world_pos.xyz;
    v_material_offset = v.material_offset;
    v_view_depth = -(hz_scene.view * world_pos).z;
    v_shore = v.uv.x / 0.3; // the signed metres to the shore, through the build's uv_per_metre
}
@end

@fs
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#define HZ_RENDERER_LIGHTING_BASIC
#define HZ_RENDERER_FOG
#define HZ_RENDERER_SCENE_COLOR
#define HZ_RENDERER_SCENE_DEPTH
#include "renderer_shaders.glsl"
in vec3 v_world_pos;
flat in uint v_material_offset;
in float v_view_depth;
in float v_shore;
layout(location = 0) out vec4 frag_color;
#ifdef HZ_RENDERER_GBUFFER
layout(location = 1) out vec2 frag_velocity;
#ifdef HZ_RENDERER_TAAU
layout(location = 2) out vec2 frag_normal;
layout(location = 3) out float frag_depth;
layout(location = 4) out float frag_reactive;
layout(location = 5) out vec4 frag_opaque;
#else
layout(location = 2) out vec4 frag_normal;
#endif
#endif

@material
struct MaterialFS {
    vec4 deep;     // the body seen straight down
    vec4 shallow;  // the silty band along the shore
    vec4 bank;     // the far shore's treeline in the reflection
    float opacity;
    float ripple;  // how far the ripples tilt the normal
};

// the slope of four sine trains at unrelated angles and wavelengths, the lookup point warped by a slow world noise, so no lattice or tile repeats
vec2 mv_ripple(vec2 p, float t) {
    p += 2.2 * vec2(hz_value_noise(p * 0.11 + 3.1), hz_value_noise(p * 0.11 - 7.7)) - 2.2;
    vec2 g = vec2(0.0);
    g += vec2(0.61, 0.79) * cos(dot(p, vec2(0.61, 0.79)) * 0.83 + t * 0.55) * 0.9;
    g += vec2(-0.83, 0.55) * cos(dot(p, vec2(-0.83, 0.55)) * 1.37 - t * 0.8) * 0.7;
    g += vec2(0.17, -0.98) * cos(dot(p, vec2(0.17, -0.98)) * 2.11 + t * 0.9 + 1.3) * 0.5;
    g += vec2(-0.96, -0.27) * cos(dot(p, vec2(-0.96, -0.27)) * 3.07 - t * 1.1 + 4.1) * 0.35;
    return g;
}

// the opaque scene along the reflected ray: a geometric march against the scene depth, refined by bisection; a = the hit's weight, 0 on a miss
vec4 mv_reflect_trace(vec3 p, vec3 R) {
    float t0 = 0.0, t = 0.5;
    for (int i = 0; i < 22; i++) {
        vec4 c = hz_scene.view_proj * vec4(p + R * t, 1.0);
        vec2 uv = vec2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
        if (c.w <= 0.0 || uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
            return vec4(0.0);
        float scene = hz_scene_depth_linear_d(hz_scene_depth_sample(uv));
        if (c.w > scene) {
            if (c.w - scene > 0.35 * t + 1.0)
                return vec4(0.0); // passed behind a nearer surface: the reflected point is hidden from the camera
            for (int k = 0; k < 4; k++) {
                float tm = 0.5 * (t0 + t);
                vec4 cm = hz_scene.view_proj * vec4(p + R * tm, 1.0);
                vec2 um = vec2(cm.x / cm.w * 0.5 + 0.5, 0.5 - cm.y / cm.w * 0.5);
                if (cm.w > hz_scene_depth_linear_d(hz_scene_depth_sample(um))) { t = tm; uv = um; } else t0 = tm;
            }
            vec2 edge = clamp(min(uv, 1.0 - uv) * 12.0, 0.0, 1.0);
            return vec4(hz_scene_color(uv), edge.x * edge.y);
        }
        t0 = t;
        t *= 1.3;
    }
    return vec4(0.0);
}

void main() {
    MaterialFS mat = MaterialFS_unpack(v_material_offset);
    float t = hz_scene.time;
    vec2 g = 0.6 * mv_ripple(v_world_pos.xz * 0.7, t);
    vec3 N = normalize(vec3(-g.x * mat.ripple, 1.0, -g.y * mat.ripple));
    vec3 V = normalize(hz_scene.camera_pos - v_world_pos);
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float fres = 0.2 + 0.8 * pow(1.0 - ndv, 5.0);
    DirectionalLight dl = hz_scene.lights.directional[0];
    vec3 L = normalize(-dl.direction);
    vec3 sun = dl.color * dl.intensity;
    vec3 amb = hz_scene.lights.ambient * hz_scene.lights.ambient_intensity;
    float tint_patch = hz_fbm(v_world_pos.xz * 0.045, 3);
    vec3 body = mat.deep.rgb * (1.0 + (tint_patch - 0.5) * 0.4) * (sun * 0.25 + amb);
    vec3 R = reflect(-V, N);
    R.y = abs(R.y);
    vec3 sky = amb * mix(vec3(0.85, 1.0, 1.25), vec3(0.55, 0.78, 1.3), R.y) * 1.2; // the palette's sky light: it follows the hour
    float tree = 1.0 - smoothstep(0.015, 0.08, R.y + 0.02 * (hz_value_noise(v_world_pos.xz * 0.35) - 0.5)); // low rays meet the treeline on the far bank
    vec3 refl = mix(sky, mat.bank.rgb * (sun * 0.2 + amb), tree);
    vec3 Rc = reflect(-V, normalize(vec3(-g.x * mat.ripple * 0.25, 1.0, -g.y * mat.ripple * 0.25))); // the mirror sees a calmer surface: at grazing angles the full ripple would scatter it into blotches
    Rc.y = abs(Rc.y);
    vec4 traced = mv_reflect_trace(v_world_pos, Rc);
    refl = mix(refl, traced.rgb, traced.a);
    refl += sun * 0.02 * pow(max(dot(R, L), 0.0), 300.0);
    vec3 lit = mix(body, refl, fres);
    float near = smoothstep(-1.4, -0.1, v_shore); // the shallow band: the bed shows through and silt clouds it
    lit = mix(lit, mat.shallow.rgb * (sun * 0.35 + amb), near * 0.35);
    lit = hz_fog_apply(lit, v_view_depth);
    float alpha = mix(mat.opacity, 0.6, near);
    frag_color = vec4(lit, alpha);
#ifdef HZ_RENDERER_GBUFFER
    frag_velocity = vec2(0.0);
#ifdef HZ_RENDERER_TAAU
    frag_normal = vec2(0.0);
    frag_depth = gl_FragCoord.z;
    frag_reactive = clamp(alpha, 0.0, 0.9);
    frag_opaque = vec4(0.0);
#else
    frag_normal = vec4(0.0, 0.0, 0.0, clamp(alpha, 0.0, 0.9));
#endif
#endif
}
@end
