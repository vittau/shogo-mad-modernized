#version 450
// fs_world of render_gpu.cpp's Metal shaders, for Vulkan. Keep them alike.
layout(location = 0) in vec3 world;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec3 rgb;
layout(location = 3) in vec2 luv;
layout(location = 4) flat in vec4 lmRect;
layout(location = 5) flat in float lit;
layout(location = 6) flat in vec4 sphere;
layout(location = 7) flat in vec4 plane;
layout(location = 8) flat in vec2 mode;
layout(location = 0) out vec4 color;

const uint kHasAlpha = 1u, kColorKey = 2u, kRound = 4u, kMasked = 8u, kAlpha = 16u, kAdditive = 32u, kPanSky = 64u;

// SDL's GPU API: fragment samplers are in set 2, uniforms in set 3.
layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 2, binding = 1) uniform sampler2D lightmaps;
layout(set = 2, binding = 2) uniform sampler2D panTex;

struct Light {
    vec4 pos;    // xyz, radius
    vec4 color;  // rgb, skip backfacing
};
layout(set = 3, binding = 0, std140) uniform FU {
    vec4 lightScale;
    vec4 atlasInv;  // 1 / atlas w, h; light count; smooth textures
    vec4 pan;       // sky shadow: x offset, z offset, 1 / x scale, 1 / z scale (texels)
    vec4 panInv;    // 1 / its w, h; on; strength
    Light lights[64];
} u;

void main()
{
    // Before any discard: the mip level needs the neighbouring pixels alive.
    vec4 t = texture(tex, uv);
    const uint flags = uint(mode.y);
    const bool blended = (flags & (kAlpha | kAdditive)) != 0u;
    vec3 light = rgb;
    if (lmRect.z > 0.0) {
        // Bilinear between the samples, clamped to this lightmap's own texels.
        vec2 c = clamp(luv, vec2(0.0), lmRect.zw - 1.0);
        light = textureLod(lightmaps, (lmRect.xy + c + 0.5) * u.atlasInv.xy, 0.0).rgb;
    }
    if ((flags & kPanSky) != 0u && u.panInv.z > 0.0) {
        vec2 p = world.xz * u.pan.zw + u.pan.xy;
        light *= 1.0 - u.panInv.w + u.panInv.w * textureLod(panTex, p * u.panInv.xy, 0.0).r;
    }
    if (lit > 0.0) {
        light *= u.lightScale.rgb;
        // The first 8 lights that reach the polygon, each fading out with distance.
        int used = 0;
        const int count = int(u.atlasInv.z);
        for (int i = 0; i < count && used < 8; ++i) {
            const vec4 lp = u.lights[i].pos, lc = u.lights[i].color;
            vec3 d = lp.xyz - sphere.xyz;
            float reach = lp.w + sphere.w;
            if (dot(d, d) > reach * reach) continue;
            float side = dot(lp.xyz, plane.xyz) - plane.w;
            if (abs(side) > lp.w) continue;
            if (lc.w > 0.0 && side < 0.0) continue;
            ++used;
            vec3 e = world - lp.xyz;
            float d2 = dot(e, e);
            if (d2 >= lp.w * lp.w) continue;
            light += lc.rgb * (1.0 - sqrt(d2) / lp.w);
        }
    }
    float fade = 1.0;
    if ((flags & kRound) != 0u && (flags & kHasAlpha) == 0u) {
        vec2 c = uv * 2.0 - 1.0;
        fade = 1.0 - dot(c, c);
        if (fade <= 0.0) discard;
    }
    if ((flags & kHasAlpha) != 0u && (flags & (kColorKey | kMasked)) != 0u) {
        // The mask shapes sprites and effects; world surfaces ignore it.
        float ta = t.a * 255.0;
        if (ta < 0.5 || (!blended && ta < 127.5)) discard;
        if (blended) fade *= t.a;
    } else if ((flags & kColorKey) != 0u) {
        // Smooth textures carry the key as alpha (black: 0), filtered.
        if (u.atlasInv.w > 0.0 ? t.a < 0.5 : all(lessThan(t.rgb * 255.0, vec3(0.5)))) discard;
    }
    float alpha = mode.x;
    if ((flags & kAlpha) != 0u) alpha *= fade;  // alpha blends fade by coverage
    else light *= fade;                         // additive (and opaque) fade the color
    // Truncated to 8 bits like the software renderer (stores round otherwise).
    vec3 c = floor(min(t.rgb * light, vec3(1.0)) * 255.0 + 0.001) / 255.0;
    color = vec4(c, blended ? alpha : 0.0);
}
