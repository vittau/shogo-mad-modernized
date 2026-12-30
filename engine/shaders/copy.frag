#version 450
// fs_copy of render_gpu.cpp's Metal shaders, for Vulkan.
layout(set = 2, binding = 0) uniform sampler2D src;
layout(location = 0) out vec4 color;
void main() { color = texelFetch(src, ivec2(gl_FragCoord.xy), 0); }
