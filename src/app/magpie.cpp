// Optional, external post-processing on Windows. No code is loaded into the game.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <SDL3/SDL.h>
#include "app/magpie.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <string_view>

namespace app::magpie {
namespace {
namespace fs = std::filesystem;
Status state = Status::Original;
HANDLE job = nullptr, process = nullptr, lock = nullptr;
DWORD pid = 0;
int requested = 0;
bool was_fullscreen = false, was_preserving = false;
Uint64 poll_at = 0;
Uint64 waiting = 0;

bool occupied() {
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W item{sizeof(item)};
    bool found = !Process32FirstW(list, &item);
    if (!found) do {
        if (!_wcsicmp(item.szExeFile, L"Magpie.exe")) { found = true; break; }
    } while (Process32NextW(list, &item));
    CloseHandle(list);
    return found;
}

bool portable_config(const fs::path &folder, const fs::path &exe, int scale, bool fullscreen, bool preserve_color) {
    const auto file = folder / L"config/v4e/config.json";
    const auto tmp = folder / L"config/v4e/config.daytona.tmp";
    std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
    if (!o) return false;
    const auto path = exe.u8string();
    // Generate only the dedicated portable instance's file. The exact executable
    // path matters when several builds of the game coexist.
    o << R"({"language":"en-us","alwaysRunAsAdmin":false,"autoCheckForUpdates":false,
"adminStartupDefaultsVersion":1,"adminAutoStartDefaultsVersion":1,
"experimentalProfileFrameSyncVersion":1,"experimentalFrameRefreshVersion":1,
"experimentalOpticalFlowDefaultsVersion":9,"experimentalProfileScopeVersion":1,
"experimentalGpuPriorityDefaultsVersion":1,"experimentalDlssnrSettingsVersion":2,
"experimentalXeSSFGSettingsVersion":1,"experimentalDepthRemovalVersion":1,"experimentalDlssSrSettingsVersion":1,
"showNotifyIcon":true,"overlay":{"fullscreenInitialToolbarState":0,"windowedInitialToolbarState":0},
"scalingModes":[{"name":"Daytona NR","effects":[{"name":"DLSSNR\\DLSSNR_AI_Filter",
"parameters":{"style":2,"resolutionControl":1,"__dlssnrModeVersion":4,"opticalFlowMethod":2,
"nvidiaOpticalFlowQuality":2,"laminarOpticalFlowQuality":2,"amdOpticalFlowMode":1,"sparseUpdateInterval":2,"enableInputResolutionScaling":1,"processingMode":0,
 )";
    // Preserve the incoming scene's chroma and broad tones. Leave the neural
    // detail gain at its normal value and never add a second grade.
    if (preserve_color)
        o << R"("residualSaturation":0,"residualLowFrequencyGain":0.1,"residualShowAdvanced":1,)";
    o << R"("intensity":1,"localToneStrength":1,"localStructureStrength":1,"inputResolutionPercent":)"
      << scale << "}}";
    o << R"(]}],"profiles":[{"autoScale":0,"scalingMode":0},{"name":"Daytona",
"packaged":false,"pathRule":)" << std::quoted(std::string(reinterpret_cast<const char *>(path.data()),path.size()))
      << R"(,"classNameRule":"SDL_app","autoScale":)" << (fullscreen ? 1 : 2)
      << R"(,"initialWindowedScaleFactor":7,"captureMethod":0,"scalingMode":0,"gpuPriority":0,
"allowScalingMaximized":true,"frameRefresh":{"contentMode":0,"idleEnabled":false}}]})";
    o.close();
    return o && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

void stop() {
    if (process && WaitForSingleObject(process,0)==WAIT_TIMEOUT) {
        const UINT quit = RegisterWindowMessageW(L"WM_MAGPIE_QUIT");
        HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
        if (list!=INVALID_HANDLE_VALUE) {
            THREADENTRY32 item{sizeof(item)};
            if (quit && Thread32First(list,&item)) do {
                if (item.th32OwnerProcessID==pid)
                    PostThreadMessageW(item.th32ThreadID,quit,0,0);
            } while (Thread32Next(list,&item));
            CloseHandle(list);
        }
        WaitForSingleObject(process,1400);
    }
    if (job) CloseHandle(job); // kill-on-close applies only to our child
    if (process) {
        // A job close can complete asynchronously. Wait for this child only
        // before looking for another active installation on a mode change.
        WaitForSingleObject(process,600);
        CloseHandle(process);
    }
    if (lock) CloseHandle(lock);
    job=process=lock=nullptr;
    pid=0;
    poll_at=waiting=0;
}

Status launch(int mode, bool fullscreen, bool preserve_color) {
    wchar_t buf[32768];
    DWORD n = GetModuleFileNameW(nullptr,buf,32768);
    if (!n || n>=32768) return Status::Failed;
    const fs::path game(buf);
    const auto folder = game.parent_path() / L"Magpie-Daytona";
    const auto app = folder / L"Magpie.exe";
    if (!fs::is_regular_file(folder / L"daytona-0.7.2-hotfix.marker") ||
        !fs::is_regular_file(app) || !fs::is_regular_file(folder / L"nvngx_dlssnr.dll") ||
        !fs::is_regular_file(folder / L"effects/DLSSNR/DLSSNR_AI_Filter.hlsl"))
        return Status::Missing;
    lock = CreateMutexW(nullptr,FALSE,L"Local\\DaytonaRebornMagpieSession");
    if (!lock || GetLastError()==ERROR_ALREADY_EXISTS || occupied()) return Status::Busy;
    const int scale = mode==1 ? 50 : 100;
    if (!portable_config(folder,game,scale,fullscreen,preserve_color)) return Status::Failed;
    job = CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
        return Status::Failed;
    std::wstring args = L"\"" + app.wstring() + L"\" -t";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(app.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED|CREATE_NO_WINDOW,
                        nullptr,folder.c_str(),&si,&pi)) return Status::Failed;
    bool ok = AssignProcessToJobObject(job,pi.hProcess) && ResumeThread(pi.hThread)!=DWORD(-1);
    CloseHandle(pi.hThread);
    if (!ok) {
        TerminateProcess(pi.hProcess,1); // still suspended
        CloseHandle(pi.hProcess);
        return Status::Failed;
    }
    process=pi.hProcess;
    pid=pi.dwProcessId;
    std::printf("daytona: Magpie pid=%lu input=%d%% fullscreen=%d grade=0 preserve_color=%d\n",pid,scale,int(fullscreen),int(preserve_color));
    return Status::Starting;
}
BOOL CALLBACK find_output(HWND w, LPARAM found) {
    DWORD owner;
    GetWindowThreadProcessId(w,&owner);
    if (owner!=pid || !IsWindowVisible(w)) return TRUE;
    wchar_t name[128]{};
    GetClassNameW(w,name,128);
    if (!std::wstring_view(name).starts_with(L"Window_Magpie_")) return TRUE;
    *reinterpret_cast<bool *>(found)=true;
    return FALSE;
}
}
Status status() { return state; }
void close() {
    stop();
    state=Status::Original;
    requested=0;
}
void update(int mode, bool preserve_color, SDL_GPUDevice *gpu, SDL_Window *window, bool hardware) {
    if (mode!=1 && mode!=2) mode=0;
    if (!mode && !requested) return;
    const auto flags = SDL_GetWindowFlags(window);
    const bool fullscreen = (flags & (SDL_WINDOW_FULLSCREEN|SDL_WINDOW_MAXIMIZED))!=0;
    const auto now=SDL_GetTicks();
    if (mode!=requested || fullscreen!=was_fullscreen || preserve_color!=was_preserving) {
        stop();
        requested=mode;
        was_fullscreen=fullscreen;
        was_preserving=preserve_color;
        state=Status::Original;
        if (!mode) return;
        const char *adapter = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(gpu),SDL_PROP_GPU_DEVICE_NAME_STRING,"");
        std::printf("daytona: Magpie request=%d GPU=%s\n",mode,adapter);
        if (!hardware || SDL_strcmp(SDL_GetGPUDeviceDriver(gpu),"direct3d12") ||
            !SDL_strstr(adapter,"RTX")) {
            state=Status::Unsupported;
        } else {
            try { state=launch(mode,fullscreen,preserve_color); }
            catch (const std::exception &) { state=Status::Failed; }
        }
        if (state!=Status::Starting) {
            std::printf("daytona: Magpie unavailable (%d), original output\n",int(state));
            stop();
        }
    }
    if (!process || now<poll_at) return;
    poll_at=now+350;
    bool visible=false;
    EnumWindows(find_output,reinterpret_cast<LPARAM>(&visible));
    if (visible || !(flags & SDL_WINDOW_INPUT_FOCUS)) waiting=0;
    else if (!waiting) waiting=now;
    if (WaitForSingleObject(process,0)!=WAIT_TIMEOUT || (waiting && now-waiting>30000)) {
        std::printf("daytona: Magpie exited or inactive, original output\n");
        stop();
        state=Status::Failed;
    } else {
        if (visible && state!=Status::Output) std::printf("daytona: Magpie output window visible\n");
        state=visible ? Status::Output : Status::Starting;
    }
}
}
