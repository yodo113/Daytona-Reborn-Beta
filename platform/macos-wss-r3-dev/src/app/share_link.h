// Links that hand a ready message to another application. The player picks the
// recipient and sends it there: the game sends nothing itself.
#pragma once

#include <string>
#include <string_view>

namespace app {

// Percent-encodes UTF-8 text for a URL query value (RFC 3986 unreserved kept).
inline std::string url_encode(std::string_view text) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size() * 3);
    for (const unsigned char c : text) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out += char(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// The sentence with the game's version in place of its "%s".
inline std::string with_version(std::string text, std::string_view version) {
    if (const auto at = text.find("%s"); at != std::string::npos) text.replace(at, 2, version);
    return text;
}

// WhatsApp with the message written, asking who to send it to: the installed
// application directly, or the "click to chat" web page.
inline std::string whatsapp_url(std::string_view message, std::string_view link, bool installed) {
    return (installed ? "whatsapp://send?text=" : "https://wa.me/?text=") +
           url_encode(std::string(message) + "\n" + std::string(link));
}

} // namespace app
