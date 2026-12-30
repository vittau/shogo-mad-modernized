#version 450
// vs_world of render_gpu.cpp's Metal shaders, for Vulkan. Keep them alike.
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inUv;      // texels
layout(location = 2) in vec3 inRgb;
layout(location = 3) in vec2 inLuv;     // lightmap samples
layout(location = 4) in vec4 inLmRect;  // lightmap's place in the atlas (texels); w = 0: none
layout(location = 5) in vec3 inMisc;    // texture w, h; lit
layout(location = 6) in vec4 inSphere;
layout(location = 7) in vec4 inPlane;
layout(location = 8) in vec2 inMode;    // alpha, flags

layout(location = 0) out vec3 world;
layout(location = 1) out vec2 uv;
layout(location = 2) out vec3 rgb;
layout(location = 3) out vec2 luv;
layout(location = 4) flat out vec4 lmRect;
layout(location = 5) flat out float lit;
layout(location = 6) flat out vec4 sphere;
layout(location = 7) flat out vec4 plane;
layout(location = 8) flat out vec2 mode;

// SDL's GPU API: vertex uniforms are in set 1.
layout(set = 1, binding = 0, std140) uniform VU {
    vec4 right, up, fwd, eye;  // right.w holds the horizontal clip offset
    vec4 proj;                 // x scale, y scale, nearZ
} u;

void main()
{
    vec3 d = inPos - u.eye.xyz;
    float x = dot(d, u.right.xyz), y = dot(d, u.up.xyz), z = dot(d, u.fwd.xyz);
    gl_Position = vec4(x * u.proj.x - z * u.right.w, y * u.proj.y, u.proj.z, z);
    world = inPos;
    uv = inUv / inMisc.xy;
    rgb = inRgb;
    luv = inLuv;
    lmRect = inLmRect;
    lit = inMisc.z;
    sphere = inSphere;
    plane = inPlane;
    mode = inMode;
}
