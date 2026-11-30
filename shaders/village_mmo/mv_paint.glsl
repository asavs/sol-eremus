// Hearthvale painted surfaces: one bake shader, one family per call. Low frequency, large shapes, creases and dirt painted in, no relief.
#include "common.glsl"
#include "procgen/pg_pattern.glsl"
#include "procgen/pg_filter.glsl"

@vs
layout(location = 0) out vec2 v_uv;
void main() {
    v_uv = fullscreen_triangle_uv(uint(gl_VertexIndex));
    gl_Position = fullscreen_triangle_pos(v_uv, 0.0);
}
@end

@fs
layout(set = 0, binding = 0) uniform _Params {
    uint seed;
    uint family;
    float tint;  // 0..1: shifts the family's hue between its two painted variants
    float _pad;
} params;

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 frag_albedo;
layout(location = 1) out vec4 frag_orm;

float fb(vec2 uv, int p, int oct, uint salt) { return pg_fbm01(uv * float(p), ivec2(p), oct, 0.55, params.seed ^ salt); }

// stones laid in a loose grid: returns (crease, cell hash)
vec2 stones(vec2 uv, int n, uint salt) {
    vec2 w = vec2(float(n));
    vec4 c = pg_worley(uv * w, ivec2(n), 0.85, params.seed ^ salt);
    float edge = pg_voronoi_edge(uv * w, ivec2(n), 0.85, params.seed ^ salt);
    return vec2(1.0 - smoothstep(0.02, 0.16, edge), c.z);
}

void main() {
    vec2 uv = v_uv;
    vec3 c = vec3(0.5);
    float h = 0.5;
    float rough = 0.95;
    float low = fb(uv, 3, 3, 0x11u);
    float mid = fb(uv, 9, 4, 0x12u);
    float fine = fb(uv, 40, 3, 0x13u);
    uint f = params.family;
    if (f == 0u) { // packed red-brown earth: mottled patches, broken cracks, scattered pebbles with a painted shadow
        vec2 q = uv + 0.07 * vec2(fb(uv, 5, 3, 0x14u) - 0.5, fb(uv, 7, 3, 0x15u) - 0.5);
        vec3 a = pg_srgb(vec3(0.36, 0.25, 0.19)), b = pg_srgb(vec3(0.24, 0.16, 0.12)), d = pg_srgb(vec3(0.10, 0.07, 0.055));
        c = mix(b, a, smoothstep(0.2, 0.8, low * 0.45 + mid * 0.55)) * (0.78 + 0.44 * fine);
        float crk = smoothstep(0.42, 0.68, fb(uv, 4, 2, 0x25u));
        float crack = (1.0 - smoothstep(0.012, 0.055, pg_voronoi_edge(q * 7.0, ivec2(7), 1.0, params.seed ^ 0x22u))) * crk;
        float crack2 = (1.0 - smoothstep(0.01, 0.04, pg_voronoi_edge(q * 19.0, ivec2(19), 1.0, params.seed ^ 0x24u))) * crk * smoothstep(0.5, 0.8, fine);
        c = mix(c, d, clamp(crack * 0.7 + crack2 * 0.35, 0.0, 0.8));
        vec4 pb = pg_worley(uv * 34.0, ivec2(34), 1.0, params.seed ^ 0x23u);
        float pebble = smoothstep(0.17, 0.09, pb.x) * step(0.55, pb.z);
        float shade = smoothstep(0.26, 0.1, pg_worley((uv + vec2(0.004, -0.006)) * 34.0, ivec2(34), 1.0, params.seed ^ 0x23u).x) * step(0.55, pb.z);
        c = mix(c, c * 0.5, (shade - pebble) * 0.6);
        c = mix(c, pg_srgb(vec3(0.45, 0.36, 0.28)) * (0.8 + 0.4 * pb.w), pebble * 0.75);
    } else if (f == 1u) { // grass: green patches, darker clumps, a few flower specks
        vec3 a = pg_srgb(vec3(0.22, 0.30, 0.11)), b = pg_srgb(vec3(0.12, 0.18, 0.07)), d = pg_srgb(vec3(0.32, 0.40, 0.16));
        c = mix(b, a, smoothstep(0.25, 0.75, low * 0.7 + mid * 0.3));
        c = mix(c, d, smoothstep(0.5, 0.85, mid) * 0.5);
        vec4 sp = pg_worley(uv * 28.0, ivec2(28), 1.0, params.seed ^ 0x31u);
        float fl = smoothstep(0.05, 0.02, sp.x) * step(0.992, sp.z);
        c = mix(c, mix(pg_srgb(vec3(0.95, 0.85, 0.30)), pg_srgb(vec3(0.85, 0.40, 0.60)), step(0.5, sp.w)), fl);
    } else if (f == 2u) { // painted plaster: warm cream washes, brush mottle, damp stains running down, grime near the edges
        vec3 a = pg_srgb(vec3(0.90, 0.84, 0.68)), b = pg_srgb(vec3(0.76, 0.68, 0.52));
        c = mix(a, b, smoothstep(0.25, 0.85, low * 0.6 + mid * 0.4));
        c *= 0.86 + 0.28 * fine;
        float streak = pg_fbm01(uv * vec2(5.0, 16.0), ivec2(5, 16), 4, 0.55, params.seed ^ 0x41u);
        c = mix(c, c * vec3(0.62, 0.55, 0.46), smoothstep(0.55, 0.9, streak) * 0.65);
        float bloom = pg_fbm01(uv * 6.0, ivec2(6), 3, 0.5, params.seed ^ 0x42u);
        c = mix(c, pg_srgb(vec3(0.80, 0.52, 0.30)), smoothstep(0.68, 0.9, bloom) * 0.22);
        vec2 e = min(uv, 1.0 - uv);
        c *= 0.74 + 0.26 * smoothstep(0.0, 0.09, min(e.x, e.y));
    } else if (f == 3u) { // dark timber: long grain, knots, worn lighter edges
        float grain = pg_fbm01(uv * vec2(3.0, 40.0), ivec2(3, 40), 4, 0.6, params.seed ^ 0x51u);
        float knot = smoothstep(0.08, 0.02, pg_worley(uv * vec2(3.0, 9.0), ivec2(3, 9), 1.0, params.seed ^ 0x52u).x);
        c = mix(pg_srgb(vec3(0.21, 0.13, 0.06)), pg_srgb(vec3(0.38, 0.25, 0.12)), grain);
        c *= 0.8 + 0.4 * low;
        c = mix(c, c * 0.45, knot * 0.7);
        float ex = min(uv.x, 1.0 - uv.x);
        c = mix(c * 0.55, c * 1.18, smoothstep(0.0, 0.12, ex));
    } else if (f == 4u) { // blue shingles: courses of overlapping tiles, light lower edge, dark gap, moss and wear
        float rows = 12.0;
        float y = uv.y * rows;
        float row = floor(y);
        float ry = fract(y);
        float off = fract(sin(row * 12.9898 + float(params.seed)) * 43758.5453);
        float xcols = 9.0;
        float x = uv.x * xcols + off;
        float col = floor(x);
        float rx = fract(x);
        float hsh = fract(sin((col + row * 7.0) * 78.233 + float(params.seed)) * 12543.3);
        vec3 a = mix(pg_srgb(vec3(0.16, 0.19, 0.32)), pg_srgb(vec3(0.22, 0.26, 0.42)), params.tint);
        vec3 b = mix(pg_srgb(vec3(0.10, 0.12, 0.21)), pg_srgb(vec3(0.15, 0.17, 0.29)), params.tint);
        c = mix(b, a, hsh) * (0.8 + 0.4 * mid);
        c = mix(c, pg_srgb(vec3(0.17, 0.24, 0.12)), smoothstep(0.65, 0.9, low) * 0.35);
        c = mix(c, c * 1.4, smoothstep(0.5, 0.1, ry) * 0.55);
        c *= 0.5 + 0.5 * smoothstep(0.0, 0.14, ry);
        c *= 0.6 + 0.4 * smoothstep(0.0, 0.06, min(rx, 1.0 - rx));
    } else if (f == 5u) { // orange plank floor: boards with dark seams and wavy grain
        float boards = 7.0;
        float bx = uv.x * boards;
        float id = floor(bx);
        float rx = fract(bx);
        float hsh = fract(sin(id * 91.7 + float(params.seed)) * 4375.5);
        float grain = pg_fbm01(vec2(uv.x * 14.0 + hsh * 9.0, uv.y * 3.0), ivec2(14, 3), 3, 0.6, params.seed ^ 0x61u);
        c = mix(pg_srgb(vec3(0.56, 0.36, 0.17)), pg_srgb(vec3(0.70, 0.46, 0.22)), hsh) * (0.78 + 0.4 * grain);
        float butt = step(0.97, fract(uv.y * 3.0 + hsh * 3.0));
        c *= 0.35 + 0.65 * smoothstep(0.0, 0.06, min(rx, 1.0 - rx));
        c *= 1.0 - butt * 0.5;
    } else if (f == 6u) { // brick
        float rows = 10.0;
        float y = uv.y * rows;
        float row = floor(y);
        float x = uv.x * 5.0 + 0.5 * mod(row, 2.0);
        float rx = fract(x), ry = fract(y);
        float hsh = fract(sin((floor(x) + row * 5.0) * 17.3 + float(params.seed)) * 9.1);
        c = mix(pg_srgb(vec3(0.52, 0.21, 0.14)), pg_srgb(vec3(0.66, 0.32, 0.20)), hsh) * (0.8 + 0.3 * mid);
        float mortar = 1.0 - smoothstep(0.0, 0.1, min(min(rx, 1.0 - rx) * 0.5, min(ry, 1.0 - ry)));
        c = mix(c, pg_srgb(vec3(0.34, 0.26, 0.22)), mortar);
    } else if (f == 7u) { // bark: tall streaks, a few dark fissures
        float s = pg_fbm01(uv * vec2(7.0, 2.0), ivec2(7, 2), 5, 0.6, params.seed ^ 0x71u);
        float fis = pg_cracks(uv * vec2(5.0, 3.0), ivec2(5, 3), 0.8, 0.05, 0.4, params.seed ^ 0x72u);
        c = mix(pg_srgb(vec3(0.20, 0.15, 0.10)), pg_srgb(vec3(0.38, 0.30, 0.20)), s);
        c = mix(c, pg_srgb(vec3(0.08, 0.06, 0.04)), clamp(fis, 0.0, 1.0) * 0.7);
        c *= 0.8 + 0.4 * low;
    } else if (f == 8u) { // leaf mass: dark heavy green with lighter dabs
        vec4 sp = pg_worley(uv * 12.0, ivec2(12), 1.0, params.seed ^ 0x81u);
        vec3 a = pg_srgb(vec3(0.075, 0.125, 0.035)), b = pg_srgb(vec3(0.16, 0.23, 0.065));
        c = mix(a, b, smoothstep(0.15, 0.85, sp.z * 0.15 + mid * 0.6 + fine * 0.25));
        c *= 0.7 + 0.5 * smoothstep(0.4, 0.05, sp.x);
    } else if (f == 9u) { // gravel-packed earth on the busiest ground: grey-brown, dense small pebbles, dark dirt between
        vec4 pb = pg_worley(uv * 40.0, ivec2(40), 1.0, params.seed ^ 0x91u);
        c = mix(pg_srgb(vec3(0.27, 0.21, 0.16)), pg_srgb(vec3(0.38, 0.31, 0.24)), smoothstep(0.25, 0.75, low * 0.5 + mid * 0.5)) * (0.8 + 0.4 * fine);
        float pebble = smoothstep(0.30, 0.16, pb.x);
        c = mix(c, mix(pg_srgb(vec3(0.34, 0.30, 0.25)), pg_srgb(vec3(0.5, 0.42, 0.33)), pb.z) * (0.85 + 0.3 * mid), pebble * 0.7);
        c = mix(c, c * 0.5, smoothstep(0.30, 0.38, pb.x) * smoothstep(0.55, 0.3, pb.x) * 0.5);
    } else if (f == 10u) { // red cloth with a woven stripe
        float st = 0.5 + 0.5 * sin(uv.x * 6.2831 * 6.0);
        c = mix(pg_srgb(vec3(0.58, 0.12, 0.10)), pg_srgb(vec3(0.74, 0.20, 0.14)), st) * (0.85 + 0.3 * mid);
        c = mix(c, params.tint > 0.5 ? pg_srgb(vec3(0.85, 0.75, 0.55)) : c, step(0.9, st) * 0.6);
    } else if (f == 11u) { // forest floor: leaf litter
        c = mix(pg_srgb(vec3(0.25, 0.18, 0.08)), pg_srgb(vec3(0.38, 0.30, 0.12)), smoothstep(0.3, 0.8, low * 0.6 + mid * 0.4));
        c = mix(c, pg_srgb(vec3(0.20, 0.30, 0.08)), smoothstep(0.7, 0.95, fine) * 0.4);
    } else { // light wood for props: barrels, fences, tables
        float grain = pg_fbm01(uv * vec2(2.0, 24.0), ivec2(2, 24), 4, 0.6, params.seed ^ 0xA1u);
        c = mix(pg_srgb(vec3(0.46, 0.28, 0.14)), pg_srgb(vec3(0.66, 0.42, 0.20)), grain) * (0.85 + 0.3 * low);
    }
    frag_albedo = vec4(clamp(c, vec3(0.01), vec3(0.95)), 1.0);
    frag_orm = vec4(1.0, rough, 0.0, h);
}
@end
