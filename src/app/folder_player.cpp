#include "app/folder_player.h"
#include "app/music_tags.h"
#include "app/playlist_order.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <vector>

#define DR_WAV_IMPLEMENTATION
#define DR_MP3_IMPLEMENTATION
#define DR_FLAC_IMPLEMENTATION
#include <dr_wav.h>
#include <dr_mp3.h>
#include <dr_flac.h>

namespace app {
namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;

std::string utf8(const fs::path &p) {
    auto s = p.u8string();
    return {reinterpret_cast<const char *>(s.data()), s.size()};
}

struct Track {
    fs::path path;
    std::string ext;
};

void mp3_tags(void *user, const drmp3_metadata *block) {
    auto &tags = *static_cast<MusicTags *>(user);
    if (!block->pRawData) return;
    const std::string_view data(static_cast<const char *>(block->pRawData), block->rawDataSize);
    if (block->type==DRMP3_METADATA_TYPE_ID3V1) tags.id3v1(data);
    if (block->type==DRMP3_METADATA_TYPE_ID3V2) tags.id3v2(data);
}

void flac_tags(void *user, drflac_metadata *block) {
    if (block->type!=DRFLAC_METADATA_BLOCK_TYPE_VORBIS_COMMENT) return;
    auto &tags = *static_cast<MusicTags *>(user);
    const auto &comments = block->data.vorbis_comment;
    drflac_vorbis_comment_iterator it;
    drflac_init_vorbis_comment_iterator(&it, comments.commentCount, comments.pComments);
    drflac_uint32 size;
    while (const char *entry = drflac_next_vorbis_comment(&it,&size)) {
        const std::string_view field(entry,size);
        if (tags.artist.empty() && size>=7 && SDL_strncasecmp(entry,"ARTIST=",7)==0)
            tags.artist = MusicTags::text(field.substr(7),MusicTags::Utf8);
        if (tags.title.empty() && size>=6 && SDL_strncasecmp(entry,"TITLE=",6)==0)
            tags.title = MusicTags::text(field.substr(6),MusicTags::Utf8);
        if (!tags.artist.empty() && !tags.title.empty()) break;
    }
}

void wav_tags(drwav &wav, MusicTags &tags) {
    for (drwav_uint32 i=0; i<wav.metadataCount; ++i) {
        const auto &item = wav.pMetadata[i];
        if (item.type==drwav_metadata_type_unknown) {
            const auto &chunk = item.data.unknown;
            if (chunk.pData && SDL_strncasecmp(reinterpret_cast<const char *>(chunk.id),"id3 ",4)==0)
                tags.id3v2({reinterpret_cast<const char *>(chunk.pData),chunk.dataSizeInBytes});
            continue;
        }
        const bool artist = item.type==drwav_metadata_type_list_info_artist;
        if (!artist && item.type!=drwav_metadata_type_list_info_title) continue;
        const auto &info = item.data.infoText;
        auto &field = artist ? tags.artist : tags.title;
        if (field.empty() && info.pString)
            field = MusicTags::text({info.pString,info.stringLength},MusicTags::Info);
    }
    drwav_free(drwav_take_ownership_of_metadata(&wav),nullptr);
}

struct Decoder {
    drwav wav{};
    drmp3 mp3{};
    drflac *flac = nullptr;
    bool wave = false, mpeg = false;
    unsigned channels = 0, rate = 0;
    uint64_t length = 0;

    explicit Decoder(const Track &file, MusicTags *tags=nullptr) {
        const auto *path = file.path.c_str();
#ifdef _WIN32
        constexpr auto open_wav = drwav_init_file_w;
        constexpr auto tagged_wav = drwav_init_file_with_metadata_w;
        constexpr auto open_mp3 = drmp3_init_file_with_metadata_w;
        constexpr auto open_flac = drflac_open_file_with_metadata_w;
#else
        constexpr auto open_wav = drwav_init_file;
        constexpr auto tagged_wav = drwav_init_file_with_metadata;
        constexpr auto open_mp3 = drmp3_init_file_with_metadata;
        constexpr auto open_flac = drflac_open_file_with_metadata;
#endif
        // Scan without tags. Only request metadata for the track being played.
        if (file.ext == ".wav") {
            if (tags && tagged_wav(&wav,path,0,nullptr)) {
                wave = true;
                wav_tags(wav,*tags);
            } else wave = open_wav(&wav,path,nullptr);
        } else if (file.ext == ".mp3") {
            mpeg = open_mp3(&mp3,path,tags ? mp3_tags : nullptr,tags,nullptr);
        } else if (file.ext == ".flac") {
            flac = open_flac(path,tags ? flac_tags : nullptr,tags,nullptr);
            if (!flac && tags) {
                *tags = {};
                flac = open_flac(path,nullptr,nullptr,nullptr);
            }
        }
        if (wave) {
            rate = wav.sampleRate;
            channels = wav.channels;
            length = wav.totalPCMFrameCount;
        } else if (mpeg) {
            rate = mp3.sampleRate;
            channels = mp3.channels;
            if (mp3.totalPCMFrameCount != DRMP3_UINT64_MAX)
                length = drmp3_get_pcm_frame_count(&mp3);
        } else if (flac) {
            rate = flac->sampleRate;
            channels = flac->channels;
            length = flac->totalPCMFrameCount;
        }
    }
    Decoder(const Decoder &) = delete;
    ~Decoder() {
        if (wave) drwav_uninit(&wav);
        if (mpeg) drmp3_uninit(&mp3);
        if (flac) drflac_close(flac);
    }
    unsigned read(float *buffer, unsigned frames) {
        if (!channels || channels > 2 || rate < 8000 || rate > 192000) return 0;
        if (wave) return unsigned(drwav_read_pcm_frames_f32(&wav, frames, buffer));
        if (mpeg) return unsigned(drmp3_read_pcm_frames_f32(&mp3, frames, buffer));
        if (flac) return unsigned(drflac_read_pcm_frames_f32(flac, frames, buffer));
        return 0;
    }
    // An mp3 needs a table first, or going far into it reads it all again.
    void prepare_seek() {
        if (!mpeg || !points.empty()) return;
        points.resize(256);
        drmp3_uint32 count = drmp3_uint32(points.size());
        if (!drmp3_calculate_seek_points(&mp3, &count, points.data()) || !drmp3_bind_seek_table(&mp3, count, points.data()))
            drmp3_bind_seek_table(&mp3, 0, nullptr);
    }
    bool seek(uint64_t frame) {
        if (wave) return drwav_seek_to_pcm_frame(&wav, frame);
        if (mpeg) return drmp3_seek_to_pcm_frame(&mp3, frame);
        return flac && drflac_seek_to_pcm_frame(flac, frame);
    }
    std::vector<drmp3_seek_point> points;
};

// Reads a song with its repeated part: the block that ends at B stops there
// exactly, and the next one starts at A, blended for 12 ms with what follows
// B, so that the joint does not click.
class LoopReader {
    Decoder &file_;
    std::vector<float> tail_;
    uint64_t at_ = 0, a_ = 0, b_ = 0;
    bool jumped_ = false;
public:
    explicit LoopReader(Decoder &file) : file_(file) {}
    void set(const MusicLoop &loop) {
        a_ = b_ = 0;
        if (!loop.on() || !file_.rate) return;
        uint64_t a = uint64_t(loop.a) * file_.rate / 1000, b = uint64_t(loop.b) * file_.rate / 1000;
        if (file_.length) b = std::min(b, file_.length);
        if (a + file_.rate / 4 > b) return; // the file is shorter than it was
        file_.prepare_seek();
        a_ = a, b_ = b;
    }
    bool seek(uint64_t frame) {
        file_.prepare_seek();
        if (!file_.seek(frame)) return false;
        at_ = frame, jumped_ = false;
        return true;
    }
    unsigned read(float *buffer, unsigned frames) {
        if (!b_) return forward(buffer, frames);
        if (at_ < b_)
            if (const unsigned got = forward(buffer, unsigned(std::min<uint64_t>(frames, b_ - at_)))) return got;
        // B, a place after it, or an end that comes before it
        const unsigned blend = std::min(frames, file_.rate * 12 / 1000), channels = file_.channels;
        tail_.assign(size_t(blend) * channels, 0.f);
        file_.read(tail_.data(), blend);
        if (!file_.seek(a_)) {
            b_ = 0;
            return 0;
        }
        at_ = a_, jumped_ = true;
        const unsigned got = forward(buffer, unsigned(std::min<uint64_t>(frames, b_ - a_)));
        for (unsigned i = 0; i < std::min(got, blend); ++i) {
            const float in = float(i + 1) / float(blend + 1);
            for (unsigned c = 0; c < channels; ++c) {
                float &v = buffer[size_t(i) * channels + c];
                v = v * in + tail_[size_t(i) * channels + c] * (1 - in);
            }
        }
        return got;
    }
    // The frame heard while `queued` ones are still to be.
    uint64_t heard(uint64_t queued) const {
        if (jumped_ && b_ > a_ && at_ >= a_ && queued > at_ - a_) return b_ - std::min(b_ - a_, queued - (at_ - a_));
        return at_ - std::min(at_, queued);
    }
private:
    unsigned forward(float *buffer, unsigned frames) {
        const unsigned got = file_.read(buffer, frames);
        at_ += got;
        return got;
    }
};

std::vector<Track> scan(const fs::path &root, const std::atomic<bool> &stop) {
    std::vector<Track> tracks;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end && !stop; it.increment(ec)) {
        std::error_code type_error;
        if (!fs::is_regular_file(it->symlink_status(type_error))) continue;
        Track t{it->path(), utf8(it->path().extension())};
        for (char &c : t.ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (t.ext != ".wav" && t.ext != ".mp3" && t.ext != ".flac") continue;
        float first[2];
        if (Decoder(t).read(first, 1)) tracks.push_back(std::move(t));
    }
    std::sort(tracks.begin(), tracks.end(), [](auto &a, auto &b) { return a.path < b.path; });
    return tracks;
}
} // namespace

void FolderPlayer::configure(bool enabled, const std::string &directory) {
    if (enabled == worker_.joinable() && (!enabled || directory_ == directory)) return;
    close();
    if (!enabled) return;
    directory_ = directory;
    stop_ = false;
    worker_ = std::thread([this] {
        try { run(); }
        catch (const std::exception &e) { SDL_Log("Music folder unavailable: %s", e.what()); }
        ready_ = false;
    });
}

void FolderPlayer::sync(bool race, bool suspended, float gain, MusicMode mode) {
    mode_ = mode;
    if (!worker_.joinable()) return;
    if (!race && race_) {
        muted_ = false;
        paused_ = false;
        skip_ = 0;
    }
    suspended_ = suspended;
    gain_ = !muted_ && std::isfinite(gain) ? std::clamp(gain, 0.f, 1.f) : 0.f;
    race_ = race;
}

void FolderPlayer::close() {
    if (!worker_.joinable()) return;
    stop_ = true;
    worker_.join();
    muted_ = false;
    race_ = paused_ = ready_ = false;
    skip_ = 0;
    state_ = {};
}

void FolderPlayer::run() {
    const std::string path = folder_path(directory_);
    const fs::path root(std::u8string(path.begin(), path.end()));
    auto tracks = scan(root, stop_);
    {
        std::lock_guard guard(lock_);
        state_.count = int(tracks.size());
        state_.scanned = true;
    }
    // One open decoder, at most 150 ms of PCM plus a block. No filesystem
    // access in the render loop or the audio callback, including at track changes.
    std::array<float, 2048 * 2> buffer;
    PlaylistOrder order(SDL_GetPerformanceCounter());
    bool finished = false;
    while (!stop_ && !tracks.empty()) {
        if (!race_) {
            ready_ = false;
            order.reset();
            finished = false;
            std::this_thread::sleep_for(20ms);
            continue;
        }
        const int current = order.pick(int(tracks.size()),mode_,skip_.exchange(0),finished);
        finished = false;
        MusicTags tags;
        Decoder decoder(tracks[current],&tags);
        const std::string file = utf8(tracks[current].path.filename());
        LoopReader reader(decoder);
        unsigned loops_seen = 0;
        const auto follow_loops = [&] { // placed or erased while it plays
            if (loops_seen == loops_version_) return;
            MusicLoop loop;
            {
                std::lock_guard guard(lock_);
                loops_seen = loops_version_;
                if (const auto it = loops_.find(file); it != loops_.end()) loop = it->second;
            }
            reader.set(loop);
        };
        follow_loops();
        unsigned frames = reader.read(buffer.data(), 2048);
        if (!frames) { // a file changed since the scan
            tracks.erase(tracks.begin() + current);
            order.reset(current<int(tracks.size()) ? current : 0);
            std::lock_guard guard(lock_);
            state_.count = int(tracks.size());
            continue;
        }
        const int stride = int(decoder.channels * sizeof(float));
        const SDL_AudioSpec spec{SDL_AUDIO_F32, int(decoder.channels), int(decoder.rate)};
        std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream(
            SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr),
            SDL_DestroyAudioStream);
        if (!stream) return;
        auto *s = stream.get();
        uint64_t sent = 0;
        const uint64_t playback_id = ++playback_id_;
        MusicSpectrum spectrum(decoder.rate,decoder.channels);
        bool playing = false, eof = false;
        float gain = -1;
        const std::string title = utf8(tracks[current].path.stem());
        const auto label = tags.label(title);
        while (!stop_ && race_ && !skip_) {
            const bool paused = paused_;
            const float level = gain_;
            if (gain != level && !SDL_SetAudioStreamGain(s, level)) return;
            gain = level;
            int queued = SDL_GetAudioStreamQueued(s);
            if (queued < 0) return;
            if (!eof && queued < int(decoder.rate * 15 / 100) * stride) {
                follow_loops();
                if (sent) frames = reader.read(buffer.data(), 2048);
                if (!frames) {
                    if (!SDL_FlushAudioStream(s)) return;
                    eof = true;
                } else {
                    if (!SDL_PutAudioStreamData(s, buffer.data(), int(frames) * stride)) return;
                    spectrum.push(buffer.data(),frames);
                    sent += frames;
                    queued += int(frames) * stride;
                }
            }
            const bool resume = !paused && !suspended_;
            if (resume != playing && !(resume ? SDL_ResumeAudioStreamDevice(s) : SDL_PauseAudioStreamDevice(s))) return;
            playing = resume;
            if (eof && playing && !queued && SDL_GetAudioStreamAvailable(s) == 0) {
                finished = true;
                break;
            }
            const auto played = sent - std::min<uint64_t>(sent, queued / stride);
            const auto levels = playing && gain>0.f ? spectrum.at(played) : MusicLevels{};
            {
                std::lock_guard guard(lock_);
                if (state_.playback_id != playback_id) {
                    state_.title = title;
                    state_.cassette_label = label;
                    state_.artist_bytes = tags.artist.size();
                    state_.playback_id = playback_id;
                }
                state_.mode = mode_;
                state_.levels = levels;
                state_.index = current + 1;
                state_.elapsed = double(reader.heard(queued / stride)) / decoder.rate;
                state_.duration = double(decoder.length) / decoder.rate;
                state_.paused = paused;
            }
            ready_ = true;
            if (eof || queued >= int(decoder.rate * 15 / 100) * stride)
                std::this_thread::sleep_for(6ms);
        }
    }
}

void MusicPreview::open(const std::string &directory) {
    if (worker_.joinable() && directory_ == directory) return;
    close();
    directory_ = directory;
    stop_ = false;
    select_ = 0;
    worker_ = std::thread([this] {
        try { run(); }
        catch (const std::exception &e) { SDL_Log("Music preview unavailable: %s", e.what()); }
        std::lock_guard guard(lock_);
        view_.playing = false;
    });
}

void MusicPreview::close() {
    if (!worker_.joinable()) return;
    stop_ = true;
    worker_.join();
    play_ = false;
    seek_ = -1;
    view_ = {};
}

void MusicPreview::run() {
    const std::string path = FolderPlayer::folder_path(directory_);
    const auto tracks = scan(fs::path(std::u8string(path.begin(), path.end())), stop_);
    {
        auto names = std::make_shared<std::vector<std::string>>();
        for (const auto &t : tracks) names->push_back(utf8(t.path.filename()));
        std::lock_guard guard(lock_);
        view_.names = names;
        view_.scanned = true;
    }
    std::vector<float> buffer(4096 * 2);
    while (!stop_ && !tracks.empty()) {
        const int song = select_, index = std::clamp(song, 0, int(tracks.size()) - 1);
        const auto left = [&] { return stop_ || select_ != song; };
        play_ = false;
        seek_ = -1;
        {
            std::lock_guard guard(lock_);
            view_.selected = index;
            view_.drawn = view_.playing = false;
            view_.position = view_.duration = 0;
            view_.peaks = nullptr;
        }
        double duration = 0;
        { // its drawing: the whole file once, a part shown at a time
            Decoder decoder(tracks[index]);
            const unsigned step = std::max(1u, decoder.rate / peaks_per_second);
            std::vector<float> peaks;
            uint64_t frames = 0;
            float loudest = 0;
            auto publish = [&](bool done) {
                std::lock_guard guard(lock_);
                view_.peaks = std::make_shared<const std::vector<float>>(peaks);
                view_.duration = duration = decoder.rate ? double(frames) / decoder.rate : 0;
                view_.drawn = done;
            };
            auto shown = std::chrono::steady_clock::now();
            while (!left()) {
                const unsigned got = decoder.read(buffer.data(), 4096);
                for (unsigned i = 0; i < got; ++i, ++frames) {
                    for (unsigned c = 0; c < decoder.channels; ++c)
                        loudest = std::max(loudest, std::abs(buffer[size_t(i) * decoder.channels + c]));
                    if ((frames + 1) % step == 0) peaks.push_back(std::min(loudest, 1.f)), loudest = 0;
                }
                if (!got) break;
                if (const auto now = std::chrono::steady_clock::now(); now - shown > 100ms) publish(false), shown = now;
            }
            if (left()) continue;
            publish(true);
        }
        Decoder decoder(tracks[index]);
        if (!decoder.channels || decoder.channels > 2) {
            while (!left()) std::this_thread::sleep_for(20ms);
            continue;
        }
        const int stride = int(decoder.channels * sizeof(float));
        const SDL_AudioSpec spec{SDL_AUDIO_F32, int(decoder.channels), int(decoder.rate)};
        std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream(nullptr, SDL_DestroyAudioStream);
        LoopReader reader(decoder);
        MusicLoop loop;
        bool playing = false, eof = false;
        float gain = -1;
        while (!left()) {
            MusicLoop wanted;
            {
                std::lock_guard guard(lock_);
                wanted = loop_;
            }
            if (wanted != loop) reader.set(loop = wanted);
            if (const double to = seek_.exchange(-1); to >= 0) {
                if (stream) SDL_ClearAudioStream(stream.get());
                reader.seek(uint64_t(std::min(to, std::max(0., duration - .05)) * decoder.rate));
                eof = false;
            }
            if (play_ && !stream) { // the first time only: a menu that stays silent opens no device
                stream.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
                if (!stream) play_ = false;
            }
            int queued = 0;
            if (auto *s = stream.get()) {
                if (gain != gain_ && !SDL_SetAudioStreamGain(s, gain = gain_)) return;
                queued = SDL_GetAudioStreamQueued(s);
                if (queued < 0) return;
                if (play_ && !eof && queued < int(decoder.rate / 10) * stride) {
                    const unsigned got = reader.read(buffer.data(), 2048);
                    if (!got) eof = true, SDL_FlushAudioStream(s);
                    else if (!SDL_PutAudioStreamData(s, buffer.data(), int(got) * stride)) return;
                    else queued += int(got) * stride;
                }
                if (eof && play_ && !queued && SDL_GetAudioStreamAvailable(s) == 0) { // the end: ready to start again
                    play_ = false;
                    reader.seek(0);
                    eof = false;
                }
                if (playing != play_) {
                    playing = play_;
                    if (!(playing ? SDL_ResumeAudioStreamDevice(s) : SDL_PauseAudioStreamDevice(s))) return;
                }
            }
            {
                std::lock_guard guard(lock_);
                view_.playing = playing;
                view_.position = double(reader.heard(uint64_t(queued / stride))) / decoder.rate;
            }
            std::this_thread::sleep_for(6ms);
        }
    }
}
} // namespace app
