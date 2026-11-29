#pragma once
#include <filesystem>
#include <fstream>
#include <string>

namespace rua {
// One active game profile per process. Keep the billboard
// preference alongside that profile's launcher settings.
inline bool animated = true;
inline bool save_failed = false;
inline void load_choice(const std::filesystem::path& directory) {
    std::ifstream file(directory / "panneau-beginner.ini");
    std::string value;
    animated = !(std::getline(file, value) && value == "original");
}
inline bool save_choice(const std::filesystem::path& directory, bool next) {
    const auto file = directory / "panneau-beginner.ini";
    const auto tmp = directory / "panneau-beginner.ini.tmp";
    std::ofstream out(tmp, std::ios::trunc);
    out << (next ? "rua" : "original") << '\n';
    out.close();
    std::error_code error;
    if (out) std::filesystem::rename(tmp, file, error);
    save_failed = !out || bool(error);
    if (!save_failed) animated = next;
    return !save_failed;
}
}
