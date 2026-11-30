// one surviving blade, 12 u32: mv_grass_stage.glsl writes it once per blade, mv_grass.glsl reads it per vertex
// readers define MV_GRASS_PAYLOAD(i) (the buffer's u32 i), the writer MV_GRASS_PAYLOAD_STORE(record, word, value)
#ifndef MV_GRASS_PAYLOAD_GLSL
#define MV_GRASS_PAYLOAD_GLSL

struct MvGrassBlade {
    vec3 root;    // world position of the base
    float h;      // blade length
    vec2 facing;  // unit xz the blade faces
    float half_w; // half width at the base
    vec3 ground;  // the terrain's albedo at the root
    float far_own; // 1 near, 0 where whole blades become the ground
    vec3 tip_color;
    vec3 root_color;
    vec2 ground_n; // xz of the terrain's normal at the root (y is positive)
};

#ifdef MV_GRASS_PAYLOAD_STORE
void mv_grass_blade_store(uint i, MvGrassBlade b) {
    MV_GRASS_PAYLOAD_STORE(i, 0u, floatBitsToUint(b.root.x));
    MV_GRASS_PAYLOAD_STORE(i, 1u, floatBitsToUint(b.root.y));
    MV_GRASS_PAYLOAD_STORE(i, 2u, floatBitsToUint(b.root.z));
    MV_GRASS_PAYLOAD_STORE(i, 3u, floatBitsToUint(b.h));
    MV_GRASS_PAYLOAD_STORE(i, 4u, packHalf2x16(b.facing));
    MV_GRASS_PAYLOAD_STORE(i, 5u, packHalf2x16(vec2(b.half_w, b.ground_n.x)));
    MV_GRASS_PAYLOAD_STORE(i, 6u, packHalf2x16(b.ground.rg));
    MV_GRASS_PAYLOAD_STORE(i, 7u, packHalf2x16(vec2(b.ground.b, b.far_own)));
    MV_GRASS_PAYLOAD_STORE(i, 8u, packHalf2x16(b.tip_color.rg));
    MV_GRASS_PAYLOAD_STORE(i, 9u, packHalf2x16(vec2(b.tip_color.b, b.ground_n.y)));
    MV_GRASS_PAYLOAD_STORE(i, 10u, packHalf2x16(b.root_color.rg));
    MV_GRASS_PAYLOAD_STORE(i, 11u, packHalf2x16(vec2(b.root_color.b, 0.0)));
}
#else

MvGrassBlade mv_grass_blade_load(uint i) {
    uint o = i * 12u;
    MvGrassBlade b;
    b.root = vec3(uintBitsToFloat(MV_GRASS_PAYLOAD(o + 0u)), uintBitsToFloat(MV_GRASS_PAYLOAD(o + 1u)),
                  uintBitsToFloat(MV_GRASS_PAYLOAD(o + 2u)));
    b.h = uintBitsToFloat(MV_GRASS_PAYLOAD(o + 3u));
    b.facing = unpackHalf2x16(MV_GRASS_PAYLOAD(o + 4u));
    vec2 w5 = unpackHalf2x16(MV_GRASS_PAYLOAD(o + 5u)), w9 = unpackHalf2x16(MV_GRASS_PAYLOAD(o + 9u));
    b.half_w = w5.x;
    b.ground_n = vec2(w5.y, w9.y);
    vec2 w7 = unpackHalf2x16(MV_GRASS_PAYLOAD(o + 7u));
    b.ground = vec3(unpackHalf2x16(MV_GRASS_PAYLOAD(o + 6u)), w7.x);
    b.far_own = w7.y;
    b.tip_color = vec3(unpackHalf2x16(MV_GRASS_PAYLOAD(o + 8u)), w9.x);
    b.root_color = vec3(unpackHalf2x16(MV_GRASS_PAYLOAD(o + 10u)), unpackHalf2x16(MV_GRASS_PAYLOAD(o + 11u)).x);
    return b;
}
#endif
#endif
