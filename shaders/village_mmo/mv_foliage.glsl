// Hearthvale's undergrowth: the standard material screen-door faded near the lens and off the lens-to-hero line (a Bayer
// dither); a cutout, so it lays its own depth with this discard, and the shadow pass keeps every leaf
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
    vec3 hero_pos;             // the hero's chest (mv_foliage_hero): a vec3, never a colour, so no srgb decode touches it
    float hero_on;             // 1 once the game has set it
};

// 4x4 ordered dither threshold in (0, 1): (m + 0.5) / 16 for m = [0 8 2 10 / 12 4 14 6 / 3 11 1 9 / 15 7 13 5]
float mv_bayer4(vec2 frag_coord) {
    uvec2 i = uvec2(ivec2(mod(frag_coord, 4.0)));
    uvec2 lo = i & 1u;
    uvec2 hi = i >> 1u;
    uint m = 4u * (2u * (lo.x ^ lo.y) + lo.y) + 2u * (hi.x ^ hi.y) + hi.y;
    return (float(m) + 0.5) / 16.0;
}

// how much of the plant stays here: none within 1.5 m of the lens (all from 4.5 m), and none inside the cone from the lens that holds the
// whole hero (1.3 m round the chest where the hero stands, narrowing to the lens), feathered over 0.9 m; leaves behind the hero stay
float mv_foliage_keep(vec3 p, vec3 cam, vec3 hero, float on) {
    float keep = smoothstep(1.5, 4.5, distance(p, cam));
    if (on > 0.5) {
        vec3 ab = hero - cam, ap = p - cam;
        float t = dot(ap, ab) / max(dot(ab, ab), 1e-4);
        if (t > 0.0 && t < 1.05) {
            float r = 1.3 * t;
            keep = min(keep, smoothstep(r, r + 0.9, distance(p, cam + ab * t)));
        }
    }
    return keep;
}

void main() {
#ifdef HZ_RENDERER_LOD_FADE
    hz_lod_fade_discard(v_lod_fade);
#endif
#ifdef HZ_RENDERER_VIEW_MODES
    hz_view_lod = v_lod_level;
#endif
    MaterialFS mat = MaterialFS_unpack(v_material_offset);
#if !defined(HZ_RENDERER_SHADOW_PASS) && !defined(HZ_RENDERER_UNLIT)
    if (mv_foliage_keep(v_world_pos, hz_scene.camera_pos, mat.hero_pos, mat.hero_on) < mv_bayer4(gl_FragCoord.xy))
        discard;
#endif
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
    s.geo_normal = v_normal;
    s.normal = apply_normal_map(v_normal, v_tangent, v_bitangent_sign, tangent_normal);
#ifdef HZ_RENDERER_DOUBLE_SIDED
    if (!gl_FrontFacing) {
        s.normal = -s.normal;
        s.geo_normal = -s.geo_normal;
    }
#endif

    vec4 orm = texture_sample(orm_map, mat.orm_map, v_uv);
    s.albedo = albedo.rgb * mat.color.rgb;
    s.alpha = out_a;
    s.metallic = mat.metallic * orm.b;
    s.smoothness = mat.smoothness * (1.0 - orm.g);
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

    // ---- shade + write ----
    hz_output(s, v_world_pos, v_view_depth, vel);
#endif // HZ_RENDERER_UNLIT
}
@end
