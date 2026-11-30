// Hearthvale's leaf cards: the standard material with the card normal pulled toward the sky and flipped on back faces (a crown lights as a mass, not as flat cards), no specular, a darker painted albedo.
#include "renderer.glsl"

@vs
// paired with standard_static_depth.glsl: the depth pre-pass writes depth
// with that shader and this one early-Z's against it with GREATER_EQUAL, so
// both must compute gl_Position identically. see the note there.
#define HZ_RENDERER_VERTEX_SHADER
#include "renderer_shaders.glsl"
invariant gl_Position;
out vec2 v_uv;
out vec4 v_color;
flat out uint v_material_offset;
#ifdef HZ_RENDERER_VIEW_MODES
flat out uint v_lod_level;
#endif
#ifdef HZ_RENDERER_DECALS
flat out uint v_decal_mask;
#endif
#ifdef HZ_RENDERER_LOD_FADE
flat out uint v_lod_fade;
#endif
out vec3 v_normal;
#ifndef HZ_RENDERER_UNLIT
out vec3 v_world_pos;
out vec3 v_tangent;
out float v_bitangent_sign;
out float v_view_depth;
#endif
#ifdef HZ_RENDERER_GBUFFER
out vec4 v_clip_cur;
out vec4 v_clip_prev;
#endif

void main() {
    VertexInstanceData v = unpack_instance_data();
#ifdef HZ_RENDERER_GBUFFER
    vec3 bind_pos = v.pos; // captured before deformation for the prev (motion) path
#endif
    // glTF order: morph deltas are bind-pose space, so they apply before skinning
#ifdef HZ_RENDERER_BLENDSHAPED
    apply_blendshapes(v.pos, v.vertex_index, v.bs_offsets_base, v.bs_weights_offset);
#endif
#ifdef HZ_RENDERER_SKINNED
    apply_skinning(v.pos, v.normal, v.tangent, v.bone_offset, v.vertex_base, v.vertex_layout_flags);
#endif

    vec4 world_pos = v.model * vec4(v.pos, 1.0);
    gl_Position = hz_instance_clip(v, world_pos); // jittered (raster)
    v_uv = v.uv;
    v_color = v.color;
    v_material_offset = v.material_offset;
#ifdef HZ_RENDERER_VIEW_MODES
    v_lod_level = v.lod_level;
#endif
#ifdef HZ_RENDERER_DECALS
    v_decal_mask = v.decal_mask;
#endif
#ifdef HZ_RENDERER_LOD_FADE
    v_lod_fade = v.lod_fade;
#endif
    v_normal = hz_normal_to_world(v.model, v.normal);
#ifndef HZ_RENDERER_UNLIT
    v_world_pos = world_pos.xyz;
    v_tangent = normalize((v.model * vec4(v.tangent, 0.0)).xyz);
    v_bitangent_sign = v.bitangent_sign;
    v_view_depth = -(hz_scene.view * world_pos).z;
#endif

#ifdef HZ_RENDERER_GBUFFER
    HzVelocity vel = hz_instance_velocity(v, world_pos, hz_world_pos_prev(bind_pos, v));
    v_clip_cur = vel.clip_cur;
    v_clip_prev = vel.clip_prev;
#endif
}
@end

@fs
// the lit path reads hz_scene (camera/lights): every lit variant (incl. the bare one the
// cook always compiles) gets it; unlit doesn't read it, so glslang strips the unused block.
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#define HZ_RENDERER_LIGHTING_BASIC
#define HZ_RENDERER_OUTPUT
#include "renderer_shaders.glsl"
#include "hz_noise.glsl"
in vec2 v_uv;
in vec4 v_color;
flat in uint v_material_offset;
#ifdef HZ_RENDERER_VIEW_MODES
flat in uint v_lod_level;
#endif
#ifdef HZ_RENDERER_DECALS
flat in uint v_decal_mask;
#endif
#ifdef HZ_RENDERER_LOD_FADE
flat in uint v_lod_fade;
#endif
in vec3 v_normal;
#ifndef HZ_RENDERER_UNLIT
in vec3 v_world_pos;
in vec3 v_tangent;
in float v_bitangent_sign;
in float v_view_depth;
#endif
#ifdef HZ_RENDERER_GBUFFER
in vec4 v_clip_cur;
in vec4 v_clip_prev;
#endif

@material
struct MaterialFS {
    vec4 color;
    float metallic;
    float smoothness;
    vec4 emission_color;      // normalized hue (cooker fills from glTF emissiveFactor)
    float emission_intensity; // magnitude; color.rgb * intensity == emissiveFactor
    @texture2D @white
    uint albedo;
    @texture2D @normal
    uint normal_map;
    @texture2D @orm
    uint orm_map;
    float occlusion_strength;  // glTF occlusion strength over orm.r; 0 (no occlusion map) ignores the red channel
    float alpha_cutoff_offset; // glTF alphaCutoff - 0.5, so 0 keeps the 0.5 every material had before it
    @texture2D @white
    uint emission_map;         // sampled only under HZ_RENDERER_EMISSION_MAP
};

void main() {
#ifdef HZ_RENDERER_LOD_FADE
    hz_lod_fade_discard(v_lod_fade);
#endif
#ifdef HZ_RENDERER_VIEW_MODES
    hz_view_lod = v_lod_level;
#endif
    MaterialFS mat = MaterialFS_unpack(v_material_offset);
    vec4 albedo = texture_sample(albedo, mat.albedo, v_uv);
    // glTF COLOR_0 multiplies base color (and alpha), so it applies before the
    // cutout test. meshes without the attribute unpack to vec4(1.0), so this is
    // a no-op for them -- see VTXLAYOUT_HAS_COLOR in common.glsl.
    albedo *= v_color;
#if defined(HZ_RENDERER_ALPHA_COVERAGE_HW) || defined(HZ_RENDERER_ALPHA_COVERAGE_MASK)
    float coverage_a = hz_alpha_coverage(albedo.a, 0.5 + mat.alpha_cutoff_offset);
#elif defined(HZ_RENDERER_ALPHA_CUTOUT)
    if (albedo.a < 0.5 + mat.alpha_cutoff_offset) {
        discard;
    }
#endif

    HzVelocity vel = HZ_VELOCITY(v_clip_cur, v_clip_prev);
#ifdef HZ_RENDERER_TRANSPARENT
    float out_a = mat.color.a * albedo.a;
#elif defined(HZ_RENDERER_ALPHA_COVERAGE_HW) || defined(HZ_RENDERER_ALPHA_COVERAGE_MASK)
    float out_a = coverage_a;
#else
    float out_a = 1.0;
#endif

#ifdef HZ_RENDERER_UNLIT
    vec3 light_dir = normalize(vec3(-0.5, -0.7, -0.5));
    float diffuse = max(0.0, dot(v_normal, -light_dir));
    HzSurface s = hz_surface_default();
    s.normal = v_normal;
    hz_output_lit(vec4(diffuse * albedo.rgb * mat.color.rgb, out_a), s, vel);
#else
    // ---- build: material + textures -> HzSurface ----
    HzSurface s = hz_surface_default();
    vec3 tangent_normal = unpack_normal_bc5(texture_sample(normal_map, mat.normal_map, v_uv).rg);
    vec3 card_n = gl_FrontFacing ? v_normal : -v_normal;
    s.geo_normal = normalize(mix(card_n, vec3(0.0, 1.0, 0.0), 0.55));
    s.normal = s.geo_normal;
#ifdef HZ_RENDERER_DOUBLE_SIDED
    if (!gl_FrontFacing) {
        s.normal = -s.normal;
        s.geo_normal = -s.geo_normal;
    }
#endif

    vec4 orm = texture_sample(orm_map, mat.orm_map, v_uv);
    s.albedo = mix(vec3(dot(albedo.rgb, vec3(0.2126, 0.7152, 0.0722))), albedo.rgb, 0.6) * mat.color.rgb * vec3(0.74, 0.76, 0.5);
    s.alpha = out_a;
    s.metallic = 0.0;
    s.smoothness = 0.0;
    s.ambient_occlusion = 1.0 + mat.occlusion_strength * (orm.r - 1.0);
    s.emission = mat.emission_color.rgb * mat.emission_intensity;
#ifdef HZ_RENDERER_EMISSION_MAP
    s.emission *= texture_sample(emission_map, mat.emission_map, v_uv).rgb;
#endif

    // ---- modify ----
#ifdef HZ_RENDERER_DECALS
    hz_apply_decals(s, v_world_pos, gl_FragCoord.xy, v_decal_mask);
#endif
#ifdef HZ_RENDERER_GTAO
    s.ambient_occlusion = min(s.ambient_occlusion, hz_ao(gl_FragCoord.xy));
#endif

    // each clump its own hue, light glowing through the backlit leaves
    vec3 cell = floor(v_world_pos / 1.7);
    float hue = hz_hash13(cell);
    s.albedo *= vec3(1.0 + (hue - 0.5) * 0.18, 1.0 + (hue - 0.5) * 0.06, 1.0 - (hue - 0.5) * 0.2) * (0.85 + 0.3 * hz_hash13(cell + 7.1));
    vec3 to_cam = normalize(hz_scene.camera_pos - v_world_pos);
    DirectionalLight sun = hz_scene.lights.directional[0];
    float through = pow(clamp(dot(to_cam, sun.direction), 0.0, 1.0), 4.0) * 0.55;
#ifdef HZ_RENDERER_SHADOWS
    through *= hz_shadow(v_world_pos);
#endif
    s.emission += s.albedo * sun.color * sun.intensity * (1.0 / 3.14159265) * through * float(min(hz_scene.lights.directional_count, 1u));

    // ---- shade + write ----
    hz_output(s, v_world_pos, v_view_depth, vel);
#endif // HZ_RENDERER_UNLIT
}
@end
