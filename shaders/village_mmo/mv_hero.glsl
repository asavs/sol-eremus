// Hearthvale's hero body: skinned, the character lighting (mv_char_light.glsl) on the engine's sun, sky and shadow
#include "renderer.glsl"

@vs
#define HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_SKINNED
#include "renderer_shaders.glsl"
invariant gl_Position;
out vec3 v_world_pos;
out vec3 v_normal;
out vec2 v_uv;
flat out uint v_material_offset;
#ifdef HZ_RENDERER_GBUFFER
out vec4 v_clip_cur;
out vec4 v_clip_prev;
#endif

void main() {
    VertexInstanceData v = unpack_instance_data();
#ifdef HZ_RENDERER_GBUFFER
    vec3 bind_pos = v.pos; // before deformation, for the previous-frame (motion) path
#endif
    apply_skinning(v.pos, v.normal, v.tangent, v.bone_offset, v.vertex_base, v.vertex_layout_flags);
    vec4 world_pos = v.model * vec4(v.pos, 1.0);
    gl_Position = hz_instance_clip(v, world_pos);
    v_world_pos = world_pos.xyz;
    v_normal = normalize((v.model * vec4(v.normal, 0.0)).xyz);
    v_uv = v.uv;
    v_material_offset = v.material_offset;
#ifdef HZ_RENDERER_GBUFFER
    HzVelocity vel = hz_instance_velocity(v, world_pos, hz_world_pos_prev(bind_pos, v));
    v_clip_cur = vel.clip_cur;
    v_clip_prev = vel.clip_prev;
#endif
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
#include "mv_char_light.glsl"
in vec3 v_world_pos;
in vec3 v_normal;
in vec2 v_uv;
flat in uint v_material_offset;
#ifdef HZ_RENDERER_GBUFFER
in vec4 v_clip_cur;
in vec4 v_clip_prev;
#endif

// the glb material's fields by name; the rest of the generated material is unused here
@material
struct MaterialFS {
    vec4 color;
    @texture2D @white
    uint albedo;
};

void main() {
    MaterialFS mat = MaterialFS_unpack(v_material_offset);
    vec3 n = normalize(v_normal);
    // no mipmaps on the atlas (they bleed skin into the seams): -15 clamps every footprint to mip 0
    vec3 albedo = texture_sample_bias(albedo, mat.albedo, v_uv, -15.0).rgb * mat.color.rgb;
    if (!gl_FrontFacing) { // the inside of the hood and cloak
        n = -n;
        albedo *= 0.45;
    }
    vec3 lit = mv_char_shade(albedo, n, v_world_pos, hz_ao(gl_FragCoord.xy));
    HzSurface hs = hz_surface_default();
    hs.normal = n;
    hs.geo_normal = n;
    hs.albedo = albedo;
    hz_output_lit(vec4(lit, 1.0), hs, HZ_VELOCITY(v_clip_cur, v_clip_prev));
}
@end
