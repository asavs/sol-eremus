// FlyFF SFX part: CSfxModel::Render2's fixed-function stage (sfxbase.cpp L2069-L2073):
// colour = texture, alpha = texture alpha x TFACTOR alpha; no lighting
#include "renderer.glsl"

@vs
#define HZ_RENDERER_VERTEX_SHADER
#include "renderer_shaders.glsl"
out vec2 v_uv;
flat out uint v_material_offset;

void main() {
    VertexInstanceData v = unpack_instance_data();
    gl_Position = hz_instance_clip(v, v.model * vec4(v.pos, 1.0));
    v_uv = v.uv;
    v_material_offset = v.material_offset;
}
@end

@fs
#undef HZ_RENDERER_VERTEX_SHADER
#define HZ_RENDERER_FRAGMENT_SHADER
#define HZ_RENDERER_DRAW_MATERIAL
#define HZ_RENDERER_OUTPUT
#include "renderer_shaders.glsl"
in vec2 v_uv;
flat in uint v_material_offset;

@material
struct FlyffSfxMaterial {
    @color
    vec4 color;
    @texture2D @white
    uint albedo;
};

void main() {
    FlyffSfxMaterial m = FlyffSfxMaterial_unpack(HZ_DRAW_MATERIAL_OFFSET(v_material_offset));
    vec4 t = texture_sample(albedo, m.albedo, v_uv);
    hz_output_unlit(vec4(t.rgb, t.a * m.color.a), HZ_VELOCITY_NONE);
}
@end
