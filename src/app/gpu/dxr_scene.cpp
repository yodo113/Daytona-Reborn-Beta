#include "aretes.h"
#include <vector>
#include "app/gpu/dxr_scene.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32) && !defined(M2_MOBILE)
#define M2_DXR 1
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include "app/gpu/dxr_shaders_gen.h"
using Microsoft::WRL::ComPtr;
#endif

#include "normales.h"
#include "air_blob.h"
#include "filtre_blob.h"
#include "couche_scene.h"
#include "base_scene.h"
#include "sakura_shadow.h"
static constexpr uint32_t avenue_coverage[]={
#include "allee_masques.inc"
};
static constexpr size_t cherry_bytes=sizeof(cherry_coverage)+sizeof(avenue_coverage);
#include "app/rua.h"
static constexpr bool geometric_light(){return true;}
namespace app {

#if M2_DXR
namespace {

constexpr int kSlots = 3; // frames the queue may hold at once (SDL_GPU keeps up to 3)
constexpr UINT kCherryInstance = 1; // shaders reserve instance 0 for the frame geometry

// The Microsoft Basic Render Driver can be a display adapter with the
// software flag clear. See "New info about enumerating adapters for Windows 8"
// https://learn.microsoft.com/windows/win32/direct3ddxgi/d3d10-graphics-programming-guide-dxgi
constexpr bool is_software_renderer(UINT flags, UINT vendor, UINT device) {
    return (flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 ||
           (vendor == 0x1414 && device == 0x008c);
}
static_assert(is_software_renderer(0, 0x1414, 0x008c));
static_assert(is_software_renderer(DXGI_ADAPTER_FLAG_SOFTWARE, 0, 0));
static_assert(!is_software_renderer(0, 0x1414, 0x1234));
static_assert(!is_software_renderer(0, 0x10de, 0x008c));
static_assert(!is_software_renderer(0, 0x10de, 0x2d04));

// WARP can report DXR tier 1.1, but compiling and running the shadow path
// on the CPU can stall the first frame for minutes. Check the adapter
// SDL actually selected, including on systems with more than one GPU.
bool software_adapter(ID3D12Device *device) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) ||
        FAILED(adapter->GetDesc1(&desc)))
        return false; // unknown adapter: retain the existing DXR capability check
    const bool software = is_software_renderer(desc.Flags, desc.VendorId, desc.DeviceId);
    std::printf("daytona: D3D12 adapter %04x:%04x, flags=%x, software=%d\n",
                desc.VendorId, desc.DeviceId, desc.Flags, int(software));
    return software;
}

ComPtr<ID3D12Resource> make_buffer(ID3D12Device *device, UINT64 size, D3D12_HEAP_TYPE heap_type,
                                   D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heap_type;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<UINT64>(size, 256);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                               IID_PPV_ARGS(&resource))))
        return nullptr;
    return resource;
}

// Grows `buffer` (a default-heap UAV buffer) to at least `size`, doubling.
bool ensure_uav(ID3D12Device *device, ComPtr<ID3D12Resource> &buffer, UINT64 &capacity, UINT64 size,
                D3D12_RESOURCE_STATES state) {
    if (buffer && capacity >= size) return true;
    const UINT64 grown = std::max<UINT64>(size, capacity * 2);
    buffer = make_buffer(device, grown, D3D12_HEAP_TYPE_DEFAULT, state, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    capacity = buffer ? grown : 0;
    return buffer != nullptr;
}

} // namespace

struct DxrScene::Impl {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12CommandQueue> queue; // SDL_GPU's direct queue (not owned)
    ComPtr<ID3D12Fence> fence;
    HANDLE event = nullptr;
    UINT64 fence_value = 0;
    ComPtr<ID3D12QueryHeap> queries;
    double tick_ms = 0;
    // the shadow pass (dxr_shadow.hlsl): root signature from its DXIL, and
    // per slot two descriptors (view z SRV, light UAV)
    ComPtr<ID3D12RootSignature> shadow_root;
    ComPtr<ID3D12PipelineState> shadow_pipe;
    // the light shafts (cs_shafts, same root signature): one float per 8x8
    // pixels, written then read on the same queue
    ComPtr<ID3D12PipelineState> shafts_pipe, plain_large_pipe, shadow_large_pipe, shafts_large_pipe;
    ComPtr<ID3D12Resource> haze;
    UINT64 haze_cap = 0;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    UINT descriptor_size = 0;
    // texture RAM for the cut-out test, copied when the board's generation changes
    static constexpr UINT64 kTexramBytes = 0x80000ull * 4 * 2;
    ComPtr<ID3D12Resource> texram;
    uint64_t texram_generation = ~0ull;
    ComPtr<ID3D12Resource> cherry_blas;
    uint64_t cherry_epoch = ~0ull;
    uint64_t cherry_builds = 0, cherry_instances = 0;

    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList4> list;
        ComPtr<ID3D12Resource> upload, blas, tlas, scratch, readback, tex_upload;
        ComPtr<ID3D12Resource> cherry_blas; // keep this frame's BLAS alive until its fence
        UINT64 upload_cap = 0, blas_cap = 0, tlas_cap = 0, scratch_cap = 0;
        UINT64 done = 0;     // fence value that marks this slot's last build finished
        bool timed = false;  // readback holds two timestamps not yet counted
    } slots[kSlots];
    int next = 0;

    // statistics
    uint64_t frames = 0, triangles = 0, cutouts = 0, timed_frames = 0, failures = 0, shaded = 0;
    double gpu_ms_sum = 0, gpu_ms_max = 0;
    std::vector<float> gpu_ms_all; // every timed frame: the report's p99 and long frames

    ~Impl() {
        if (fence && event) { // let the queue finish with our buffers
            for (auto &slot : slots)
                if (fence->GetCompletedValue() < slot.done) {
                    fence->SetEventOnCompletion(slot.done, event);
                    WaitForSingleObject(event, 2000);
                }
        }
        if (event) CloseHandle(event);
    }

    void collect(Slot &slot) {
        if (!slot.timed) return;
        slot.timed = false;
        void *mapped = nullptr;
        const D3D12_RANGE range{0, 16};
        if (FAILED(slot.readback->Map(0, &range, &mapped))) return;
        uint64_t stamps[2];
        std::memcpy(stamps, mapped, sizeof stamps);
        const D3D12_RANGE none{0, 0};
        slot.readback->Unmap(0, &none);
        if (stamps[1] < stamps[0]) return;
        const double ms = double(stamps[1] - stamps[0]) * tick_ms;
        gpu_ms_sum += ms;
        gpu_ms_max = std::max(gpu_ms_max, ms);
        gpu_ms_all.push_back(float(ms));
        ++timed_frames;
    }
};

DxrScene::DxrScene() = default;
DxrScene::~DxrScene() = default;

bool DxrScene::ok() const { return impl_ != nullptr; }

bool DxrScene::init(SDL_GPUDevice *dev) {
    impl_.reset();
    const SDL_PropertiesID props = SDL_GetGPUDeviceProperties(dev);
    auto *raw_device = static_cast<ID3D12Device *>(SDL_GetPointerProperty(props, "SDL.gpu.device.d3d12.device", nullptr));
    auto *raw_queue = static_cast<ID3D12CommandQueue *>(
        SDL_GetPointerProperty(props, "SDL.gpu.device.d3d12.command_queue", nullptr));
    if (!raw_device || !raw_queue) {
        error_ = "not a Direct3D 12 device with the native handles (patch 0002)";
        return false;
    }
    if (software_adapter(raw_device)) {
        error_ = "D3D12 software adapter, skipping ray tracing for this session";
        return false;
    }
    auto impl = std::make_unique<Impl>();
    if (FAILED(raw_device->QueryInterface(IID_PPV_ARGS(&impl->device)))) {
        error_ = "ID3D12Device5 unavailable";
        return false;
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options{};
    if (FAILED(impl->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof options)) ||
        options.RaytracingTier < D3D12_RAYTRACING_TIER_1_1) {
        error_ = "ray tracing tier 1.1 unsupported by this GPU or driver";
        return false;
    }
    impl->queue = raw_queue;
    UINT64 frequency = 0;
    if (FAILED(raw_queue->GetTimestampFrequency(&frequency)) || !frequency) {
        error_ = "no timestamp frequency";
        return false;
    }
    impl->tick_ms = 1000.0 / double(frequency);
    if (FAILED(impl->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&impl->fence))) ||
        !(impl->event = CreateEventW(nullptr, FALSE, FALSE, nullptr))) {
        error_ = "fence";
        return false;
    }
    D3D12_QUERY_HEAP_DESC qd{};
    qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qd.Count = 2 * kSlots;
    if (FAILED(impl->device->CreateQueryHeap(&qd, IID_PPV_ARGS(&impl->queries)))) {
        error_ = "timestamp query heap";
        return false;
    }
    for (auto &slot : impl->slots) {
        if (FAILED(impl->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator))) ||
            FAILED(impl->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                                   IID_PPV_ARGS(&slot.list)))) {
            error_ = "command list";
            return false;
        }
        slot.list->Close();
        slot.readback = make_buffer(impl->device.Get(), 16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST,
                                    D3D12_RESOURCE_FLAG_NONE);
        if (!slot.readback) {
            error_ = "readback buffer";
            return false;
        }
    }
    if (FAILED(impl->device->CreateRootSignature(0, k_cs_shadow_dxil, sizeof k_cs_shadow_dxil,
                                                 IID_PPV_ARGS(&impl->shadow_root)))) {
        error_ = "shadow root signature";
        return false;
    }
    D3D12_COMPUTE_PIPELINE_STATE_DESC cp{};
    cp.pRootSignature = impl->shadow_root.Get();
    cp.CS = {filtre_standard, sizeof filtre_standard};
    if (FAILED(impl->device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&impl->shadow_pipe)))) {
        error_ = "shadow compute pipeline";
        return false;
    }
    cp.CS = {air_cs_shafts, sizeof air_cs_shafts};
    if (FAILED(impl->device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&impl->shafts_pipe)))) {
        error_ = "light shafts compute pipeline";
        return false;
    }
    cp.CS = {k_cs_shadow_large_dxil, sizeof k_cs_shadow_large_dxil};
    if(geometric_light()){
        cp.CS={couche_scene,sizeof couche_scene};
    }
    if (SUCCEEDED(impl->device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&impl->shadow_large_pipe)))) {
        cp.CS={base_scene,sizeof base_scene};
        if(FAILED(impl->device->CreateComputePipelineState(&cp,IID_PPV_ARGS(&impl->plain_large_pipe)))){error_="regional shadow pipeline";return false;}
        cp.CS = {air_cs_shafts_large, sizeof air_cs_shafts_large};
        impl->device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&impl->shafts_large_pipe));
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = 2 * kSlots;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(impl->device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&impl->descriptors)))) {
        error_ = "descriptor heap";
        return false;
    }
    impl->descriptor_size = impl->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    impl_ = std::move(impl);
    error_.clear();
    return true;
}

bool DxrScene::build(const std::vector<float> &xyz, const Shade *shade) {
    if (!impl_) return false;
    Impl &d = *impl_;
    const int index = d.next;
    Impl::Slot &slot = d.slots[index];
    d.next = (d.next + 1) % kSlots;
    if (d.fence->GetCompletedValue() < slot.done) { // normally already finished
        d.fence->SetEventOnCompletion(slot.done, d.event);
        WaitForSingleObject(d.event, INFINITE);
    }
    d.collect(slot);
    slot.cherry_blas.Reset();

    const UINT triangles = UINT(xyz.size() / 9);
    const bool texram_ready = shade && shade->tex0 && shade->tex1;
    const UINT cut = texram_ready && shade->cutout_xyz && shade->cutout_records
        ? UINT(std::min(shade->cutout_xyz->size() / 9, shade->cutout_records->size() / 8)) : 0;
    const StaticInstance *cherries = shade && shade->cherries.xyz && !shade->cherries.xyz->empty()
        ? &shade->cherries : nullptr;
    const bool dynamic_geometry = triangles || cut;
    ++d.frames;
    d.triangles += triangles;
    d.cutouts += cut;
    if (!dynamic_geometry && !cherries) return !shade; // no casters, leave the light texture unwritten

    const bool build_cherries = cherries && (!d.cherry_blas || d.cherry_epoch != cherries->epoch);
    ComPtr<ID3D12Resource> cherry_blas;
    if (cherries && !build_cherries) cherry_blas = d.cherry_blas;

    // Upload layout: up to two 64-byte instances, the per-frame geometry and
    // material data, and the cherry vertices only when their BLAS is built.
    auto align = [](UINT64 v) { return (v + 255) & ~UINT64(255); };
    const UINT64 vertex_offset = 256;
    const UINT64 cut_offset = align(vertex_offset + UINT64(triangles) * 9 * sizeof(float));
    const UINT64 edge_offset = align(cut_offset + UINT64(cut)*9*sizeof(float));
    const UINT64 record_offset = edge_offset+sizeof(terrain_edge::Packet);
    const size_t source_words=texram_ready && shade->cutout_records ? shade->cutout_records->size() : 0;
    const bool vehicle_info=triangles && cut<0xfffffu && source_words==size_t(cut)*8+8*((triangles+63)/64);
    const size_t record_words=vehicle_info?source_words:size_t(cut)*8;
    const UINT64 record_end = record_offset + std::max(record_words, size_t(8)) * sizeof(uint32_t);
    const UINT64 cherry_offset = align(record_end);
    const UINT64 cherry_bytes_to_build = build_cherries ? cherries->xyz->size() * sizeof(float) : 0;
    const UINT64 upload_size = build_cherries ? cherry_offset + cherry_bytes_to_build
                                             : record_end;
    if (!slot.upload || slot.upload_cap < upload_size) {
        const UINT64 grown = std::max<UINT64>(upload_size, slot.upload_cap * 2);
        slot.upload = make_buffer(d.device.Get(), grown, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                  D3D12_RESOURCE_FLAG_NONE);
        slot.upload_cap = slot.upload ? grown : 0;
        if (!slot.upload) return ++d.failures, false;
    }

    // geometry 0 opaque; the cut-out one non-opaque, so the ray query hands
    // its triangles to the shader's texel test
    D3D12_RAYTRACING_GEOMETRY_DESC geometries[2]{};
    UINT geometry_count = 0;
    auto add_geometry = [&](UINT count, UINT64 offset, bool opaque) {
        if (!count) return;
        D3D12_RAYTRACING_GEOMETRY_DESC &g = geometries[geometry_count++];
        g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        g.Flags = opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
        g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        g.Triangles.VertexCount = count * 3;
        g.Triangles.VertexBuffer.StartAddress = slot.upload->GetGPUVirtualAddress() + offset;
        g.Triangles.VertexBuffer.StrideInBytes = 3 * sizeof(float);
    };
    add_geometry(triangles, vertex_offset, true);
    static const bool cut_opaque = [] { // diagnostic: M2_DXR_CUTOUT_OPAQUE=1 skips the texel test
        const char *v = std::getenv("M2_DXR_CUTOUT_OPAQUE");
        return v && v[0] == '1';
    }();
    add_geometry(cut, cut_offset, cut_opaque);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom{};
    bottom.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    bottom.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
    bottom.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    bottom.NumDescs = geometry_count;
    bottom.pGeometryDescs = geometries;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bottom_info{};
    if (dynamic_geometry)
        d.device->GetRaytracingAccelerationStructurePrebuildInfo(&bottom, &bottom_info);

    D3D12_RAYTRACING_GEOMETRY_DESC cherry_mesh{};
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS cherry_bottom{};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO cherry_info{};
    if (build_cherries) {
        cherry_mesh.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        cherry_mesh.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        cherry_mesh.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        cherry_mesh.Triangles.VertexCount = UINT(cherries->xyz->size() / 3);
        cherry_mesh.Triangles.VertexBuffer.StartAddress = slot.upload->GetGPUVirtualAddress() + cherry_offset;
        cherry_mesh.Triangles.VertexBuffer.StrideInBytes = 3 * sizeof(float);
        cherry_bottom.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        cherry_bottom.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        cherry_bottom.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        cherry_bottom.NumDescs = 1;
        cherry_bottom.pGeometryDescs = &cherry_mesh;
        d.device->GetRaytracingAccelerationStructurePrebuildInfo(&cherry_bottom, &cherry_info);
        cherry_blas = make_buffer(d.device.Get(), cherry_info.ResultDataMaxSizeInBytes,
                                  D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        if (!cherry_blas) return ++d.failures, false;
    }

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top{};
    top.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    top.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    top.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    top.NumDescs = UINT(dynamic_geometry) + UINT(cherries != nullptr);
    top.InstanceDescs = slot.upload->GetGPUVirtualAddress();
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO top_info{};
    d.device->GetRaytracingAccelerationStructurePrebuildInfo(&top, &top_info);

    const auto as_state = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    if ((dynamic_geometry &&
         !ensure_uav(d.device.Get(), slot.blas, slot.blas_cap, bottom_info.ResultDataMaxSizeInBytes, as_state)) ||
        !ensure_uav(d.device.Get(), slot.tlas, slot.tlas_cap, top_info.ResultDataMaxSizeInBytes, as_state) ||
        !ensure_uav(d.device.Get(), slot.scratch, slot.scratch_cap,
                    std::max({bottom_info.ScratchDataSizeInBytes, top_info.ScratchDataSizeInBytes,
                              cherry_info.ScratchDataSizeInBytes}),
                    D3D12_RESOURCE_STATE_UNORDERED_ACCESS))
        return ++d.failures, false;

    uint8_t *mapped = nullptr;
    const D3D12_RANGE none{0, 0};
    if (FAILED(slot.upload->Map(0, &none, reinterpret_cast<void **>(&mapped)))) return ++d.failures, false;
    D3D12_RAYTRACING_INSTANCE_DESC instances[2]{};
    if (dynamic_geometry) {
        auto &instance = instances[0];
        instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.0f;
        instance.InstanceMask = 0xff;
        instance.AccelerationStructure = slot.blas->GetGPUVirtualAddress();
    }
    if (cherries) {
        auto &instance = instances[dynamic_geometry ? 1 : 0];
        std::memcpy(instance.Transform, cherries->transform.data(), sizeof instance.Transform);
        instance.InstanceMask = 0xff;
        instance.InstanceID = kCherryInstance;
        instance.AccelerationStructure = cherry_blas->GetGPUVirtualAddress();
    }
    std::memcpy(mapped, instances, top.NumDescs * sizeof instances[0]);
    if (build_cherries)
        std::memcpy(mapped + cherry_offset, cherries->xyz->data(), cherry_bytes_to_build);
    if (triangles)
        std::memcpy(mapped + vertex_offset, xyz.data(), size_t(triangles) * 9 * sizeof(float));
    if (cut) {
        std::memcpy(mapped + cut_offset, shade->cutout_xyz->data(), size_t(cut) * 9 * sizeof(float));
    }
    if(shade && shade->large_supersampled && geometric_light()){terrain_edge::prepare(*shade);std::memcpy(mapped+edge_offset,terrain_edge::packet.data(),sizeof(terrain_edge::packet));}
    if(record_words)std::memcpy(mapped + record_offset,shade->cutout_records->data(),record_words*sizeof(uint32_t));
    slot.upload->Unmap(0, nullptr);

    // texture RAM, when it changed since the last copy (the queue runs the
    // copies in order; each slot has its own staging buffer)
    const bool tex_copy = texram_ready && shade->tex_generation != d.texram_generation;
    if (texram_ready && !d.texram) {
        d.texram = make_buffer(d.device.Get(), Impl::kTexramBytes + cherry_bytes, D3D12_HEAP_TYPE_DEFAULT,
                               D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_NONE);
        if (!d.texram) return ++d.failures, false;
    }
    if (tex_copy) {
        if (!slot.tex_upload) {
            slot.tex_upload = make_buffer(d.device.Get(), Impl::kTexramBytes + cherry_bytes, D3D12_HEAP_TYPE_UPLOAD,
                                          D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
            if (!slot.tex_upload) return ++d.failures, false;
        }
        uint8_t *tex = nullptr;
        if (FAILED(slot.tex_upload->Map(0, &none, reinterpret_cast<void **>(&tex)))) return ++d.failures, false;
        std::memcpy(tex, shade->tex0, Impl::kTexramBytes / 2);
        std::memcpy(tex + Impl::kTexramBytes / 2, shade->tex1, Impl::kTexramBytes / 2);
        std::memcpy(tex+Impl::kTexramBytes,cherry_coverage,sizeof(cherry_coverage));
        std::memcpy(tex+Impl::kTexramBytes+sizeof(cherry_coverage),avenue_coverage,sizeof(avenue_coverage));
        slot.tex_upload->Unmap(0, nullptr);
        d.texram_generation = shade->tex_generation;
    }

    if (FAILED(slot.allocator->Reset()) || FAILED(slot.list->Reset(slot.allocator.Get(), nullptr)))
        return ++d.failures, false;
    auto *list = slot.list.Get();
    list->EndQuery(d.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(2 * index));
    if (tex_copy) { // COMMON promotes to COPY_DEST; the shader reads it after the barrier below
        list->CopyBufferRegion(d.texram.Get(), 0, slot.tex_upload.Get(), 0, Impl::kTexramBytes+cherry_bytes);
        D3D12_RESOURCE_BARRIER copied{};
        copied.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copied.Transition.pResource = d.texram.Get();
        copied.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        copied.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        copied.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        list->ResourceBarrier(1, &copied);
    }

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
    build.ScratchAccelerationStructureData = slot.scratch->GetGPUVirtualAddress();
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    auto record_bottom = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS &input,
                             ID3D12Resource *target) {
        build.Inputs = input;
        build.DestAccelerationStructureData = target->GetGPUVirtualAddress();
        list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
        barrier.UAV.pResource = target;
        list->ResourceBarrier(1, &barrier);
        barrier.UAV.pResource = slot.scratch.Get(); // the next build reuses the scratch
        list->ResourceBarrier(1, &barrier);
    };
    if (dynamic_geometry)
        record_bottom(bottom, slot.blas.Get());
    if (build_cherries)
        record_bottom(cherry_bottom, cherry_blas.Get());

    build.Inputs = top;
    build.DestAccelerationStructureData = slot.tlas->GetGPUVirtualAddress();
    list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    barrier.UAV.pResource = slot.tlas.Get();
    list->ResourceBarrier(1, &barrier);

    const bool shading = shade && shade->view_z && shade->light && shade->width > 0 && shade->height > 0;
    if (shading) {
        auto *view_z = static_cast<ID3D12Resource *>(shade->view_z);
        auto *light = static_cast<ID3D12Resource *>(shade->light);
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = d.descriptors->GetCPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE gpu = d.descriptors->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T(2 * index) * d.descriptor_size;
        gpu.ptr += UINT64(2 * index) * d.descriptor_size;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = view_z->GetDesc().Format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        d.device->CreateShaderResourceView(view_z, &srv, cpu);
        cpu.ptr += d.descriptor_size;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R8G8_UNORM; // light, light shafts
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        d.device->CreateUnorderedAccessView(light, nullptr, &uav, cpu);

        // SDL keeps a sampled texture in "all shader resource" between passes
        const auto rest = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        D3D12_RESOURCE_BARRIER to{};
        to.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to.Transition.pResource = light;
        to.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        to.Transition.StateBefore = rest;
        to.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        list->ResourceBarrier(1, &to);

        ID3D12DescriptorHeap *heaps[] = {d.descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(d.shadow_root.Get());
        const bool large_grid = shade->large_supersampled && d.shadow_large_pipe && d.shafts_large_pipe;
        auto *shadow_pipe = large_grid ? d.shadow_large_pipe.Get() : d.shadow_pipe.Get();
        list->SetPipelineState(shadow_pipe);
        struct {
            uint32_t size[2];
            float to_screen[2], origin[2], strength, bias, sun[3], sky, focus[2], sky_radius, sun_radius;
            float shaft, shaft_dist, origin2[2], focus2[2], shaft_phase, sky_walls;
            uint32_t physical_air;
            float up[3];
            uint32_t fixed_opaque_begin;
            uint32_t stable;
            float min_start;
        } params{{uint32_t(shade->width), uint32_t(shade->height)},
                 {shade->to_screen[0], shade->to_screen[1]},
                 {shade->origin[0], shade->origin[1]},
                 shade->strength,
                 shade->bias,
                 {shade->sun[0], shade->sun[1], shade->sun[2]},
                 shade->sky,
                 {shade->focus[0], shade->focus[1]},
                 shade->sky_radius,
                 shade->sun_radius,
                 shade->shaft,
                 shade->shaft_dist,
                 {shade->origin2[0], shade->origin2[1]},
                 {shade->focus2[0], shade->focus2[1]},
                 shade->shaft_phase,
                 shade->sky_walls, shade->physical_air,
                 {shade->up[0], shade->up[1], shade->up[2]}, shade->fixed_opaque_begin,
                 shade->stable | (vehicle_info ? (cut+1u)<<12 : 0u), shade->min_start};
        static_assert(sizeof params == 31 * 4, "dxr_shadow.hlsl Params");
        // The light in the air from the sunlit share of the eye ray (mode 3,
        // illuminated_air), on every course: the old shafts (mode 0) weigh it
        // by 4f(1-f), which lifts the thin sunlit sheets between two shadows,
        // and they shone as beams through every gap of a wall, a fence, the
        // rocks and buildings of Expert and Canyon (Mel, 1/12). 0.14 kept it
        // to Beginner. M2_DXR_AIR_ALL=0: Beginner only, as 0.14.
        static const bool air_all = [] { const char *v = std::getenv("M2_DXR_AIR_ALL"); return !(v && v[0] == '0'); }();
        if ((air_all || rua::beginner) && params.physical_air==0) params.physical_air=3;
        list->SetComputeRoot32BitConstants(0, 31, &params, 0);
        list->SetComputeRootShaderResourceView(1, slot.tlas->GetGPUVirtualAddress());
        list->SetComputeRootDescriptorTable(2, gpu);
        // texture RAM and cut-out records (any valid address when there are none: never read)
        const D3D12_GPU_VIRTUAL_ADDRESS records = slot.upload->GetGPUVirtualAddress() + record_offset;
        list->SetComputeRootShaderResourceView(3, d.texram ? d.texram->GetGPUVirtualAddress() : records);
        list->SetComputeRootShaderResourceView(4, records);
        // The shaft and shadow pipelines have matching sample grids.
        const UINT shaft_stride = large_grid ? 12 : 8;
        const UINT lo_w = (UINT(shade->width) + shaft_stride - 1) / shaft_stride;
        const UINT lo_h = (UINT(shade->height) + shaft_stride - 1) / shaft_stride;
        const bool shafts = shade->shaft > 0.0f &&
                            ensure_uav(d.device.Get(), d.haze, d.haze_cap, UINT64(lo_w) * lo_h * 4,
                                       D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (!shafts) params.shaft = 0.0f, list->SetComputeRoot32BitConstants(0, 31, &params, 0);
        // any valid address when there are no shafts: never read then
        list->SetComputeRootUnorderedAccessView(5, d.haze ? d.haze->GetGPUVirtualAddress() : slot.scratch->GetGPUVirtualAddress());
        if (shafts) {
            list->SetPipelineState(large_grid ? d.shafts_large_pipe.Get() : d.shafts_pipe.Get());
            list->Dispatch((lo_w + 7) / 8, (lo_h + 7) / 8, 1); // cs_shafts: 8x8 groups
            D3D12_RESOURCE_BARRIER uav{};
            uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            uav.UAV.pResource = d.haze.Get();
            list->ResourceBarrier(1, &uav);
            list->SetPipelineState(shadow_pipe);
        }
        if(large_grid && geometric_light()){
            // Shaft tracing has finished using this root constant. The sun shader
            // reuses the same DWORD for the origin of its rectangular dispatch.
            constexpr unsigned offsetWord=offsetof(decltype(params),fixed_opaque_begin)/sizeof(uint32_t);
            for(bool edge:{false,true}){
                list->SetPipelineState(edge?shadow_pipe:d.plain_large_pipe.Get());
                list->SetComputeRootShaderResourceView(4,edge?slot.upload->GetGPUVirtualAddress()+edge_offset:records);
                for(const auto& rect:terrain_edge::regions.runs){
                    if(rect.edge!=edge)continue;
                    unsigned x=rect.x*terrain_edge::Regions::span,y=rect.y*terrain_edge::Regions::span;
                    unsigned w=std::min<unsigned>(rect.width*terrain_edge::Regions::span,shade->width-x);
                    unsigned h=std::min<unsigned>(rect.height*terrain_edge::Regions::span,shade->height-y);
                    list->SetComputeRoot32BitConstant(0,x/2u|((y/2u)<<16u),offsetWord);
                    list->Dispatch((w+31)/32,(h+31)/32,1);
                }
            }
        }else list->Dispatch((UINT(shade->width)+15)/16,(UINT(shade->height)+15)/16,1);

        std::swap(to.Transition.StateBefore, to.Transition.StateAfter);
        list->ResourceBarrier(1, &to);
        ++d.shaded;
    }

    list->EndQuery(d.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(2 * index + 1));
    list->ResolveQueryData(d.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(2 * index), 2, slot.readback.Get(), 0);
    if (FAILED(list->Close())) return ++d.failures, false;

    ID3D12CommandList *lists[] = {list};
    d.queue->ExecuteCommandLists(1, lists);
    if (cherries) {
        slot.cherry_blas = cherry_blas;
        ++d.cherry_instances;
        if (build_cherries) {
            d.cherry_blas = cherry_blas;
            d.cherry_epoch = cherries->epoch;
            ++d.cherry_builds;
            std::fprintf(stderr, "daytona: DXR cherry BLAS epoch %llu, %zu triangles\n",
                         static_cast<unsigned long long>(cherries->epoch), cherries->xyz->size() / 9);
        }
    }
    slot.done = ++d.fence_value;
    d.queue->Signal(d.fence.Get(), slot.done);
    slot.timed = true;
    return shade ? shading : true;
}

double DxrScene::warm_up() {
    if (!impl_) return -1;
    Impl &d = *impl_;
    const auto start = std::chrono::steady_clock::now();
    // stand-ins for the frame's view z and light, in SDL's sampled state as build() expects
    auto make_texture = [&](DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = 64;
        desc.Height = 64;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = flags;
        ComPtr<ID3D12Resource> texture;
        d.device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr,
            IID_PPV_ARGS(&texture));
        return texture;
    };
    ComPtr<ID3D12Resource> view_z = make_texture(DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_NONE);
    ComPtr<ID3D12Resource> light = make_texture(DXGI_FORMAT_R8G8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (!view_z || !light) return -1;
    const std::vector<float> triangle{0, 0, 1, 1, 0, 1, 0, 1, 1};
    const std::vector<uint32_t> records(8, 0);
    const std::vector<uint32_t> sheet(0x80000, 0);
    Shade shade;
    shade.view_z = view_z.Get();
    shade.light = light.Get();
    shade.width = shade.height = 64;
    shade.sky = 0.45f;
    shade.shaft = 0.2f;
    shade.cutout_xyz = &triangle; // the non-opaque geometry and its texel test
    shade.cutout_records = &records;
    shade.tex0 = shade.tex1 = sheet.data();
    // one build per slot, so each has its buffers; both shadow grids
    bool ok = true;
    for (int k = 0; k < kSlots; ++k) {
        shade.large_supersampled = k == 1;
        shade.tex_generation = uint64_t(k) + 1;
        ok = build(triangle, &shade) && ok;
    }
    if (d.fence->GetCompletedValue() < d.fence_value) {
        d.fence->SetEventOnCompletion(d.fence_value, d.event);
        WaitForSingleObject(d.event, 5000);
    }
    // forget the warm-up: the statistics, and the texture RAM (the first frame copies its own)
    d.frames = d.triangles = d.cutouts = d.timed_frames = d.failures = d.shaded = 0;
    d.gpu_ms_sum = d.gpu_ms_max = 0;
    d.gpu_ms_all.clear();
    for (auto &slot : d.slots) slot.timed = false;
    d.texram_generation = ~0ull;
    if (!ok) return -1;
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void DxrScene::shutdown() {
    report();
    impl_.reset();
}

void DxrScene::report() const {
    if (!impl_) return;
    const Impl &d = *impl_;
    if (!d.frames) return;
    // The slow tail matters at 120 frames/s (8.3 ms a frame): the 99th
    // percentile and the frames over 4 ms.
    double p99 = 0;
    size_t over4 = 0;
    if (!d.gpu_ms_all.empty()) {
        std::vector<float> sorted = d.gpu_ms_all;
        const size_t k = std::min(sorted.size() - 1, sorted.size() * 99 / 100);
        std::nth_element(sorted.begin(), sorted.begin() + ptrdiff_t(k), sorted.end());
        p99 = sorted[k];
        for (const float ms : d.gpu_ms_all) over4 += ms > 4.0f;
    }
    char line[320];
    std::snprintf(line, sizeof line,
                  "daytona: DXR scene: %llu frames (%llu shaded), %.0f triangles + %.0f cut-out per frame, GPU %.3f ms mean,"
                  " %.3f ms p99, %.3f ms max, %zu over 4 ms (%llu timed), %llu failures\n",
                  (unsigned long long)d.frames, (unsigned long long)d.shaded, double(d.triangles) / double(d.frames),
                  double(d.cutouts) / double(d.frames),
                  d.timed_frames ? d.gpu_ms_sum / double(d.timed_frames) : 0.0, p99, d.gpu_ms_max, over4,
                  (unsigned long long)d.timed_frames, (unsigned long long)d.failures);
    std::fputs(line, stdout);
    char cherry_line[128]{};
    if (d.cherry_instances) {
        std::snprintf(cherry_line, sizeof cherry_line,
                      "daytona: DXR cherries: %llu BLAS builds, %llu instanced frames\n",
                      static_cast<unsigned long long>(d.cherry_builds),
                      static_cast<unsigned long long>(d.cherry_instances));
        std::fputs(cherry_line, stdout);
    }
    std::fflush(stdout);
    // M2_DXR_SCENE_REPORT=FILE: the same line appended to FILE (scripted runs
    // have no console).
    if (const char *path = std::getenv("M2_DXR_SCENE_REPORT"); path && *path)
        if (std::FILE *f = std::fopen(path, "a")) {
            std::fputs(line, f);
            std::fputs(cherry_line, f);
            std::fclose(f);
        }
}

#else // no Direct3D 12: the rendering stays as it is

struct DxrScene::Impl {};
DxrScene::DxrScene() = default;
DxrScene::~DxrScene() = default;
bool DxrScene::ok() const { return false; }
bool DxrScene::init(SDL_GPUDevice *) {
    error_ = "Direct3D 12 only";
    return false;
}
bool DxrScene::build(const std::vector<float> &, const Shade *) { return false; }
double DxrScene::warm_up() { return -1; }
void DxrScene::report() const {}
void DxrScene::shutdown() {}

#endif

} // namespace app
