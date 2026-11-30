// Hearthvale's ground albedo, shared by the terrain and the grass blades' stage so a blade's root is the earth it stands in
// the includer defines MV_GROUND_TEX(name, idx, uv, per_m) -> vec4 (per_m: uv units per metre, for an explicit lod) and includes hz_noise.glsl
#ifndef MV_GROUND_GLSL
#define MV_GROUND_GLSL

struct MvGround {
    vec3 albedo;
    float grassy; // 1 on the meadow, 0 on earth and road
};

// cells of `cell` metres: x distance to the nearest centre, y the gap to the second (0 on a joint), z the cell's hash
vec3 mv_ground_cells(vec2 xz, float cell) {
    vec2 p = xz / cell, i = floor(p), f = p - i;
    float d1 = 8.0, d2 = 8.0, id = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            vec2 g = vec2(float(x), float(y));
            vec2 o = g + 0.15 + 0.7 * hz_hash22(i + g) - f;
            float d = dot(o, o);
            if (d < d1) {
                d2 = d1;
                d1 = d;
                id = hz_hash12(i + g + 3.1);
            } else if (d < d2) {
                d2 = d;
            }
        }
    return vec3(sqrt(d1), sqrt(d2) - sqrt(d1), id);
}

// grass_root, grass_tip: the blades' base and tip (mv_grass_stage.glsl), whose field tone the earth under dense grass takes
// foot: the metres one pixel spans here, for an includer that picks the mip itself (the terrain's derivatives pick it)
MvGround mv_ground(vec2 xz, float slope, vec3 rock, vec3 grass_root, vec3 grass_tip, uint t_mask, uint t_grass, uint t_road, uint t_stone, uint t_ground, float foot) {
    vec4 m = MV_GROUND_TEX(mask, t_mask, (xz + 380.0) / 760.0, 1.0 / 760.0);
    vec3 grass = MV_GROUND_TEX(grass_tex, t_grass, xz / 7.0, 1.0 / 7.0).rgb;
    vec3 grass2 = MV_GROUND_TEX(grass_tex, t_grass, xz / 23.0 + 0.37, 1.0 / 23.0).rgb;
    vec3 dirt = MV_GROUND_TEX(road_tex, t_road, xz / 6.0, 1.0 / 6.0).rgb;
    // the targets' warm umber earth: the paint's cracks and pebbles softened, a broad soft mottle over them
    float dl = mix(0.16, dot(dirt, vec3(0.30, 0.59, 0.11)), 0.7) * (0.62 + 0.85 * hz_fbm(xz * 0.17 + 5.3, 3));
    dirt = vec3(dl) * vec3(1.05, 0.74, 0.58);
    vec3 cobble = MV_GROUND_TEX(stone_tex, t_stone, xz / 4.0, 1.0 / 4.0).rgb;
    vec4 dens = MV_GROUND_TEX(ground_mask, t_ground, (xz + 380.0) / 760.0, 1.0 / 760.0);
    float plaza = 1.0 - dens.g;
    float er = max(m.r + (hz_fbm(xz * 0.31, 4) - 0.5) * 0.9, plaza);
    float earth = smoothstep(0.3, 0.8, er);
    // the packed earth's inset flat stones, in loose patches, and a few fallen leaves
    vec3 c = mv_ground_cells(xz, 0.55);
    float inset = smoothstep(0.54, 0.68, hz_fbm(xz * 0.13 + 9.0, 3)) * earth;
    float stone = step(c.z, 0.17) * smoothstep(0.05, 0.16, c.y) * inset * 0.85; // half buried: the earth shows through their worn tops
    vec3 slab = mix(vec3(0.2, 0.18, 0.16), vec3(0.29, 0.26, 0.23), hz_hash12(vec2(c.z * 91.0, 7.0))) * (0.85 + 0.3 * hz_value_noise(xz * 3.1));
    slab *= mix(0.6, 1.0, smoothstep(0.05, 0.3, c.y)); // each slab's worn edge darkens into its joint
    dirt = mix(dirt * mix(1.0, 0.55, inset * step(c.z, 0.17) * (1.0 - smoothstep(0.0, 0.12, c.y))), slab, stone);
    float leaf = smoothstep(0.935, 0.955, hz_value_noise(xz * 7.1 + 2.0)) * smoothstep(0.45, 0.7, hz_value_noise(xz * 0.4 + 5.0)) * earth * (1.0 - stone);
    dirt = mix(dirt, vec3(0.26, 0.17, 0.09) * (0.8 + 0.4 * hz_value_noise(xz * 17.0)), leaf * 0.5);
    vec3 road = mix(dirt, cobble, m.a * smoothstep(0.52, 0.66, hz_fbm(xz * 0.09 + 3.1, 3)));
    // a cart road off the plaza: darker trodden umber, small pebbles pressed into it
    float lane = m.r * (1.0 - plaza);
    vec3 pc = mv_ground_cells(xz, 0.16);
    float pebble = step(pc.z, 0.09) * (1.0 - smoothstep(0.08, 0.18, pc.x)) * lane;
    road *= mix(vec3(1.0), vec3(0.74, 0.62, 0.56) * (0.75 + 0.3 * hz_fbm(xz * 0.6 + 1.7, 2)), lane);
    road = mix(road, vec3(dot(road, vec3(0.3, 0.55, 0.15))), 0.3 * lane); // trodden earth is greyer than raw clay
    road = mix(road, vec3(0.16, 0.15, 0.13) * (0.75 + 0.5 * hz_hash12(vec2(pc.z * 53.0, 1.0))) * (1.15 - pc.x * 1.5), pebble * 0.85);
    vec3 litter = MV_GROUND_TEX(grass_tex, t_grass, xz / 5.0, 1.0 / 5.0).rgb * vec3(1.15, 0.95, 0.55);
    float broad = hz_fbm(xz * 0.03, 3);
    vec3 albedo = mix(grass, grass2, 0.45) * (0.7 + 0.5 * broad);
    albedo = mix(vec3(dot(albedo, vec3(0.3, 0.55, 0.15))), albedo, 0.5) * vec3(1.04, 1.04, 0.92); // the targets' sunlit meadow is a warm yellow-green
    albedo = mix(albedo, litter, m.g);
    float bare = smoothstep(0.7, 0.8, hz_fbm(xz * 0.11 + 7.7, 3)) * (1.0 - m.g);
    albedo = mix(albedo, dirt * vec3(0.85, 0.8, 0.75), bare * 0.45);
    albedo = mix(albedo, road, smoothstep(0.12, 0.8, er));
    albedo = mix(albedo, road * vec3(0.8, 0.7, 0.6), m.b * 0.5 * (1.0 - m.r));
    float grassy = 1.0 - smoothstep(0.12, 0.8, er);
    albedo *= mix(vec3(1.0), vec3(0.9, 0.9, 0.72), grassy); // the ground under the blades is their own deep shade, not a lawn
    albedo *= 1.0 - 0.25 * m.g * (1.0 - m.r);                 // the forest floor sits in shade under the canopy
    // under dense grass the earth is the blades' field tone, so the gaps read as more grass
    vec3 field = mix(grass_root, mix(grass_root, grass_tip, 0.5), 0.55) * (0.85 + 0.3 * broad) * (0.85 + 0.3 * hz_value_noise(xz * 1.7));
    albedo = mix(albedo, field, grassy * smoothstep(0.1, 0.5, dens.r));
    albedo = mix(albedo, rock, smoothstep(0.18, 0.34, slope));
    return MvGround(albedo, grassy * (1.0 - smoothstep(0.18, 0.34, slope)));
}

#endif
