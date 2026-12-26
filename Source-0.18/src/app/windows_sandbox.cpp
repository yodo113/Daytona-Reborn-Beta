#include "app/windows_sandbox.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace app {

bool windows_sandbox_session() {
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
    return is_windows_sandbox_container(status == ERROR_SUCCESS && size == sizeof(value), value);
#else
    return false;
#endif
}

} // namespace app
