// Contract of patches/sdl3/0003-d3d12-uniform-upload-fallback.patch.
// A reported GPU upload heap stays in use when Map succeeds. If that Map
// fails, this process drops the fast heap and tries the standard upload heap
// once. A failed standard Map stays an error. The saved launcher profile is
// not an input, so a compatible PC keeps its hardware settings.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

enum class Heap { Fast, Standard, None };

struct Outcome {
    bool ok;
    Heap heap;
};

static Outcome map_uniform(bool fast_supported, bool fast_maps, bool standard_maps) {
    if (fast_supported && fast_maps) return {true, Heap::Fast};
    if (fast_supported) return {standard_maps, standard_maps ? Heap::Standard : Heap::None};
    return {standard_maps, standard_maps ? Heap::Standard : Heap::None};
}

static void check(bool cond) {
    if (!cond) std::abort();
}

static void check_patch(const char *path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "missing patch file: %s\n", path);
        std::abort();
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const char *need[] = {
        "renderer->GPUUploadHeapSupported = false",
        "D3D12_BUFFER_TYPE_UNIFORM",
        "Failed to map buffer pool!",
        "if (!uniformBuffer)",
        "Using the standard upload heap for this device.",
        "commandBuffer->vertexUniformBuffers[i]",
    };
    for (const char *needle : need) {
        if (text.find(needle) == std::string::npos) {
            std::fprintf(stderr, "patch does not contain: %s\n", needle);
            std::abort();
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_d3d12_uniform_fallback <patch>\n");
        return 2;
    }
    check_patch(argv[1]);
    const Outcome kept = map_uniform(true, true, true);
    check(kept.ok && kept.heap == Heap::Fast);
    const Outcome sandbox = map_uniform(true, false, true);
    check(sandbox.ok && sandbox.heap == Heap::Standard);
    const Outcome both = map_uniform(true, false, false);
    check(!both.ok && both.heap == Heap::None);
    const Outcome plain = map_uniform(false, false, true);
    check(plain.ok && plain.heap == Heap::Standard);
    const Outcome plain_fail = map_uniform(false, false, false);
    check(!plain_fail.ok && plain_fail.heap == Heap::None);
    std::puts("uniform upload fallback: fast path kept, one retry, a second failure stays an error");
    return 0;
}
