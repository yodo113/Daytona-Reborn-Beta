#pragma once
#include <SDL3/SDL.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace app {

// Only the decoder worker reads tags. Never keep artwork, a pointer into a
// decoder's temporary buffer, or an arbitrarily long string in the HUD.
struct MusicTags {
    std::string artist, title;

    std::string label(const std::string &filename) const {
        const auto &name = title.empty() ? filename : title;
        if (artist.empty() || name == artist || name.starts_with(artist + " - ")) return name;
        return artist + " - " + name;
    }

    // ID3 encodings 0..3. RIFF INFO can contain either UTF-8 or Latin-1.
    enum Encoding { Latin1, Utf16, Utf16BE, Utf8, Info };
    static std::string text(std::string_view bytes, int encoding) {
        if (bytes.empty() || bytes.size() > 2048) return {};
        std::unique_ptr<char, decltype(&SDL_free)> converted(nullptr, SDL_free);
        if (encoding == Latin1 || encoding == Utf16 || encoding == Utf16BE) {
            const char *charset = encoding == Latin1 ? "ISO-8859-1" : "UTF-16BE";
            if (encoding == Utf16) {
                if (bytes.starts_with("\xff\xfe")) charset = "UTF-16LE";
                else if (!bytes.starts_with("\xfe\xff")) return {};
                bytes.remove_prefix(2);
                if (bytes.empty()) return {};
            }
            if (encoding != Latin1 && bytes.size()%2) return {};
            converted.reset(SDL_iconv_string("UTF-8", charset, bytes.data(), bytes.size()));
            if (!converted) return {};
            bytes = converted.get();
        } else if (encoding != Utf8 && encoding != Info) return {};

        std::string result;
        const char *p = bytes.data();
        size_t left = bytes.size();
        bool space = false;
        while (left && *p) {
            const char *start = p;
            const auto cp = SDL_StepUTF8(&p, &left);
            if (cp == SDL_INVALID_UNICODE_CODEPOINT)
                return encoding == Info ? text(bytes, Latin1) : std::string{};
            if (cp == 0xfeff) continue;
            if (cp <= 32 || (cp >= 127 && cp <= 160) || cp == 0x2028 || cp == 0x2029) {
                space = !result.empty();
                continue;
            }
            if (space) result += ' ';
            space = false;
            result.append(start, p);
        }
        return result;
    }

    void id3v1(std::string_view data) {
        if (data.size()!=128 || !data.starts_with("TAG")) return;
        if (title.empty()) title = text(data.substr(3,30), Latin1);
        if (artist.empty()) artist = text(data.substr(33,30), Latin1);
    }

    // dr_mp3 supplies the raw ID3 block. Accept the standard uncompressed
    // text frames, skip everything else by length (including cover images).
    void id3v2(std::string_view data) {
        if (data.size()<10 || !data.starts_with("ID3")) return;
        const int version = data[3], flags = uint8_t(data[5]);
        if (version<2 || version>4 || (version==2 && (flags & 0x40))) return;
        auto number = [](std::string_view field, bool syncsafe) {
            uint32_t n=0;
            for (unsigned char c : field) {
                if (syncsafe && c>=128) return UINT32_MAX;
                n = (n << (syncsafe ? 7 : 8)) | c;
            }
            return n;
        };
        const size_t size = number(data.substr(6,4),true);
        if (size>data.size()-10) return;
        data = data.substr(10,size);
        if (flags & 0x40) {
            if (data.size()<4) return;
            const size_t ext = number(data.substr(0,4),version==4);
            if (version==3) data.remove_prefix(4);
            if (ext<4 || ext>data.size()) return;
            data.remove_prefix(ext);
        }
        const size_t header = version==2 ? 6 : 10;
        for (int count=0; count<1024 && data.size()>=header && data[0]; ++count) {
            const auto key = data.substr(0,version==2 ? 3 : 4);
            const size_t length = number(data.substr(key.size(),key.size()),version==4);
            const unsigned format = version==2 ? 0 : uint8_t(data[9]);
            data.remove_prefix(header);
            if (length>data.size()) return;
            auto body = data.substr(0,length);
            data.remove_prefix(length);
            const bool is_artist = key=="TPE1" || key=="TP1";
            if (!is_artist && key!="TIT2" && key!="TT2") continue;
            if (body.empty() || length>2049 || (format & (version==4 ? 0xfd : 0xff))) continue;
            const int encoding = uint8_t(body[0]);
            if (encoding>Utf8) continue;
            body.remove_prefix(1);
            std::string restored;
            if ((flags & 0x80) || (format & 2)) {
                for (size_t i=0; i<body.size(); ++i) {
                    restored += body[i];
                    if (uint8_t(body[i])==255 && i+1<body.size() && body[i+1]==0) ++i;
                }
                body=restored;
            }
            const auto value = text(body,encoding);
            if (!value.empty()) (is_artist ? artist : title) = value;
        }
    }
};
} // namespace app
