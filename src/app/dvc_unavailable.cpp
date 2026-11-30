#include "dvc.h"

namespace vibrance {

void open(SDL_GPUDevice*, const std::filesystem::path&) {
    available = false;
    reason = "RTX Dynamic Vibrance is unavailable in this build.";
}

void apply(SDL_GPUCommandBuffer*, SDL_GPUTexture*, unsigned, unsigned) {}
void close() {}

}
