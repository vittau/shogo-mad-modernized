#version 450
// fs_2d of gpu_screen.cpp's Metal shaders, for Vulkan. Keep them alike.
layout(set = 2, binding = 0) uniform sampler2D src;
layout(set = 2, binding = 1) uniform sampler2D msk;
layout(location = 0) out vec4 color;

layout(set = 3, binding = 0, std140) uniform Op {
    ivec4 a;     // kind, mode (+ 8: smooth), source w, h
    uvec4 b;     // key, fill, mask w, h
    ivec4 i0;    // blit/masked: dx, dy, source left, top; scale: dest left, top, w, h
    ivec4 i1;    // blit: source left, top, right, bottom; scale: source left, top, w, h; warp/transform: point count
    vec4 f0;     // warp: a, b, c; transform: pivot x, y, cos, sin
    vec4 f1;     // warp: d, e, f; transform: scale x, y, half w, h
    vec4 add;    // add: rgb / 255
    vec4 poly[5];
    ivec4 rect;  // the screen pixels drawn
    vec4 sc;     // x, z: screen pixels per target pixel; y, w: down, source pixels per target pixel
} o;

const int kFill = 0, kBlit = 1, kScale = 2, kWarp = 3, kTransform = 4, kMasked = 5, kAdd = 6, kDown = 7, kRing = 8;
const int kCopy = 0, kTransparent = 1;

uint pack(vec4 c)
{
    uvec4 v = uvec4(round(clamp(c, 0.0, 1.0) * 255.0));
    return v.a << 24 | v.r << 16 | v.g << 8 | v.b;
}
vec4 unpack(uint p) { return vec4((p >> 16) & 255u, (p >> 8) & 255u, p & 255u, p >> 24) / 255.0; }
bool same565(uint a, uint b) { return ((a ^ b) & 0xF8FCF8u) == 0u; }

vec2 corner(int i) { vec4 q = o.poly[i / 2]; return (i & 1) != 0 ? q.zw : q.xy; }

// rasterConvex's rule: the pixel centre is inside the polygon's span on its row.
bool covered(float cy, int x)
{
    float xl = 1e30, xr = -1e30;
    int n = o.i1.x;
    for (int i = 0; i < n; ++i) {
        vec2 a = corner(i), b = corner((i + 1) % n);
        if ((cy < a.y) == (cy < b.y)) continue;
        precise float ex = a.x + (cy - a.y) * (b.x - a.x) / (b.y - a.y);
        xl = min(xl, ex);
        xr = max(xr, ex);
    }
    if (xl > xr) return false;
    return x >= int(ceil(xl - 0.5)) && x <= int(floor(xr - 0.5));
}

// ---- smooth enlarging (mode + 8), for a screen texture larger than the screen
float cubic(float t)  // Catmull-Rom
{
    t = abs(t);
    return t < 1.0 ? (1.5 * t - 2.5) * t * t + 1.0 : t < 2.0 ? ((-0.5 * t + 2.5) * t - 4.0) * t + 2.0 : 0.0;
}
// A source pixel: its colour, and 1 where it shows; all 0 where it's the key.
vec4 keyed(ivec2 p)
{
    uint s = pack(texelFetch(src, p, 0));
    int mode = o.a.y & 7;
    if (mode != kCopy && same565(s, o.b.x)) return vec4(0.0);
    return vec4(mode == 2 ? unpack(o.b.y).rgb : unpack(s).rgb, 1.0);
}
// The source around p (in its pixels), of which `up` target pixels show each,
// keeping to the pixels in `in4` (left, top, right, bottom). Its outline is drawn
// anew at the target's resolution. The colour comes multiplied by the alpha.
vec4 enlarged(vec2 p, vec2 up, ivec4 in4)
{
    vec4 sum = vec4(0.0);
    if (min(up.x, up.y) < 0.999) {  // smaller, really: the average of what each pixel covers
        vec2 r = 0.5 / up, lo = p - r, hi = p + r;
        ivec2 i0 = ivec2(floor(lo)), i1 = min(ivec2(ceil(hi)), i0 + 12);
        float total = 0.0;
        for (int y = i0.y; y < i1.y; ++y)
            for (int x = i0.x; x < i1.x; ++x) {
                vec2 part = min(hi, vec2(float(x) + 1.0, float(y) + 1.0)) - max(lo, vec2(float(x), float(y)));
                float w = max(part.x, 0.0) * max(part.y, 0.0);
                sum += w * keyed(clamp(ivec2(x, y), in4.xy, in4.zw - 1));
                total += w;
            }
        return sum / max(total, 1e-6);
    }
    vec2 c = p - 0.5, base = floor(c), f = c - base;
    vec3 low = vec3(1.0), high = vec3(0.0);
    for (int j = -1; j <= 2; ++j)
        for (int i = -1; i <= 2; ++i) {
            vec4 t = keyed(clamp(ivec2(base) + ivec2(i, j), in4.xy, in4.zw - 1));
            sum += cubic(float(i) - f.x) * cubic(float(j) - f.y) * t;
            if (t.a > 0.0 && i >= 0 && i <= 1 && j >= 0 && j <= 1) low = min(low, t.rgb), high = max(high, t.rgb);
        }
    float a = clamp((sum.a - 0.5) * max(up.x, up.y) + 0.5, 0.0, 1.0);
    vec3 rgb = sum.rgb / max(sum.a, 0.25);
    // No ringing: within the nearest pixels' colours.
    rgb = low.r <= high.r ? clamp(rgb, low, high) : clamp(rgb, 0.0, 1.0);
    return vec4(rgb * a, a);
}

// Part of a ring: f0 centre, inner and outer radius; f1 the normals of its two
// straight sides; poly[0] and [1] its colour inside and outside; poly[2].x half
// the gap left at the sides.
vec4 ringPart(vec2 p)
{
    vec2 d = p - o.f0.xy;
    float r = length(d), k = 1.0 / o.sc.x;
    float edge = min(min(r - o.f0.z, o.f0.w - r), min(dot(d, o.f1.xy), -dot(d, o.f1.zw)) - o.poly[2].x);
    vec4 c = mix(o.poly[0], o.poly[1], clamp((r - o.f0.z) / (o.f0.w - o.f0.z), 0.0, 1.0));
    float a = c.a * clamp(edge * k + 0.5, 0.0, 1.0);
    return vec4(c.rgb * a, a);
}

// covered, for a point rather than a pixel.
bool holds(vec2 p)
{
    float xl = 1e30, xr = -1e30;
    int n = o.i1.x;
    for (int i = 0; i < n; ++i) {
        vec2 a = corner(i), b = corner((i + 1) % n);
        if ((p.y < a.y) == (p.y < b.y)) continue;
        float ex = a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
        xl = min(xl, ex);
        xr = max(xr, ex);
    }
    return xl <= xr && p.x >= xl && p.x <= xr;
}

void main()
{
    int kind = o.a.x, w = o.a.z, h = o.a.w;
    if (kind == kDown) {
        color = texelFetch(src, ivec2(floor(gl_FragCoord.xy * o.sc.yw)), 0);
        return;
    }
    // The screen pixel this texture pixel shows.
    int x = int(floor(gl_FragCoord.x * o.sc.x)), y = int(floor(gl_FragCoord.y * o.sc.z));
    if (x < o.rect.x || x >= o.rect.z || y < o.rect.y || y >= o.rect.w) discard;
    if (kind == kFill) {
        color = unpack(o.b.y);
        return;
    }
    if (kind == kAdd) {
        color = o.add;
        return;
    }
    vec2 at = gl_FragCoord.xy * o.sc.xz;  // in screen pixels, with their fractions
    if (kind == kRing) {
        vec4 c = ringPart(at);
        if (c.a <= 0.0) discard;
        color = c;
        return;
    }
    if ((o.a.y & 8) != 0 && kind != kMasked) {
        vec2 p, up = 1.0 / o.sc.xz;
        ivec4 in4 = ivec4(0, 0, w, h);
        if (kind == kBlit) {
            p = at - vec2(o.i0.xy) + vec2(o.i0.zw);
            in4 = o.i1;
        } else if (kind == kScale) {
            p = vec2(o.i1.xy) + (at - vec2(o.i0.xy)) * vec2(o.i1.zw) / vec2(o.i0.zw);
            up *= vec2(o.i0.zw) / vec2(o.i1.zw);
            in4 = ivec4(o.i1.xy, o.i1.xy + o.i1.zw);
        } else {
            if (!holds(at)) discard;
            if (kind == kWarp) {
                p = vec2(dot(o.f0.xy, at) + o.f0.z, dot(o.f1.xy, at) + o.f1.z);
            } else {
                vec2 r = at - o.f0.xy;
                p = vec2(dot(r, o.f0.zw) / o.f1.x + o.f1.z, dot(r, vec2(-o.f0.w, o.f0.z)) / o.f1.y + o.f1.w);
                up *= abs(o.f1.xy);
            }
        }
        in4.xy = max(in4.xy, ivec2(0));
        in4.zw = min(in4.zw, ivec2(w, h));
        vec4 c = enlarged(p, up, in4);
        if (c.a <= 0.0) discard;
        color = c;
        return;
    }
    int sx = 0, sy = 0;
    if (kind == kBlit || kind == kMasked) {
        sx = x - o.i0.x + o.i0.z;
        sy = y - o.i0.y + o.i0.w;
    } else if (kind == kScale) {
        sy = o.i1.y + ((y - o.i0.y) * o.i1.w) / o.i0.w;
        sx = o.i1.x + ((x - o.i0.x) * o.i1.z) / o.i0.z;
        if (sy < 0 || sy >= h || sx < 0 || sx >= w) discard;
    } else {
        float fx = float(x) + 0.5, fy = float(y) + 0.5;
        if (!covered(fy, x)) discard;
        precise float ux, uy;
        if (kind == kWarp) {
            ux = o.f0.x * fx + o.f0.y * fy + o.f0.z;
            uy = o.f1.x * fx + o.f1.y * fy + o.f1.z;
        } else {
            float rx = fx - o.f0.x, ry = fy - o.f0.y, cs = o.f0.z, sn = o.f0.w;
            ux = (rx * cs + ry * sn) / o.f1.x + o.f1.z;
            uy = (-rx * sn + ry * cs) / o.f1.y + o.f1.w;
        }
        sx = clamp(int(ux), 0, w - 1);
        sy = clamp(int(uy), 0, h - 1);
    }
    uint s = pack(texelFetch(src, ivec2(sx, sy), 0));
    if (kind == kMasked) {
        if (same565(s, o.b.x)) discard;
        color = texelFetch(msk, ivec2(uint(x - o.i0.x) % o.b.z, uint(y - o.i0.y) % o.b.w), 0);
        return;
    }
    if (o.a.y == kCopy) {
        color = unpack(s);
        return;
    }
    if (same565(s, o.b.x)) discard;
    color = o.a.y == kTransparent ? unpack(s) : unpack(o.b.y);
}
