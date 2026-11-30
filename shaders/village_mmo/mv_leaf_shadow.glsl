// Hearthvale's leaf shadow caster: the engine's cutout caster (standard_shadow_cutout.glsl) plus sun-aligned gaps, so a dense canopy throws dappled light
// (every card in a column along the sun agrees on a gap, as the canopy's real openings would); the MaterialFS block stays standard.glsl's
#define HZ_RENDERER_SHADOW_PASS
#include "renderer.glsl"
#include "hz_noise.glsl"

@vs
#define HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_SKINNED   // pulls in hz_bones + apply_skinning
#define HZ_RENDERER_BLENDSHAPED // hz_bs_* + apply_blendshapes: a morphed mesh casts its deformed shape
#include "renderer_shaders.glsl"
out vec2 v_uv;
out vec2 v_sun_ground;
flat out uint v_material_offset;

void main() {
    ShadowPassInstance s = unpack_shadow_pass_instance_data();
    vec3 pos     = s.v.pos;
    vec3 normal  = s.v.normal;
    vec3 tangent = s.v.tangent;

    apply_blendshapes(pos, s.v.vertex_index, s.v.bs_offsets_base, s.v.bs_weights_offset);
    // 0xFFFFFFFFu = static; matches the renderer's static-instantiate sentinel.
    if (s.v.bone_offset != 0xFFFFFFFFu) {
        apply_skinning(pos, normal, tangent, s.v.bone_offset, s.v.vertex_base, s.v.vertex_layout_flags);
    }

    v_uv = s.v.uv;
    v_material_offset = s.v.material_offset;

    vec3 world_pos    = (s.v.model * vec4(pos, 1.0)).xyz;
    vec3 world_normal = normalize(mat3(s.v.model) * normal);
    vec3 ray = normalize(hz_shadow_pass.light_direction.xyz); // projected down the sun's ray onto the ground
    v_sun_ground = world_pos.xz - world_pos.y * ray.xz / (abs(ray.y) > 0.05 ? ray.y : 0.05);
    world_pos = apply_shadow_bias(world_pos, world_normal, s.cascade);
    gl_Position = apply_shadow_clamping(hz_shadow_pass.light_view_proj[s.cascade] * vec4(world_pos, 1.0));
#ifndef SHADER_BACKEND_WGSL
    gl_ViewportIndex = int(s.cascade);
#endif
}
@end

@fs
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#include "renderer_shaders.glsl"
in vec2 v_uv;
in vec2 v_sun_ground;
flat in uint v_material_offset;
layout(location = 0) out vec4 frag_color;

@material
struct MaterialFS {
    vec4 color;
    float metallic;
    float smoothness;
    vec4 emission_color;
    float emission_intensity;
    @texture2D @white
    uint albedo;
    // plain uints, NOT @texture2D: the cutout test only samples albedo, and
    // each extra @texture2D adds a bind-group entry the shadow pass does not
    // supply (webgpu validates arity strictly; metal tolerates it). same types
    // and offsets as standard.glsl so MaterialFS_unpack still resolves.
    uint normal_map;
    uint orm_map;
    float occlusion_strength;
    float alpha_cutoff_offset;
    uint emission_map;
};

void main() {
    MaterialFS mat = MaterialFS_unpack(v_material_offset);
    // same threshold as the lit pass so the shadow silhouette matches exactly
    // what the lit pass keeps.
    if (texture_sample(albedo, mat.albedo, v_uv).a < 0.5 + mat.alpha_cutoff_offset) {
        discard;
    }
    // the canopy's openings: blobs of light about a metre across with finer flecks, a third of the crown open
    float gap = hz_value_noise(v_sun_ground * 0.42) * 0.7 + hz_value_noise(v_sun_ground * 1.6 + 7.3) * 0.3; // openings a couple of metres across: the soft sun penumbra under a tall crown blurs smaller ones away
    if (gap > 0.52) // about half the canopy's columns let the sun through, as the targets' broken shade does
        discard;
    // depth-only pass; color writes are disabled at the pipeline level.
    frag_color = vec4(0.0);
}
@end
