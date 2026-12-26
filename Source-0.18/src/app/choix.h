#pragma once
#include <filesystem>
#include <fstream>
#include <string>
namespace rua {
enum class Pattern { Original, Rua, Chart };
inline Pattern pattern=Pattern::Rua;
inline bool save_failed=false;
inline void load_choice(const std::filesystem::path &dir) {
    std::ifstream input(dir/"panneau-beginner.ini");
    std::string value; std::getline(input,value);
    pattern=value=="original" ? Pattern::Original : value=="mire" ? Pattern::Chart : Pattern::Rua;
}
inline bool save_choice(const std::filesystem::path &dir,Pattern next) {
    const auto file=dir/"panneau-beginner.ini";
    const auto tmp=dir/"panneau-beginner.ini.tmp";
    std::ofstream out(tmp,std::ios::trunc);
    out<<(next==Pattern::Original ? "original" : next==Pattern::Chart ? "mire" : "rua")<<'\n';
    out.close();
    std::error_code err;
    if(out)std::filesystem::rename(tmp,file,err);
    save_failed=!out || bool(err);
    if(!save_failed)pattern=next;
    return !save_failed;
}
}
