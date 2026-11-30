// Hearthvale's character lighting on the engine's sun, sky, shadow and AO; after renderer_shaders.glsl in a lit FS
#ifndef MV_CHAR_LIGHT_GLSL
#define MV_CHAR_LIGHT_GLSL

// a wrapped smooth terminator, a little light through cloth, a sky rim and a soft sheen; fogged, in the pass's scene units
// skin (0-1) reddens the terminator: the light scattered under the skin where the sun grazes it
vec3 mv_char_shade_skin(vec3 albedo, vec3 n, vec3 world_pos, float occlusion, float skin) {
    vec3 v = normalize(hz_scene.camera_pos - world_pos);
    DirectionalLight sun = hz_scene.lights.directional[0];
    vec3 l = -sun.direction;
    vec3 radiance = sun.color * sun.intensity * float(min(hz_scene.lights.directional_count, 1u));
    float ndl = dot(n, l);
    float wrapped = clamp((ndl + 0.55) / 1.55, 0.0, 1.0);
    float diffuse = wrapped * wrapped * (3.0 - 2.0 * wrapped);
    float transmitted = pow(clamp(dot(v, -l), 0.0, 1.0), 4.0) * 0.1 * (0.45 + 0.55 * clamp(0.5 - ndl, 0.0, 1.0));
    float fresnel = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 4.0);
    vec3 rim = fresnel * 0.45 * mix(albedo, vec3(1.0), 0.35);
    float spec = pow(clamp(dot(n, normalize(l + v)), 0.0, 1.0), 14.0) * 0.05;
#ifdef HZ_RENDERER_SHADOWS
    float shadow = hz_shadow(world_pos);
#else
    float shadow = 1.0;
#endif
    vec3 sky = hz_scene.lights.ambient * hz_scene.lights.ambient_intensity;
    vec3 lit = sky * albedo;
#ifdef HZ_RENDERER_IBL
    lit += hz_ambient_diffuse(SurfaceInput(albedo, 0.0, 0.8), LightingInput(world_pos, n, hz_scene.camera_pos));
#endif
    lit = lit * occlusion + sky * 1.4 * rim;
    float graze = clamp(1.0 - abs(ndl - 0.05) * 2.2, 0.0, 1.0);
    vec3 scatter = skin * graze * graze * vec3(0.32, 0.07, 0.03);
    lit += radiance * (1.0 / 3.14159265) * (albedo * (diffuse + transmitted + scatter) + 0.25 * rim + spec) * shadow;
#ifdef HZ_RENDERER_FOG
    lit = hz_fog_apply(lit, -(hz_scene.view * vec4(world_pos, 1.0)).z);
#endif
    return lit;
}

vec3 mv_char_shade(vec3 albedo, vec3 n, vec3 world_pos, float occlusion) { return mv_char_shade_skin(albedo, n, world_pos, occlusion, 0.0); }

#endif
