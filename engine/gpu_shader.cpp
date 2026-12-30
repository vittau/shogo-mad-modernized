#include "engine/gpu_shader.h"

#include <cstring>

#ifndef __APPLE__
// Written by glslangValidator from engine/shaders (see CMakeLists.txt).
#include "shaders/copy.frag.h"
#include "shaders/full.vert.h"
#include "shaders/screen.frag.h"
#include "shaders/screen.vert.h"
#include "shaders/world.frag.h"
#include "shaders/world.vert.h"
#endif

namespace shogo {

SDL_GPUShader *makeGpuShader(SDL_GPUDevice *device, const char *msl, const char *entry, SDL_GPUShaderStage stage,
                             Uint32 uniformBuffers, Uint32 samplers)
{
    SDL_GPUShaderCreateInfo si{};
    si.format = kGpuShaderFormat;
    si.stage = stage;
    si.num_uniform_buffers = uniformBuffers;
    si.num_samplers = samplers;
#ifdef __APPLE__
    si.code = reinterpret_cast<const Uint8 *>(msl);
    si.code_size = strlen(msl);
    si.entrypoint = entry;
#else
    (void)msl;
    static const struct {
        const char *entry;
        const uint32_t *code;
        size_t size;
    } modules[] = {
        {"vs_world", spv_world_vert, sizeof spv_world_vert}, {"fs_world", spv_world_frag, sizeof spv_world_frag},
        {"vs_full", spv_full_vert, sizeof spv_full_vert},    {"fs_copy", spv_copy_frag, sizeof spv_copy_frag},
        {"vs_2d", spv_screen_vert, sizeof spv_screen_vert},  {"fs_2d", spv_screen_frag, sizeof spv_screen_frag},
    };
    for (const auto &m : modules)
        if (!strcmp(m.entry, entry)) {
            si.code = reinterpret_cast<const Uint8 *>(m.code);
            si.code_size = m.size;
        }
    if (!si.code) {
        SDL_SetError("no SPIR-V shader %s", entry);
        return nullptr;
    }
    si.entrypoint = "main";
#endif
    return SDL_CreateGPUShader(device, &si);
}

}  // namespace shogo
