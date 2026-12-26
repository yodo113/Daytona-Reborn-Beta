#pragma once

#include <cstdint>

namespace app {

// HKLM\SYSTEM\CurrentControlSet\Control\ContainerType, in the guest.
// 4 is Windows Sandbox. The failing guest had that value.
// A Windows Server container uses 2. A normal PC and a Hyper-V VM leave
// the value absent. The advertised GPU name is not used: Sandbox reports
// the host card.
inline constexpr std::uint32_t kWindowsSandboxContainerType = 4;

inline bool is_windows_sandbox_container(bool present, std::uint32_t value) {
    return present && value == kWindowsSandboxContainerType;
}

// This process only. The saved renderer string is not an input or an output.
inline bool draws_hardware_renderer(bool session_software, bool saved_hardware) {
    return !session_software && saved_hardware;
}

// True only inside the Windows Sandbox guest.
bool windows_sandbox_session();

} // namespace app
