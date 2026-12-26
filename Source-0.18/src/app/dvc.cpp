#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include "dvc.h"
#include "nvsdk_ngx.h"
#include "nvsdk_ngx_defs_deepdvc.h"
#include <cstdio>
extern "C" int DaytonaEvaluateDVC(SDL_GPUCommandBuffer*,SDL_GPUTexture*,unsigned,unsigned,int(*)(void*,void*,unsigned,unsigned));
namespace vibrance {
static SDL_GPUDevice* gpu=nullptr;
static ID3D12Device* native=nullptr;
static NVSDK_NGX_Parameter* params=nullptr;
static NVSDK_NGX_Handle* feature=nullptr;
static SDL_GPUTexture* scratch=nullptr;
static unsigned width=0,height=0;
static bool initialized=false;
static void fail(const char* why,unsigned code=0){
 available=false;reason=why;std::printf("daytona: DeepDVC %s (%08x)\n",why,code);
}
void open(SDL_GPUDevice* device,const std::filesystem::path& profile){
 gpu=device;
 native=static_cast<ID3D12Device*>(SDL_GetPointerProperty(SDL_GetGPUDeviceProperties(device),"SDL.gpu.device.d3d12.device",nullptr));
 if(!native)return;
 const char* base=SDL_GetBasePath();
 if(!base){fail("Dossier du jeu inaccessible");return;}
 const auto dir=std::filesystem::u8path(base)/"ngx";
 std::error_code lookup_error;
 if(!std::filesystem::is_regular_file(dir/"nvngx_deepdvc.dll",lookup_error)){fail("Module NVIDIA absent");return;}
 const auto cache=profile/"ngx";
 std::error_code ec;std::filesystem::create_directories(cache,ec);
 if(ec){fail("Cache du profil inaccessible");return;}
 const wchar_t* paths[]={dir.c_str()};NVSDK_NGX_FeatureCommonInfo info{};info.PathListInfo={paths,1};
 auto r=NVSDK_NGX_D3D12_Init_with_ProjectID(DAYTONA_NGX_PROJECT_ID,NVSDK_NGX_ENGINE_TYPE_CUSTOM,"0.13",cache.c_str(),native,&info);
 if(NVSDK_NGX_FAILED(r)){fail("Initialisation NVIDIA indisponible",unsigned(r));return;}
 initialized=true; r=NVSDK_NGX_D3D12_GetCapabilityParameters(&params);
 int status=0;
 if(NVSDK_NGX_FAILED(r)||!params||NVSDK_NGX_FAILED(params->Get(NVSDK_NGX_Parameter_DeepDVC_Available,&status))||!status){fail("RTX Dynamic Vibrance indisponible",unsigned(r));return;}
 available=true;reason="";std::printf("daytona: DeepDVC available; requested=%d intensity=%d\n",int(enabled),intensity);
}
static int evaluate(void* command,void* resource,unsigned w,unsigned h){
 auto* list=static_cast<ID3D12GraphicsCommandList*>(command);
 if(!feature){
  params->Set(NVSDK_NGX_Parameter_CreationNodeMask,1u);params->Set(NVSDK_NGX_Parameter_VisibilityNodeMask,1u);
  auto r=NVSDK_NGX_D3D12_CreateFeature(list,NVSDK_NGX_Feature_DeepDVC,params,&feature);
  if(NVSDK_NGX_FAILED(r)||!feature){fail("Création du filtre impossible",unsigned(r));return 0;}
 }
 params->Set(NVSDK_NGX_Parameter_Color,static_cast<ID3D12Resource*>(resource));
 params->Set(NVSDK_NGX_Parameter_DLSS_Input_Color_Subrect_Base_X,0u);
 params->Set(NVSDK_NGX_Parameter_DLSS_Input_Color_Subrect_Base_Y,0u);
 params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width,w);
 params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height,h);
 params->Set(NVSDK_NGX_Parameter_DeepDVC_Strength,float(intensity)/100.f);
 params->Set(NVSDK_NGX_Parameter_DeepDVC_SaturationBoost,0.5f);
 auto r=NVSDK_NGX_D3D12_EvaluateFeature_C(list,feature,params,nullptr);
 if(NVSDK_NGX_FAILED(r)){fail("Calcul du filtre impossible",unsigned(r));return 0;}
 applied_intensity=intensity;
 static int last=-1;if(intensity!=last){last=intensity;std::printf("daytona: DeepDVC evaluated %ux%u intensity=%d\n",w,h,intensity);}
 return 1;
}
static void blit(SDL_GPUCommandBuffer* cmd,SDL_GPUTexture* source,SDL_GPUTexture* dest,unsigned w,unsigned h){
 SDL_GPUBlitInfo b{};b.source.texture=source;b.destination.texture=dest;
 b.source.w=b.destination.w=w;b.source.h=b.destination.h=h;b.filter=SDL_GPU_FILTER_NEAREST;b.load_op=SDL_GPU_LOADOP_DONT_CARE;
 SDL_BlitGPUTexture(cmd,&b);
}
void apply(SDL_GPUCommandBuffer* cmd,SDL_GPUTexture* image,unsigned w,unsigned h){
 applied_intensity=0;
 if(!available||!enabled||intensity<=0)return;
 if(!scratch||width!=w||height!=h){
  if(scratch)SDL_ReleaseGPUTexture(gpu,scratch);
  SDL_GPUTextureCreateInfo ci{};ci.type=SDL_GPU_TEXTURETYPE_2D;ci.format=SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  ci.usage=SDL_GPU_TEXTUREUSAGE_COLOR_TARGET|SDL_GPU_TEXTUREUSAGE_SAMPLER|SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
  ci.width=w;ci.height=h;ci.layer_count_or_depth=ci.num_levels=1;
  scratch=SDL_CreateGPUTexture(gpu,&ci);width=w;height=h;
  if(!scratch){fail("Texture de traitement indisponible");return;}
 }
 blit(cmd,image,scratch,w,h);
 if(DaytonaEvaluateDVC(cmd,scratch,w,h,evaluate))blit(cmd,scratch,image,w,h);
}
void close(){
 if(feature)NVSDK_NGX_D3D12_ReleaseFeature(feature);
 if(params)NVSDK_NGX_D3D12_DestroyParameters(params);
 if(initialized)NVSDK_NGX_D3D12_Shutdown1(native);
 if(scratch)SDL_ReleaseGPUTexture(gpu,scratch);
 feature=nullptr;params=nullptr;scratch=nullptr;initialized=available=false;
}
}
