// Windows Sandbox is ContainerType 4. That session draws with the software
// renderer, which reaches the menu. The saved profile is not an output.
// A failed command allocator stays a reported error.
#include "app/windows_sandbox.h"

#include <cstdio>
#include <fstream>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

static void check(bool cond) {
    if (!cond) std::abort();
}

static std::string read_file(const char *path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "missing file: %s\n", path);
        std::abort();
    }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static void need(const std::string &text, const char *needle) {
    if (text.find(needle) == std::string::npos) {
        std::fprintf(stderr, "missing: %s\n", needle);
        std::abort();
    }
}

int main(int argc, char **argv) {
    if (argc != 6) {
        std::fprintf(stderr, "usage: test_windows_sandbox_session <header> <sandbox.cpp> <config.h> <config.cpp> <main.cpp>\n");
        return 2;
    }
    const std::string header = read_file(argv[1]);
    const std::string sandbox_cpp = read_file(argv[2]);
    const std::string config_h = read_file(argv[3]);
    const std::string config_cpp = read_file(argv[4]);
    const std::string main_cpp = read_file(argv[5]);

    need(header, "kWindowsSandboxContainerType = 4");
    need(header, "CurrentControlSet\\Control");
    need(header, "ContainerType");
    need(sandbox_cpp, "SYSTEM\\\\CurrentControlSet\\\\Control");
    need(sandbox_cpp, "ContainerType");
    need(sandbox_cpp, "is_windows_sandbox_container");
    need(config_h, "draws_hardware_renderer(session_software, renderer == \"hardware\")");
    need(config_cpp, "f << \"renderer=\" << renderer");
    check(config_cpp.find("session_software") == std::string::npos);

    const auto session_at = main_cpp.find("cfg.session_software = true");
    const auto device_at = main_cpp.find("app::create_gpu_device()");
    const auto demo_at = main_cpp.find("set_external_3d(cfg.uses_hardware_renderer() && gpu.ok(), true)");
    const auto hdr_at = main_cpp.find("cfg.hdr10 && cfg.uses_hardware_renderer()");
    const auto dxr_at = main_cpp.find("dxr_wanted && gpu.ok() && cfg.uses_hardware_renderer()");
    check(session_at != std::string::npos);
    check(device_at != std::string::npos && session_at < device_at);
    check(demo_at != std::string::npos && session_at < demo_at);
    check(hdr_at != std::string::npos && session_at < hdr_at);
    check(dxr_at != std::string::npos && session_at < dxr_at);
    need(main_cpp, "if (!cmd) return fail(\"SDL_AcquireGPUCommandBuffer\");");
    need(main_cpp, "windows_sandbox_session()");

    check(!app::is_windows_sandbox_container(false, 4));
    check(!app::is_windows_sandbox_container(true, 0));
    check(!app::is_windows_sandbox_container(true, 2));
    check(app::is_windows_sandbox_container(true, 4));

    const bool saved_hardware = true;
    check(app::draws_hardware_renderer(false, saved_hardware));
    check(!app::draws_hardware_renderer(true, saved_hardware));
    check(!app::draws_hardware_renderer(false, false));
    check(!app::draws_hardware_renderer(true, false));

#if defined(_WIN32)
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LONG status = RegGetValueW(
        HKEY_LOCAL_MACHINE,
        L"SYSTEM\\CurrentControlSet\\Control",
        L"ContainerType",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size);
    const bool present = status == ERROR_SUCCESS && size == sizeof(value);
    check(app::windows_sandbox_session() == app::is_windows_sandbox_container(present, value));
#else
    check(!app::windows_sandbox_session());
#endif

    std::puts("windows sandbox session: software path, saved profile kept, allocator failure still reported");
    return 0;
}
