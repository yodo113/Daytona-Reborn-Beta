#include "runtime/race_announcements.h"
#include "app/test_display.h"
#include "app/dvc.h"
#include "app/choix.h"
#include "rua.h"
// daytona: the recompiled game with its launcher, in one window. SDL3 for the
// window, input and GPU (SDL_GPU: Vulkan or Direct3D 12 on Windows, Vulkan
// on Linux, Metal on macOS); Dear ImGui for the launcher. The game runs on
// the native board runtime (rt::GameLoop), loaded straight from the user's
// ROM zip (rt::import_rom_set); each composed frame is uploaded to a GPU
// texture and scaled onto the swapchain, and the sound board's output is
// played through SDL audio.
//
//   daytona [--rom FILE.zip] [--autostart] [--gpu vulkan|direct3d12|metal]
//           (the launcher's "Skip launcher" is a saved --autostart)
//           [--fullscreen] [--window WxH] [--frames N] [--audio native|reference] [--profile NAME]
//           [--arcade] (Revision A desktop: use the cabinet launcher)
//           [--direct-solo] [--start-solo 1|2|3 [--transmission automatic|manual] [--race-mode normal|time-attack]] (Revision A desktop)
//           [--capture-home FILE.bmp]
//           [--inputs FILE] (bounded PC solo race, after the native start)
//           [--trace-player-inputs FILE | --trace-effective-inputs FILE]
//           [--trace-software-presents FILE.csv] (bounded software solo race)
//           [--trace-hardware-presents FILE.csv] (bounded hardware solo race at 1x)
//           [--interpolate-poses] (desktop PC solo, experimental hardware presentation)
//           [--hdr10 [--hdr10-paper-white N]] (desktop D3D12, N in cd/mÂ², default 200)
//           (--profile: a separate data folder, e.g. a second cabinet for link play)
//           [--join CODE | daytona-reborn://join/CODE] (network game: join a host's party)
//
// In the game: Esc opens the launcher (resume, reset, controls), F11
// toggles fullscreen. On Windows Ctrl+F11 toggles the window frame, and
// Ctrl+Shift+F11 recovers a standard window. Controls are set in the launcher and saved.

#include "app/config.h"
#include "app/panorama.h"
#include "app/garage.h"
#include "app/windows_sandbox.h"
#include "app/i18n_mark.h"
#include "app/gpu_device.h"
#include "app/hdr10_choice.h"
#ifndef M2_MOBILE
#include "app/gpu/hdr10_present.h"
#include "app/gpu/night_glow.h"
#include "app/gpu/nightona.h"
#include "app/hdr_shadow.h"
#ifdef M2_MAGPIE
#include "app/magpie.h"
#include "app/nvidia_vibrance.h"
#endif
#endif
#include "app/startup_error.h"
#include "app/ffb.h"
#ifndef M2_MOBILE
#include "app/wheel_screen.h"
#endif
#include "app/pacing.h"
#include "runtime/test_hold.h"
#include "app/link_socket.h"
#include "app/hub_link.h"
#ifndef M2_MOBILE
#include "app/net_test.h"
#endif
#include "runtime/net_opponents.h"
#include "runtime/wall_guard.h"
#include "app/relay_bridge.h"
#include "app/share_link.h"
#include "app/upnp.h"
#include "app/gpu/dxr_scene.h"
#include "app/gpu/gpu_renderer.h"
#ifdef M2_RAY_TRACING
#include <future>
#include <SDL3/SDL.h>
#include "app/gpu/vehicle_window_light.h"
#endif
#include "app/launcher.h"
#ifdef M2_DISC_SCRIPT
#include "app/course_import.h"
#endif
#include "app/update_button.h"
#include "app/i18n.h"
#include "app/native_audio.h"
#ifndef M2_MOBILE
#include "app/local_music.h"
#include "app/music_hud.h"
#include "app/music_keys.h"
#include "app/cassette_audio.h"
#endif
#include "app/player_input_trace.h"
#include <ostream>
#include <streambuf>
#include "app/native_audio_sim_clock.h"
#include <charconv>
#include "runtime/native_sound_engine.h"
#include "runtime/game_loop.h"
#include "runtime/rom_import.h"
#include "runtime/race_request.h"
#include "runtime/geo.h"
#include "runtime/checked_trace_file.h"

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlgpu3.h"
#include "imgui.h"
#ifdef M2_MOBILE
#include "app/touch_overlay.h"
#else
#include "app/gpu/hardware_present_trace.h"
#include "app/frame_counter.h"
#include "app/home_menu.h"
#ifdef M2_EXTRA_COURSES
#include "app/course_pack.h"
#endif
#include "common/input_script.h"
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // AttachConsole
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h> // Windows: the WinMain entry point a WIN32 (GUI) program links against

#include <algorithm>
#include <utility>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <stdexcept>
#include <vector>

namespace {

#if defined(_WIN32) && !defined(M2_MOBILE) && defined(NTDDI_WIN11_GA) && NTDDI_VERSION >= NTDDI_WIN11_GA
#define DAYTONA_HAS_WINDOWS_COLOR_MODE
std::optional<bool> windows_display_hdr(SDL_PropertiesID props) {
    const auto monitor = static_cast<HMONITOR>(
        SDL_GetPointerProperty(props, SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, nullptr));
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return std::nullopt;

    constexpr UINT32 flags = QDC_ONLY_ACTIVE_PATHS;
    UINT32 path_count = 0, mode_count = 0;
    if (GetDisplayConfigBufferSizes(flags, &path_count, &mode_count) != ERROR_SUCCESS)
        return std::nullopt;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
    if (QueryDisplayConfig(flags, &path_count, paths.data(), &mode_count, modes.data(), nullptr) != ERROR_SUCCESS)
        return std::nullopt;

    for (UINT32 i = 0; i < path_count; ++i) {
        const auto &path = paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source),
                         path.sourceInfo.adapterId, path.sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
            std::wcscmp(source.viewGdiDeviceName, info.szDevice) != 0)
            continue;
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 color{};
        color.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2, sizeof(color),
                        path.targetInfo.adapterId, path.targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&color.header) == ERROR_SUCCESS)
            return color.activeColorMode == DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR;
    }
    return std::nullopt;
}
#endif

constexpr double kArcadeHz = rt::GameLoop::kFrameHz; // 16 MHz / (656 x 424), the board's frame rate

#ifndef M2_MOBILE
// Observe a single uninterrupted segment of accepted submissions. The digest
// is the software game's source surface, before GPU scaling and presentation.
class FileOutput final : public std::streambuf {
public:
    explicit FileOutput(FILE *file) : file_(file) {}
private:
    std::streamsize xsputn(const char *data, std::streamsize size) override {
        return static_cast<std::streamsize>(std::fwrite(data, 1, size_t(size), file_));
    }

    int_type overflow(int_type value) override {
        if (traits_type::eq_int_type(value, traits_type::eof())) return traits_type::not_eof(value);
        const auto written = std::fputc(static_cast<unsigned char>(traits_type::to_char_type(value)), file_);
        return written == EOF ? traits_type::eof() : value;
    }

    int sync() override { return std::fflush(file_) == 0 ? 0 : -1; }

    FILE *file_;
};


class PlayerInputCapture {
public:
    explicit PlayerInputCapture(const char *path)
        : file_(path), buffer_(file_.get()), stream_(&buffer_), writer_(stream_) {
        if (!writer_.begin()) throw std::runtime_error("cannot start player input trace");
    }

    bool write(uint64_t tick, const rt::Inputs &input) {
        return writer_.write(tick, {input.steer, input.accel, input.brake, input.in0, input.in1, input.in2});
    }

    bool close(bool completed, uint64_t ticks) {
        const bool recorded = completed && writer_.next_tick() == ticks && writer_.finish();
        const bool closed = file_.close();
        return recorded && closed;
    }

private:
    rt::CheckedTraceFile file_;
    FileOutput buffer_;
    std::ostream stream_;
    app::PlayerInputTraceWriter writer_;
};

class SoftwarePresentTrace {
public:
    explicit SoftwarePresentTrace(const char *path) : file_(path) {
        if (std::fputs("present_ns,digest\n", file_.get()) < 0) {
            file_.close();
            throw std::runtime_error("cannot write presentation trace header");
        }
    }

    bool sample(bool submitted, bool eligible, Uint32 width, Uint32 height,
                int source_width, uint64_t digest) {
        if (!submitted) return false;
        if (!eligible || (samples_ && (width != width_ || height != height_ ||
                                      source_width != source_width_))) {
            if (samples_) end_reason_ = eligible ? "image size changed" : "left eligible race";
            return true;
        }
        const uint64_t now = SDL_GetTicksNS();
        if (samples_ && now <= last_ns_) return false;
        if (std::fprintf(file_.get(), "%llu,%dx%016llx\n",
                static_cast<unsigned long long>(now), source_width,
                static_cast<unsigned long long>(digest)) < 0) return false;
        width_ = width;
        height_ = height;
        source_width_ = source_width;
        last_ns_ = now;
        ++samples_;
        return true;
    }

    bool ended() const { return end_reason_ != nullptr; }

    bool finish() {
        std::printf("daytona: software present trace samples=%llu (%s)\n",
                    static_cast<unsigned long long>(samples_),
                    end_reason_ ? end_reason_ : "run ended");
        return file_.close() && samples_ >= 2;
    }

private:
    rt::CheckedTraceFile file_;
    uint64_t last_ns_ = 0, samples_ = 0;
    Uint32 width_ = 0, height_ = 0;
    int source_width_ = 0;
    const char *end_reason_ = nullptr;
};

// A BMP file as a sampled B8G8R8A8 texture (the colour test pattern, M2_MIRE).
SDL_GPUTexture *load_bmp_texture(SDL_GPUDevice *dev, const char *path, Uint32 &w, Uint32 &h) {
    SDL_Surface *loaded = SDL_LoadBMP(path);
    if (!loaded) return nullptr;
    SDL_Surface *s = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_BGRA32);
    SDL_DestroySurface(loaded);
    if (!s) return nullptr;
    w = Uint32(s->w), h = Uint32(s->h);
    const SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        SDL_GPU_TEXTUREUSAGE_SAMPLER, w, h, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(dev, &info);
    SDL_GPUTransferBufferCreateInfo tb{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, w * h * 4, 0};
    SDL_GPUTransferBuffer *upload = texture ? SDL_CreateGPUTransferBuffer(dev, &tb) : nullptr;
    bool ok = false;
    if (upload) {
        if (auto *dst = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(dev, upload, false))) {
            for (Uint32 y = 0; y < h; y++)
                std::memcpy(dst + size_t(y) * w * 4, static_cast<const Uint8 *>(s->pixels) + size_t(y) * s->pitch, w * 4);
            SDL_UnmapGPUTransferBuffer(dev, upload);
            if (SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev)) {
                SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
                const SDL_GPUTextureTransferInfo from{upload, 0, w, h};
                SDL_GPUTextureRegion to{};
                to.texture = texture;
                to.w = w, to.h = h, to.d = 1;
                SDL_UploadToGPUTexture(copy, &from, &to, false);
                SDL_EndGPUCopyPass(copy);
                ok = SDL_SubmitGPUCommandBuffer(cmd);
            }
        }
        SDL_ReleaseGPUTransferBuffer(dev, upload);
    }
    SDL_DestroySurface(s);
    if (!ok && texture) SDL_ReleaseGPUTexture(dev, texture), texture = nullptr;
    return texture;
}

bool save_home_capture(SDL_GPUDevice *dev, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *image,
                       SDL_GPUTextureFormat format, Uint32 w, Uint32 h, const char *path, Uint32 level = 0) {
    const SDL_PixelFormat pixels = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ? SDL_PIXELFORMAT_BGRA32
        : format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM ? SDL_PIXELFORMAT_RGBA32 : SDL_PIXELFORMAT_UNKNOWN;
    if (pixels == SDL_PIXELFORMAT_UNKNOWN) {
        SDL_CancelGPUCommandBuffer(cmd);
        return SDL_SetError("Home capture requires an 8-bit SDR target");
    }
    const Uint32 stride = (w + 63) & ~63u; // D3D12 copy rows are aligned to 256 bytes
    SDL_GPUTransferBufferCreateInfo info{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, stride * h * 4, 0};
    auto *download = SDL_CreateGPUTransferBuffer(dev, &info);
    if (!download) {
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }
    SDL_GPUTextureRegion from{image,level,0,0,0,0,w,h,1};
    SDL_GPUTextureTransferInfo to{download,0,stride,h};
    auto *copy = SDL_BeginGPUCopyPass(cmd);
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    bool saved = false;
    if (fence && SDL_WaitForGPUFences(dev, true, &fence, 1)) {
        if (void *data = SDL_MapGPUTransferBuffer(dev, download, false)) {
            if (auto *surface = SDL_CreateSurfaceFrom(int(w), int(h), pixels, data, int(stride * 4))) {
                saved = SDL_SaveBMP(surface, path);
                SDL_DestroySurface(surface);
            }
            SDL_UnmapGPUTransferBuffer(dev, download);
        }
    }
    if (fence) SDL_ReleaseGPUFence(dev, fence);
    SDL_ReleaseGPUTransferBuffer(dev, download);
    return saved;
}
#endif

// The sound board's two outputs (the YM3438, and the two MultiPCMs mixed) go
// to their own SDL audio streams at the chips' own rates; SDL resamples and
// mixes them on the device. The game advances on the display's clock and the
// device plays on its own, so a small speed trim on both streams holds the
// queue near kLatency instead of letting it drift into a gap or a backlog.
class Audio {
public:
    static constexpr double kLatency = 0.06; // seconds queued
    ~Audio() { close(); }

    bool open(double fm_rate, double pcm_rate) {
        dev_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
        if (!dev_) return false;
        fm_rate_ = int(fm_rate + 0.5);
        const SDL_AudioSpec fm{SDL_AUDIO_F32, 2, fm_rate_}, pcm{SDL_AUDIO_F32, 2, int(pcm_rate + 0.5)};
        fm_ = SDL_CreateAudioStream(&fm, nullptr);
        pcm_ = SDL_CreateAudioStream(&pcm, nullptr);
        if (!fm_ || !pcm_ || !SDL_BindAudioStream(dev_, fm_) || !SDL_BindAudioStream(dev_, pcm_)) {
            close(); return false;
        }
        return true;
    }
    // speed: the game's rate over the arcade's (Sync to display: 1.043 at 60
    // frames/s), so the sound keeps up with the game; the trim works around it.
    void push(snd::SoundBoard &sb, float gain, double speed = 1.0) {
        if (!fm_) return;
        const std::vector<float> fm = sb.take_fm(), pcm = sb.take_pcm();
        SDL_PutAudioStreamData(fm_, fm.data(), int(fm.size() * sizeof(float)));
        SDL_PutAudioStreamData(pcm_, pcm.data(), int(pcm.size() * sizeof(float)));
        const double queued = double(SDL_GetAudioStreamQueued(fm_)) / (8.0 * fm_rate_);
        if (queued > kLatency * 4) { // a stall (window drag, debugger): drop the backlog
            SDL_ClearAudioStream(fm_);
            SDL_ClearAudioStream(pcm_);
        }
        // Keep the usual trim through 120 ms. Slow devices can need more
        // than +0.5% to stop a gradual backlog reaching the stall reset.
        const double err = std::clamp((queued - kLatency) / kLatency, -1.0, 2.0);
        const float ratio = float(speed * (1.0 + 0.005 * err));
        SDL_SetAudioStreamFrequencyRatio(fm_, ratio);
        SDL_SetAudioStreamFrequencyRatio(pcm_, ratio);
        SDL_SetAudioStreamGain(fm_, gain);
        SDL_SetAudioStreamGain(pcm_, gain);
    }
    void clear() {
        if (fm_) SDL_ClearAudioStream(fm_);
        if (pcm_) SDL_ClearAudioStream(pcm_);
    }
    void close() {
        if (fm_) SDL_DestroyAudioStream(fm_);
        if (pcm_) SDL_DestroyAudioStream(pcm_);
        if (dev_) SDL_CloseAudioDevice(dev_);
        fm_ = pcm_ = nullptr;
        dev_ = 0;
    }

private:
    SDL_AudioDeviceID dev_ = 0;
    SDL_AudioStream *fm_ = nullptr, *pcm_ = nullptr;
    int fm_rate_ = 1;
};

// The launcher's link play status line.
std::string link_status(const rt::CommBoard *board, const rt::LinkTransport *link, const app::Config &cfg) {
    if (!cfg.link) return "coupÃ©";
    if (!board || !link) return "pas dÃ©marrÃ©";
    switch (board->link()) {
    case rt::CommBoard::Link::Off: return "actif (le jeu n'a pas lancÃ© la liaison : rÃ©gler LINK ID en mode test)";
    case rt::CommBoard::Link::Waiting: {
        // which half of the ring is missing
        std::string s = "en attente : ";
        s += link->tx_open() ? "borne suivante " + cfg.link_next + " jointe ; "
                             : "borne suivante " + cfg.link_next + " pas encore jointe (Ã©coute-t-elle sur ce port ?) ; ";
        s += link->rx_open() ? "une borne est connectÃ©e au port " + std::to_string(cfg.link_port)
                             : "aucune borne ne s'est encore connectÃ©e au port " + std::to_string(cfg.link_port);
        return s;
    }
    case rt::CommBoard::Link::Up:
        return "reliÃ© : borne " + std::to_string(board->id()) + " sur " + std::to_string(board->count());
    case rt::CommBoard::Link::Lost: return "perdu (rÃ©initialiser pour rÃ©essayer)";
    }
    return "";
}

std::string pref_file(const char *name) { return app::Config::pref_dir() + name; } // per ROM set and profile
template <typename C> void load_file(const std::string &path, C &into) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return;
    std::vector<uint8_t> d{std::istreambuf_iterator<char>(f), {}};
    if (d.size() == into.size()) std::copy(d.begin(), d.end(), into.begin());
}
template <typename C> void save_file(const std::string &path, const C &from) {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(from.data()), std::streamsize(from.size()));
}

int fail(const char *what) {
	char msg[4096];

    std::snprintf(
        msg,
        sizeof(msg),
        "%s failed: %s",
        what,
        SDL_GetError());

	SDL_Log("%s failed: %s", what, SDL_GetError());   // add this line
    std::fprintf(stderr, "daytona: %s: %s\n", what, SDL_GetError());
	SDL_ShowSimpleMessageBox(
	SDL_MESSAGEBOX_ERROR,
	"Daytona Error",
	msg,
	nullptr);
    return 1;
}

} // namespace

// Windows builds daytona as a GUI program, which has no console of its own:
// nothing it prints is seen. Started from a command window, attach to that
// window; otherwise write to daytona.log beside the settings.
void open_log() {
#ifdef _WIN32
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
        std::printf("\n");
        return;
    }
    const std::string log = pref_file("daytona.log");
    std::freopen(log.c_str(), "w", stdout);
    std::freopen(log.c_str(), "a", stderr);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
#endif
}

#include "app/local_pair.h"
#if defined(_WIN32) && !defined(M2_MOBILE)
#include "app/local_setup.h"
#endif
int main(int argc, char **argv) {
    std::string invitation_rom;
    std::string join_code;
    if (argc > 1 && !std::strcmp(argv[1], "--open-invitation")) {
        if (argc != 4) return 2;
        join_code = argv[3];
        if (join_code.ends_with('/')) join_code.pop_back();
        if (!join_code.starts_with("daytona-reborn://room/") || app::RelayBridge::room_of(join_code).empty()) return 2;
        const auto rom = std::filesystem::u8path(argv[2]);
        std::error_code error;
        if (!rom.is_absolute() || !std::filesystem::is_regular_file(rom, error)) return 3;
        std::filesystem::current_path(rom.parent_path().parent_path(), error);
        if (error) return 3;
        invitation_rom = argv[2];
        if (std::getenv("M2_NET_TEST")) app::Config::profile = "reseau-2";
        argc = 1; // The browser supplies only an invitation, never launcher options.
    }
    LocalPair pair;
#if defined(_WIN32) && !defined(M2_MOBILE)
    app::local::Setup local_setup;
#endif
    bool autostart = false;
    unsigned start_layout = 0;
#ifndef M2_MOBILE
    bool pc_home = std::strcmp(rt::rom_set_name(), "daytona") == 0;
#endif
    for (int i = 1; i < argc; i++) { // before anything reads or writes the data folder
        if (!std::strcmp(argv[i], "--profile") && i + 1 < argc) app::Config::profile = argv[++i];
        else if (!std::strcmp(argv[i], "--autostart")) autostart = true;
#ifndef M2_MOBILE
        else if (!std::strcmp(argv[i], "--arcade")) pc_home = false;
        else if (!std::strcmp(argv[i], "--start-solo") && i + 1 < argc) {
            const std::string_view value(argv[++i]);
            if (value.size() != 1 || unsigned(value.front() - '1') >= app::courses::count) {
                std::fprintf(stderr, "daytona: --start-solo expects a number from 1 to %u\n", app::courses::count);
                return 1;
            }
            start_layout = unsigned(value.front() - '1');
        }
#endif
    }
#ifndef M2_MOBILE
    pc_home &= !autostart;
    if (pc_home && app::Config::profile.empty()) app::Config::profile = "pc-solo";
#endif
    open_log();
    app::Config cfg;
    cfg.load();
    app::garage::chosen=cfg.garage_car;
#ifdef _WIN32
    // Sandbox advertises the host GPU, then Direct3D 12 hangs (0x887A0006)
    // before the menu. The software path reaches it. Chosen before the device
    // and the home demo; launcher.ini is left as the player saved it.
    if (app::windows_sandbox_session()) {
        cfg.session_software = true;
        std::printf("daytona: Windows Sandbox session uses the software renderer; saved profile stays %s\n",
                    cfg.renderer.c_str());
    }
#endif
    if (!invitation_rom.empty()) cfg.rom_path = invitation_rom;
    rt::PcSolo::game_length = unsigned(cfg.game_length);
#ifdef _WIN32
    // Take a copy before installing process-local scenery overrides. Each
    // subsequent race should derive its scenery from its own graphics preset.
    std::unique_ptr<SDL_Environment, decltype(&SDL_DestroyEnvironment)> race_environment(
        SDL_CreateEnvironment(true), SDL_DestroyEnvironment);
    const bool night_at_start = cfg.night_mode && !pair.seat && start_layout < 3;
    if (night_at_start) {
        _putenv_s("M2_NIGHTONA", "1");
        cfg.apply_night_graphics();
    }
#endif
    rua::load_choice(std::filesystem::u8path(app::Config::pref_dir()));
    app::i18n::set(cfg.language.empty() ? app::i18n::system_default() : cfg.language); // before the fonts
    app::i18n::translate = &app::i18n::tr; // controls and force feedback labels
    app::i18n::translate_logical = &app::i18n::logical; // pacing status, formatted in the launcher
    // Launcher enhancements the runtime reads from the environment once, on
    // first use; a variable the player set by hand wins.
    if (cfg.scenery_3d) {
        const auto enable = [](const char *name, const char *value = "1") {
            if (std::getenv(name)) return;
#ifdef _WIN32
            _putenv_s(name, value);
#else
            setenv(name, value, 0);
#endif
        };
        for (const char *name : {"M2_TREE_STAR", "M2_TREE_VOLUME", "M2_STAND_FILL", "M2_CANYON_FILL"})
            enable(name);
#ifdef _WIN32
        for (const char *name : {"M2_PALM_VOLUME", "M2_CANYON_ROCK_ABUTMENT", "M2_EXPERT_TOWER",
                                 "M2_EXPERT_PETALES_SOL", "M2_EXPERT_OMBRES_STATIQUES",
                                 "M2_EXPERT_SANS_COUCHES", "M2_EXPERT_PROFONDEUR_REELLE"})
            enable(name);
        enable("M2_EXPERT_CHERRIES", "light");
#endif
    }
    if (cfg.cars_near_model && !std::getenv("M2_CAR_NEAR_MODEL")) {
#ifdef _WIN32
        _putenv_s("M2_CAR_NEAR_MODEL", "1");
#else
        setenv("M2_CAR_NEAR_MODEL", "1", 0);
#endif
    }
    bool audio_timing_probe = false;
    uint64_t max_frames = 0;
    int window_width = 0, window_height = 0;
    bool requested_fullscreen = false;
#ifndef M2_MOBILE
    bool hdr10 = false;
    const char *raster_capture = nullptr;
    bool interpolate_poses = cfg.interpolate; // the launcher option, or --interpolate-poses
    bool interpolate_flag = false;           // --interpolate-poses given on the command line
    std::optional<float> hdr10_paper_white;
    const char *capture_home = nullptr;
    const char *present_trace_path = nullptr;
    const char *hardware_trace_path = nullptr;
    const char *input_script_path = nullptr;
    const char *input_trace_path = nullptr;
    const char *effective_input_trace_path = nullptr;
    const char *max_frames_text = nullptr;
    rt::SoloStartup solo_startup = rt::SoloStartup::Compatibility;
    std::optional<rt::StartRaceRequest> start_solo;
    std::optional<rt::RaceTransmission> solo_transmission;
    std::optional<rt::RaceMode> solo_mode;
#endif
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--rom") && i + 1 < argc) cfg.rom_path = argv[++i];
        else if (!std::strcmp(argv[i], "--gpu") && i + 1 < argc) cfg.gpu = argv[++i];
        else if (!std::strcmp(argv[i], "--audio")) {
            if (i + 1 == argc || (std::strcmp(argv[i + 1], "native") && std::strcmp(argv[i + 1], "reference"))) {
                std::fprintf(stderr, "daytona: --audio expects native or reference\n");
                return 1;
            }
            cfg.native_audio = !std::strcmp(argv[++i], "native");
        }
        else if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) {
            const char *value = argv[++i];
#ifndef M2_MOBILE
            max_frames_text = value;
#endif
            max_frames = std::strtoull(value, nullptr, 10);
        }
        else if (!std::strcmp(argv[i], "--window")) {
            if (i + 1 == argc || !app::panorama::parse_size(argv[++i], window_width, window_height)) {
                std::fprintf(stderr, "daytona: --window requires WxH (496..11520 x 360..4320, up to 33177600 pixels)\n");
                return 1;
            }
        }
#ifndef M2_MOBILE
        else if (!std::strcmp(argv[i], "--capture-home") && i + 1 < argc) capture_home = argv[++i];
        else if (!std::strcmp(argv[i], "--capture-raster")) {
            if (i + 1 >= argc) return 1;
            raster_capture = argv[++i];
        }
        else if (!std::strcmp(argv[i], "--trace-software-presents")) {
            if (i + 1 == argc) {
                std::fprintf(stderr, "daytona: --trace-software-presents requires a CSV path\n");
                return 1;
            }
            present_trace_path = argv[++i];
        }
        else if (!std::strcmp(argv[i], "--trace-hardware-presents")) {
            if (i + 1 == argc) {
                std::fprintf(stderr, "daytona: --trace-hardware-presents requires a CSV path\n");
                return 1;
            }
            hardware_trace_path = argv[++i];
        }
        else if (!std::strcmp(argv[i], "--inputs")) {
            if (input_script_path || i + 1 == argc || !argv[i + 1][0] || argv[i + 1][0] == '-') {
                std::fprintf(stderr, "daytona: --inputs expects one file\n");
                return 1;
            }
            input_script_path = argv[++i];
        }
        else if (!std::strcmp(argv[i], "--trace-player-inputs") ||
                 !std::strcmp(argv[i], "--trace-effective-inputs")) {
            const char *flag = argv[i];
            if (input_trace_path || effective_input_trace_path) {
                std::fprintf(stderr, "daytona: choose one input trace option once\n");
                return 1;
            }
            if (i + 1 == argc || !argv[i + 1][0] || argv[i + 1][0] == '-') {
                std::fprintf(stderr, "daytona: %s expects a file\n", flag);
                return 1;
            }
            if (!std::strcmp(flag, "--trace-effective-inputs")) effective_input_trace_path = argv[++i];
            else input_trace_path = argv[++i];
        }
        else if (!std::strcmp(argv[i], "--native-audio-timing-probe")) audio_timing_probe = true;
        else if (!std::strcmp(argv[i], "--hdr10")) hdr10 = true;
        else if (!std::strcmp(argv[i], "--interpolate-poses")) interpolate_poses = interpolate_flag = true;
        else if (!std::strcmp(argv[i], "--hdr10-paper-white")) {
            if (hdr10_paper_white || i + 1 == argc) {
                std::fprintf(stderr, "daytona: --hdr10-paper-white expects one value in (0, 10000] cd/m2\n");
                return 1;
            }
            hdr10_paper_white = app::parse_hdr10_paper_white(argv[++i]);
            if (!hdr10_paper_white) {
                std::fprintf(stderr, "daytona: --hdr10-paper-white expects a value in (0, 10000] cd/m2\n");
                return 1;
            }
        }
        else if (!std::strcmp(argv[i], "--direct-solo")) solo_startup = rt::SoloStartup::Direct;
        else if (!std::strcmp(argv[i], "--start-solo")) {
            if (i + 1 == argc) return 1;
            ++i; // validated before applying the night profile
            start_solo = rt::StartRaceRequest{rt::RaceCourse(app::courses::slot(start_layout))};
        }
        else if (!std::strcmp(argv[i], "--transmission")) {
            if (solo_transmission || i + 1 == argc ||
                !(solo_transmission = rt::parse_race_transmission(argv[i + 1]))) {
                std::fprintf(stderr, "daytona: --transmission expects automatic or manual once\n");
                return 1;
            }
            ++i;
        }
        else if (!std::strcmp(argv[i], "--race-mode")) {
            if (solo_mode || i + 1 == argc || !(solo_mode = rt::parse_race_mode(argv[i + 1]))) {
                std::fprintf(stderr, "daytona: --race-mode expects normal or time-attack once\n");
                return 1;
            }
            ++i;
        }
#endif
        else if (!std::strcmp(argv[i], "--fullscreen")) requested_fullscreen = true;
        else if (!std::strcmp(argv[i], "--autostart")) autostart = true;
        else if (!std::strcmp(argv[i], "--profile") && i + 1 < argc) ++i; // read above
        else if (!std::strcmp(argv[i], "--join") && i + 1 < argc) join_code = argv[++i];
        else if (!std::strncmp(argv[i], "daytona-reborn://", 17)) join_code = argv[i];
    }
    if (requested_fullscreen) cfg.fullscreen = true;
#if defined(_WIN32) && !defined(M2_MOBILE)
    else if (window_width && !pair.seat && !capture_home && !raster_capture &&
             !app::Config::profile.starts_with("assistance-") &&
             !app::Config::profile.starts_with("qa-assistance-")) cfg.fullscreen = false;
#endif

#ifndef M2_MOBILE
#ifdef _WIN32
    // Keep a command-line request distinct from the saved player setting.
    std::printf("daytona: hdr-profile pid=%lu saved=%d cli=%d\n",
                GetCurrentProcessId(), int(cfg.hdr10), int(hdr10));
#endif
    // The launcher's "Affichage HDR10" (hdr10=1), as --hdr10; captures stay SDR.
    if (cfg.hdr10 && cfg.uses_hardware_renderer() && !raster_capture && !capture_home) hdr10 = true;
    if (raster_capture && (!cfg.uses_hardware_renderer() || !start_solo || !max_frames ||
                           hdr10 || capture_home || hardware_trace_path || present_trace_path)) {
        std::fprintf(stderr, "daytona: raster capture requires hardware, SDR and a bounded solo race\n");
        return 1;
    }
    if (hdr10_paper_white && !hdr10) {
        std::fprintf(stderr, "daytona: --hdr10-paper-white requires --hdr10\n");
        return 1;
    }
    if (interpolate_poses && ((!pc_home && !pair.seat) || !cfg.uses_hardware_renderer() || cfg.draw_mode != 0)) {
        // The launcher option is simply not applied there; the flag is an error.
        if (!interpolate_flag) {
            std::fprintf(stderr, "daytona: smoothing needs PC mode, hardware rendering and draw mode 0; off\n");
            interpolate_poses = false;
        } else {
            std::fprintf(stderr, "daytona: --interpolate-poses requires PC mode, hardware rendering and draw mode 0\n");
            return 1;
        }
    }
    if (solo_transmission && !start_solo) {
        std::fprintf(stderr, "daytona: --transmission requires --start-solo\n");
        return 1;
    }
    if (solo_mode && !start_solo) {
        std::fprintf(stderr, "daytona: --race-mode requires --start-solo\n");
        return 1;
    }
    if (start_solo && (!pc_home || capture_home)) {
        std::fprintf(stderr, "daytona: --start-solo requires the Revision A PC home\n");
        return 1;
    }
    if (solo_transmission) start_solo->transmission = *solo_transmission;
    if (solo_mode) start_solo->mode = *solo_mode;
    std::unique_ptr<SoftwarePresentTrace> present_trace;
    std::unique_ptr<app::HardwarePresentTrace> hardware_trace;
    const char *const capture_trace_path = input_trace_path ? input_trace_path : effective_input_trace_path;
    if (audio_timing_probe || capture_trace_path || input_script_path) {
        const char *first = max_frames_text ? max_frames_text : "";
        const char *end = first + std::strlen(first);
        const auto parsed = std::from_chars(first, end, max_frames);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !max_frames) {
            std::fprintf(stderr, "daytona: a positive decimal --frames is required for this diagnostic\n");
            return 1;
        }
    }
    if (audio_timing_probe && (!pc_home || !start_solo || !max_frames || capture_home)) {
        std::fprintf(stderr, "daytona: audio timing probe requires PC solo and --frames\n");
        return 1;
    }
    if (capture_trace_path && (!pc_home || !start_solo || !max_frames || capture_home)) {
        std::fprintf(stderr, "daytona: input trace requires PC solo and --frames\n");
        return 1;
    }
    std::optional<tools::Script> input_script;
    if (input_script_path) {
        if (!start_solo) {
            std::fprintf(stderr, "daytona: --inputs requires PC solo and --frames\n");
            return 1;
        }
        try {
            input_script.emplace().load(input_script_path);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "daytona: input script: %s\n", e.what());
            return 1;
        }
    }
    std::optional<PlayerInputCapture> player_input_capture;
    if (hardware_trace_path &&
        (present_trace_path || !pc_home || !start_solo || !max_frames ||
         capture_home || !cfg.uses_hardware_renderer() || cfg.supersampling != 1)) {
        std::fprintf(stderr, "daytona: hardware present trace requires hardware renderer at 1x, "
                             "--start-solo and --frames\n");
        return 1;
    }
    uint64_t software_digest = 0;
    if (present_trace_path) {
        if (!pc_home || !start_solo || !max_frames || capture_home || cfg.uses_hardware_renderer()) {
            std::fprintf(stderr, "daytona: software present trace requires software renderer, "
                                 "--start-solo and --frames\n");
            return 1;
        }
        try {
            present_trace = std::make_unique<SoftwarePresentTrace>(present_trace_path);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "daytona: %s\n", e.what());
            return 1;
        }
    }
#endif

    // the name graphics overlays and drivers see (patches/sdl3: Vulkan's application name)
    SDL_SetAppMetadata("Daytona USA", nullptr, "daytona-recomp");
#ifdef M2_MOBILE
    // Mobile shells are landscape-only and always occupy the display.
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    cfg.fullscreen = true;
#endif
    if (!cfg.gpu.empty()) SDL_SetHint(SDL_HINT_GPU_DRIVER, cfg.gpu.c_str());
#if !defined(M2_MOBILE) && defined(_WIN32)
    if (hdr10 && cfg.gpu.empty()) SDL_SetHint(SDL_HINT_GPU_DRIVER, "direct3d12");
#endif
    if (cfg.legacy_logitech_wheels) { // before the joysticks start: SDL reads it when it finds the devices
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_LG4FF, "0");
        std::fprintf(stderr, "daytona: Logitech wheels through the system's driver\n");
    }
#if !defined(M2_MOBILE) && defined(_WIN32)
    // M2_JOYSTICK_DIRECTINPUT=0 (option, 28/11): no DirectInput devices. After
    // any device change (a wireless pad waking, a USB headset), SDL lists every
    // DirectInput device again on the main thread: a 142 ms frame at Expert
    // (PRECHAUFFAGE.md). XInput pads and the Logitech wheels through SDL's own
    // driver (the default, not the legacy option) stay; other DirectInput-only
    // wheels and their force feedback do not.
    if (const char *v = std::getenv("M2_JOYSTICK_DIRECTINPUT"); v && v[0] == '0') {
        if (cfg.legacy_logitech_wheels)
            std::fprintf(stderr, "daytona: M2_JOYSTICK_DIRECTINPUT=0 ignored: the legacy Logitech wheels need DirectInput\n");
        else
            SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "0");
    }
#endif
    if(pair.seat) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return fail("SDL_Init");
#ifndef M2_MOBILE
    if (!cfg.player.mute_key_loaded) cfg.player.default_mute_key();
#endif
    if (!SDL_InitSubSystem(SDL_INIT_HAPTIC)) std::fprintf(stderr, "daytona: no force feedback (%s)\n", SDL_GetError());
    Audio audio;
#ifndef M2_MOBILE
    app::LocalMusic local_music;
    app::FolderPlayer player;
    app::music_display::CassetteDeck deck;
    app::music_display::TapeShuffle tape_shuffle(SDL_GetPerformanceCounter());
    app::music_display::CassetteAudio deck_audio;
#endif
    app::NativeAudio<snd::NativeSoundEngine> native_audio;
    const bool audio_initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
    bool have_audio = false, native_active = false, native_fault = false;
    bool timed_audio_active = false;
    if (audio_initialized) std::printf("daytona: audio driver %s\n", SDL_GetCurrentAudioDriver());
    else std::fprintf(stderr, "daytona: no audio output (%s)\n", SDL_GetError());

    constexpr int W = rt::GameLoop::kWidth, H = rt::GameLoop::kHeight;
    const int kMaxW = W + 2 * rt::GameLoop::wide_margin(app::Config::kMaxAspect);
    int screen_w = W; // this frame's width: W, or wider with widescreen
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (cfg.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
#ifndef M2_MOBILE
#ifdef _WIN32
    const bool desktop_window = !pair.seat && !capture_home && !raster_capture && !app::test_display_wanted();
    const bool restore_panorama = desktop_window && !window_width && cfg.window_4k;
    if (desktop_window) app::panorama::configure_styles();
#endif
    if (pair.seat) flags |= SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (pc_home) {
        flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (!window_width) {
            window_width = 1440;
            window_height = 810;
        }
    }
    if (capture_home) {
        if (!pc_home) {
            std::fprintf(stderr, "daytona: --capture-home requires the Revision A PC home\n");
            return 1;
        }
        flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    }
#endif
#ifdef M2_GAME_VERSION
    // La version dans le titre de la fenetre aussi (07/12).
    const char *window_title = "Daytona USA - Daytona Reborn " M2_SHOWN_VERSION;
#else
    const char *window_title = "Daytona USA";
#endif
    const int created_w = window_width ? window_width : W * 2, created_h = window_height ? window_height : H * 2;
    SDL_Window *window = app::test_display_wanted()
        ? app::create_window_on_test_display(window_title, created_w, created_h, flags)
        : SDL_CreateWindow(window_title, created_w, created_h, flags);
    if (!window && app::test_display_wanted()) { // no message box: it would open on the primary display
        std::fprintf(stderr, "daytona: %s\n", SDL_GetError());
        return 1;
    }
    if (!window) return fail("SDL_CreateWindow");
    app::apply_fullscreen_mode(window, cfg.fullscreen_mode);
    pair.place(window);
#if defined(_WIN32) && !defined(M2_MOBILE)
    pair.register_view(window);
#endif
#if defined(_WIN32) && !defined(M2_MOBILE)
    if (desktop_window) {
        SDL_SetWindowHitTest(window, app::panorama::drag, nullptr);
        if (!cfg.fullscreen) {
            if (cfg.window_borderless) app::panorama::frame(window, cfg, true);
            if (restore_panorama && !app::panorama::preset(window, cfg, cfg.window_4k)) {
                SDL_Log("Panorama unavailable on this desktop, restoring a framed window");
                app::panorama::reset(window, cfg);
            }
        }
    }
#endif
    SDL_Log("SDL %d; compiled GPU backends: %d", SDL_GetVersion(), SDL_GetNumGPUDrivers());
    for (int i = 0; i < SDL_GetNumGPUDrivers(); ++i)
        SDL_Log("GPU backend: %s", SDL_GetGPUDriver(i));
    SDL_GPUDevice *dev = app::create_gpu_device();
    if (!dev && (!cfg.gpu.empty() || SDL_GetHint(SDL_HINT_GPU_DRIVER))) {
        // The chosen API is not available here (Vulkan on a Mac without MoltenVK): use the automatic choice.
        std::fprintf(stderr, "daytona: %s; falling back to automatic\n", SDL_GetError());
        SDL_ResetHint(SDL_HINT_GPU_DRIVER);
        cfg.gpu.clear();
        dev = app::create_gpu_device();
    }
    if (!dev) return fail("SDL_CreateGPUDevice");
    if (!SDL_ClaimWindowForGPUDevice(dev, window)) return fail("SDL_ClaimWindowForGPUDevice");
    if (const char *v = std::getenv("M2_FRAMES_IN_FLIGHT")) // experiment: 1 = each pass waits for the refresh
        SDL_SetGPUAllowedFramesInFlight(dev, Uint32(std::clamp(std::atoi(v), 1, 3)));
    std::printf("daytona: GPU driver %s\n", SDL_GetGPUDeviceDriver(dev));
#ifndef M2_MOBILE
    const float paper_white = hdr10_paper_white.value_or(app::kHdr10PaperWhiteNits);
    // Display curve: the launcher setting, or M2_DISPLAY_GAMMA (0 = the PC
    // sRGB curve, the reference; 2.0..2.8 = a CRT-like power law).
    float display_gamma = cfg.display_gamma;
    if (const char *v = std::getenv("M2_DISPLAY_GAMMA"); v && *v) {
        const float g = std::strtof(v, nullptr);
        display_gamma = std::isfinite(g) && g >= 2.0f ? std::min(g, 2.8f) : 0.0f;
    }
    float display_saturation = cfg.display_saturation;
    if (const char *v = std::getenv("M2_DISPLAY_SATURATION"); v && *v) {
        const float s = std::strtof(v, nullptr);
        display_saturation = std::isfinite(s) ? std::clamp(s, 0.5f, 1.5f) : 1.0f;
    }
    const bool display_adjusted = display_gamma > 0.0f || std::fabs(display_saturation - 1.0f) > 0.004f;
    app::Hdr10Present hdr_present(dev, paper_white, display_gamma, false, display_saturation);
    bool hdr_active = false;
    const char *gpu_driver = SDL_GetGPUDeviceDriver(dev);
    // The same curve without HDR10: a last pass into the SDR swapchain.
    app::Hdr10Present sdr_curve(dev, 0.0f, display_gamma, true, display_saturation);
#if !defined(M2_NVAPP_SCRIPT)
    vibrance::open(dev,std::filesystem::u8path(app::Config::pref_dir()));
#endif
    // The native slider must work immediately, including when the user starts at 0.
#ifdef M2_MAGPIE
    constexpr bool native_curve = true;
#else
    constexpr bool native_curve = false;
#endif
    const bool sdr_curve_available = (native_curve || display_adjusted || vibrance::available) && gpu_driver && std::strcmp(gpu_driver, "direct3d12") == 0 &&
                                 SDL_GetGPUSwapchainTextureFormat(dev, window) == app::Hdr10Present::scene_format &&
                                 sdr_curve.init();
    // M2_MIRE=FILE.bmp: show a colour test pattern instead of the game, through
    // the same display passes (curve, saturation, HDR10), to measure a capture chain.
    Uint32 mire_w = 0, mire_h = 0;
    SDL_GPUTexture *mire = nullptr;
    if (const char *path = std::getenv("M2_MIRE"); path && *path) {
        mire = load_bmp_texture(dev, path, mire_w, mire_h);
        if (!mire) SDL_Log("Test pattern %s not loaded: %s", path, SDL_GetError());
    }
    if (display_adjusted)
        std::printf("daytona: display curve gamma %.2f (0 = sRGB), saturation %.2f (%s)\n", display_gamma,
                    display_saturation, sdr_curve_available ? "SDR pass ready" : "SDR pass unavailable; HDR10 only");
    // HDR10 follows the launcher's box while the game runs (Direct3D 12 only).
    const bool hdr_capable = !capture_home && !raster_capture && gpu_driver &&
                             std::strcmp(gpu_driver, "direct3d12") == 0;
    bool follow_hdr = hdr10 && hdr_capable;
    bool hdr_cfg_seen = cfg.hdr10;
    std::string hdr_reason = hdr10 && !hdr_capable ? "needs Direct3D 12" : "";
    auto update_hdr_output = [&](const char *event, bool window_hdr_changed = false) {
        const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
        const SDL_PropertiesID props = display ? SDL_GetDisplayProperties(display) : 0;
        bool display_hdr = props &&
            SDL_GetBooleanProperty(props, SDL_PROP_DISPLAY_HDR_ENABLED_BOOLEAN, false);
        const char *hdr_source = "SDL display";
        // SDL updates the window property before sending an HDR-state event.
        // On a display move, the window property may still describe the old display.
        if (window_hdr_changed) {
            const auto window_props = SDL_GetWindowProperties(window);
            if (SDL_HasProperty(window_props, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN)) {
                display_hdr = SDL_GetBooleanProperty(window_props,
                    SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, display_hdr);
                hdr_source = "SDL window";
            }
        }
#ifdef DAYTONA_HAS_WINDOWS_COLOR_MODE
        // SDL's display-level property can retain the startup value on Windows.
        if (follow_hdr) {
            if (const auto windows_hdr = windows_display_hdr(props)) {
                display_hdr = *windows_hdr;
                hdr_source = "DisplayConfig";
            }
        }
#endif
        const bool supported = follow_hdr && SDL_WindowSupportsGPUSwapchainComposition(
            dev, window, SDL_GPU_SWAPCHAINCOMPOSITION_HDR10_ST2084);
        const auto choice = app::choose_hdr10(follow_hdr, supported, display_hdr, gpu_driver);
        hdr_reason = hdr10 && !hdr_capable ? "needs Direct3D 12" : choice.reason;
        const bool want_hdr = choice.composition == app::Hdr10Composition::Hdr10St2084;
        if (want_hdr && !hdr_active && !hdr_present.init()) {
            SDL_Log("HDR10 compose setup failed, using SDR: %s", SDL_GetError());
            hdr_present.reset();
        } else if (want_hdr != hdr_active) {
            const auto composition = want_hdr ? SDL_GPU_SWAPCHAINCOMPOSITION_HDR10_ST2084
                                              : SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
            const auto expected_format = want_hdr ? app::Hdr10Present::output_format
                                                  : app::Hdr10Present::scene_format;
            if (!SDL_SetGPUSwapchainParameters(dev, window, composition, SDL_GPU_PRESENTMODE_VSYNC) ||
                SDL_GetGPUSwapchainTextureFormat(dev, window) != expected_format) {
                SDL_Log("HDR10 swapchain transition failed, restoring SDR: %s", SDL_GetError());
                // D3D12 can destroy the previous swapchain before a failed recreation.
                SDL_ReleaseWindowFromGPUDevice(dev, window);
                if (!SDL_ClaimWindowForGPUDevice(dev, window) ||
                    SDL_GetGPUSwapchainTextureFormat(dev, window) != app::Hdr10Present::scene_format)
                    return false;
                hdr_active = false;
            } else {
                hdr_active = want_hdr;
            }
            if (!hdr_active) hdr_present.reset();
        }
        if (pair.seat &&
            SDL_WindowSupportsGPUPresentMode(dev,window,SDL_GPU_PRESENTMODE_IMMEDIATE)) {
            const auto comp=hdr_active?SDL_GPU_SWAPCHAINCOMPOSITION_HDR10_ST2084:SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
            if(!SDL_SetGPUSwapchainParameters(dev,window,comp,SDL_GPU_PRESENTMODE_IMMEDIATE)) return false;
        }
        const char *name = display ? SDL_GetDisplayName(display) : nullptr;
        const auto format = SDL_GetGPUSwapchainTextureFormat(dev, window);
        std::printf("daytona: %s, display %s id %u, display HDR %s, active output %s (%s), "
                    "swapchain SDL_GPUTextureFormat=%u%s, HDR state source %s\n",
                    event, name ? name : "unknown", static_cast<unsigned>(display),
                    display_hdr ? "on" : "off", hdr_active ? "HDR10_ST2084" : "SDR", hdr_reason.c_str(),
                    static_cast<unsigned>(format),
                    format == app::Hdr10Present::output_format ? " (R10G10B10A2_UNORM)" : "",
                    hdr_source);
        return true;
    };
    if (hdr10 && !capture_home && !hdr_capable)
        std::printf("daytona: HDR10 requested, but the GPU driver is %s: SDR (Direct3D 12 needed)\n",
                    gpu_driver ? gpu_driver : "unknown");
    if (hdr10 && hdr_capable) {
        SDL_SyncWindow(window);
        if (!update_hdr_output("HDR10 startup")) return fail("restore SDR swapchain");
        std::printf("daytona: HDR10 paper white %.5g cd/m2\n", paper_white);
    } else if (!capture_home && !raster_capture) {
        std::printf("daytona: HDR10 startup, active output SDR (%s)\n",
                    hdr10 ? "needs Direct3D 12" : "not requested");
    }
#endif

    // Dear ImGui on SDL3 + SDL_GPU (its shaders ship precompiled for every backend)
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
#ifdef SDL_PLATFORM_IOS
    // UIKit reports logical points; the SDL backend handles Retina framebuffer
    // scaling. Applying the display scale here again makes controls oversized.
    ImGui::GetStyle().FontSizeBase = 17.0f;
    ImGui::GetStyle().FramePadding = ImVec2(8, 6);
    ImGui::GetStyle().ScrollbarSize = 20.0f;
#else
    ImGui::GetStyle().ScaleAllSizes(SDL_GetWindowDisplayScale(window));
#endif
    ImGui_ImplSDL3_InitForSDLGPU(window);
    ImGui_ImplSDLGPU3_InitInfo ii;
    ii.Device = dev;
    ii.ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(dev, window);
#ifndef M2_MOBILE
    if (hdr_active) ii.ColorTargetFormat = app::Hdr10Present::scene_format;
#endif
    ImGui_ImplSDLGPU3_Init(&ii);

#ifndef M2_MOBILE
    app::HomeMenu home_menu;
    if (pc_home || pair.seat) {
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        home_menu.init();
        if(capture_home && std::getenv("RUA_GARAGE_PREVIEW")) home_menu.open_garage(cfg.garage_car);
        home_menu.set_cars(app::load_car_model(app::Config::pref_dir() + "voitures.bin"));
        if (const char *base = SDL_GetBasePath()) // the added layouts, from their installed files
            for (unsigned i = 3; i < app::courses::count; ++i)
                home_menu.set_course_map(i, app::read_course_map(std::filesystem::u8path(base) / "courses" / ("cs" + std::to_string(i)) / "main_data.bin"));
        if (start_solo) home_menu.select(*start_solo, start_layout);
    } else {
        ImGui::GetIO().Fonts->AddFontDefaultVector(); // the launcher's, with the other scripts merged in
        app::i18n::add_fonts();
    }
#ifndef M2_MOBILE
    app::music_display::add_marker_font();
#endif
    bool settings = false, pc_race = false, local_menu = false;
    bool solo = false;
    std::string home_message;
    uint64_t reveal_at = 0;
    SDL_GPUTexture *capture_image = nullptr;
    int capture_status = 0;
    if (capture_home) {
        const SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_2D, ii.ColorTargetFormat,
            SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, Uint32(window_width), Uint32(window_height),
            1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
        capture_image = SDL_CreateGPUTexture(dev, &info);
        if (!capture_image) {
            SDL_Log("Home capture setup failed: %s", SDL_GetError());
            capture_status = 1;
        }
    }
#endif

    // Hardware renderer (launcher > Renderer): the 3D on the GPU. If it cannot
    // start here, the software renderer is used and the launcher says why.
    app::GpuRenderer gpu;
    gpu.request_glass(cfg.glass_reflections, cfg.glass_cabin);
    if (!gpu.init(dev, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM))
        std::fprintf(stderr, "daytona: hardware renderer unavailable: %s\n", gpu.error().c_str());
#ifndef M2_MOBILE
    // Halos et eclats des feux, de nuit seulement (Direct3D 12, rendu materiel).
    app::NightGlow night_glow;
    nightona::dim = float(cfg.night_dim) * 0.01f;
    if (gpu.ok() && cfg.uses_hardware_renderer()) { // by day too: the home's demo can turn to night
        const char *driver = SDL_GetGPUDeviceDriver(dev);
        if (driver && std::strcmp(driver, "direct3d12") == 0 && night_glow.init(dev, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM))
            std::printf("daytona: night glow ready (halo %d%%, star %d%%)\n", cfg.night_glow, cfg.night_star);
    }
#endif
    // The experimental ray-tracing options are both off by
    // default. M2_DXR_SCENE=1 builds the frame's acceleration structure after
    // each hardware render (nothing reads it; the image is unchanged).
    // M2_DXR_SHADOWS=1 also casts sun shadows on the native-resolution path:
    // the frame is drawn in its own command buffer, submitted, the DXR pass
    // runs on the same queue, then the frame is multiplied by its light.
    // M2_DXR_SUN=x,y,z replaces the game's light vector (camera space),
    // M2_DXR_STRENGTH the light left in shadow (0.6). The GPU time is
    // reported at exit, where it is released before SDL destroys the device
    // (and unloads d3d12.dll: releasing after that crashed).
    app::DxrScene dxr_scene;
    std::vector<float> dxr_triangles;
    bool dxr_shadows = false;
    constexpr int kShadowTopMargin = 384; // Geo::set_top_margin, pixels above full-screen viewports
    float dxr_strength = 0.6f;
    std::array<float, 3> dxr_sun_override{};
    // sky light: its share of the light (M2_DXR_SKY, 0..1) and reach (M2_DXR_SKY_RADIUS)
    float dxr_sky = cfg.sky_light ? 0.45f : 0.0f, dxr_sky_radius = 3.0f;
    // the sun's disc, degrees across (the real one 0.53: slightly soft edges; M2_DXR_SUN_SIZE)
    float dxr_sun_size = 0.53f;
    // light shafts: sunlit air between shadows (M2_DXR_SHAFTS strength, 0 = off,
    // M2_DXR_SHAFT_DIST how far the eye ray is marched, camera units)
    static const bool shelter_air = [] {
        const char *mode = std::getenv("M2_CANYON_PHYSICAL_AIR");
        return !mode || std::strcmp(mode, "shelter") == 0;
    }();
    float dxr_shafts = 0.2f, dxr_shaft_dist = 60.0f; // with the shadows; 0.8, then 0.4 until 24/11: a veil that moved with the car; weighted by the angle to the sun
    int dxr_sun_height = cfg.sun_height; // degrees, 0 = the game's own (M2_DXR_SUN_HEIGHT overrides)
    bool dxr_sun_fixed = false;
    const char *dxr_scene_env = std::getenv("M2_DXR_SCENE");
    const char *dxr_shadows_env = std::getenv("M2_DXR_SHADOWS");
    // the launcher's "Ombres du soleil" (sun_shadows), unless the variable says otherwise
    const bool dxr_shadows_wanted = dxr_shadows_env ? dxr_shadows_env[0] == '1' : cfg.sun_shadows;
#ifdef M2_RAY_TRACING
    const bool dxr_wanted = (dxr_scene_env && dxr_scene_env[0] == '1') || dxr_shadows_wanted;
#else
    const bool dxr_wanted = false; // built without ray tracing (CMake M2_RAY_TRACING)
    (void)dxr_scene_env;
#endif
    if (dxr_wanted && gpu.ok() && cfg.uses_hardware_renderer()) {
        if (dxr_scene.init(dev)) {
            gpu.collect_triangles(&dxr_triangles);
            dxr_shadows = dxr_shadows_wanted && gpu.enable_shadows();
            rt::Geo::imported_shadow_mesh = dxr_shadows && !std::getenv("RUA_DC_OLD_SHADOWS");
            if (const char *v = std::getenv("M2_DXR_SUN_SIZE")) dxr_sun_size = std::clamp(float(std::atof(v)), 0.0f, 10.0f);
            if (const char *v = std::getenv("M2_DXR_SKY")) dxr_sky = std::clamp(float(std::atof(v)), 0.0f, 1.0f);
            if (const char *v = std::getenv("M2_DXR_SKY_RADIUS")) dxr_sky_radius = std::max(float(std::atof(v)), 0.1f);
            if (const char *v = std::getenv("M2_DXR_SHAFTS")) dxr_shafts = std::clamp(float(std::atof(v)), 0.0f, 1.0f);
            if (const char *v = std::getenv("M2_DXR_SHAFT_DIST")) dxr_shaft_dist = std::max(float(std::atof(v)), 1.0f);
            if (const char *v = std::getenv("M2_DXR_SUN_HEIGHT")) dxr_sun_height = std::clamp(std::atoi(v), 0, 89);
            if (const char *v = std::getenv("M2_DXR_STRENGTH")) dxr_strength = std::clamp(float(std::atof(v)), 0.0f, 1.0f);
            if (const char *v = std::getenv("M2_DXR_SUN"))
                dxr_sun_fixed = std::sscanf(v, "%f,%f,%f", &dxr_sun_override[0], &dxr_sun_override[1],
                                            &dxr_sun_override[2]) == 3;
            std::printf("daytona: DXR scene on (ray tracing tier 1.1), shadows %s\n", dxr_shadows ? "on" : "off");
            // The driver's ray-tracing start-up, paid here while loading rather
            // than at the first 3D frame (a ~70 ms freeze at the start, GELS.md
            // 27/11). M2_DXR_WARMUP=0 leaves it to the first frame (comparisons).
            const char *warm_env = std::getenv("M2_DXR_WARMUP");
            if (!(warm_env && warm_env[0] == '0')) {
                const double warm_ms = dxr_scene.warm_up();
                std::printf("daytona: DXR warm-up %.1f ms\n", warm_ms);
                if (const char *path = std::getenv("M2_DXR_SCENE_REPORT"); path && *path)
                    if (std::FILE *f = std::fopen(path, "a")) {
                        std::fprintf(f, "daytona: DXR warm-up %.1f ms\n", warm_ms);
                        std::fclose(f);
                    }
            }
        } else {
            std::fprintf(stderr, "daytona: DXR scene unavailable: %s\n", dxr_scene.error().c_str());
        }
    }
#ifndef M2_MOBILE
    if (hardware_trace_path) {
        if (!gpu.ok()) return 1;
        try {
            hardware_trace = std::make_unique<app::HardwarePresentTrace>(dev, Uint32(kMaxW), H, hardware_trace_path);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "daytona: %s\n", e.what());
            return 1;
        }
    }
#endif

    SDL_GPUTextureCreateInfo ti{};
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM; // the screen's 0xAARRGGBB words, little-endian
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET; // the hardware renderer draws into it
    ti.width = kMaxW; // the widest screen (widescreen); each frame uses its own width
    ti.height = H;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    SDL_GPUTexture *screen = SDL_CreateGPUTexture(dev, &ti);
#ifndef M2_MOBILE
    SDL_GPUTexture *raster_target = nullptr;
    Uint32 raster_width = 0, raster_height = 0, raster_scale = 1;
    bool raster_reported = false;
    bool raster_captured = false;
#endif
    SDL_GPUTransferBufferCreateInfo tbi{};
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = Uint32(kMaxW) * H * 4;
    SDL_GPUTransferBuffer *upload = SDL_CreateGPUTransferBuffer(dev, &tbi);
    if (!screen || !upload) return fail("SDL_CreateGPUTexture");
    // The hardware renderer at a higher internal resolution (launcher >
    // Super sampling) draws into its own texture, made when the scale changes,
    // with mip levels: the window shows the level nearest its size, so a
    // frame bigger than the window is averaged down (supersampled).
    SDL_GPUTexture *hires = nullptr;
    int hires_scale = 1, hires_levels = 1;
    SDL_GPUTexture *shown = screen; // the last frame's texture, and its scale
    int shown_scale = 1;

    app::Launcher launcher(cfg, window);
    launcher.billboard().set_eyes(app::load_beginner_eyes(app::Config::pref_dir() + "panneau.bin"));
#ifndef M2_MOBILE
    if (pc_home) launcher.set_fonts(home_menu.display_font(), home_menu.body_font()); // the settings in the home's type
    SDL_GPUTexture *hud_preview = nullptr;
    if (const char *dir = SDL_GetBasePath()) {
        const auto path = std::filesystem::path(dir) / "hud-preview.bmp";
        std::error_code ec;
        if (std::filesystem::is_regular_file(path, ec)) {
            Uint32 preview_w = 0, preview_h = 0;
            hud_preview = load_bmp_texture(dev, path.string().c_str(), preview_w, preview_h);
            launcher.set_hud_preview(hud_preview);
        }
    }
#endif
#ifndef M2_MOBILE
    // The home's channel logo: the billboard's own animation (rua-96.bin next
    // to the game, 96 frames of 256 x 256 with their mipmaps), the first
    // level of each frame in a 10 x 10 grid
    SDL_GPUTexture *home_logo = nullptr;
    if (const char *dir = SDL_GetBasePath()) {
        size_t size = 0;
        void *bytes = SDL_LoadFile((std::string(dir) + "rua-96.bin").c_str(), &size);
        constexpr Uint32 side = 256, frames = 96, columns = 10, mip_texels = 87381;
        if (bytes && size == size_t(frames) * mip_texels * 4) {
            const Uint32 aw = side * columns, ah = side * ((frames + columns - 1) / columns);
            const SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                SDL_GPU_TEXTUREUSAGE_SAMPLER, aw, ah, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
            home_logo = SDL_CreateGPUTexture(dev, &info);
            SDL_GPUTransferBufferCreateInfo tb{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, aw * ah * 4, 0};
            SDL_GPUTransferBuffer *upload = home_logo ? SDL_CreateGPUTransferBuffer(dev, &tb) : nullptr;
            bool ok = false;
            if (upload) {
                if (auto *dst = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(dev, upload, false))) {
                    std::memset(dst, 0, size_t(aw) * ah * 4);
                    for (Uint32 f = 0; f < frames; ++f) {
                        const Uint8 *src = static_cast<const Uint8 *>(bytes) + size_t(f) * mip_texels * 4;
                        const Uint32 x0 = (f % columns) * side, y0 = (f / columns) * side;
                        for (Uint32 y = 0; y < side; ++y)
                            std::memcpy(dst + (size_t(y0 + y) * aw + x0) * 4, src + size_t(y) * side * 4, side * 4);
                    }
                    SDL_UnmapGPUTransferBuffer(dev, upload);
                    if (SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev)) {
                        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
                        const SDL_GPUTextureTransferInfo from{upload, 0, aw, ah};
                        SDL_GPUTextureRegion to{};
                        to.texture = home_logo;
                        to.w = aw, to.h = ah, to.d = 1;
                        SDL_UploadToGPUTexture(copy, &from, &to, false);
                        SDL_EndGPUCopyPass(copy);
                        ok = SDL_SubmitGPUCommandBuffer(cmd);
                    }
                }
                SDL_ReleaseGPUTransferBuffer(dev, upload);
            }
            if (!ok && home_logo) SDL_ReleaseGPUTexture(dev, home_logo), home_logo = nullptr;
            if (home_logo) {
                home_menu.set_logo((ImTextureID)(intptr_t)home_logo, int(frames), int(columns));
                launcher.billboard().set_logo((ImTextureID)(intptr_t)home_logo, int(frames), int(columns));
            }
        }
        SDL_free(bytes);
    }
    app::WheelScreen wheel_screen; // the home's wheel preview; the Wheels page is the launcher's
#endif
    app::ForceFeedback ffb; // the drive board on the steering device
    // Network game in a star (app/hub_link.h): the host relays the ring;
    // declared before the game, which holds it as its link.
    std::unique_ptr<app::HubLink> hub;
    bool hub_in_game = false; // the running game is linked through the hub
    bool hub_launched = false; // this party's game was started (once)
    // The network race (protocol 2, runtime/net_cabinet.h). Its screens are
    // ours: the arcade's own link and selection screens pass behind.
    std::unique_ptr<rt::NetCabinet> hub_net;
    uint32_t hub_round = 0; // the last race of this party (NetCabinet's number; 0 when no party)
    rt::NetOpponents hub_opponents;
    std::optional<rt::PcSolo> hub_menu; // Start, course and gearbox, pressed for the player
    enum class HubRace { None, Starting, Racing, Over } hub_race_state = HubRace::None;
    uint64_t hub_over_at = 0;
#ifdef M2_GAME_VERSION
    static const std::string kGameVersion = M2_GAME_VERSION;
#else
    static const std::string kGameVersion = "dev";
#endif
    std::string party_code; // the host's, computed once (again with the public address)
    std::unique_ptr<app::PortMapper> port_mapper; // the host's port on the router (UPnP)
    bool party_code_public = false;
    std::unique_ptr<app::RelayBridge> relay; // the Internet relay (relais/), when one is set
    std::string join_text;                   // the code a guest joined with: names the relay room
    bool invite_on_host = false;
    bool open_discord_after_post = false;
    bool whatsapp_on_host = false, whatsapp_failed = false;
    bool relay_joined = false;               // the guest's HubLink goes through the relay
    std::unique_ptr<rt::LinkTransport> link; // link play (declared first: outlives the game, which holds it)
    std::unique_ptr<rt::GameLoop> game;
    bool pose_session = false, last_render_was_pose = false;
    uint64_t pose_interval_ns = 0;
    double pose_lag_mean = 0, pose_lag_dev = 0; // snapshot availability after its due instant, ns
    double pose_sample_ns = 0;          // the drawn instant, on its own steady clock
    double pose_shown_ns = 0, pose_shown_lead = 0; // when the pass will be shown (fixed refresh)
    uint64_t pose_presentations = 0, pose_fallbacks = 0;
    struct PoseReport { // printed at exit: how often smoothing gave up for the latest tick
        const uint64_t &total, &fallbacks;
        ~PoseReport() {
            if (total) std::printf("daytona: smoothing fell back to the latest tick on %llu of %llu presentations\n",
                                   (unsigned long long)fallbacks, (unsigned long long)total);
            std::fflush(stdout);
        }
    } pose_report{pose_presentations, pose_fallbacks};
    bool pose_discontinuity = true;
    // This belongs to the loaded game, never to the next selection in Pause.
    std::string nv_prefix;
    const auto nv_file = [&](const char *name) { return app::Config::pref_dir() + nv_prefix + name; };
    // One backup RAM per race length: on a GAME MODE change the guest resets
    // every course's best times to its defaults (0x2270d0), so each length
    // keeps its own records. Normal keeps the original file name.
    const auto backup_file = [&](unsigned length) {
        return nv_file(length == 1 ? "backup_ram-grand-prix.bin" : length == 2 ? "backup_ram-endurance.bin" : "backup_ram.bin");
    };
    unsigned nv_length = rt::PcSolo::game_length; // the length of the running game's backup RAM
    auto save_nv = [&] {
        if (!game) return;
        save_file(nv_file("ioboard_eeprom.bin"), game->board().io().eeprom);
        save_file(backup_file(nv_length), game->board().backup_ram());
    };
    app::CarSource car_source; // until the home has its two cars
    auto start_game = [&](bool solo_mode = false, unsigned extra_id = 0) {
        save_nv();
        pose_session = last_render_was_pose = false;
        pose_sample_ns = pose_shown_ns = pose_shown_lead = 0;
        pose_discontinuity = true;
        ffb.reset(); // a new game: the drive board as at power-on
        native_audio.close(); // joins callback before replacing its ROMs/engine
#ifndef M2_MOBILE
        deck_audio.close();
        deck={};
        player.sync(false, true, 0.f);
        local_music.reset();
#endif
        audio.close();
        game.reset();
        nv_prefix = extra_id ? "cs" + std::to_string(extra_id) + "-" : "";
        link.reset();
        if (hub_net) hub_round = std::max(hub_round, hub_net->round());
        hub_net.reset();
        hub_race_state = HubRace::None;
        hub_in_game = false;
        have_audio = false;
        native_fault = false;
        const bool hub_race = hub && hub->state() == app::HubLink::State::Started && !solo_mode;
        if (hub_race) rt::PcSolo::game_length = hub->game_length(); // the host's race length, everywhere
        timed_audio_active = audio_timing_probe && solo_mode;
        native_active = pair.seat <= 1 && (cfg.native_audio || timed_audio_active);
        try {
            auto images = rt::import_rom_set(cfg.rom_path);
#ifndef M2_MOBILE
            if (!extra_id && !(home_menu.has_cars() && launcher.billboard().has_eyes())) car_source = app::CarSource(images.polygons, images.textures, images.main_data); // read once the game has loaded its textures
            if (!extra_id) // the circuits in relief on the home, drawn from the player's own ROM
                for (unsigned i = 0; i < 3; ++i) // their records: Three Seven, Seaside, Dinosaur
                    if (!home_menu.has_course_map(i)) home_menu.set_course_map(i, app::read_course_map(images.main_data, i ? 3 - i : 0));
#endif
#ifdef M2_EXTRA_COURSES
            if (extra_id) {
                const char *base = SDL_GetBasePath();
                if (!base || !solo_mode || pair.seat || hub_race)
                    throw std::runtime_error("Additional layouts require local solo play");
                app::courses::load(images, std::filesystem::u8path(base) / "courses", extra_id);
                std::printf("daytona: solo layout %u %s, direct start\n", extra_id + 1, app::courses::all[extra_id].title);
            }
#endif
            if (native_active) {
                if (!audio_initialized) throw std::runtime_error("Native audio needs an available audio device.");
                auto engine = std::make_unique<snd::NativeSoundEngine>(std::move(images.sound_program),
                    std::move(images.pcm1), std::move(images.pcm2),
                    timed_audio_active ? snd::NativeSoundEngine::Timing::SerializedUart
                                       : snd::NativeSoundEngine::Timing::Immediate);
                constexpr uint64_t kProbeLeadSamples = 2048;
                const bool opened = timed_audio_active ? native_audio.open_timed(std::move(engine), kProbeLeadSamples)
                                                       : native_audio.open(std::move(engine));
                if (!opened)
                    throw std::runtime_error(std::string("Cannot open native audio: ") + SDL_GetError());
                native_audio.volume(cfg.volume);
                native_audio.volumes(cfg.music_volume, cfg.effects_volume);
                native_audio.mute(cfg.mute || (pair.seat && !pair.raced));
            } else if (audio_initialized && pair.seat <= 1) {
                have_audio = audio.open(snd::SoundBoard::kYmClock / 144.0, snd::SoundBoard::kPcmClock / 224.0);
                if (!have_audio) std::fprintf(stderr, "daytona: reference audio unavailable (%s)\n", SDL_GetError());
            }
            game = std::make_unique<rt::GameLoop>(std::move(images), !native_active && pair.seat <= 1);
            game->set_imported_course(extra_id != 0);
            // cars pushed by others stay out of the walls (M2_WALL_GUARD=0: the arcade's own pushes)
            if (const char *e = std::getenv("M2_WALL_GUARD"); !(e && *e == '0')) game->board().guard_walls = true; if (const char *e = std::getenv("M2_PIN_ROLL"); !(e && *e == '0')) game->board().roll_pinned = true;
            if (!extra_id && rt::Geo::scenery_course() >= 3) rt::Geo::set_scenery_course(-1);
            if (timed_audio_active) std::printf("daytona: experimental UART audio timing probe\n");
            std::printf("daytona: audio backend %s\n", native_active
                ? "native (experimental, 48000 Hz device clock; no reference sound board)" : "reference");
            load_file(nv_file("ioboard_eeprom.bin"), game->board().io().eeprom);
            nv_length = std::min(rt::PcSolo::game_length, 2u);
            const std::string backup_path = backup_file(nv_length);
            // a length's first race starts from the Normal file (bookkeeping);
            // the guest then sets that length's default records once
            load_file(std::filesystem::exists(std::filesystem::u8path(backup_path)) ? backup_path : backup_file(0),
                      game->board().backup_ram());
            if (hub_race) { // network game: LINK ID and car number from the seat, no test mode
                rt::PcSolo::configure(game->board(), unsigned(hub->seat()));
                if (hub->setup().ring) game->board().set_link(hub.get(), cfg.link_framesync); // the arcade's own exchange
                else {
                    hub_net = std::make_unique<rt::NetCabinet>(*hub, hub->seat(), hub->players(),
                                                               [] { return double(SDL_GetTicksNS()) / 1e6; }, hub_round);
                    hub_opponents = {};
                    hub_opponents.share_rolls = game->board().roll_pinned;
                    hub_menu.emplace(rt::RaceCourse(std::min<int>(hub->setup().course, 2)),
                                     launcher.party_manual() ? rt::RaceTransmission::Manual : rt::RaceTransmission::Automatic);
                    game->board().set_cabinet(hub_net.get());
                    hub_net->race_shown = [&game] { return rt::PcSolo::in_race(game->board()); };
                    hub_net->keep_off_walls = [&game](const float (&said)[3], uint16_t said_yaw, float (&shown)[3], uint16_t shown_yaw) {
                        if (!game->board().guard_walls) return;
                        const auto wall = [&game](float x, float y, float z) { return game->board().wall_at(x, y, z); };
                        const auto d = rt::wall_guard::aside(wall, {said[0], said[1], said[2], said_yaw}, {shown[0], shown[1], shown[2], shown_yaw});
                        shown[0] += d.x, shown[2] += d.z;
                    };
                    // the computer cars drive as in a solo race (M2_LINK_TRAFFIC=0: as linked cabinets)
                    if (const char *e = std::getenv("M2_LINK_TRAFFIC"); !(e && *e == '0')) game->board().solo_traffic = true;
                    // and wear their solo liveries (M2_LINK_LIVERY=0: all pink, as linked cabinets)
                    if (const char *e = std::getenv("M2_LINK_LIVERY"); !(e && *e == '0')) game->board().solo_liveries = true;
                    hub_race_state = HubRace::Starting;
#ifndef M2_MOBILE
                    rua::beginner = hub->setup().course == 0;
                    rt::Geo::set_scenery_course(hub->setup().course);
                    home_menu.select({rt::RaceCourse(std::min<int>(hub->setup().course, 2)),
                                      launcher.party_manual() ? rt::RaceTransmission::Manual : rt::RaceTransmission::Automatic,
                                      rt::RaceMode::Normal});
#endif
                }
                hub_in_game = true;
                std::printf("daytona: network game, cabinet %d of %d\n", hub->seat(), hub->players());
            } else if (cfg.link && !solo_mode
#ifndef M2_MOBILE
                       && !pc_home
#endif
            ) { // link play: the communication board on TCP
#ifdef _WIN32
                if (pair.seat) {
                    rt::PcSolo::configure(game->board(), unsigned(pair.seat));
                    link = std::make_unique<LocalCable>(std::getenv("DAYTONA_LOCAL_SESSION"),pair.seat,pair.seats,pair.route.active());
                    std::printf("daytona: local arcade link, player %d\n",pair.seat);
                } else
#endif
                {
                    rt::PcSolo::apply_game_length(game->board()); // the same race length on every cabinet
                    auto tcp = std::make_unique<app::TcpLink>(uint16_t(cfg.link_port),cfg.link_next);
                    if(!tcp->error().empty()) throw std::runtime_error("Link play: "+tcp->error());
                    link = std::move(tcp);
                }
                game->board().set_link(link.get(),cfg.link_framesync);
            }
            launcher.set_error("");
            return true;
        } catch (const std::exception &e) {
            native_audio.close();
            audio.close();
            game.reset();
            link.reset();
            launcher.set_error(e.what());
            return false;
        }
    };

    bool in_launcher = true, running = true, have_frame = false, new_frame = false;
    bool home_attract_failed = false; // the home's live background could not start: keep the drawn scene
#ifndef M2_MOBILE
    if (capture_status) running = false;
#endif
    bool cursor_hidden = false; // the launcher's "Hide mouse cursor in game", in effect now
    int reported_hardware = -1; // the renderer last reported (-1: none yet)
    // Skip launcher (saved) or --autostart: straight into the game when the ROM
    // set checks out; otherwise the launcher shows, with the reason.
#ifndef M2_MOBILE
    if (!pc_home)
#endif
        if ((autostart || cfg.skip_launcher) && launcher.rom_ok() && start_game()) in_launcher = false;
#ifndef M2_MOBILE
    auto begin_solo = [&](rt::StartRaceRequest request) {
        if (!rt::valid_course(request.course) || !rt::valid_transmission(request.transmission)) {
            home_message = "ParamÃ¨tres de course invalides.";
            return false;
        }
        if (!launcher.rom_ok()) {
            home_message = "Choisis une archive Daytona Revision A valide dans RÃ©glages.";
            return false;
        }
        // start_game replaces the old session even if loading fails. Once that
        // destructive attempt begins, Resume must not refer to the old race.
        // Keep it available when the earlier ROM preflight alone fails.
        solo = pc_race = have_frame = false;
        const unsigned extra_id = app::courses::extra(home_menu.layout()) ? home_menu.layout() : 0;
        if (!start_game(true, extra_id)) {
            home_message = launcher.error();
            return false;
        }
        const auto accepted = game->request_race(request, extra_id ? rt::SoloStartup::Direct : solo_startup);
        rua::beginner = !extra_id && request.course == rt::RaceCourse::Beginner;
        rt::Geo::set_scenery_course(int(home_menu.layout()));
        // Expert solo, native panoramas. Keep the car until the nose exits the viewport.
        // 100 selects the existing wide car list at the unmodified 210-unit focus.
        if (!extra_id && request.course == rt::RaceCourse::Expert &&
            (cfg.aspect == "21:9" || cfg.aspect == "32:9" || cfg.aspect == "48:9") &&
            cfg.uses_hardware_renderer() && !cfg.night_mode)
            game->board().set_canyon_lens(100);
        if (!extra_id && request.course == rt::RaceCourse::Advanced && cfg.aspect == "21:9" &&
            cfg.uses_hardware_renderer() && !cfg.hdr10 && !cfg.night_mode) {
            if (const char *lens = std::getenv("M2_PRIVATE_CANYON_LENS")) {
                const int percent = !std::strcmp(lens,"95") ? 95 : !std::strcmp(lens,"100") ? 100 :
                                    !std::strcmp(lens,"105") ? 105 : 0;
                if (percent) game->board().set_canyon_lens(percent);
            }
        }
        if (accepted != rt::RaceStartResult::Accepted) {
            // No accepted PC session: the diagnostic launcher must not resume
            // this fresh game either. Close audio before discarding its owner.
            native_audio.close();
            audio.close();
            game.reset();
            link.reset();
            have_audio = false;
            home_message = "La demande de course a Ã©tÃ© refusÃ©e.";
            return false;
        }
        solo = true;
        pc_race = have_frame = false;
        in_launcher = false;
        home_message.clear();
        return true;
    };
    if (capture_trace_path) {
        try {
            player_input_capture.emplace(capture_trace_path);
        } catch (const std::exception &error) {
            std::fprintf(stderr, "%s\n", error.what());
            capture_status = 1;
            running = false;
        }
    }
    bool start_solo_ok = !start_solo;
    int replay_lap = -1;
    if (running && start_solo && !begin_solo(*start_solo)) {
        std::fprintf(stderr, "daytona: %s\n", home_message.c_str());
        running = false;
    }
#endif
    // our screen covers the arcade's: before the network race and after it
    const auto hub_hidden = [&] { return hub_race_state == HubRace::Starting || hub_race_state == HubRace::Over; };
    auto arcade_music_volume = [&] {
#ifndef M2_MOBILE
        if (player.active() || local_music.playing()) return 0.f;
#endif
        return cfg.music_volume;
    };
    auto sync_native_audio = [&] {
#ifndef M2_MOBILE
        snd::enable_race_calls(cfg.race_announcements || std::strcmp(rt::rom_set_name(), "daytona") != 0);
#endif
        if (native_fault) in_launcher = true;
#ifndef M2_MOBILE
        if (audio_initialized && std::strcmp(rt::rom_set_name(), "daytona") == 0) {
            const bool race = game && !solo && !hub_hidden() &&
                (pc_race || (pair.seat && pair.raced) || (!pc_home && rt::PcSolo::in_race(game->board())));
            const float gain = cfg.mute || solo || hub_hidden() || (pair.seat && !pair.raced)
                ? 0.f : cfg.volume * cfg.music_volume;
            if (launcher.refresh_music()) player.close();
            player.configure(cfg.player.enabled, cfg.player.folder(cfg.music_directory));
            player.loops(cfg.player.loops);
            launcher.preview_tick();
            player.sync(race, in_launcher || local_menu || !running, gain, cfg.player.mode);
            if (in_launcher && cfg.player.enabled) {
                const auto status = player.status();
                launcher.set_song_count(status.scanned ? status.count : -1);
                home_menu.set_song_count(status.scanned ? status.count : -1);
            }
            local_music.configure(cfg.music_version, cfg.music_directory, cfg.original_track);
            if (in_launcher) launcher.set_circuit_track_count(local_music.circuit_track_count());
            local_music.sync(game && !in_launcher && running && !player.active(), gain);
        }
#endif
        if (!native_audio.available()) return;
        native_audio.volume(
#ifndef M2_MOBILE
            solo || hub_hidden() ? 0.f :
#endif
            cfg.volume);
        native_audio.volumes(arcade_music_volume(), cfg.effects_volume);
        native_audio.mute(cfg.mute || (pair.seat && !pair.raced));
        if (in_launcher || !running) {
            if (!native_audio.pause() && timed_audio_active) {
                launcher.set_error(std::string("Timed native audio pause failed: ") + SDL_GetError());
                native_fault = true;
            }
        } else if (!native_audio.resume()) {
            launcher.set_error(std::string("Native audio resume failed; reset the game: ") + SDL_GetError());
            in_launcher = native_fault = true;
            native_audio.pause();
        }
    };
    sync_native_audio();
#ifndef M2_MOBILE
    app::MusicKeys music_keys;
    auto music_press = [&](SDL_Scancode key, bool native) {
        if (!running || in_launcher || local_menu || solo || hub_hidden() ||
            SDL_GetKeyboardFocus()!=window || (SDL_GetModState() & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI)))
            return false;
        if (!music_keys.press(key,native,SDL_GetTicks(),player,cfg.player,cfg.controls,cfg.music_volume))
            return false;
        deck.wake = true;
        return true;
    };
#ifdef _WIN32
    app::MusicWindowCommands media_commands(
        static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr)),
        [&](SDL_Scancode key) { return music_press(key,true); });
#endif
#endif
    pair.setup(cfg.controls);
    app::Devices devices; // the gamepad and every joystick (wheels, pedals, shifters)
    // Frame pacing (launcher > Display; app/pacing.h): the arcade's speed on
    // the wall clock unless a setting syncs to the display or holds frames for VRR.
    static_assert(app::kArcadeFrameHz == kArcadeHz);
    auto display_refresh = [&] {
        const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        if (!mode) return 0.0;
        if (mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0)
            return double(mode->refresh_rate_numerator) / mode->refresh_rate_denominator;
        return double(mode->refresh_rate);
    };
    app::Pacer pacer;
    pacer.set(app::Pacing{}, SDL_GetTicksNS());
    rt::TestHold test_hold; // the launcher's "Hold Test button"
#ifdef M2_MOBILE
    // Preserve startup detection for a controller paired before launching.
    int pad_count = 0;
    SDL_JoystickID *pads = SDL_GetGamepads(&pad_count);
    if (pads && pad_count > 0) devices.add_pad(SDL_OpenGamepad(pads[0]));
    SDL_free(pads);
#endif

#ifdef M2_MOBILE
    app::TouchControls touch;
    SDL_Rect touch_area{};
    int touch_width = 0, touch_height = 0;
#endif
#ifndef M2_MOBILE
    bool ffb_focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    // Use the same decision for focus events and for the motor update.
    // Never keep an effect alive on an unknown or external foreground window.
    auto force_enabled = [&]() {
        if (!running || in_launcher || solo) return false;
        const auto flags = SDL_GetWindowFlags(window);
        const bool focused = ffb_focused && (flags & SDL_WINDOW_INPUT_FOCUS);
#ifdef _WIN32
        if (pair.route.active()) {
            const bool visible = !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
            const bool linked = link && link->rx_open() && link->tx_open();
            return pair.route.allow_force(pair.raced && !pair.finished && linked,
                                          pair.local_foreground(focused), local_menu, visible);
        }
#endif
        return focused;
    };
#endif
    // The network game's machine goes: a cabinet out of the ring leaves the
    // others' boards on their communication error screen for good (09/12).
    auto end_network_game = [&] {
        if (hub_in_game && game) {
            save_nv();
            native_audio.close();
            audio.close();
            game.reset();
            link.reset();
            have_audio = false;
            have_frame = false;
        }
        if (hub_net) hub_round = std::max(hub_round, hub_net->round());
        hub_net.reset();
        hub_race_state = HubRace::None;
        hub_in_game = false;
    };
    auto leave_party = [&] {
        invite_on_host = false;
        open_discord_after_post = false;
        whatsapp_on_host = whatsapp_failed = false;
        end_network_game();
        hub_in_game = hub_launched = false;
        hub.reset();
        hub_round = 0;
        // after the hub: its connections close first. A relay that does not answer
        // takes seconds to let go: not on the menu's thread
        if (relay) std::thread([r = std::move(relay)] {}).detach();
        join_text.clear();
        relay_joined = false;
        party_code.clear();
        party_code_public = false;
        // the router's answer may still be on its way: let it go and close
        // the port on its own thread, not the menu's
        if (port_mapper) std::thread([m = std::move(port_mapper)] {}).detach();
        rt::PcSolo::game_length = unsigned(cfg.game_length);
    };
    // M2_RELAY_ONLY=1 (tests): no address is tried, the guest goes through the relay
    // even when the host is on the same PC
    const bool relay_only = std::getenv("M2_RELAY_ONLY") != nullptr;
    const auto join_party = [&](const std::string &code) {
        return app::HubLink::join(relay_only ? std::string("127.0.0.1:1") : code, kGameVersion);
    };
    if (!join_code.empty()) {
        launcher.set_join_code(join_code);
        hub = join_party(join_code);
        join_text = join_code;
        if (join_code.starts_with("daytona-reborn://")) launcher.open_invitation_lobby();
        else launcher.open(app::Launcher::PageNetwork);
#ifndef M2_MOBILE
        settings = true;
#endif
        in_launcher = true;
    }
#ifndef M2_MOBILE
    const auto net_test = app::NetTest::from_environment(!join_code.empty());
    const uint64_t net_test_start = SDL_GetTicksNS();
#endif
#ifndef M2_MOBILE
    app::FrameCounter frame_counter;
    unsigned long long counted_frame = 0;
#endif
#ifdef M2_MAGPIE
    // A recovery profile must remain usable even if the saved filter is broken.
    // A direct race launch can block event processing during the initial track
    // upload. Let the game present the first playable frame before capture.
    app::magpie::FeedPacer magpie_feed;
    bool magpie_ready = !start_solo;
    int native_grade = 0;
    const bool allow_magpie = pc_home && !pair.seat && !capture_home && !raster_capture && !cfg.session_software &&
                              !app::Config::profile.starts_with("assistance-") &&
                              !app::Config::profile.starts_with("qa-assistance-");
    if (capture_home && std::getenv("RUA_DISPLAY_PREVIEW")) {
        launcher.open(app::Launcher::PageDisplay);
        in_launcher = settings = true;
    }
#endif
    while (running) {
#ifdef M2_MAGPIE
        if (pc_race) magpie_ready=true;
        int magpie_mode = allow_magpie && magpie_ready ? cfg.magpie_mode : 0;
        // One colour owner. Render locally even when Magpie is absent. A confirmed
        // external filter wins, and a pending query never enables the local pass.
        const bool native_path = allow_magpie && (hdr_active || sdr_curve_available);
        const bool want_color = native_path && cfg.native_vibrance > 0;
        const bool focused = (SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS)!=0;
        const bool color_ok = app::nvfilter::local_allowed(want_color && focused);
        const bool wait_for_grade = !focused || app::nvfilter::ui.child ||
            (!app::nvfilter::local_confirmed && app::nvfilter::ui.local_probe_pending());
        if (app::magpie::status()==app::magpie::Status::Original && want_color && wait_for_grade)
            magpie_mode=0;
        const int next_grade = color_ok ? cfg.native_vibrance : 0;
        if (next_grade != native_grade) {
            native_grade = next_grade;
            hdr_present.set_native_grade(native_grade);
            sdr_curve.set_native_grade(native_grade);
            std::printf("daytona: native grade=%d HDR=%d NVIDIA status=%d\n",
                        native_grade, int(hdr_active), app::nvfilter::ui.observed);
        }
        launcher.set_native_grade(native_path ? native_grade : -1);
        app::magpie::update(magpie_mode, cfg.magpie_preserve_color, dev, window, cfg.uses_hardware_renderer());
#endif
#ifndef M2_MOBILE
        const bool sdr_curve_ready = sdr_curve_available && (display_adjusted || vibrance::available
#ifdef M2_MAGPIE
                                                             || native_grade > 0
#endif
                                                             );
#endif
        gpu.set_glass_levels(cfg.glass_cabin, cfg.glass_opacity);
#ifdef M2_DISC_SCRIPT
        app::course_import::poll(window);
#endif
#ifndef M2_MOBILE
        if (net_test) {
            const double s = double(SDL_GetTicksNS() - net_test_start) / 1e9;
            using S = app::HubLink::State;
            if (!net_test->guest && !net_test->hosted && s > 3) {
                net_test->hosted = true;
                launcher.open(app::Launcher::PageNetwork);
                in_launcher = settings = true;
                launcher.ask_party(app::Launcher::PartyRequest::Host);
            }
            if (hub && hub->state() == S::Lobby) {
                if (hub->is_host()) launcher.set_party_choice(net_test->length, 0, false);
                hub->set_ready(true);
                if (hub->players() < net_test->players || net_test->lobby_since < 0) net_test->lobby_since = s;
                if (hub->is_host() && net_test->races < 2 && s > net_test->lobby_since + 8) launcher.ask_party(app::Launcher::PartyRequest::Start);
            } else net_test->lobby_since = -1;
            const bool racing = hub_race_state == HubRace::Racing;
            if (racing && net_test->race_since < 0) net_test->race_since = s, ++net_test->races, net_test->pilot = {};
            if (!racing) net_test->race_since = -1;
            if (s > net_test->end || (net_test->leave && racing && net_test->races == net_test->leave_race && s > net_test->race_since + net_test->leave))
                running = false;
        }
#endif
        { // the network game: requests from the Network page, the hub's news
            std::string code;
            const auto request = launcher.take_party_request(code);
            const auto invite_whatsapp = [&](const std::string &url) {
                std::string message = TXL("Viens courir avec moi sur Daytona Reborn !");
#ifdef M2_GAME_VERSION
                message += "\n" + app::with_version(TXL("Il te faut le jeu installé, dans la même version que moi : %s"), M2_SHOWN_VERSION);
#endif
                bool opened = false;
#ifdef _WIN32
                // The installed application registers its own address; without it Windows
                // would offer the Store, so the web page is used instead.
                if (RegGetValueW(HKEY_CLASSES_ROOT, L"whatsapp", L"URL Protocol", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
                    opened = SDL_OpenURL(app::whatsapp_url(message, url, true).c_str());
#endif
                whatsapp_failed = !opened && !SDL_OpenURL(app::whatsapp_url(message, url, false).c_str());
            };
            switch (request) {
            case app::Launcher::PartyRequest::HostAndInvite:
            case app::Launcher::PartyRequest::HostAndInviteWhatsApp:
            case app::Launcher::PartyRequest::Host:
                leave_party();
                invite_on_host = request == app::Launcher::PartyRequest::HostAndInvite;
                whatsapp_on_host = request == app::Launcher::PartyRequest::HostAndInviteWhatsApp;
                hub = app::HubLink::host(uint16_t(cfg.link_port), kGameVersion, uint8_t(std::min(rt::PcSolo::game_length, 2u)));
                if (hub->state() != app::HubLink::State::Failed) {
                    party_code = hub->code();
                    port_mapper = std::make_unique<app::PortMapper>(hub->port(), app::HubLink::local_ipv4());
#ifndef M2_MOBILE
                    launcher.set_party_choice(cfg.game_length, int(home_menu.request().course),
                                              home_menu.request().transmission == rt::RaceTransmission::Manual);
#endif
                }
                break;
            case app::Launcher::PartyRequest::Join:
                leave_party();
                hub = join_party(code);
                join_text = code;
#ifndef M2_MOBILE
                launcher.set_party_choice(0, 0, home_menu.request().transmission == rt::RaceTransmission::Manual);
#endif
                break;
            case app::Launcher::PartyRequest::InviteDiscord:
                if (relay && hub && hub->is_host() && hub->state() == app::HubLink::State::Lobby) {
                    open_discord_after_post = true;
                    relay->announce(unsigned(launcher.party_course()));
                }
                break;
            case app::Launcher::PartyRequest::InviteWhatsApp:
                if (relay && hub && hub->is_host() && hub->state() == app::HubLink::State::Lobby)
                    if (const auto invite = relay->invitation(); !invite.url.empty()) invite_whatsapp(invite.url);
                break;
            case app::Launcher::PartyRequest::ToggleReady:
                if (hub) hub->set_ready(!hub->ready());
                break;
            case app::Launcher::PartyRequest::Start:
                if (hub) hub->start();
                break;
            case app::Launcher::PartyRequest::Leave:
                leave_party();
                if (launcher.in_invitation_lobby()) {
                    launcher.leave();
#ifndef M2_MOBILE
                    settings = false;
#endif
                }
                break;
            default: break;
            }
            if (hub) {
                hub->poll();
                if (hub->is_host() && hub->state() == app::HubLink::State::Lobby) {
                    // M2_NET_RING=1: the arcade's own exchange (a cable or a local network only)
                    static const bool ring = std::getenv("M2_NET_RING") != nullptr;
                    hub->set_setup({uint8_t(launcher.party_length()), uint8_t(launcher.party_course()), ring});
                }
                // everyone has finished: back to the lobby together
                if (hub_net && hub->is_host() && hub->state() == app::HubLink::State::Started &&
                    (hub_net->lost() || (hub_race_state == HubRace::Over && hub_net->finished() == hub_net->present())))
                    hub->regroup();
                // the host is gone: this race ends here, then the party does
                if (hub_net && hub->host_left() && hub_race_state != HubRace::Racing) hub->end_alone();
                // a guest no address reached: through the relay, if one is set
                if (!hub->is_host() && !relay_joined && hub->state() == app::HubLink::State::Failed &&
                    !cfg.relay_url.empty()) {
                    if (!relay) {
                        const std::string room = app::RelayBridge::room_of(join_text);
                        if (!room.empty()) relay = app::RelayBridge::guest(cfg.relay_url, room, cfg.relay_frames);
                    } else if (relay->state() == app::RelayBridge::State::Ready) {
                        hub = app::HubLink::join("127.0.0.1:" + std::to_string(relay->local_port()), kGameVersion);
                        relay_joined = true;
                    }
                }
                if (hub->state() == app::HubLink::State::Started && !hub_launched) {
                    if (start_game()) {
                        SDL_FlashWindow(window, SDL_FLASH_BRIEFLY);
#ifdef _WIN32
                        if (!cfg.mute && cfg.volume > 0 && cfg.effects_volume > 0) MessageBeep(MB_OK);
#endif
                        hub_launched = true;
                        in_launcher = false, have_frame = false;
#ifndef M2_MOBILE
                        if (settings) launcher.leave(), settings = false;
#endif
                    } else leave_party();
                } else if (hub_in_game && (hub->state() == app::HubLink::State::Lost || hub->state() == app::HubLink::State::Lobby ||
                                           hub->state() == app::HubLink::State::Failed || (hub_net && hub_net->lost()))) {
                    // Lobby: the race is over and the host brought everyone back
                    if (hub->state() == app::HubLink::State::Lobby) hub_launched = false;
                    // someone left: back to the Network page, which says who;
                    // Leave there lets the party go
                    end_network_game();
                    rt::PcSolo::game_length = unsigned(cfg.game_length); // the host's race length was for that game
                    solo = pc_race = false;
                    in_launcher = true;
#ifndef M2_MOBILE
                    if (join_text.starts_with("daytona-reborn://")) launcher.open_invitation_lobby();
                    else launcher.open(app::Launcher::PageNetwork);
                    settings = true;
#endif
                } else if (hub_launched && !hub_in_game && hub->state() == app::HubLink::State::Started)
                    leave_party(); // a solo race replaced the network game
            }
            app::Launcher::Party party;
            if (hub) {
                using S = app::HubLink::State;
                party.lobby = hub->state() == S::Lobby;
                if (relay && hub->is_host()) relay->set_lobby_open(party.lobby && hub->players() < app::HubLink::kMaxCabinets);
                party.players = hub->players(), party.length = hub->setup().length, party.course = hub->setup().course;
                if (relay && relay->state() == app::RelayBridge::State::Ready && hub->is_host() && party.lobby) {
                    const auto invite = relay->invitation();
                    party.invite_url = invite.url;
#ifndef M2_MOBILE
                    if (net_test) net_test->invitation(invite.url);
#endif
                    using A = app::RelayBridge::Announcement;
                    party.can_announce = invite.discord && (invite.status == A::Available || invite.status == A::Failed);
                    if (invite_on_host && invite.discord && invite.status == A::Available) {
                        invite_on_host = false;
                        open_discord_after_post = true;
                        relay->announce(unsigned(launcher.party_course()));
                    } else if (invite_on_host && !invite.discord) {
                        party.invite_status = TX("Annonce Discord indisponible. Partagez le code ou le lien.");
                    }
                    if (whatsapp_on_host && !invite.url.empty()) {
                        whatsapp_on_host = false;
                        invite_whatsapp(invite.url);
                    }
                    if (invite.status == A::Failed) party.invite_status = TX("Envoi impossible. Réessayez ou copiez le lien.");
                    if (invite.status == A::Sending) party.invite_status = TX("Envoi sur Discord…");
                    if (invite.status == A::Published) {
                        party.invite_status = TX("Invitation publiée sur Discord.");
                        if (open_discord_after_post) {
                            auto base = invite.url.substr(0, invite.url.find("/join/"));
                            SDL_OpenURL((base + "/community").c_str());
                            open_discord_after_post = false;
                        }
                    }
                    if (whatsapp_failed) party.invite_status = TX("WhatsApp ne s’est pas ouvert. Copiez le lien.");
                }
                party.relay_ready = relay && relay->state() == app::RelayBridge::State::Ready;
                party.mode = hub->is_host() ? app::Launcher::Party::Host : app::Launcher::Party::Guest;
                if (port_mapper && hub->is_host() && hub->state() != S::Failed) {
                    using R = app::upnp::Result;
                    const R r = port_mapper->result();
                    const int port = port_mapper->port();
                    if (r.state == R::Mapped && !party_code_public) {
                        party_code = hub->code(r.public_ip); // guests outside the house can use it too
                        party_code_public = true;
                    }
                    const std::string ip = std::to_string(r.public_ip >> 24) + "." + std::to_string((r.public_ip >> 16) & 255) +
                                           "." + std::to_string((r.public_ip >> 8) & 255) + "." + std::to_string(r.public_ip & 255);
                    switch (r.state) {
                    case R::Pending: party.internet = TX("Internet : ouverture du port sur la box..."); break;
                    case R::Mapped:
                        party.internet = TXF("Internet : port %d ouvert sur la box (adresse publique %s). Le code marche aussi hors de chez vous.",
                                             port, ip.c_str());
                        break;
                    case R::NoRouter:
                        party.internet = TXF("Internet : la box n'a pas répondu (UPnP désactivé ?). Pour des joueurs hors de chez vous, ouvrez le port TCP %d vers ce PC dans les réglages de la box.", port);
                        party.internet_failed = true;
                        break;
                    case R::Refused:
                        party.internet = TXF("Internet : la box a refusé d'ouvrir le port. Ouvrez le port TCP %d vers ce PC dans les réglages de la box.", port);
                        party.internet_failed = true;
                        break;
                    case R::NotPublic:
                        party.internet = TX("Internet : la box n'a pas d'adresse publique (partagée par l'opérateur). Seuls les joueurs de votre réseau peuvent rejoindre.");
                        party.internet_failed = true;
                        break;
                    }
                    // the relay once the router answered: the long code names its room,
                    // with the public address or else a random tag
                    if (!relay && !cfg.relay_url.empty() && r.state != R::Pending) {
                        if (!party_code_public) {
                            std::random_device rd;
                            party_code = hub->code(0xF0000000u | (uint32_t(rd()) & 0x0FFFFFFFu));
                        }
                        relay = app::RelayBridge::host(cfg.relay_url, app::RelayBridge::room_of(party_code), hub->port(),
                                                       cfg.relay_frames);
                    }
                }
                // with a relay, the code waits for it (its room is in the code)
                party.code = cfg.relay_url.empty() || relay ? party_code : std::string();
                if (relay) {
                    using B = app::RelayBridge::State;
                    switch (relay->state()) {
                    case B::Connecting: party.relay = TX("Relais Internet : connexion..."); break;
                    case B::Ready:
                        party.relay = hub->is_host()
                            ? TX("Relais Internet : prêt. Les joueurs hors de chez vous passent par lui si besoin.")
                            : TX("Partie rejointe par le relais Internet.");
                        break;
                    case B::Failed:
                    case B::Closed:
                        party.relay = TX(relay->error().c_str());
                        party.relay_failed = true;
                        break;
                    }
                } else if (hub->is_host() && !cfg.relay_url.empty() && hub->state() != S::Failed)
                    party.relay = TX("Relais Internet : en attente de la box...");
#ifndef M2_MOBILE
                if (net_test && party.relay_ready) net_test->code(party.code);
#endif
                const rt::CommBoard *board = hub_in_game && game ? game->board().comm_board() : nullptr;
                switch (hub->state()) {
                case S::Connecting: party.status = TX("Connexion à l'hôte..."); break;
                case S::Lobby:
                    party.status = hub->is_host()
                        ? TXF("En attente de joueurs : %d/%d", hub->players(), app::HubLink::kMaxCabinets)
                        : TXF("Dans la partie : %d joueurs. L'hôte lance la course.", hub->players());
                    party.ready = hub->ready();
                    party.ready_count = hub->ready_count();
                    party.can_start = hub->can_start();
                    break;
                case S::Started:
                    party.status = board && board->link() == rt::CommBoard::Link::Up
                        ? TXF("Relié : borne %d sur %d", board->id(), board->count())
                        : TXF("Borne %d sur %d : liaison en cours...", hub->seat(), hub->players());
                    break;
                case S::Rejected:
                case S::Lost:
                case S::Failed:
                    party.failed = true;
                    party.status = hub->host_version().empty()
                        ? std::string(TX(hub->error().c_str()))
                        : TXF("Versions du jeu différentes : l'hôte a la %s, vous la %s.", hub->host_version().c_str(), kGameVersion.c_str());
                    break;
                }
                // a guest on its way through the relay
                if (!hub->is_host() && !relay_joined && hub->state() == S::Failed && relay) {
                    if (relay->state() == app::RelayBridge::State::Failed || relay->state() == app::RelayBridge::State::Closed)
                        party.status = TX(relay->error().c_str());
                    else party.status = TX("Passage par le relais Internet..."), party.failed = false;
                    party.relay.clear();
                }
            }
            launcher.set_party(std::move(party));
        }
#ifndef M2_MOBILE
        auto cancel_start = [&] {
            if (game) game->cancel_race_start();
            solo = false;
            pc_race = false;
            in_launcher = true;
            have_frame = false;
        };
#endif
#ifdef M2_MOBILE
        int tw = 0, th = 0;
        SDL_GetWindowSize(window, &tw, &th);
        SDL_Rect area{0, 0, tw, th};
        SDL_GetWindowSafeArea(window, &area);
        if (tw != touch_width || th != touch_height || area.x != touch_area.x || area.y != touch_area.y ||
            area.w != touch_area.w || area.h != touch_area.h) {
            touch.layout(float(area.x), float(area.y), float(area.w), float(area.h));
            touch_area = area; touch_width = tw; touch_height = th;
        }
        if (in_launcher) touch.clear();
#endif
#ifndef M2_MOBILE
        const char *hdr_output_event = nullptr;
        bool hdr_window_changed = false;
#endif
        {
            // The input chain's trace (app/controls.h): M2_INPUT_TRACE=FILE, or
            // the launcher's checkbox into daytona.log. The bindings as read
            // back from launcher.ini open it, and again whenever it starts.
            static std::FILE *trace_file = [] {
                const char *p = std::getenv("M2_INPUT_TRACE");
                return p && *p ? std::fopen(p, "a") : nullptr;
            }();
            std::FILE *want = trace_file ? trace_file : cfg.input_log ? stderr : nullptr;
            if (want != cfg.controls.trace) {
                cfg.controls.trace = want;
                if (want) cfg.controls.log_bindings(want, devices);
            }
            cfg.controls.trace_frame = game ? game->frames() : 0;
        }
#ifdef M2_MAGPIE
        // Sleep before pumping events to sample the most recent steering.
        const bool pace_magpie = app::magpie::FeedPacer::enabled(
            cfg.magpie_pacing, magpie_mode, app::magpie::status(),
            game && (solo || pc_race) && !in_launcher && !hub_in_game && !pair.seat);
        magpie_feed.tick(pace_magpie, [] { return SDL_GetTicksNS(); },
                         [](uint64_t ns) { SDL_DelayPrecise(ns); });
#endif
        const double refresh = display_refresh();
        pair.pace(refresh, interpolate_poses);
        pair.pass_start=SDL_GetTicksNS();
        SDL_Event e;
#ifndef M2_MOBILE
        // Diagnostic: M2_INPUT_STALL_LOG=FILE logs each event pump longer than
        // M2_INPUT_STALL_MS (20) and the controllers added or removed, to find
        // what makes SDL list the devices again in a race (28/11, 142 ms).
        static std::FILE *stall_log = [] {
            const char *p = std::getenv("M2_INPUT_STALL_LOG");
            std::FILE *f = p && *p ? std::fopen(p, "a") : nullptr;
            if (f) std::fprintf(f, "# daytona start, ticks_ms=%llu\n", (unsigned long long)SDL_GetTicks());
            return f;
        }();
        static const double stall_ms = [] {
            const char *v = std::getenv("M2_INPUT_STALL_MS");
            return v && *v ? std::atof(v) : 20.0;
        }();
        if (stall_log) {
            const Uint64 t0 = SDL_GetPerformanceCounter();
            SDL_PumpEvents();
            const double ms = double(SDL_GetPerformanceCounter() - t0) * 1000.0 / double(SDL_GetPerformanceFrequency());
            if (ms >= stall_ms) {
                std::fprintf(stall_log, "%llu ms: pump %.1f ms (game frame %llu)\n", (unsigned long long)SDL_GetTicks(), ms,
                             game ? (unsigned long long)game->board().frame() : 0ull);
                std::fflush(stall_log);
            }
        }
#endif
        while (SDL_PollEvent(&e)) {
#ifndef M2_MOBILE
            if (stall_log && (e.type == SDL_EVENT_JOYSTICK_ADDED || e.type == SDL_EVENT_JOYSTICK_REMOVED ||
                              e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED)) {
                const bool added = e.type == SDL_EVENT_JOYSTICK_ADDED || e.type == SDL_EVENT_GAMEPAD_ADDED;
                const char *name = SDL_GetJoystickNameForID(e.jdevice.which);
                std::fprintf(stall_log, "%llu ms: %s %s %u \"%s\"\n", (unsigned long long)SDL_GetTicks(),
                             e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED ? "gamepad" : "joystick",
                             added ? "added" : "removed", unsigned(e.jdevice.which), name ? name : "?");
                std::fflush(stall_log);
            }
#endif
#ifndef M2_MOBILE
            if (follow_hdr && (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
                               e.type == SDL_EVENT_WINDOW_HDR_STATE_CHANGED) &&
                e.window.windowID == SDL_GetWindowID(window)) {
                hdr_window_changed = e.type == SDL_EVENT_WINDOW_HDR_STATE_CHANGED;
                hdr_output_event = hdr_window_changed ? "HDR10 display state changed"
                                                      : "HDR10 display changed";
            }
#endif
#ifdef M2_MOBILE
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
                touch.clear();
                in_launcher = true;
            }
            if (!in_launcher && (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION ||
                e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED)) {
                const float tx = e.tfinger.x * touch_width, ty = e.tfinger.y * touch_height;
                if (e.type == SDL_EVENT_FINGER_DOWN)
                    in_launcher = touch.down(e.tfinger.touchID, e.tfinger.fingerID, tx, ty);
                else if (e.type == SDL_EVENT_FINGER_MOTION)
                    touch.move(e.tfinger.touchID, e.tfinger.fingerID, tx, ty);
                else if (e.type == SDL_EVENT_FINGER_UP)
                    touch.up(e.tfinger.touchID, e.tfinger.fingerID);
                else if (e.type == SDL_EVENT_FINGER_CANCELED)
                    touch.cancel(e.tfinger.touchID, e.tfinger.fingerID);
            }
#endif
            // Release host effects before Devices drops its SDL reference.
            if (e.type == SDL_EVENT_JOYSTICK_REMOVED) ffb.device_removed(e.jdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED) ffb.device_removed(e.gdevice.which);
#ifndef M2_MOBILE
            if ((e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) &&
                e.window.windowID == SDL_GetWindowID(window)) {
                ffb_focused = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
                if (!ffb_focused && !force_enabled()) ffb.stop();
            }
#endif
#if defined(_WIN32) && !defined(M2_MOBILE)
            if(pair.route.active() && (e.type==SDL_EVENT_JOYSTICK_ADDED || e.type==SDL_EVENT_GAMEPAD_ADDED)) {
                const auto id=e.type==SDL_EVENT_GAMEPAD_ADDED?e.gdevice.which:e.jdevice.which;
                if((pair.test && !SDL_IsJoystickVirtual(id)) || !pair.route.accepts(pair.seat,id,cfg.controls))
                    continue;
            }
#endif
            devices.handle_event(e);
#if defined(_WIN32) && !defined(M2_MOBILE)
            local_setup.event(e);
            if(e.type==SDL_EVENT_JOYSTICK_ADDED || e.type==SDL_EVENT_JOYSTICK_REMOVED ||
               e.type==SDL_EVENT_GAMEPAD_ADDED || e.type==SDL_EVENT_GAMEPAD_REMOVED)
                pair.route.dirty=true;
            if(pair.seat && link && pair.route.active() && e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat &&
               e.key.scancode==SDL_SCANCODE_F4 && (e.key.mod & SDL_KMOD_CTRL) && !(e.key.mod & (SDL_KMOD_ALT|SDL_KMOD_GUI)))
                static_cast<LocalCable*>(link.get())->identify();
#endif
#ifndef M2_MOBILE
            if (pc_home && !settings) wheel_screen.preview_event(e);
#endif
            app::trace_input_event(cfg.controls.trace, e, game ? game->frames() : 0);
            if (e.type == SDL_EVENT_QUIT ||
                (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(window))) {
                ffb.stop();
                running = false;
            } else if (!pair.seat && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
                       e.key.scancode == SDL_SCANCODE_F11 && !launcher.keeps_back(e)) {
#if defined(_WIN32) && !defined(M2_MOBILE)
                if (desktop_window && !(e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI)) &&
                    app::panorama::hotkey(window, cfg, e.key.mod)) cfg.save();
#else
                cfg.fullscreen = !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN);
                SDL_SetWindowFullscreen(window, cfg.fullscreen);
                cfg.save();
#endif
            }
#if defined(_WIN32) && !defined(M2_MOBILE)
            // Leaving fullscreen after a fresh launch must restore the window style too.
            if (desktop_window && e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN &&
                e.window.windowID == SDL_GetWindowID(window) && !cfg.fullscreen) {
                app::panorama::frame(window, cfg, cfg.window_borderless);
                if (cfg.window_4k && !app::panorama::preset(window, cfg, cfg.window_4k))
                    app::panorama::reset(window, cfg);
            }
#endif
#ifndef M2_MOBILE
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
                !(e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI)) &&
                music_press(e.key.scancode,false)) continue;
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F4 && !in_launcher &&
                !(e.key.mod & (SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI)) &&
                !(e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI)) &&
                std::none_of(std::begin(cfg.controls.bind), std::end(cfg.controls.bind),
                             [](const auto &b) { return b.key == SDL_SCANCODE_F4; })) { // a driving key keeps its use
                cfg.show_fps = !cfg.show_fps;
                cfg.save();
            }
            const bool back = (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_ESCAPE) ||
                (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST);
            if (pair.seat) {
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_ESCAPE) {
                    if (pair.raced) local_menu = !local_menu;
                    else running = false;
                }
                if (local_menu || !pair.raced || in_launcher) ImGui_ImplSDL3_ProcessEvent(&e);
            } else
            // Back leaves the settings unless a capture takes it, or East is a
            // button under test on the Wheels page (Launcher::keeps_back).
            if (pc_home && hub_in_game && hub_hidden()) ImGui_ImplSDL3_ProcessEvent(&e); // our screen's button
            else if (pc_home && back && solo) cancel_start();
            else if (pc_home && back && settings && !launcher.keeps_back(e)) {
                if (launcher.in_invitation_lobby()) leave_party();
                launcher.leave();
                settings = false;
            }
            else if (pc_home && pc_race && !in_launcher && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                     e.gbutton.button == SDL_GAMEPAD_BUTTON_START) in_launcher = true;
            else if (pc_home && (solo || (in_launcher && !settings))) ImGui_ImplSDL3_ProcessEvent(&e);
            else
#endif
            if (in_launcher) {
                if (!launcher.handle_event(e)) ImGui_ImplSDL3_ProcessEvent(&e);
            } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) {
                in_launcher = true; // pause and show the launcher
            }
        }

#ifndef M2_MOBILE
        // D3D12 SDR and the HDR intermediate use the same BGRA8 target.
        // Switch after draining events and before acquiring a command buffer.
        if (running && hdr_output_event && !update_hdr_output(hdr_output_event, hdr_window_changed)) {
            SDL_Log("Could not restore the SDR swapchain: %s", SDL_GetError());
            capture_status = 1;
            break;
        }
#endif
#ifndef M2_MOBILE
        if (cfg.hdr10 != hdr_cfg_seen) {
            hdr_cfg_seen = cfg.hdr10;
            if (!capture_home && !raster_capture && cfg.uses_hardware_renderer()) {
                hdr10 = cfg.hdr10;
                follow_hdr = hdr10 && hdr_capable;
                if (hdr_capable) {
                    if (!update_hdr_output(hdr10 ? "HDR10 turned on" : "HDR10 turned off")) {
                        running = false;
                        std::fprintf(stderr, "daytona: could not restore the SDR swapchain\n");
                    }
                } else {
                    hdr_reason = hdr10 ? "needs Direct3D 12" : "";
                }
            }
        }
        const bool original_shadows = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) &&
                                      SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_F8];
        const int shadow_depth = hdr_active && !original_shadows ? hdr_shadow::depth : 0;
        static int last_shadow_depth = -1;
        if (shadow_depth != last_shadow_depth) {
            hdr_present.set_shadow_depth(shadow_depth);
            std::printf("daytona: HDR shadow depth %d percent\n", shadow_depth);
            last_shadow_depth = shadow_depth;
        }
        launcher.set_hdr_status(app::hdr10_status_text(hdr_active, hdr10, hdr_reason));
#endif
#ifdef M2_MOBILE
        if (in_launcher) touch.clear();
        cfg.controls.touch = touch.values;
        cfg.controls.touch_steering = touch.steering;
#endif
        // The mouse cursor: hidden while the game plays if the launcher says so,
        // shown whenever the launcher is open. ImGui sets the cursor on every
        // frame it draws (mobile draws its touch controls in play), so it is
        // told to leave the cursor alone while hidden.
        bool hide_game_cursor = cfg.hide_cursor && game && !in_launcher;
#ifndef M2_MOBILE
        if (pair.seat && (!pair.raced || local_menu)) hide_game_cursor = false;
        pair.route.refresh(pair.seat,devices,cfg.controls);
#endif
        if (const bool hide = hide_game_cursor; hide != cursor_hidden) {
            hide ? SDL_HideCursor() : SDL_ShowCursor();
            if (hide) ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            else ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
            cursor_hidden = hide;
        }

        sync_native_audio();
        if (audio_timing_probe && native_fault) break;
        if (native_active) {
            const auto health = native_audio.stats();
            // Unsupported audio operations leave playback running.
            static uint32_t unsupported_reported = 0;
            if (health.unsupported > unsupported_reported) {
                if (!unsupported_reported)
                    std::fprintf(stderr, "daytona: native audio: skipped unsupported operations\n");
                unsupported_reported = health.unsupported;
            }
            if (health.failed || health.invalid) {
                native_audio.pause();
                char message[192];
                std::snprintf(message, sizeof message,
                    "Native audio fault (callback %u, invalid %u, unsupported %u); reset or select reference audio.",
                    health.failed, health.invalid, health.unsupported);
                launcher.set_error(message);
                in_launcher = native_fault = true;
                if (audio_timing_probe) break;
            }
        }

        // Game: arcade speed (57.52 frames/s), presented at the display's rate,
        // unless a frame pacing setting says otherwise.
        if (const app::Pacing p = app::choose_pacing(refresh,
#ifndef M2_MOBILE
            (pc_home || pair.seat) ? app::PacingSettings{} :
#endif
            app::PacingSettings{cfg.pace_smooth, cfg.pace_sync_display, cfg.pace_vrr});
            !(p == pacer.pacing())) {
            pacer.set(p, SDL_GetTicksNS());
            std::printf("daytona: frame pacing: %s\n", p.describe(refresh).c_str());
        }
        launcher.set_pacing_status(pacer.pacing().describe(refresh));
#ifndef M2_MOBILE
        // The home's background: the game itself in its attract mode, running
        // live behind the menu (its demo races), silent and without inputs.
        // Off in Settings, during a race, a paused one or its start; after a
        // race the game finds its way back to attract on its own.
        // M2_HOME_ATTRACT=0: the drawn scene only.
        static const bool attract_wanted = [] {
            const char *v = std::getenv("M2_HOME_ATTRACT");
            return !(v && v[0] == '0');
        }();
        // Only the GPU demo can omit the cabinet prompts. The software renderer
        // uses the animated track scene already drawn while the menu is loading.
        const bool attract_home = attract_wanted && cfg.uses_hardware_renderer() && gpu.ok() &&
                                  pc_home && !pair.seat && in_launcher && !solo && !pc_race &&
                                  !hub_in_game && !settings && !capture_image && !native_fault;
        if (attract_home && !game && !home_attract_failed && launcher.rom_ok()) {
            home_attract_failed = !start_game();
            if (home_attract_failed) launcher.set_error("");
            // single cabinet, free play, as a solo race sets it: a profile
            // left as a link MASTER would wait at the boot screen
            else rt::PcSolo::configure(game->board());
            have_frame = false;
        }
        const bool attract_bg = attract_home && game != nullptr;
#ifdef _WIN32
        {   // The demo in the light chosen on the home, day or night, at once. The
            // night's lamps belong to a circuit: the one the demo is racing. A
            // race itself keeps the light its process started with.
            static int demo_course = -1; // whose lamps we lit
            const bool wanted = attract_bg ? cfg.night_mode && home_menu.local_players() == 1 && !app::courses::extra(home_menu.layout())
                                           : night_at_start;
            const bool followed = gpu.set_night(wanted);
            home_menu.set_night_live(attract_bg && followed);
            const bool light = attract_bg && gpu.night() && rt::PcSolo::in_attract(game->board());
            const int course = light ? rt::PcSolo::course(game->board()) : -1;
            if (attract_bg && course != demo_course) { // never once a race is starting: it has set its own
                rua::beginner = course == 0;
                rt::Geo::set_scenery_course(course);
                demo_course = course;
            } else if (!attract_bg) demo_course = -2; // to be set again
        }
#endif
        // The two cars of the gearbox screen, and the eyes of the billboard on
        // Beginner for the settings: the game has their textures from
        // its 190th picture until its demo races replace a few, after 3000.
        if (game && car_source && game->board().frame() >= 220) {
            if (game->board().frame() < (rt::PcSolo::in_attract(game->board()) ? 2900u : 420u)) {
                auto cars = app::read_car_model(car_source, game->board().video_mem());
                if (cars) {
                    app::save_car_model(nv_file("voitures.bin"), cars); // the player's own folder only
                    home_menu.set_cars(std::move(cars));
                }
                if (auto eyes = app::read_beginner_eyes(game->board().video_mem())) {
                    app::save_beginner_eyes(nv_file("panneau.bin"), eyes);
                    launcher.billboard().set_eyes(std::move(eyes));
                }
            }
            car_source = {}; // else at the next start of the game
        }
        gpu.hide_front = attract_bg; // its demo without PUSH START, FREEPLAY and logos (hardware renderer)
#else
        const bool attract_bg = false;
#endif
        // A network race keeps running behind the menu: the other cabinets
        // wait for this one's frames, and a paused cabinet loses the link.
        // No inputs (the car coasts), as a cabinet with nobody at the wheel.
        const bool linked_bg = hub_in_game && game && in_launcher;
        const bool hub_steps = hub_net && hub_in_game && game;
        if (game && (!in_launcher || attract_bg || linked_bg))
            if (const uint64_t wait = pacer.wait_ns(SDL_GetTicksNS())) SDL_DelayPrecise(wait); // VRR: hold the frame
        const uint64_t now = SDL_GetTicksNS();
#ifndef M2_MOBILE
        int pixel_width = 0, pixel_height = 0;
        // Native mode uses the DXIL viewport-aware tile shaders.
        const bool native_resolution = !capture_image && cfg.uses_hardware_renderer() && gpu.ok() && gpu_driver &&
            std::strcmp(gpu_driver, "direct3d12") == 0 &&
            cfg.uses_native_resolution() &&
            SDL_GetWindowSizeInPixels(window, &pixel_width, &pixel_height) &&
            pixel_width > 0 && pixel_height > 0;
#endif
        if (game && (!in_launcher || attract_bg || linked_bg)) {
#ifndef M2_MOBILE
            // The solo panorama can be previewed letterboxed on a narrower display.
            {
                const double window = native_resolution ? double(pixel_width) / pixel_height : 0.0;
                if (pair.seat && window > 0) {
                    // A portrait monitor still gets a landscape race in its centre.
                    game->set_aspect(window >= 1.0 ? std::min(window, 21.0 / 9.0) : 16.0 / 9.0);
                } else if (attract_bg && window > 0) {
                    game->set_aspect(window); // the home's background fills the window
                } else game->set_aspect(cfg.solo_race_aspect(window));
            }
#else
            game->set_aspect(cfg.arcade_43() ? 0.0 : cfg.aspect_ratio());
#endif
            // The in-race counter ends before the car coasts past the flag.
            // Use the same HUD anchors through the two finish phases, then
            // let the cabinet draw its score page and menus normally.
            const auto hud_phase=game->board().read_byte(0x5010a0);
            const bool showing_race_hud = rt::PcSolo::in_race(game->board()) ||
                (pc_race && (hud_phase==23 || hud_phase==24));
            game->board().video().set_hud_layout(cfg.hud_layout,
                (cfg.hud_layout.custom() || cfg.hud_edges) && showing_race_hud);
            game->set_hud_edges(cfg.hud_edges);
            // shadows: a screen height above the top edge stays in the scene
            // (gantry, arch overhead), hidden by the clip rectangle
            static const int top_margin = [] { // M2_DXR_TOP_MARGIN: pixels (diagnostic)
                const char *v = std::getenv("M2_DXR_TOP_MARGIN");
                return v && *v ? std::atoi(v) : kShadowTopMargin;
            }();
            game->board().set_top_margin(dxr_shadows && native_resolution ? top_margin : 0);
            game->set_frame_skip(cfg.draw_mode);
            game->board().video().set_external_3d(cfg.uses_hardware_renderer() && gpu.ok(), true);
            // The distant mountain belongs to the scrolling tile layer. Preserve
            // its angular speed with a matched panorama on the imported layouts.
            // Video::backdrop still fills the screen when no panorama matches.
            game->set_stretch_backdrop(cfg.stretch_backdrop && !game->imported_course());
            rt::GameLoop::set_draw_distance(cfg.draw_distance);
            game->set_draw_budget(cfg.draw_budget);
#ifndef M2_MOBILE
            const bool track_shafts = dxr_shadows && dxr_shafts > 0.0f && native_resolution &&
                                      cfg.uses_hardware_renderer() && gpu.ok();
            game->board().track_shaft_route(track_shafts);
#endif
            pair.pre_input=SDL_GetTicksNS();
            int due = pacer.frames(now);
            if (hub_steps) due = hub_net->pace(due, rt::PcSolo::in_race(game->board())); // the host's clock; 0 at the start line
            for (int frames = due; frames > 0; --frames) {
#ifdef _WIN32
                if (pair.seat && pair.seats == 3 && link && game->frames() % 4 == 0) {
                    const auto *board = game->board().comm_board();
                    const bool board_paces = cfg.link_framesync && board && board->link() == rt::CommBoard::Link::Up;
                    static_cast<LocalCable *>(link.get())->pace_three(static_cast<unsigned>(game->frames()), board_paces);
                }
#endif
                rt::Inputs inputs = pair.seat ? pair.inputs(game->board(),cfg.controls,devices,game->frames()) : cfg.controls.sample(SDL_GetKeyboardState(nullptr), devices);
#ifndef M2_MOBILE
                if (hub_steps && hub_race_state == HubRace::Starting) {
                    inputs = hub_menu->input(game->board());
                    // linked cabinets first join the entry countdown
                    if (game->board().read_byte(0x5010a0) != 18 && game->frames() % 32 < 5) inputs.in0 &= 0xef;
                } else if (hub_steps && hub_race_state == HubRace::Over) inputs = {};
                else if (hub_steps && net_test && !net_test->hand) inputs = net_test->pilot.drive(game->board());
                // M2_SOLO_PILOT=1 (measurements): the autopilot drives a solo race
                else if (static const bool solo_pilot = [] { const char *e = std::getenv("M2_SOLO_PILOT"); return e && *e == '1'; }();
                         solo_pilot && (solo || pc_race) && !hub_steps && game->board().read_byte(0x5010a0) == 22) {
                    static rt::Autopilot pilot = [] { // M2_AUTOPILOT_TUNING=gain,lookahead: as m2run
                        rt::Autopilot::Tuning tuning;
                        if (const char *t = std::getenv("M2_AUTOPILOT_TUNING")) std::sscanf(t, "%f,%f", &tuning.steer_gain, &tuning.lookahead);
                        return rt::Autopilot(tuning);
                    }();
                    inputs = pilot.drive(game->board());
                }
                else if (solo || attract_bg || linked_bg) inputs = {}; // the runtime owns native startup inputs; the home's attract and a network race behind the menu get none
                else if (pc_home) {
                    // Replays use absolute simulation ticks after the native start.
                    if (input_script && game->race_status() == rt::RaceStatus::Racing)
                        inputs = input_script->at(game->frames());
                    app::filter_pc_controls(inputs);
                }
                else
#endif
                {
                    if (cfg.hold_test != test_hold.armed()) cfg.hold_test ? test_hold.arm() : test_hold.cancel();
                    if (test_hold.apply(game->frames(), inputs.in0)) cfg.hold_test = false; // held: the box clears
                }
#ifndef M2_MOBILE
                if (local_music.available() && game->sound() && !attract_bg) {
                    game->run_frame_deferred_sound(inputs);
                    local_music.consume(game->deferred_sound_bytes());
                    game->sound()->set_volumes(arcade_music_volume(), cfg.effects_volume);
                    game->complete_deferred_sound(game->execute_deferred_sound());
                } else
#endif
                {
                    pair.board_start=SDL_GetTicksNS();
                    game->run_frame(inputs);
                    pair.board_ns+=SDL_GetTicksNS()-pair.board_start;
                }
#ifndef M2_MOBILE
                pair.after_frame(game->board());
                // Bounded driving scripts only. Timestamp the actual lap counter,
                // not the number of intermediate checkpoints or a frame estimate.
                if (input_script && max_frames && game->board().read_byte(0x5010a0) == 22) {
                    const int lap = game->board().read_byte(0x5051ef);
                    if (lap != replay_lap) {
                        replay_lap = lap;
                        std::printf("daytona: replay laps=%d tick=%llu qpc=%llu frequency=%llu smoothing=%d\n",
                            lap, (unsigned long long)game->frames(),
                            (unsigned long long)SDL_GetPerformanceCounter(),
                            (unsigned long long)SDL_GetPerformanceFrequency(), int(interpolate_poses));
                    }
                }
                // M2_CAR_DUMP=FILE (measurements): every car's 0x300 bytes, once a
                // second of race (mode 22), solo or network: tick,car,hex
                if (static std::FILE *car_dump = [] { const char *f = std::getenv("M2_CAR_DUMP"); return f && *f ? std::fopen(f, "w") : nullptr; }();
                    car_dump && game->board().read_byte(0x5010a0) == 22 && game->frames() % 58 == 0) {
                    const unsigned total = std::min(game->board().read_dword(0x501080), 40u);
                    for (unsigned k = 0; k < total; ++k) {
                        std::fprintf(car_dump, "%llu,%u,", (unsigned long long)game->frames(), k);
                        for (uint32_t o = 0; o < 0x300; ++o) std::fprintf(car_dump, "%02x", game->board().read_byte(0x505180 + 0x300 * k + o));
                        std::fputc('\n', car_dump);
                    }
                    std::fflush(car_dump);
                }
                if (hub_steps) {
                    hub_opponents.after_frame(game->board(), *hub_net);
                    if (hub_race_state == HubRace::Starting && hub_net->phase() == rt::NetCabinet::Phase::Race && hub_net->tick() >= 1) {
                        hub_race_state = HubRace::Racing;
                        pc_race = true;
                        pose_discontinuity = true;
                        reveal_at = now;
                    } else if (hub_race_state == HubRace::Racing && rt::PcSolo::back_to_menu(game->board())) {
                        // past the results (25 to 30) the arcade goes back to its attract or
                        // entry screens: the race is over
                        hub_race_state = HubRace::Over;
                        pc_race = false;
                        in_launcher = settings = false;
                        hub_net->finish();
                    }
                }
                if (interpolate_poses && !pose_session && (solo || pc_race || (pair.seat && pair.raced))) {
                    pose_session = game->board().enable_pose_presentation();
                    if (!pose_session) {
                        std::fprintf(stderr, "daytona: interpolation unavailable for this program revision\n");
                        interpolate_poses = false;
                    }
                }
                if (pose_session || track_shafts) {
                    pose_interval_ns = uint64_t(std::llround(1e9 / pacer.pacing().game_hz));
                    const uint64_t owed = uint64_t(frames - 1) * pose_interval_ns;
                    // Clock mode may process the tick after its deadline.
                    // Use the scheduled instant when sampling the delayed pose.
                    const uint64_t last_due = pacer.last_due_ns(now);
                    const uint64_t tick_time = last_due > owed ? last_due - owed : 0;
                    if (auto stamp = rt::completed_snapshot_stamp(game->frames(), tick_time,
                                                                 game->board().video().instance())) {
                        stamp->discontinuity_before |= pose_discontinuity || (!pc_race && !pair.raced) || solo;
                        game->board().stamp_pose_scene(*stamp);
                        pose_discontinuity = (!pc_race && !pair.raced) || solo;
                        // How long after its due instant this snapshot became
                        // available (the loop waits on vsync: about 7 ms at
                        // 119 Hz). Sampling exactly one interval back ran past
                        // the latest snapshot for that long every tick: 38% of
                        // the presentations froze at alpha 1, then the cars
                        // jumped ahead, a car doubled forward (22/11). Sample
                        // that much further back: the mean lag (the
                        // deviation is measured, not added).
                        if (pose_session && frames == 1) {
                            const double lag = double(SDL_GetTicksNS() - std::min(SDL_GetTicksNS(), tick_time));
                            const double clamped = std::min(lag, double(pose_interval_ns));
                            pose_lag_mean += (clamped - pose_lag_mean) * 0.05;
                            pose_lag_dev += (std::abs(clamped - pose_lag_mean) - pose_lag_dev) * 0.05;
                        }
                    }
                }
#endif
#ifndef M2_MOBILE
                static std::FILE *cherry_marks=[](){
                    const char *path=std::getenv("M2_EXPERT_CHERRY_MARKS");
                    return path?std::fopen(path,"w"):nullptr;
                }();
                if(cherry_marks && (game->frames() % 32)==0){
                    const double ms=1000.*double(SDL_GetPerformanceCounter())/double(SDL_GetPerformanceFrequency());
                    std::fprintf(cherry_marks,"%llu,%.3f\n",static_cast<unsigned long long>(game->frames()),ms);
                }
                if (player_input_capture && !player_input_capture->write(game->frames() - 1,
                        effective_input_trace_path ? game->board().io().inputs : inputs)) {
                    std::fprintf(stderr, "daytona: input trace write failed\n");
                    capture_status = 1;
                    running = false;
                    break;
                }
#endif
#ifdef M2_MOBILE
                touch.consumed();
                cfg.controls.touch = touch.values;
                cfg.controls.touch_steering = touch.steering;
#endif
                if (pair.seat > 1) game->board().take_sound_bytes();
                if (native_active && attract_bg) game->board().take_sound_bytes(); // silent behind the home
                else if (native_active) {
                    const auto bytes = game->board().take_sound_bytes();
#ifndef M2_MOBILE
                    if (local_music.available()) {
                        local_music.consume(bytes);
                        native_audio.volumes(arcade_music_volume(), cfg.effects_volume);
                    }
#endif
                    bool accepted;
                    if (timed_audio_active) {
                        const auto stamp = app::NativeAudioSimClock{}.frame_for(game->frames() - 1);
                        accepted = stamp && native_audio.send_at(*stamp, bytes.data(), bytes.size());
                    } else {
                        accepted = native_audio.send(bytes.data(), bytes.size());
                    }
                    if (!accepted) {
                        native_audio.pause();
                        launcher.set_error("Native audio command queue failed; reset the game or select reference audio.");
                        in_launcher = native_fault = true;
                        break;
                    }
                }
                new_frame = have_frame = true;
                if (max_frames && game->frames() >= max_frames) running = false;
#ifndef M2_MOBILE
                if (solo) {
                    const auto status = game->race_status();
                    if (status == rt::RaceStatus::Racing) {
                        std::printf("daytona: PC solo race started at frame %llu\n", (unsigned long long)game->frames());
                        solo = false;
                        pc_race = true;
                        start_solo_ok = true;
                        reveal_at = now;
                    } else if (status != rt::RaceStatus::Starting) {
                        if (status == rt::RaceStatus::WrongCourse)
                            home_message = "Le jeu a sÃ©lectionnÃ© un autre circuit.";
                        else if (status == rt::RaceStatus::WrongMode)
                            home_message = "Le jeu a sÃ©lectionnÃ© un autre mode.";
                        else if (status == rt::RaceStatus::WrongTransmission)
                            home_message = "Le jeu a sÃ©lectionnÃ© une autre boÃ®te de vitesses.";
                        else
                            home_message = "Le jeu nâ€™a pas confirmÃ© le dÃ©part.";
                        cancel_start();
                        if (start_solo && max_frames) running = false;
                        break;
                    }
                } else if (pc_race && game->race_status() == rt::RaceStatus::Finished) {
                    if (player_input_capture) running = false;
                    cancel_start();
                    break;
                }
#endif
                if (!running) break;
            }
            // Keep the emulated drive board current while host output is disabled.
#ifndef M2_MOBILE
            const bool enable_ffb = force_enabled();
#else
            const bool enable_ffb = running && !in_launcher;
#endif
            ffb.update(std::exchange(game->board().io().drive_commands, {}), pair.route.active()?pair.route.own:devices, cfg.controls,
                       enable_ffb ? cfg.ffb_strength : 0.f,
                       cfg.ffb_invert, cfg.ffb_log, game->frames(),
                       (float(game->board().io().inputs.steer) - 128.0f) / 96.0f,
#ifdef __linux__
                       cfg.ffb_centring_override); // Linux only: drivers without a spring effect
#else
                       false);
#endif
            launcher.set_ffb_device(ffb.device_kind());
            launcher.set_link_status(link_status(game->board().comm_board(), link.get(), cfg));
            if (game->sound()) {
                game->sound()->set_volumes(arcade_music_volume(), cfg.effects_volume);
                if (have_audio) audio.push(*game->sound(),
#ifndef M2_MOBILE
                    solo || hub_hidden() || in_launcher ? 0.f :
#endif
                    cfg.mute || (pair.seat && !pair.raced) ? 0.f : cfg.volume, pacer.pacing().game_hz / kArcadeHz);
                else game->sound()->take_fm(), game->sound()->take_pcm(); // nowhere to play it
            }
        } else {
            pacer.pause(now);
            if (pose_session && game) {
                game->board().discard_pose_history();
                pose_discontinuity = true;
            }
            ffb.stop(); // paused in the launcher: let the wheel go
        }

        pair.acquire_start=SDL_GetTicksNS();
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);
        if (!cmd) return fail("SDL_AcquireGPUCommandBuffer");
#ifndef M2_MOBILE
        SDL_GPUTexture *swap = nullptr;
        Uint32 sw = 0, sh = 0;
        if (native_resolution &&
            !SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &swap, &sw, &sh))
            return fail("swapchain");
        if (native_resolution && !swap) {
            // SDL may return no texture while the window is minimized.
            // Keep the pending game image for the first drawable iteration:
            // this viewport can be wider than the legacy fallback texture.
            if (!SDL_SubmitGPUCommandBuffer(cmd)) return fail("submit without swapchain");
            SDL_Delay(1);
            continue;
        }
#endif
        pair.acquire_end=SDL_GetTicksNS();
        const bool hardware = game && game->board().video().external_3d();
        if (game && hardware != reported_hardware) { // say which renderer is drawing, whenever it changes
            std::printf("daytona: renderer %s\n", hardware ? "hardware (GPU)" : "software (CPU)");
            reported_hardware = hardware;
        }
        const std::vector<rt::GeoPoly> *pose_polys = nullptr;
#ifndef M2_MOBILE
        double hud_time_ns = double(pair.acquire_end);
        if (pose_session && hardware && (pc_race || (pair.seat && pair.raced)) && !in_launcher && cfg.draw_mode == 0) {
            // The drawn instant is the real time of this pass minus a fixed
            // delay: 1.25 intervals plus the measured lag (1.5 before the display clock: centred, 23/11). Snapshots n-2, n-1
            // and n are kept (the third snapshot), so the instant stays
            // between n-2 and n with half an interval of margin either side.
            // The passes are not locked to the refresh (4 to 17 ms apart,
            // about 60 per second in heavy traffic): a clock stepping one
            // refresh per pass fell behind there, then caught up in jumps,
            // sometimes backwards, a car moving back and forth (5-lap runs,
            // 22/11). The real time is also what a variable-refresh screen shows.
            //
            // On a fixed-refresh screen the passes are not shown when they run
            // but one per refresh: with every opponent at the near model they
            // came in pairs 3 then 14 ms apart, shown 8.3 ms apart at 120 Hz,
            // so a car moved a small step then a large one, every other
            // refresh: it was seen to shake in play, not in a 60 frames/s video
            // (23/11). Sample for when the pass will be shown instead: the
            // refresh after the previous one shown, or the next one after now
            // if the queue ran dry, at most two ahead (frames in flight).
            // Its mean lead on the real time is taken off, so the delay to the
            // snapshots stays as measured. M2_POSE_DISPLAY_CLOCK=0: real time.
            const uint64_t present_now = SDL_GetTicksNS();
            static const bool display_clock = [] {
                const char *v = std::getenv("M2_POSE_DISPLAY_CLOCK");
                return !(v && v[0] == '0');
            }();
            double shown = double(present_now);
            if (display_clock && refresh > 1.0 && !cfg.pace_vrr) {
                const double period = 1e9 / refresh;
                const double next = std::ceil(double(present_now) / period) * period;
                pose_shown_ns = std::min(std::max(pose_shown_ns + period, next), double(present_now) + 2.0 * period);
                pose_shown_lead += (pose_shown_ns - double(present_now) - pose_shown_lead) * 0.02;
                shown = pose_shown_ns - pose_shown_lead;
            }
            hud_time_ns = shown;
            static const double delay_intervals = [] { // M2_POSE_DELAY (experiment): intervals before the lag
                const char *v = std::getenv("M2_POSE_DELAY");
                return v && *v ? std::clamp(std::atof(v), 0.0, 2.0) : 1.25;
            }();
            const double delay = delay_intervals * double(pose_interval_ns) + std::min(pose_lag_mean, double(pose_interval_ns));
            const double target = shown - delay;
            pose_sample_ns = std::max(pose_sample_ns, target); // never back
            ++pose_presentations;
            pose_polys = game->board().present_pose_scene(uint64_t(std::max(pose_sample_ns, 0.0)), 0);
            if (!pose_polys) ++pose_fallbacks; // the game's own latest tick instead
        }
        const auto poster_ns = SDL_GetTicksNS();
        constexpr uint64_t poster_period_ns = 960000000ull;
        rua::phase = unsigned((poster_ns % poster_period_ns) * 96 / poster_period_ns);
        const bool hardware_rasterized = hardware && (new_frame || pose_polys || last_render_was_pose);
#else
        const bool hardware_rasterized = hardware && new_frame;
#endif
        if (hardware_rasterized) {
            gpu.set_cherry_presentation(pose_polys != nullptr);
            screen_w = game->screen_width();
            const int scale = cfg.uses_native_resolution() ? 1 : std::clamp(cfg.supersampling, 1, 4);
            if (scale > 1 && scale != hires_scale) {
                if (hires) SDL_ReleaseGPUTexture(dev, hires);
                SDL_GPUTextureCreateInfo hi = ti;
                hi.width = Uint32(kMaxW * scale);
                hi.height = Uint32(H * scale);
                hires_levels = scale >= 4 ? 3 : 2;
                hi.num_levels = Uint32(hires_levels);
                hires = SDL_CreateGPUTexture(dev, &hi);
                hires_scale = hires ? scale : 1;
                if (!hires) std::fprintf(stderr, "daytona: %dx super sampling unavailable: %s\n", scale, SDL_GetError());
            }
#ifndef M2_MOBILE
            // Match moving lights at identical board ticks in scripted image comparisons.
            static const bool replay_light_clock = [] {
                const char *v = std::getenv("M2_REPLAY_LIGHT_CLOCK");
                return v && std::strcmp(v, "1") == 0;
            }();
            if (replay_light_clock)
                gpu.set_replay_light_time(input_script_path && game ?
                    float(std::fmod(double(game->board().frame()) / kArcadeHz, 60.0)) : -1.f);
            if (native_resolution && swap) {
                // Round the logical viewport to fit, allowing the even-pixel
                // FOV rounding. Preserve proportions outside the supported range.
                Uint32 w = sw, h = sh;
                if (std::abs(double(sw) / sh - double(screen_w) / H) > 1.0 / H) {
                    const double fit = std::min(double(sw) / screen_w, double(sh) / H);
                    w = std::max(1u, Uint32(std::lround(screen_w * fit)));
                    h = std::max(1u, Uint32(std::lround(H * fit)));
                }
                // One scene per display. Preserve the wide field of view and
                // render the interface at display resolution.
                if (pair.seat && h > 900) {
                    w = std::max(1u, Uint32(std::lround(double(w) * 900 / h)));
                    h = 900;
                }
                // Mip 1 averages four samples per output pixel. Leave the
                // exact arcade raster alone and bound the intermediate size.
                const bool supersample = cfg.supersampling == app::Config::kNativeResolution &&
                    (w != Uint32(screen_w) || h != H) && w <= 4096 && h <= 4096;
                const Uint32 aa = supersample ? 2u : 1u;
                if (!raster_target || w != raster_width || h != raster_height || aa != raster_scale) {
                    auto info = ti;
                    info.width = w * aa;
                    info.height = h * aa;
                    info.num_levels = aa;
                    auto *replacement = SDL_CreateGPUTexture(dev, &info);
                    if (!replacement) {
                        SDL_SubmitGPUCommandBuffer(cmd);
                        return fail("native resolution texture");
                    }
                    if (raster_target) SDL_ReleaseGPUTexture(dev, raster_target);
                    raster_target = replacement;
                    raster_width = w;
                    raster_height = h;
                    raster_scale = aa;
                    std::printf("daytona: native raster %ux%u, output %ux%u, drawable %ux%u\n",
                                info.width, info.height, w, h, sw, sh);
                }
                // With shadows the frame goes in its own command buffer:
                // the DXR pass must run after it and before what reads it.
                SDL_GPUCommandBuffer *frame_cmd = dxr_shadows ? SDL_AcquireGPUCommandBuffer(dev) : nullptr;
                gpu.set_shadow_casters(&game->board().shadow_casters(pose_polys != nullptr)); // behind the camera
                const auto &fixed_scenery = game->board().fixed_scenery();
                const bool imported_track = rt::Geo::scenery_course() >= 3;
                const bool use_fixed = dxr_shadows && fixed_scenery.camera_valid &&
                                      !fixed_scenery.faces.empty() && (!pose_polys || fixed_scenery.presented_valid);
                gpu.set_fixed_scenery(use_fixed ? &fixed_scenery : nullptr, pose_polys != nullptr);
                const auto &render_view = pose_polys && fixed_scenery.presented_valid ?
                                          fixed_scenery.presented_view : fixed_scenery.world_to_view;
                auto light = dxr_sun_fixed ? dxr_sun_override : game->board().light();
                if (use_fixed && pose_polys && fixed_scenery.presented_valid &&
                    fixed_scenery.camera_valid && !dxr_sun_fixed) {
                    const auto &native = fixed_scenery.world_to_view;
                    const auto direction = light;
                    light = {0, 0, 0};
                    for (int col = 0; col < 3; ++col) {
                        const int i = 3 * col;
                        const float world = native[i] * direction[0] + native[i+1] * direction[1] + native[i+2] * direction[2];
                        for (int row = 0; row < 3; ++row) light[row] += render_view[i+row] * world;
                    }
                }
                if (dxr_sun_height > 0 && imported_track && use_fixed && !dxr_sun_fixed) {
                    // The user sets an elevation above the course, not above
                    // the banking of the chase camera. Keep the world azimuth.
                    const auto &m = render_view;
                    const auto project = [&](int j) {
                        return m[j]*light[0] + m[j+1]*light[1] + m[j+2]*light[2];
                    };
                    const float x = project(0), z = project(6);
                    const float h = std::hypot(x,z);
                    if (h > 1e-6f) {
                        const float e = float(dxr_sun_height) * 3.14159265f / 180.0f;
                        const float scale = std::cos(e) / h;
                        for (int i = 0; i < 3; ++i)
                            light[i] = (x*m[i] + z*m[i+6])*scale - std::sin(e)*m[i+3];
                    }
                } else if (dxr_sun_height > 0) {
                    // the game's direction, another height: keep the horizontal
                    // part, set the angle above it. Up is taken as the camera's y
                    // (a level camera; banked turns tilt it a little).
                    const float h = std::hypot(light[0], light[2]);
                    if (h > 1e-6f) {
                        const float e = float(dxr_sun_height) * 3.14159265f / 180.0f;
                        light = {light[0] / h * std::cos(e), -std::sin(e), light[2] / h * std::cos(e)};
                    }
                }
                if (imported_track) {
                    static const auto report = []() -> std::FILE* {
                        const char *file = std::getenv("RUA_DC_REPORT");
                        return file && *file ? std::fopen(file, "w") : nullptr;
                    }();
                    if (report) {
                        const auto &m = render_view;
                        auto w = [&](int i) { return m[i]*light[0] + m[i+1]*light[1] + m[i+2]*light[2]; };
                        std::fprintf(report,"%llu,%d,%d,%zu,%zu,%.6f,%.6f,%.6f,%.3f,%.3f,%.3f\n",
                            (unsigned long long)game->board().frame(), int(pose_polys!=nullptr), int(use_fixed),
                            fixed_scenery.objects.size(),fixed_scenery.faces.size(), w(0),w(3),w(6),m[9],m[10],m[11]);
                    }
                }
                gpu.set_surface_sun(light, dxr_sun_size);
                const auto* lit_polys = pose_polys;
#ifdef M2_RAY_TRACING
                // Build from the player's own scenery off the presentation thread.
                // A completed field can be used only with its original object list.
                static std::future<local_sky::Field> pending_field;
                static local_sky::Field field;
                static std::vector<rt::GeoPoly> window_lit;
                if (pending_field.valid() &&
                    pending_field.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                    field = pending_field.get();
                if (use_fixed && !imported_track && field.objects != fixed_scenery.objects && !pending_field.valid()) {
                    const auto directory = std::filesystem::u8path(app::Config::pref_dir());
                    pending_field = std::async(std::launch::async, [scenery = fixed_scenery, directory]() {
                        local_sky::Field result;
                        result.reset(scenery, directory);
                        return result;
                    });
                }
                if (use_fixed && !imported_track && field.objects == fixed_scenery.objects) {
                    window_lit = pose_polys ? *pose_polys : game->board().video().gpu_polys();
                    local_sky::illuminate(window_lit, render_view, field, true);
                    lit_polys = &window_lit;
                }
#endif
                if (!gpu.render(frame_cmd ? frame_cmd : cmd, raster_target, screen_w, H, game->board().video(),
                                1, int(w * aa), int(h * aa), aa > 1, lit_polys, game->board().scenery()->canyon_lens)) {
                    if (frame_cmd) SDL_SubmitGPUCommandBuffer(frame_cmd);
                    SDL_SubmitGPUCommandBuffer(cmd);
                    return fail("native resolution render");
                }
                if (frame_cmd) {
                    SDL_SubmitGPUCommandBuffer(frame_cmd);
                    const auto *frame = gpu.shadow_frame();
                    bool lit = false;
                    if (frame) {
                        app::DxrScene::Shade shade;
                        shade.view_z = frame->view_z;
                        shade.light = frame->light;
                        shade.width = frame->width;
                        shade.height = frame->height;
                        // At large 2x targets, the shadow queries still cover
                        // every two displayed pixels in each direction.
                        static const bool full_dxr_rate = [] {
                            const char *v = std::getenv("M2_DXR_FULL_RATE");
                            return v && v[0] == '1';
                        }();
                        shade.large_supersampled = !full_dxr_rate && raster_scale == 2 &&
                                                  uint64_t(frame->width) * frame->height >= 5120ull * 2160;
                        std::copy(std::begin(frame->to_screen), std::end(frame->to_screen), shade.to_screen);
                        std::copy(std::begin(frame->origin), std::end(frame->origin), shade.origin);
                        std::copy(std::begin(frame->origin2), std::end(frame->origin2), shade.origin2);
                        std::copy(std::begin(frame->focus2), std::end(frame->focus2), shade.focus2);
                        shade.cutout_xyz = frame->cutout_xyz;
                        shade.cutout_records = frame->cutout_records;
                        shade.tex0 = frame->tex0;
                        shade.tex1 = frame->tex1;
                        shade.tex_generation = frame->tex_generation;
                        shade.cherries = frame->cherries;
                        static const float bias_override = [] {
                            const char *v = std::getenv("M2_DXR_BIAS");
                            return v && *v ? float(std::atof(v)) : -1.0f;
                        }();
                        if (bias_override >= 0.0f) shade.bias = bias_override;
                        // towards the sun in the polygons' scaled camera space:
                        // the game's light vector is where the light goes (it
                        // points down, y -0.94 on Beginner), so the opposite
                        const float sun[3] = {-light[0] * frame->focus[0], -light[1] * frame->focus[1], -light[2]};
                        const float length = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
                        if (length > 0) {
                            for (int k = 0; k < 3; ++k) shade.sun[k] = sun[k] / length;
                            // what the pass works with, whenever it changes (40 lines at most)
                            static std::array<float, 7> told{};
                            static int told_lines = 0;
                            const std::array<float, 7> now{light[0], light[1], light[2], frame->focus[0],
                                                           frame->focus[1], frame->origin[0], frame->origin[1]};
                            if (const char *path = std::getenv("M2_DXR_SCENE_REPORT");
                                now != told && told_lines < 40 && path && *path)
                                if (std::FILE *f = std::fopen(path, "a")) {
                                    std::fprintf(f, "daytona: DXR frame %llu light %.4f %.4f %.4f focus %.2f %.2f"
                                                 " origin %.1f %.1f to_screen %.4f %.4f size %dx%d\n",
                                                 (unsigned long long)game->board().frame(), light[0], light[1], light[2],
                                                 frame->focus[0], frame->focus[1], frame->origin[0], frame->origin[1],
                                                 frame->to_screen[0], frame->to_screen[1], frame->width, frame->height);
                                    std::fclose(f);
                                    told = now;
                                    ++told_lines;
                                }
                            // diagnostic: M2_DXR_CAMERAS=FILE lists the frame's cameras every 30 frames
                            if (const char *path = std::getenv("M2_DXR_CAMERAS");
                                path && *path && game->board().frame() % 30 == 0)
                                if (std::FILE *f = std::fopen(path, "a")) {
                                    const auto &cams = gpu.shadow_cameras();
                                    for (size_t c = 0; c < cams.size(); ++c)
                                        std::fprintf(f, "%llu,%s,%.1f,%.1f,%.2f,%.2f,%.0f,%u\n",
                                                     (unsigned long long)game->board().frame(),
                                                     c == gpu.shadow_main_camera() ? "main" : "other",
                                                     cams[c].first[0], cams[c].first[1], cams[c].first[2],
                                                     cams[c].first[3], cams[c].first[4], cams[c].second);
                                    std::fclose(f);
                                }
                            shade.strength = dxr_strength;
                            shade.sky = dxr_sky;
                            // M2_DXR_SKY_WALLS: the sky light's share on walls (0.35);
                            // 0 keeps it whole, as before (27/11)
                            static const float sky_walls = [] {
                                const char *v = std::getenv("M2_DXR_SKY_WALLS");
                                if (!v || !*v) return 0.35f;
                                const float f = float(std::atof(v));
                                return f <= 0.0f ? 1.0f : std::min(f, 1.0f);
                            }();
                            shade.sky_walls = sky_walls;
                            // M2_DXR_SKY_WORLD=0 / M2_DXR_SUN_WORLD=0: the sky's rays, the
                            // sun's disc rotated with the screen again, as before 28/11
                            static const uint32_t stable = [] {
                                const char *sky = std::getenv("M2_DXR_SKY_WORLD"), *sun = std::getenv("M2_DXR_SUN_WORLD");
                                const char *normal = std::getenv("M2_DXR_NORMAL_OFFSET"); // 0: the sun ray leaves along the sun only
                                return uint32_t((sky && sky[0] == '0') ? 0 : 1) | uint32_t((sun && sun[0] == '0') ? 0 : 2) |
                                       uint32_t((normal && normal[0] == '0') ? 0 : 4);
                            }();
                            shade.stable = stable;
                            // M2_DXR_MIN_START: the sun ray's least start (0.012 true units; 0 = as before 29/11)
                            static const float min_start = [] {
                                const char *v = std::getenv("M2_DXR_MIN_START");
                                return v && *v ? std::max(float(std::atof(v)), 0.0f) : 0.012f;
                            }();
                            shade.min_start = min_start;
                            shade.sky_radius = dxr_sky_radius;
                            shade.sun_radius = dxr_sun_size * 0.5f * 3.14159265f / 180.0f;
                            shade.shaft = dxr_shafts;
                            shade.shaft_dist = dxr_shaft_dist;
                            shade.physical_air = use_fixed && !imported_track && shelter_air ? 2u : 0u;
                            shade.fixed_opaque_begin = gpu.fixed_opaque_begin();
                            if (fixed_scenery.camera_valid)
                                std::copy_n(render_view.begin() + 3, 3, shade.up);
                            if (!shade.physical_air && shade.shaft > 0.0f) {
                                const double steps = game->board().shaft_route(pose_polys != nullptr) * 12.0 / shade.shaft_dist;
                                shade.shaft_phase = float(steps - std::floor(steps));
                            }
                            shade.focus[0] = frame->focus[0];
                            shade.focus[1] = frame->focus[1];
                            lit = dxr_scene.build(dxr_triangles, &shade);
                        }
                    }
                    if (!frame) dxr_scene.build(dxr_triangles);
                    if (lit) gpu.apply_shadow(cmd, raster_target);
                }
                // apres les ombres, avant le niveau 1 : les halos suivent l'image affichee
                if (nightona::requested()) night_glow.apply(cmd, raster_target, raster_width * aa, raster_height * aa, aa,
                                 cfg.night_glow, cfg.night_star);
                nightona::dim = float(cfg.night_dim) * 0.01f; // reglable en course (image suivante)
                if (aa > 1) SDL_GenerateMipmapsForGPUTexture(cmd, raster_target);
                shown = raster_target;
                shown_scale = 1;
            } else
#endif
            if (scale > 1 && hires) {
                gpu.render(cmd, hires, screen_w, H, game->board().video(), scale, 0, 0, false, pose_polys, game->board().scenery()->canyon_lens);
                SDL_GenerateMipmapsForGPUTexture(cmd, hires);
                shown = hires, shown_scale = scale;
            } else {
                const bool rendered = gpu.render(cmd, screen, screen_w, H, game->board().video(), 1, 0, 0, false, pose_polys, game->board().scenery()->canyon_lens);
#ifndef M2_MOBILE
                if (!rendered && raster_capture) {
                    SDL_SubmitGPUCommandBuffer(cmd);
                    return fail("GPU raster");
                }
#else
                (void)rendered;
#endif
                shown = screen, shown_scale = 1;
            }
            if (dxr_scene.ok() && !dxr_shadows) dxr_scene.build(dxr_triangles);
            last_render_was_pose = pose_polys != nullptr;
            new_frame = false;
        }
        if (new_frame) {
            void *p = SDL_MapGPUTransferBuffer(dev, upload, true);
            screen_w = game->screen_width();
            std::memcpy(p, game->screen().data(), size_t(screen_w) * H * 4);
#ifndef M2_MOBILE
            if (present_trace) software_digest = game->board().video().screen_hash();
#endif
            SDL_UnmapGPUTransferBuffer(dev, upload);
            SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = upload;
            src.pixels_per_row = Uint32(screen_w);
            SDL_GPUTextureRegion dst{};
            dst.texture = screen;
            dst.w = Uint32(screen_w);
            dst.h = H;
            dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, true);
            SDL_EndGPUCopyPass(copy);
            shown = screen, shown_scale = 1;
            new_frame = false;
        }

        ImDrawData *draw = nullptr;
#ifndef M2_MOBILE
        if (pc_home && solo && native_fault) {
            home_message = launcher.error();
            cancel_start();
        }
        bool music_overlay = !in_launcher && !local_menu && !solo && !hub_hidden() &&
                             cfg.player.visible && player.active();
        const bool fps_overlay = cfg.show_fps && game && !in_launcher && !local_menu && !solo && !hub_hidden();
        const bool cassette = app::MusicPanel::is_tape(cfg.player.skin);
        const float music_level = (cfg.mute || player.muted()) ? 0.f : cfg.music_volume;
        if (music_overlay && cassette) {
            // Tick before the ImGui decision so a hidden deck costs no draw pass.
            const double previous=deck.travel;
            music_overlay=deck.update(hud_time_ns/1e9,player.status(),music_level,cfg.player.hide_cassette);
            const bool silent=cfg.mute || !running || (pair.seat && !pair.raced);
            deck_audio.sync(app::music_display::tape_cue(previous,deck.travel),
                            silent ? 0.f : cfg.volume*cfg.effects_volume);
        } else if (deck.started || deck.wake) {
            deck_audio.close();
            deck={};
        }
        const bool local_screen = pair.seat && (!pair.raced || local_menu || in_launcher);
        bool show_numbers = false;
#ifdef _WIN32
        if(pair.seat && pair.route.active()) show_numbers = pair.raceTicks<240 || local_menu || !pair.route.connected ||
            (link && static_cast<LocalCable*>(link.get())->identifying());
#endif
        const bool hub_screen = hub_in_game && hub_hidden();
        const bool draw_home = local_screen || (pc_home && !settings && (in_launcher || solo || hub_screen));
        std::string hub_line;
        if (hub_screen && hub_net) {
            if (hub_race_state == HubRace::Over)
                hub_line = TXF("Course terminée. En attente des autres joueurs : %d/%d", hub_net->finished(), hub_net->present());
            else if (!hub_net->linked()) hub_line = TX("Connexion aux autres joueurs...");
            else if (hub_net->ready() > 0) hub_line = TXF("Sur la ligne de départ : %d joueurs sur %d", hub_net->ready(), hub_net->present());
            else hub_line = TX("Préparation de la course...");
        }
        home_menu.set_loading(pair.finished ? TX("Course terminée") : hub_line);
        // the game's attract behind the home, once it is in attract (not its
        // boot, nor the results after a race): else the drawn scene
        const bool attract_shown = attract_bg && hardware && have_frame && draw_home && rt::PcSolo::in_attract(game->board());
        const float reveal = reveal_at ? std::clamp(float(now - reveal_at) / 240'000'000.f, 0.f, 1.f) : 1.f;
#endif
        if (in_launcher
#ifdef M2_MOBILE
            || game != nullptr
#else
            || draw_home || music_overlay || fps_overlay || show_numbers || reveal < 1.f
#endif
        ) {
            ImGui_ImplSDLGPU3_NewFrame();
#ifndef M2_MOBILE
            if (pc_home || pair.seat) {
                // The home is shared. In local play each pause screen must
                // follow its own driver, including after SDL re-enumeration.
                SDL_Gamepad *local_pad = pair.menu_pad ? SDL_GetGamepadFromID(pair.menu_pad) : nullptr;
                int count = pair.seat ? int(local_pad != nullptr) : int(devices.pads.size());
#ifdef _WIN32
                if(local_setup.active) count=0; // buttons identify seats; keyboard and mouse edit the setup
#endif
                ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual,
                    pair.seat ? &local_pad : devices.pads.data(), count);
                // With no pads the backend returns without sending key-up.
                auto &io = ImGui::GetIO();
                if (!count && (io.BackendFlags & ImGuiBackendFlags_HasGamepad))
                    for (int key = ImGuiKey_GamepadStart; key <= ImGuiKey_GamepadRStickDown; ++key)
                        io.AddKeyEvent(ImGuiKey(key), false);
            }
#endif
            ImGui_ImplSDL3_NewFrame();
#ifndef M2_MOBILE
            if (capture_image) {
                ImGui::GetIO().DisplaySize = {float(window_width), float(window_height)};
                ImGui::GetIO().DisplayFramebufferScale = {1.f, 1.f};
            }
#endif
            ImGui::NewFrame();
#ifndef M2_MOBILE
            if (draw_home) {
                home_menu.set_live(attract_shown);
                home_menu.set_hdr(hdr_active, hdr10, hdr_reason);
                {   // the quick switches: the settings' own values
                    app::HomeMenu::Quick quick;
#ifdef M2_RAY_TRACING
                    quick.shadows = &cfg.sun_shadows, quick.sky = &cfg.sky_light;
#endif
                    quick.smooth = &cfg.interpolate;
                    quick.ready = cfg.uses_hardware_renderer() && cfg.draw_mode == 0;
#ifdef M2_MAGPIE
                    if (!pair.seat) {
                        quick.native_level = &cfg.native_vibrance;
                        quick.applied_level = native_path ? native_grade : -1;
                    }
#endif
                    home_menu.set_quick(quick);
                }
                home_menu.set_game_length(cfg.game_length);
                home_menu.set_update("", app::update_busy());
                auto home_action = app::HomeMenu::Stay;
#ifdef _WIN32
                const bool assigning=local_setup.active;
                if(assigning) {
                    if(local_setup.draw(devices,cfg,home_menu.display_font(),home_menu.body_font()))
                        home_action=app::HomeMenu::DualScreen;
                } else
#endif
                home_action = home_menu.draw(pc_race || (local_screen && pair.raced), solo || hub_screen || (local_screen && !pair.raced),
                    cfg.night_mode, local_screen && in_launcher ? launcher.error().c_str() : home_message.c_str(), 1.f, [&] {
                    return wheel_screen.draw_preview(cfg, devices);
                }, pair.seat, cfg.original_track, pair.seats, &cfg);
                if (home_menu.quick_changed()) cfg.save();
                if (home_menu.language_changed()) {
                    cfg.language = app::i18n::current();
                    cfg.save();
                    launcher.language_changed();
                }
                if (home_menu.game_length_changed()) { // the next race's laps, kept for every player
                    cfg.game_length = home_menu.game_length();
                    rt::PcSolo::game_length = unsigned(cfg.game_length);
                    cfg.save();
                }
                switch (home_action) {
                case app::HomeMenu::Update: app::check_for_updates(window); break;
#ifdef _WIN32
                case app::HomeMenu::MusicChanged: cfg.save(); break;
                case app::HomeMenu::Day:
                case app::HomeMenu::Night:
                    cfg.night_mode = home_action == app::HomeMenu::Night;
                    cfg.save();
                    break;
#endif
                case app::HomeMenu::Play: {
#ifdef _WIN32
                    const bool play_night = cfg.night_mode && !app::courses::extra(home_menu.layout());
                    if (play_night != night_at_start && launcher.rom_ok()) {
                        const auto request = home_menu.request();
                        const auto course = std::to_string(1 + home_menu.layout());
                        int current_w = window_width, current_h = window_height;
                        SDL_GetWindowSize(window, &current_w, &current_h);
                        const auto size = std::to_string(current_w) + "x" + std::to_string(current_h);
                        std::vector<const char *> args = {argv[0], "--rom", cfg.rom_path.c_str(), "--profile", app::Config::profile.c_str(),
                            "--start-solo", course.c_str(), "--transmission",
                            request.transmission == rt::RaceTransmission::Manual ? "manual" : "automatic",
                            "--race-mode", request.mode == rt::RaceMode::TimeAttack ? "time-attack" : "normal"};
                        if (solo_startup == rt::SoloStartup::Direct) args.push_back("--direct-solo");
                        // A saved 4K preset also restores the left edge, including negative coordinates.
                        int valid_w, valid_h;
                        if (!cfg.fullscreen && !cfg.window_4k && app::panorama::parse_size(size, valid_w, valid_h))
                            args.insert(args.end(), {"--window", size.c_str()});
                        args.push_back(nullptr);
                        cfg.save();
                        save_nv();
                        const SDL_PropertiesID props = SDL_CreateProperties();
                        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data());
                        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
                        if (race_environment) {
                            SDL_SetEnvironmentVariable(race_environment.get(), "M2_NIGHTONA", play_night ? "1" : "0", true);
                            SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, race_environment.get());
                        }
                        SDL_Process *race = SDL_CreateProcessWithProperties(props);
                        SDL_DestroyProperties(props);
                        if (race) {
                            SDL_DestroyProcess(race);
                            running = false;
                        } else home_message = TX("Impossible de lancer la course.");
                        break;
                    }
#endif
                    begin_solo(home_menu.request());
                    break;
                }
                case app::HomeMenu::Resume: if (pair.seat) local_menu = false; else in_launcher = false; break;
                case app::HomeMenu::AdjustGrade:
                    launcher.open_native_grade();
                    settings = true;
                    break;
                case app::HomeMenu::Settings:
                    if (launcher.page() == app::Launcher::PageWheels || (launcher.page() == app::Launcher::PageNetwork && !hub)) launcher.open(app::Launcher::PageGame);
                    settings = true;
                    break;
                case app::HomeMenu::Wheels: launcher.open(app::Launcher::PageWheels), settings = true; break;
                case app::HomeMenu::Multiplayer: launcher.open(app::Launcher::PageNetwork), settings = true; break;
#ifdef _WIN32
                case app::HomeMenu::DualScreen: {
                    if(!assigning) {
                        local_setup.open(home_menu.local_players(),devices,cfg);
                        break;
                    }
                    const int players=local_setup.plan.count;
                    const auto allocation=local_setup.plan.encode();
                    std::error_code rom_error;
                    if(!std::filesystem::is_regular_file(std::filesystem::u8path(cfg.rom_path), rom_error)) {
                        local_setup.active=true;
                        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Daytona Reborn",
                            TX("Impossible d’ouvrir la ROM arcade. Vérifiez son emplacement dans les réglages du jeu."), window);
                        break;
                    }
                    cfg.save();
                    if(cfg.save_failed) {local_setup.active=true; break;}
                    const char *base=SDL_GetBasePath();
                    const std::string helper=std::string(base ? base : "")+"Daytona-DualScreen.exe";
                    const auto profile=app::Config::pref_dir();
                    const char *args[]={helper.c_str(), cfg.rom_path.c_str(), profile.c_str(), app::i18n::current().c_str(), players == 3 ? "3" : "2", allocation.c_str(), nullptr};
                    const SDL_PropertiesID props=SDL_CreateProperties();
                    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char **>(args));
                    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN,true);
                    // Pass the shared bindings' owner to this group of processes only.
                    std::unique_ptr<SDL_Environment, decltype(&SDL_DestroyEnvironment)> local_env(
                        SDL_CreateEnvironment(true), SDL_DestroyEnvironment);
                    const int owner=local_setup.owner();
                    const bool ready=local_env &&
                        SDL_SetEnvironmentVariable(local_env.get(), "DAYTONA_LOCAL_ACCESSORY_SEAT",
                                                   std::to_string(owner).c_str(), true) &&
                        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, local_env.get());
                    SDL_Process *helper_process=ready ? SDL_CreateProcessWithProperties(props) : nullptr;
                    SDL_DestroyProperties(props);
                    if (helper_process) { SDL_DestroyProcess(helper_process); running=false; }
                    else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Daytona Reborn",SDL_GetError(),window);
                    break;
                }
#endif
                case app::HomeMenu::Quit: running = false; break;
                case app::HomeMenu::Cancel:
                    if (!hub_screen) { cancel_start(); break; }
                    // the host ends the race for everyone; a guest leaves the party
                    if (hub_race_state == HubRace::Over && hub && hub->is_host()) hub->regroup();
                    else {
                        leave_party();
                        solo = pc_race = false;
                        launcher.open(app::Launcher::PageNetwork);
                        in_launcher = settings = true;
                    }
                    break;
                default: break;
                }
            } else
#endif
            if (in_launcher) switch (launcher.draw(game != nullptr, devices
#ifndef M2_MOBILE
                , pc_home
#endif
                )) {
            case app::Launcher::StartGame:
            case app::Launcher::Reset:
                if (start_game()) in_launcher = false, have_frame = false;
                break;
            case app::Launcher::Resume: in_launcher = false; break;
            case app::Launcher::Quit: running = false; break;
#ifndef M2_MOBILE
            case app::Launcher::Back: launcher.leave(), settings = false; break;
#endif
            default: break;
            }
#ifdef M2_MOBILE
            else app::draw_touch_controls(touch);
#else
            if (music_overlay) {
                const float aspect = cfg.arcade_43() ? 4.f/3.f : float(screen_w)/H;
                if (cassette) {
                    const auto model = cfg.player.skin==app::MusicPanel::Skin::RandomTape
                        ? tape_shuffle.pick(deck.shown.playback_id) : cfg.player.skin;
                    app::draw_race_music(cfg.player,deck.shown,deck.volume,aspect,deck.travel,model);
                } else app::draw_race_music(cfg.player,player.status(),music_level,aspect,0.,cfg.player.skin);
            }
            if (fps_overlay && !draw_home) app::draw_frame_counter(frame_counter.value());
            if (!draw_home && !in_launcher && reveal < 1.f) {
                const auto *view = ImGui::GetMainViewport();
                ImGui::GetForegroundDrawList()->AddRectFilled(view->Pos,
                    {view->Pos.x + view->Size.x, view->Pos.y + view->Size.y},
                    IM_COL32(0, 0, 0, int(255 * (1 - reveal))));
            }
#endif
#if defined(_WIN32) && !defined(M2_MOBILE)
            if(show_numbers) app::local::identify(pair.seat,pair.route,home_menu.display_font(),home_menu.body_font());
            if (draw_home || in_launcher) {
                static unsigned last_save = cfg.save_serial;
                static double saved_until = 0;
                if (last_save != cfg.save_serial) {
                    last_save = cfg.save_serial;
                    saved_until = ImGui::GetTime() + 1.25;
                }
                if (cfg.save_failed || ImGui::GetTime() < saved_until) {
                    const auto *vp = ImGui::GetMainViewport();
                    const float s = std::min(vp->Size.x / 1300.f, vp->Size.y / 1080.f);
                    const char *notice = cfg.save_failed ? TX("Réglages non enregistrés. Vérifiez l’accès au profil.") :
                                                         TX("Réglages enregistrés");
                    ImGui::PushFont(home_menu.body_font(), 27 * s);
                    const auto span = ImGui::CalcTextSize(notice);
                    const auto origin = ImVec2(vp->Pos.x + (vp->Size.x - span.x) * .5f, vp->Pos.y + 10 * s);
                    auto *dl = ImGui::GetForegroundDrawList();
                    dl->AddRectFilled({origin.x-16*s, origin.y-6*s},
                                      {origin.x+span.x+16*s, origin.y+span.y+6*s},
                                      cfg.save_failed ? IM_COL32(153,25,25,255) : IM_COL32(4,79,57,244), 10*s);
                    dl->AddText(origin, IM_COL32_WHITE, notice);
                    ImGui::PopFont();
                }
            }
#endif
            sync_native_audio();
            ImGui::Render();
            draw = ImGui::GetDrawData();
            ImGui_ImplSDLGPU3_PrepareDrawData(draw, cmd);
        }

#ifndef M2_MOBILE
        if (capture_image) {
            swap = capture_image;
            sw = Uint32(window_width);
            sh = Uint32(window_height);
        } else if (!native_resolution)
#else
        SDL_GPUTexture *swap = nullptr;
        Uint32 sw = 0, sh = 0;
#endif
            if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &swap, &sw, &sh)) return fail("swapchain");
        if (swap) {
            SDL_GPUTexture *target = swap;
#ifndef M2_MOBILE
            if (hdr_active) {
                target = hdr_present.scene(sw, sh);
                if (!target) {
                    SDL_Log("HDR10 intermediate allocation failed: %s", SDL_GetError());
                    SDL_GPUColorTargetInfo clear{};
                    clear.texture = swap;
                    clear.load_op = SDL_GPU_LOADOP_CLEAR;
                    clear.store_op = SDL_GPU_STOREOP_STORE;
                    clear.clear_color = SDL_FColor{0, 0, 0, 1};
                    if (auto *pass = SDL_BeginGPURenderPass(cmd, &clear, 1, nullptr))
                        SDL_EndGPURenderPass(pass);
                    SDL_SubmitGPUCommandBuffer(cmd);
                    capture_status = 1;
                    break;
                }
            } else if (sdr_curve_ready) {
                if (SDL_GPUTexture *scene = sdr_curve.scene(sw, sh)) target = scene;
            }
#endif
            bool painted = false;
#ifndef M2_MOBILE
            // the menu paints its own background when the races do not run behind it
            if (have_frame && (!draw_home || attract_shown))
#else
            if (have_frame)
#endif
            { // the game's screen at its own shape, letterboxed
                const double scale = std::min(double(sw) / screen_w, double(sh) / H);
                const Uint32 dw = Uint32(screen_w * scale), dh = Uint32(H * scale);
                // a higher resolution frame: from its smallest level still at least the window's size
                Uint32 level = 0;
                while (shown == hires && int(level) + 1 < hires_levels && Uint32((H * shown_scale) >> (level + 1)) >= dh)
                    ++level;
                SDL_GPUBlitInfo blit{};
                blit.source.texture = shown;
                blit.source.mip_level = level;
                blit.source.w = Uint32(screen_w * shown_scale) >> level;
                blit.source.h = Uint32(H * shown_scale) >> level;
                blit.destination.texture = target;
                blit.destination.x = (sw - dw) / 2;
                blit.destination.y = (sh - dh) / 2;
                blit.destination.w = dw;
                blit.destination.h = dh;
#ifndef M2_MOBILE
                if (raster_target && shown == raster_target) {
                    blit.source.mip_level = raster_scale > 1 ? 1u : 0u;
                    blit.source.w = raster_width;
                    blit.source.h = raster_height;
                    const double fit = std::min(double(sw) / raster_width, double(sh) / raster_height);
                    blit.destination.w = std::min(sw, Uint32(std::lround(raster_width * fit)));
                    blit.destination.h = std::min(sh, Uint32(std::lround(raster_height * fit)));
                    blit.destination.x = (sw - blit.destination.w) / 2;
                    blit.destination.y = (sh - blit.destination.h) / 2;
                }
#endif
                if (cfg.arcade_43()) {
                    // Present the original raster on a 4:3 canvas without changing
                    // its logical resolution or the view used to render the scene.
                    constexpr double arcade_aspect = 4.0 / 3.0;
                    blit.destination.w = Uint32(std::lround(std::min(double(sw), sh * arcade_aspect)));
                    blit.destination.h = Uint32(std::lround(std::min(double(sh), sw / arcade_aspect)));
                    blit.destination.x = (sw - blit.destination.w) / 2;
                    blit.destination.y = (sh - blit.destination.h) / 2;
                }
#ifndef M2_MOBILE
                if (pc_race && hardware && !raster_reported && raster_capture) {
                    std::printf("daytona: race source %ux%u, swapchain %ux%u, destination %ux%u at %u,%u\n",
                                blit.source.w, blit.source.h, sw, sh, blit.destination.w,
                                blit.destination.h, blit.destination.x, blit.destination.y);
                    raster_reported = true;
                }
#endif
                blit.load_op = SDL_GPU_LOADOP_CLEAR;
                blit.clear_color = SDL_FColor{0, 0, 0, 1};
                blit.filter = SDL_GPU_FILTER_LINEAR;
                SDL_BlitGPUTexture(cmd, &blit);
                painted = true;
            }
            if (draw || !painted) { // the launcher on top (or a clear screen)
                SDL_GPUColorTargetInfo ct{};
                ct.texture = target;
                ct.load_op = painted ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
                ct.store_op = SDL_GPU_STOREOP_STORE;
                ct.clear_color = SDL_FColor{0.05f, 0.05f, 0.08f, 1};
                SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
                if (draw) ImGui_ImplSDLGPU3_RenderDrawData(draw, cmd, pass);
                SDL_EndGPURenderPass(pass);
            }
#ifndef M2_MOBILE
            if (mire) { // the colour test pattern over everything, then the same display passes
                SDL_GPUBlitInfo blit{};
                blit.source.texture = mire;
                blit.source.w = mire_w;
                blit.source.h = mire_h;
                blit.destination.texture = target;
                blit.destination.w = sw;
                blit.destination.h = sh;
                blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
                blit.filter = SDL_GPU_FILTER_NEAREST;
                SDL_BlitGPUTexture(cmd, &blit);
            }
            if (target != swap) vibrance::apply(cmd,target,sw,sh);

            if (hdr_active && !hdr_present.compose(cmd, swap)) {
                SDL_Log("HDR10 composition failed: %s", SDL_GetError());
                SDL_SubmitGPUCommandBuffer(cmd);
                capture_status = 1;
                break;
            }
            if (!hdr_active && target != swap && !sdr_curve.compose(cmd, swap)) {
                SDL_Log("Display curve composition failed: %s", SDL_GetError());
                SDL_SubmitGPUCommandBuffer(cmd);
                capture_status = 1;
                break;
            }
#endif
        }
#ifndef M2_MOBILE
        if (raster_capture && !running && swap && hardware_rasterized && pc_race) {
            const bool native = raster_target && shown == raster_target;
            raster_captured = save_home_capture(dev, cmd, shown,
                SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                native ? raster_width : Uint32(screen_w * shown_scale),
                native ? raster_height : Uint32(H * shown_scale),
                raster_capture, native && raster_scale > 1 ? 1u : 0u);
            if (!raster_captured) SDL_Log("Race raster capture failed: %s", SDL_GetError());
            // Diagnostic: M2_CAPTURE_DISPLAYED=FILE.bmp also saves the window's
            // image after the SDR display curve (the frame above is submitted).
            const char *displayed = std::getenv("M2_CAPTURE_DISPLAYED");
            if (raster_captured && displayed && *displayed && !hdr_active && sdr_curve_ready) {
                const SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_2D, app::Hdr10Present::scene_format,
                    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, sw, sh, 1, 1,
                    SDL_GPU_SAMPLECOUNT_1, 0};
                SDL_GPUCommandBuffer *again = SDL_AcquireGPUCommandBuffer(dev);
                SDL_GPUTexture *copy = again ? SDL_CreateGPUTexture(dev, &info) : nullptr;
                if (!copy || !sdr_curve.compose(again, copy) ||
                    !save_home_capture(dev, again, copy, app::Hdr10Present::scene_format, sw, sh, displayed, 0u))
                    SDL_Log("Displayed capture failed: %s", SDL_GetError());
                if (copy) SDL_ReleaseGPUTexture(dev, copy);
            }
        } else if (capture_image) {
            if (!save_home_capture(dev, cmd, capture_image, ii.ColorTargetFormat, sw, sh, capture_home)) {
                SDL_Log("Home capture failed: %s", SDL_GetError());
                capture_status = 1;
            }
            running = false;
        } else if (hardware_trace) {
            const bool eligible = swap && pc_race && !in_launcher && have_frame &&
                                  !draw_home && !draw && hardware && shown_scale == 1 && reveal >= 1.f;
            if (!hardware_trace->submit(cmd, shown, eligible, hardware_rasterized, sw, sh, Uint32(screen_w))) {
                capture_status = 1;
                running = false;
            } else if (hardware_trace->ended() || (!solo && !pc_race)) {
                running = false;
            }
        } else {
            // Diagnostic: M2_CAPTURE_EVERY=N with M2_CAPTURE_DIR=FOLDER saves one
            // presented frame in N (the raster, as --capture-raster) while the
            // game runs, attract mode included: a place the scripted race does
            // not reach (the Canyon tunnel, 23/11). It waits for the GPU.
            static const unsigned capture_every = [] {
                const char *v = std::getenv("M2_CAPTURE_EVERY");
                return v ? unsigned(std::max(std::atoi(v), 0)) : 0u;
            }();
            static const char *capture_dir = std::getenv("M2_CAPTURE_DIR");
            static const unsigned long long capture_from = [] { // M2_CAPTURE_FROM: first one counted
                const char *v = std::getenv("M2_CAPTURE_FROM");
                return v ? std::strtoull(v, nullptr, 10) : 0ull;
            }();
            static unsigned long long capture_count = 0;
            // M2_CAPTURE_GAME_FRAME=1: counted in game frames (the board's), not
            // presented ones, so two replays capture the same moments (27/11).
            static const bool capture_game_frame = [] {
                const char *v = std::getenv("M2_CAPTURE_GAME_FRAME");
                return v && v[0] == '1';
            }();
            static unsigned long long capture_last = ~0ull;
            bool submitted;
            bool capture_now = false;
            if (capture_every && capture_dir && *capture_dir && swap && shown && hardware_rasterized) {
                if (capture_game_frame) {
                    capture_count = game->board().frame();
                    capture_now = capture_count >= capture_from && (capture_last == ~0ull || capture_count / capture_every != capture_last / capture_every);
                    if (capture_now) capture_last = capture_count;
                } else {
                    capture_now = ++capture_count >= capture_from && capture_count % capture_every == 0;
                }
            }
            if (capture_now) {
                const bool native = raster_target && shown == raster_target;
                char path[600];
                std::snprintf(path, sizeof path, "%s/f%07llu.bmp", capture_dir, capture_count);
                submitted = save_home_capture(dev, cmd, shown, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                    native ? raster_width : Uint32(screen_w * shown_scale),
                    native ? raster_height : Uint32(H * shown_scale), path, native && raster_scale > 1 ? 1u : 0u);
            } else {
                submitted = SDL_SubmitGPUCommandBuffer(cmd);
            }
            if (net_test && swap && submitted) {
                const double s = double(SDL_GetTicksNS() - net_test_start) / 1e9;
                const SDL_WindowFlags wf = SDL_GetWindowFlags(window);
                net_test->window.clear();
                if (wf & SDL_WINDOW_HIDDEN) net_test->window += 'c';
                if (wf & SDL_WINDOW_MINIMIZED) net_test->window += 'r';
                if (wf & SDL_WINDOW_OCCLUDED) net_test->window += 'm';
                if (!(wf & SDL_WINDOW_INPUT_FOCUS)) net_test->window += 'f';
                if (net_test->window.empty()) net_test->window = "-";
                net_test->line(s, draw_home ? "attente" : settings ? "reglages" : in_launcher ? "accueil" : "course",
                               game ? &game->board() : nullptr, hub_net.get());
                if (!hdr_active && sdr_curve_ready && net_test->picture_due(s, in_launcher || draw_home)) {
                    // the window's picture again, after the display curve
                    const SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_2D, app::Hdr10Present::scene_format,
                        SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, sw, sh, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
                    SDL_GPUCommandBuffer *again = SDL_AcquireGPUCommandBuffer(dev);
                    SDL_GPUTexture *copy = again ? SDL_CreateGPUTexture(dev, &info) : nullptr;
                    if (!copy || !sdr_curve.compose(again, copy) ||
                        !save_home_capture(dev, again, copy, app::Hdr10Present::scene_format, sw, sh, net_test->picture_path(s).c_str(), 0u))
                        SDL_Log("Test picture failed: %s", SDL_GetError());
                    if (copy) SDL_ReleaseGPUTexture(dev, copy);
                }
            }
            if(swap && submitted && game) pair.rendered(game->frames());
            // Without smoothing the display may show the same game picture twice: counted once.
            if (swap && submitted && game && !in_launcher && (pose_polys || game->frames() != counted_frame)) {
                counted_frame = game->frames();
                frame_counter.picture(SDL_GetTicksNS());
            }
            if (present_trace) {
                const bool eligible = swap && pc_race && !in_launcher && have_frame &&
                                      !draw_home && !draw && !hardware && reveal >= 1.f;
                if (!present_trace->sample(submitted, eligible, sw, sh, screen_w, software_digest)) {
                    std::fprintf(stderr, "daytona: software present trace interrupted\n");
                    capture_status = 1;
                    running = false;
                } else if (present_trace->ended() || (!solo && !pc_race)) {
                    running = false;
                }
            }
        }
#else
        SDL_SubmitGPUCommandBuffer(cmd);
#endif
    }

#ifndef M2_MOBILE
    if (present_trace && !present_trace->finish()) {
        std::fprintf(stderr, "daytona: incomplete software present trace\n");
        capture_status = 1;
    }
#endif
    save_nv();
#ifndef M2_MOBILE
    if (!capture_home)
#endif
        cfg.save();
    if (game) std::printf("daytona: %llu frames\n", (unsigned long long)game->frames());
    if (native_audio.available()) {
        const bool paused = native_audio.pause();
        const auto stats = native_audio.stats();
        native_fault |= !paused || stats.failed || stats.invalid;
        if (timed_audio_active) {
            if (!stats.callbacks || !stats.frames) {
                std::fprintf(stderr, "daytona: audio timing probe received no completed callback\n");
                native_fault = true;
            }
            std::printf("daytona: audio timing packets pending=%u retimed=%u\n",
                        stats.queued_packets, stats.late_packets);
        }
        std::printf("daytona: native audio callbacks=%u frames=%u queued=%u overflows=%u failed=%u invalid=%u unsupported=%u unsupported_modulation=%u\n",
            stats.callbacks, stats.frames, stats.queued, stats.overflows, stats.failed, stats.invalid, stats.unsupported,
            stats.unsupported_modulation);
    }
    native_audio.close();
#ifndef M2_MOBILE
    deck_audio.close();
    player.close();
    local_music.close();
#endif
    audio.close();
    SDL_WaitForGPUIdle(dev);
#ifndef M2_MOBILE
    if (hardware_trace) {
        if (!hardware_trace->finish()) {
            std::fprintf(stderr, "daytona: incomplete hardware present trace\n");
            capture_status = 1;
        }
        hardware_trace.reset();
    }
#ifdef M2_MAGPIE
    app::magpie::close();
#endif
    vibrance::close();
    hdr_present.reset();
    sdr_curve.reset(); // before the device goes
    night_glow.reset(); // release the night passes before SDL destroys their device
    if (hud_preview) SDL_ReleaseGPUTexture(dev, hud_preview);
    if (home_logo) SDL_ReleaseGPUTexture(dev, home_logo);
    if (mire) SDL_ReleaseGPUTexture(dev, mire);
    if (capture_image) SDL_ReleaseGPUTexture(dev, capture_image);
    if (raster_target) SDL_ReleaseGPUTexture(dev, raster_target);
    if (raster_capture && !raster_captured) capture_status = 1;
#endif
    dxr_scene.shutdown();
    gpu.shutdown();
    ImGui_ImplSDLGPU3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_ReleaseGPUTransferBuffer(dev, upload);
    SDL_ReleaseGPUTexture(dev, screen);
    if (hires) SDL_ReleaseGPUTexture(dev, hires);
    SDL_ReleaseWindowFromGPUDevice(dev, window);
    SDL_DestroyGPUDevice(dev);
    ffb.close();
#if defined(_WIN32) && !defined(M2_MOBILE)
    pair.unregister_view();
#endif
    SDL_DestroyWindow(window);
    devices.close_all();
    SDL_Quit();
#ifndef M2_MOBILE
    if (player_input_capture) {
        const bool completed = !capture_status && start_solo_ok && !native_fault && game &&
            (game->frames() == max_frames || game->race_status() == rt::RaceStatus::Finished);
        if (!player_input_capture->close(completed, game ? game->frames() : 0)) {
            std::fprintf(stderr, "daytona: incomplete input trace\n");
            return 1;
        }
    }
    return capture_status || !start_solo_ok || (audio_timing_probe && native_fault) ? 1 : 0;
#else
    return 0;
#endif
}
