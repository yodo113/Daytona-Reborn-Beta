#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
namespace vibrance {
inline bool enabled=false, available=false;
inline int intensity=25, applied_intensity=0;
inline bool active(){return enabled && available && intensity>0 && applied_intensity==intensity;}
inline const char* reason="Direct3D 12 et GPU NVIDIA RTX requis";
void open(SDL_GPUDevice* device,const std::filesystem::path& profile);
void apply(SDL_GPUCommandBuffer* command,SDL_GPUTexture* image,unsigned w,unsigned h);
void close();
}
