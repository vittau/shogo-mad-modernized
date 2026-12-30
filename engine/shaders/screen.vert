#version 450
// vs_2d of gpu_screen.cpp's Metal shaders, for Vulkan. Keep them alike.
layout(set = 1, binding = 0, std140) uniform RectU { vec4 rect; vec4 size; } u;
void main()
{
    vec2 k = vec2((0x16u >> gl_VertexIndex) & 1u, (0x34u >> gl_VertexIndex) & 1u);
    vec2 p = mix(u.rect.xy, u.rect.zw, k);
    gl_Position = vec4(p.x / u.size.x * 2.0 - 1.0, 1.0 - p.y / u.size.y * 2.0, 0.0, 1.0);
}
