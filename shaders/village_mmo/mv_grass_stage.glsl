// Hearthvale grass blades' per-blade stage (GrassBladeStageDesc): frustum, the plaza-edge thinning and every per-blade colour once
#include "common.glsl"

@cs
#include "grass_blade_stage.glsl"
#include "hz_noise.glsl"

// the kind's look, linear colours (mv_env.c)
layout(set = 1, binding = 1) uniform _MvGrassLook {
    vec4 root;  // rgb the blade's base
    vec4 tip;   // rgb the blade's tip
    vec4 dry;   // rgb the tint dry patches drift toward
    vec4 blade; // x width (m), y height (m), z height spread, w the distance whole blades become the ground (m)
    vec4 rock;  // rgb the terrain's rock colour
    vec4 view;  // x the metres one rendered pixel spans 1 m from the camera: the terrain's mip at the root
    vec4 height_rect; // xy the heightmap's world origin, zw its world size (m)
    vec4 height;      // x the world y of 0, y the world height of 1, z one texel in uv
} look;

// one MvGrassBlade, packed (mv_grass_payload.glsl): the record's size is the payload's stride
struct MvGrassBladeRecord {
    uint w[12];
};
layout(set = 0, binding = 3) buffer _GrassPayload { MvGrassBladeRecord data[]; } grass_payload;

layout(set = 2, binding = 0) uniform texture2D mask;
layout(set = 2, binding = 1) uniform texture2D grass_tex;
layout(set = 2, binding = 2) uniform texture2D road_tex;
layout(set = 2, binding = 3) uniform texture2D stone_tex;
layout(set = 2, binding = 4) uniform texture2D ground_mask;
layout(set = 2, binding = 5) uniform sampler linear_sampler;
layout(set = 2, binding = 6) uniform texture2D heightmap; // the terrain chunk's

// the mip the terrain's derivatives pick for a texture of `size` texels over 1 / per_m metres, a pixel `foot` metres wide
float mv_ground_lod(float foot, float per_m, int size) {
    return log2(max(foot * per_m * float(size), 1.0));
}
#define MV_GROUND_TEX(name, idx, uv, per_m) \
    textureLod(sampler2D(name, linear_sampler), uv, mv_ground_lod(foot, per_m, textureSize(sampler2D(name, linear_sampler), 0).x))
#include "mv_ground.glsl"

float mv_height_at(vec2 uv) {
    vec2 half_texel = vec2(look.height.z * 0.5);
    return textureLod(sampler2D(heightmap, linear_sampler), clamp(uv, half_texel, vec2(1.0) - half_texel), 0.0).r;
}

// terrain_common.glsl's central-difference normal at xz, so the root lights like the ground around it
vec3 mv_terrain_normal(vec2 xz) {
    vec2 uv = (xz - look.height_rect.xy) / look.height_rect.zw;
    float ts = look.height.z;
    float hl = mv_height_at(uv + vec2(-ts, 0.0)), hr = mv_height_at(uv + vec2(ts, 0.0));
    float hd = mv_height_at(uv + vec2(0.0, -ts)), hu = mv_height_at(uv + vec2(0.0, ts));
    float wx = ts * look.height_rect.z, wz = ts * look.height_rect.w;
    return normalize(vec3((hl - hr) * look.height.y * wz, 2.0 * wx * wz, (hd - hu) * look.height.y * wx));
}
#define MV_GRASS_PAYLOAD_STORE(i, k, v) grass_payload.data[i].w[k] = (v)
#include "mv_grass_payload.glsl"

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= grass_candidate_count())
        return;
    GrassCandidate cand = grass_candidate_load(i);
    vec2 root = cand.root.xz;
    float r1 = hz_hash12(root * 5.17 + 9.1);
    float r2 = hz_hash12(root * 7.31 + 3.7);
    // the plaza's edge: blades thin out, shorten and dry toward the bare earth instead of stopping on a line
    float dens = textureLod(sampler2D(ground_mask, linear_sampler), (root + 380.0) / 760.0, 0.0).r;
    float edge = smoothstep(0.02, 0.55, dens);
    if (r1 > edge * 1.6 + 0.05)
        return;
    float h = look.blade.y * cand.scale * (1.0 - look.blade.z * 0.5 + look.blade.z * r1) * mix(0.35, 1.0, edge);
    float half_w = look.blade.x * 0.5 * (0.8 + 0.4 * r2) * cand.scale;
    vec3 centre = vec3(root.x, cand.root.y + h * 0.5, root.y);
    float radius = h + 4.0 * half_w + 0.4;
    for (int p = 0; p < 6; p++) {
        if (dot(grass_blade.planes[p].xyz, centre) + grass_blade.planes[p].w < -radius)
            return;
    }
    float yaw = cand.yaw_t * 6.2831853;
    float dist = distance(cand.root, grass_blade.camera.xyz);
    vec3 n = mv_terrain_normal(root);
    // exactly the terrain's albedo here: its slope, its textures at the mip its pixels read
    MvGround g = mv_ground(root, 1.0 - n.y, look.rock.rgb, look.root.rgb, look.tip.rgb, 0u, 0u, 0u, 0u, 0u, dist * look.view.x);

    MvGrassBlade b;
    b.root = cand.root;
    b.h = h;
    b.facing = vec2(cos(yaw), sin(yaw));
    b.half_w = half_w;
    b.ground = g.albedo;
    b.ground_n = n.xz;
    b.far_own = 1.0 - smoothstep(look.blade.w * 0.4, look.blade.w, dist);
    float dry = max(smoothstep(0.55, 0.85, hz_value_noise(root * 0.09 + 13.0)) * 0.7, (1.0 - edge) * 0.8);
    b.tip_color = mix(look.tip.rgb, look.dry.rgb, dry) * (0.8 + 0.4 * r1);
    // the base is the tuft's shade of the earth it grows from
    b.root_color = mix(look.root.rgb, g.albedo, 0.5);
    mv_grass_blade_store(grass_blade_append(), b);
}
@end
