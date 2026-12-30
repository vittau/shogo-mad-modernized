#version 450
// vs_full of render_gpu.cpp's Metal shaders, for Vulkan: one triangle over the whole target.
void main() { gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0); }
