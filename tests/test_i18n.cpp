// app/i18n: PO parsing and the Arabic shaping (joined forms, right to left).
#include "app/i18n.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <SDL3/SDL.h>

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

int main() {
    using namespace app::i18n;
    const auto po = parse_po("# comment\nmsgid \"\"\nmsgstr \"header\"\n\nmsgid \"Plein \u00e9cran\"\nmsgstr \"Full\"\n"
                             "msgid \"A\\nB\"\nmsgstr \"\"\n\"C\\n\"\n\"D\"\n");
    CHECK(po.size() == 3);
    CHECK(po[2].first == "A\nB" && po[2].second == "C\nD");
    // French is the source: no translation, the same pointer
    const char *fr = "Plein écran";
    CHECK(tr(fr) == fr);
    // salam (sin, lam, alef, mim): sin initial, lam-alef ligature (final),
    // mim isolated; shown right to left: mim, lam-alef, sin
    CHECK(shape_arabic("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85") ==
          "\xEF\xBB\xA1" "\xEF\xBB\xBC" "\xEF\xBA\xB3");
    // a Latin run keeps its order inside the right-to-left line
    const std::string mixed = shape_arabic("\xD8\xA8 ABC");
    CHECK(mixed.find("ABC") != std::string::npos);
    const std::string formats = shape_arabic("العدد %d والنص %s والنسبة %.2f ثم %%");
    CHECK(formats.find("%d") != std::string::npos);
    CHECK(formats.find("%s") != std::string::npos);
    CHECK(formats.find("%.2f") != std::string::npos);
    CHECK(formats.find("%%") != std::string::npos);
    CHECK(shape_arabic("السرعة -12.50%").find("-12.50%") != std::string::npos);
    CHECK(format("Valeurs %d, %s, %.2f, %%.", 42, "Daytona", 2.75) == "Valeurs 42, Daytona, 2.75, %.");
    if (available("ar")) {
        set("ar");
        CHECK(std::string(logical("Les %d fichiers sont vérifiés.")).find("%d") != std::string::npos);
        CHECK(format("Les %d fichiers sont vérifiés.", 42) ==
              shape_arabic("تم التحقق من الملفات وعددها 42."));
        set("fr");
    }
    // Test every installed language after switching in the same session.
    // Check the file itself: English fallback can otherwise mask missing keys.
    CHECK(languages().size() == 11);
    const char *keys[] = {
        "Fenêtre sans bordure (Ctrl + F11)", "Fenêtre standard", "Taille de la fenêtre",
        "Maj + glisser pour déplacer la fenêtre sans cadre. Ctrl + Maj + F11 pour revenir à une fenêtre normale.",
        "Adapte le format à la fenêtre. Pour plusieurs écrans, étendez le bureau Windows.",
        "Taille indisponible sur ce bureau. Vérifiez la disposition des écrans.",
        "Avec le HDR10 du jeu, gardez le HDR de Windows actif. Désactivez HDR automatique et RTX HDR pour ce jeu.",
        "Ce bouton et Alt + F3 règlent le même filtre NVIDIA. Évitez un second effet de vibrance.",
        "Ma liste de lecture", "Lire", "Lecture / Pause", "Rétablir les touches",
        "Liste vide - voir Son", "Morceaux disponibles : %d", "Lecteur en course", "Mode de lecture",
        "Toute la liste", "Un seul morceau", "Au hasard", "Lecteur visible en course",
        "Cassette audio", "Cassette or", "Cassette argent", "Cassette aléatoire", "Masquer après 5 s",
        "Autoradio vert", "Autoradio ambre", "Style du lecteur", "Précédent", "Suivant", "Muet"};
    for (const auto &lang : languages()) {
        const char *code = lang.code;
        CHECK(available(code));
        set(code);
        CHECK(current() == code);
        if (current() == "fr") continue;
        std::ifstream file(std::string(SDL_GetBasePath()) + "lang/" + code + ".po", std::ios::binary);
        CHECK(file.good());
        const std::string text((std::istreambuf_iterator<char>(file)), {});
        std::unordered_map<std::string, std::string> dict;
        for (const auto &[key, value] : parse_po(text)) {
            if (key.empty()) continue;
            CHECK(dict.emplace(key, value).second);
            if (current() == "it" || current() == "ru" || current() == "ko" || current() == "de") CHECK(!value.empty());
        }
        if (current() == "de") {
            std::ifstream pot(std::string(SDL_GetBasePath()) + "lang/messages.pot", std::ios::binary);
            CHECK(pot.good());
            const std::string source((std::istreambuf_iterator<char>(pot)), {});
            const auto entries = parse_po(source);
            CHECK(!entries.empty());
            for (const auto &entry : entries) {
                if (entry.first.empty()) continue;
                CHECK(dict.count(entry.first));
                if (logical(entry.first.c_str()) != dict.at(entry.first)) {
                    std::fprintf(stderr, "German translation or format mismatch: %s\n", entry.first.c_str());
                    return 1;
                }
            }
        }
        for (const auto *key : keys) {
            CHECK(!dict[key].empty());
            CHECK(logical(key) == dict[key]);
            CHECK(tr(key) == (current() == "ar" ? shape_arabic(dict[key]) : dict[key]));
        }
        CHECK(format("Morceaux disponibles : %d", 123).find("123") != std::string::npos);
        CHECK(std::string(tr("Ma liste de lecture##player")) == std::string(tr("Ma liste de lecture")) + "##player");
    }
    set("it");
    CHECK(std::strcmp(tr("Ma liste de lecture"), "La mia playlist") == 0);
    set("ru");
    CHECK(std::string(tr("Cassette or")).find("кассет") != std::string::npos);
    set("ko");
    CHECK(std::strcmp(tr("Ma liste de lecture"), "내 재생 목록") == 0);
    CHECK(std::strcmp(tr("Cassette or"), "금색 카세트") == 0);
    CHECK(std::strcmp(tr("Cassette aléatoire"), "무작위 카세트") == 0);
    CHECK(format("Morceaux disponibles : %d", 42) == "재생 가능한 곡: 42곡");
    set("de");
    CHECK(current() == "de");
    CHECK(std::strcmp(tr("Endurance"), "Langstrecke") == 0);
    CHECK(std::strcmp(tr("Ma liste de lecture"), "Meine Playlist") == 0);
    CHECK(std::strcmp(tr("Cassette aléatoire"), "Zufällige Kassette") == 0);
    CHECK(format("Morceaux disponibles : %d", 42) == "Verfügbare Titel: 42");
    CHECK(format("Course choisie par l'hôte : %s, %d tours", "Beginner", 80)
          == "Auswahl des Hosts: Beginner, 80 Runden");
    CHECK(std::string(tr("Réglages##menu")) == "Optionen##menu");
    set("fr");
    CHECK(std::strcmp(tr("Cassette or"), "Cassette or") == 0);
    std::puts("i18n ok");
    return 0;
}
