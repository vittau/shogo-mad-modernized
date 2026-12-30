// The GPU shaders in the form this platform's SDL GPU device takes: Metal
// source on macOS (kept in the renderers), SPIR-V elsewhere (Vulkan), compiled
// from engine/shaders at build time.
#ifndef SHOGO_ENGINE_GPU_SHADER_H
#define SHOGO_ENGINE_GPU_SHADER_H

#include <SDL3/SDL.h>

namespace shogo {

#ifdef __APPLE__
constexpr SDL_GPUShaderFormat kGpuShaderFormat = SDL_GPU_SHADERFORMAT_MSL;
#else
constexpr SDL_GPUShaderFormat kGpuShaderFormat = SDL_GPU_SHADERFORMAT_SPIRV;
#endif

// `entry` names the function in `msl`, and the SPIR-V module elsewhere.
// Null (and SDL's error set) when it can't be made.
SDL_GPUShader *makeGpuShader(SDL_GPUDevice *device, const char *msl, const char *entry, SDL_GPUShaderStage stage,
                             Uint32 uniformBuffers, Uint32 samplers);

}  // namespace shogo

#endif
