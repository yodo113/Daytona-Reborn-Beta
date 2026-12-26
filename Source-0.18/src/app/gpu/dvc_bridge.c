#include "SDL_gpu_d3d12.c"
#ifdef SDL_GPU_D3D12
typedef int (*EvaluateDVC)(void*,void*,unsigned,unsigned);
int DaytonaEvaluateDVC(SDL_GPUCommandBuffer *cmd,SDL_GPUTexture *image,unsigned w,unsigned h,EvaluateDVC eval)
{
    D3D12CommandBuffer *cb=(D3D12CommandBuffer*)cmd;
    D3D12Texture *tex=((D3D12TextureContainer*)image)->activeTexture;
    D3D12_INTERNAL_TrackTexture(cb,tex);
    D3D12_INTERNAL_TextureSubresourceTransitionFromDefaultUsage(cb,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,&tex->subresources[0]);
    int ok=eval(cb->graphicsCommandList,tex->resource,w,h);
    D3D12_INTERNAL_TextureSubresourceTransitionToDefaultUsage(cb,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,&tex->subresources[0]);
    ID3D12DescriptorHeap *heaps[2]={cb->gpuDescriptorHeaps[0]->handle,cb->gpuDescriptorHeaps[1]->handle};
    ID3D12GraphicsCommandList_SetDescriptorHeaps(cb->graphicsCommandList,2,heaps);
    return ok;
}
#endif
