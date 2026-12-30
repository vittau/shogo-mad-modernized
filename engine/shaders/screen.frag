#version 450
// fs_2d of gpu_screen.cpp's Metal shaders, for Vulkan. Keep them alike.
layout(set = 2, binding = 0) uniform sampler2D src;
layout(set = 2, binding = 1) uniform sampler2D msk;
layout(location = 0) out vec4 color;

layout(set = 3, binding = 0, std140) uniform Op {
    ivec4 a;     // kind, mode, source w, h
    uvec4 b;     // key, fill, mask w, h
    ivec4 i0;    // blit/masked: dx, dy, source left, top; scale: dest left, top, w, h
    ivec4 i1;    // scale: source left, top, w, h; warp/transform: point count
    vec4 f0;     // warp: a, b, c; transform: pivot x, y, cos, sin
    vec4 f1;     // warp: d, e, f; transform: scale x, y, half w, h
    vec4 add;    // add: rgb / 255
    vec4 poly[5];
    ivec4 rect;  // the screen pixels drawn
    vec4 sc;     // x, z: screen pixels per target pixel; y, w: down, source pixels per target pixel
} o;

const int kFill = 0, kBlit = 1, kScale = 2, kWarp = 3, kTransform = 4, kMasked = 5, kAdd = 6, kDown = 7;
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
