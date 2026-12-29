#include "dvc.h"
#include "app/i18n.h"

namespace vibrance {

void open(SDL_GPUDevice*, const std::filesystem::path&) {
    available = false;
    reason = TX_KEY("RTX Dynamic Vibrance n'est pas disponible dans cette version.");
}

void apply(SDL_GPUCommandBuffer*, SDL_GPUTexture*, unsigned, unsigned) {}
void close() {}

}
