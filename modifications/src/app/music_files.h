#pragma once
#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace app {
// Immutable selections: the audio worker sees a snapshot. Comparing the snapshot
// in the frame loop is O(1), even for a long list. Never copies or uploads audio.
using MusicFileList = std::vector<std::string>;
using MusicFiles = std::shared_ptr<const MusicFileList>;
inline std::filesystem::path music_file_path(std::string_view utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(),utf8.end()));
}
inline bool add_music_file(MusicFileList &files, const std::string &name) {
    // INI records are one UTF-8 path per line. Reject control characters,
    // URLs, UNC/network shares, relative paths and unbounded lists.
    if (files.size() >= 512 || name.empty() || name.size() > 4096 ||
        name.rfind("//",0)==0 || name.rfind("\\\\",0)==0 ||
        std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32;})) return false;
    try {
        const auto path = music_file_path(name);
        if (!path.is_absolute()) return false;
        auto ext=path.extension().u8string();
        for(auto &c:ext) if(c>=u8'A' && c<=u8'Z') c+=u8'a'-u8'A';
        if(ext!=u8".mp3" && ext!=u8".flac" && ext!=u8".wav") return false;
    } catch (const std::filesystem::filesystem_error &) {
        return false; // malformed path in an old or hand-edited profile
    }
    if(std::find(files.begin(),files.end(),name)==files.end()) files.push_back(name);
    return true;
}
} // namespace app
