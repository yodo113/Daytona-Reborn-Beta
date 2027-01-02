#include "app/wheel_catalog.h"
#include "app/i18n_mark.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace app::wheels {

namespace {
// Generic profiles, then the wheel bases SDL lists (VID/PID facts from SDL).
const Model kModels[] = {
    {"generic-wheel", "", TXR("Volant générique"), 0, 0, Role::Base},
    {"generic-pedals", "", TXR("Pédalier générique"), 0, 0, Role::Pedals},
    {"generic-shifter", "", TXR("Levier générique (H ou séquentiel)"), 0, 0, Role::Shifter},
    {"generic-handbrake", "", TXR("Frein à main générique"), 0, 0, Role::Handbrake},
    {"generic-buttons", "", TXR("Boîtier de boutons générique"), 0, 0, Role::ButtonBox},
    {"generic-gamepad", "", TXR("Manette"), 0, 0, Role::Gamepad},
    {"generic", "", TXR("Périphérique générique"), 0, 0, Role::Generic},

    {"fanatec-csw-v1", "Fanatec", "ClubSport Wheel Base V1", 0x0eb7, 0x038e, Role::Base},
    {"fanatec-csw-v2", "Fanatec", "ClubSport Wheel Base V2", 0x0eb7, 0x0001, Role::Base},
    {"fanatec-csw-v25", "Fanatec", "ClubSport Wheel Base V2.5", 0x0eb7, 0x0004, Role::Base},
    {"fanatec-csl-elite-ps4", "Fanatec", "CSL Elite Wheel Base+ (PS4)", 0x0eb7, 0x0005, Role::Base},
    {"fanatec-csl-elite", "Fanatec", "CSL Elite Wheel Base", 0x0eb7, 0x0e03, Role::Base},
    {"fanatec-podium-dd1", "Fanatec", "Podium Wheel Base DD1", 0x0eb7, 0x0006, Role::Base},
    {"fanatec-podium-dd2", "Fanatec", "Podium Wheel Base DD2", 0x0eb7, 0x0007, Role::Base},
    {"fanatec-csr", "Fanatec", "CSR Wheel / CSR Elite", 0x0eb7, 0x0011, Role::Base},
    {"fanatec-dd", "Fanatec", "CSL DD / GT DD Pro / ClubSport DD", 0x0eb7, 0x0020, Role::Base},
    {"fanatec-porsche", "Fanatec", "Porsche Wheel (Turbo, GT3 RS, GT2)", 0x0eb7, 0x0197, Role::Base},

    {"logitech-g29-ps3", "Logitech", "G29 (PS3)", 0x046d, 0xc24f, Role::Base},
    {"logitech-g29", "Logitech", "G29", 0x046d, 0xc260, Role::Base},
    {"logitech-g920-init", "Logitech", "G920 (initial mode)", 0x046d, 0xc261, Role::Base},
    {"logitech-g920", "Logitech", "G920", 0x046d, 0xc262, Role::Base},
    {"logitech-g923-ps-pc", "Logitech", "G923 PlayStation / PC (PC)", 0x046d, 0xc266, Role::Base},
    {"logitech-g923-ps", "Logitech", "G923 PlayStation / PC (PS4)", 0x046d, 0xc267, Role::Base},
    {"logitech-g923-xbox", "Logitech", "G923 Xbox", 0x046d, 0xc26d, Role::Base},
    {"logitech-g923", "Logitech", "G923", 0x046d, 0xc26e, Role::Base},
    {"logitech-pro-pc", "Logitech", "PRO Racing Wheel (PC)", 0x046d, 0xc268, Role::Base},
    {"logitech-pro-ps", "Logitech", "PRO Racing Wheel (PS4/PS5)", 0x046d, 0xc269, Role::Base},
    {"logitech-pro-xbox", "Logitech", "PRO Racing Wheel Xbox (PC)", 0x046d, 0xc272, Role::Base},
    {"logitech-generic", "Logitech", TXR("volant (mode compatibilité)"), 0x046d, 0xc294, Role::Base},
    {"logitech-momo-force", "Logitech", "MOMO Force", 0x046d, 0xc295, Role::Base},
    {"logitech-dfp", "Logitech", "Driving Force Pro", 0x046d, 0xc298, Role::Base},
    {"logitech-g25", "Logitech", "G25", 0x046d, 0xc299, Role::Base},
    {"logitech-dfgt", "Logitech", "Driving Force GT", 0x046d, 0xc29a, Role::Base},
    {"logitech-g27", "Logitech", "G27", 0x046d, 0xc29b, Role::Base},
    {"logitech-momo-racing", "Logitech", "MOMO Racing", 0x046d, 0xca03, Role::Base},

    {"thrustmaster-ffb", "Thrustmaster", TXR("volant à retour de force"), 0x044f, 0xb65d, Role::Base},
    {"thrustmaster-t500rs", "Thrustmaster", "T500 RS", 0x044f, 0xb65e, Role::Base},
    {"thrustmaster-tx-init", "Thrustmaster", "TX (initial mode)", 0x044f, 0xb664, Role::Base},
    {"thrustmaster-tx", "Thrustmaster", "TX", 0x044f, 0xb669, Role::Base},
    {"thrustmaster-t300-ps4", "Thrustmaster", "T300 RS (PS4)", 0x044f, 0xb66d, Role::Base},
    {"thrustmaster-t300", "Thrustmaster", "T300 RS", 0x044f, 0xb66e, Role::Base},
    {"thrustmaster-t300-adv", "Thrustmaster", "T300 RS (advanced mode)", 0x044f, 0xb66f, Role::Base},
    {"thrustmaster-t150", "Thrustmaster", "T150", 0x044f, 0xb677, Role::Base},
    {"thrustmaster-tmx", "Thrustmaster", "TMX", 0x044f, 0xb67f, Role::Base},
    {"thrustmaster-tsxw-init", "Thrustmaster", "TS-XW (initial mode)", 0x044f, 0xb691, Role::Base},
    {"thrustmaster-tsxw", "Thrustmaster", "TS-XW", 0x044f, 0xb692, Role::Base},
    {"thrustmaster-t248", "Thrustmaster", "T248", 0x044f, 0xb696, Role::Base},
    // Manual choices for shared USB identities. Keep existing saved ids.
    {"thrustmaster-t598", "Thrustmaster", "T598", 0, 0, Role::Base},
    {"thrustmaster-th8a", "Thrustmaster", "TH8A USB", 0, 0, Role::Shifter},

    {"moza-r16-r21", "MOZA", "R16 / R21", 0x346e, 0x0000, Role::Base},
    {"moza-r9", "MOZA", "R9", 0x346e, 0x0002, Role::Base},
    {"moza-r5", "MOZA", "R5", 0x346e, 0x0004, Role::Base},
    {"moza-r3", "MOZA", "R3", 0x346e, 0x0005, Role::Base},
    {"moza-r12", "MOZA", "R12", 0x346e, 0x0006, Role::Base},

    {"simagic-base", "Simagic", "Alpha / Alpha Mini / Alpha U / M10", 0x0483, 0x0522, Role::Base},
    {"vrs-dfp", "VRS", "DirectForce Pro", 0x0483, 0xa355, Role::Base},
    {"simucube-1", "Simucube", "Simucube 1", 0x16d0, 0x0d5a, Role::Base},
    {"simucube-2-ultimate", "Simucube", "Simucube 2 Ultimate", 0x16d0, 0x0d5f, Role::Base},
    {"simucube-2-pro", "Simucube", "Simucube 2 Pro", 0x16d0, 0x0d60, Role::Base},
    {"simucube-2-sport", "Simucube", "Simucube 2 Sport", 0x16d0, 0x0d61, Role::Base},
    {"asetek-invicta", "Asetek SimSports", "Invicta", 0x2433, 0xf300, Role::Base},
    {"asetek-forte", "Asetek SimSports", "Forte", 0x2433, 0xf301, Role::Base},
    {"asetek-la-prima", "Asetek SimSports", "La Prima", 0x2433, 0xf303, Role::Base},
    {"asetek-tk", "Asetek SimSports", "Tony Kanaan", 0x2433, 0xf306, Role::Base},
    {"cammus-c5", "Cammus", "C5", 0x3416, 0x0301, Role::Base},
    {"cammus-c12", "Cammus", "C12", 0x3416, 0x0302, Role::Base},
    {"pxn-vd6", "PXN", "VD6", 0x36e6, 0x400f, Role::Base},
    {"pxn-v900", "PXN / DragonRise", "V900, SV-750, Seaborg 400", 0x0079, 0x1864, Role::Base},
    {"pxn-v900-init", "PXN / DragonRise", "V900 (initial mode)", 0x11ff, 0x0511, Role::Base},
    {"openffboard", "OpenFFBoard", TXR("base libre"), 0x1209, 0xffb0, Role::Base},
};

bool contains(const char *name, const char *word) {
    if (!name) return false;
    std::string n(name);
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return n.find(word) != std::string::npos;
}

const Model &generic(Role r) {
    for (const Model &m : kModels)
        if (!m.vendor && m.role == r) return m;
    return kModels[6];
}
} // namespace

const Model *models(int &count) {
    count = int(std::size(kModels));
    return kModels;
}

const Model *model_by_id(const std::string &id) {
    for (const Model &m : kModels)
        if (id == m.id) return &m;
    return nullptr;
}

const char *brand_of_vendor(uint16_t vendor) {
    switch (vendor) {
    case 0x0eb7: return "Fanatec";
    case 0x046d: return "Logitech";
    case 0x044f: return "Thrustmaster";
    case 0x346e: return "MOZA";
    case 0x16d0: return "Simucube";
    case 0x2433: return "Asetek SimSports";
    case 0x3416: return "Cammus";
    case 0x36e6: return "PXN";
    default: return ""; // 0x0483 is STMicroelectronics: many brands' boards
    }
}

const Model &identify(uint16_t vendor, uint16_t product, const char *name, bool is_gamepad, bool &exact) {
    exact = false;
    if (vendor == 0x044f) {
        // A T598 in PC mode may expose the T248 PID and a generic
        // "Advance Racer" name. The ID alone does not identify the base.
        if (contains(name, "th8a")) return exact = true, *model_by_id("thrustmaster-th8a");
        if (product == 0xb660) return generic(Role::Shifter);
        if (contains(name, "t598") || contains(name, "t-598") || contains(name, "t 598"))
            return exact = true, *model_by_id("thrustmaster-t598");
        // PS Mode 1 on Linux can mimic the T300 RS. Keep explicit names.
        if (product == 0xb66d && !contains(name, "t300")) return generic(Role::Base);
        if (product == 0xb696 && !contains(name, "t248")) return generic(Role::Base);
        // Initial Xbox-compatible mode has also been reported as B691.
        if (product == 0xb691 && !contains(name, "ts-xw") && !contains(name, "ts xw"))
            return generic(Role::Base);
        // B6A1 appears in game presets. No local hardware confirmation.
        if (product == 0xb6a1 || product == 0xb6a5) return generic(Role::Base);
    }
    for (const Model &m : kModels)
        if (m.vendor && m.vendor == vendor && m.product == product) return exact = true, m;
    // Separate units, by name: the order matters ("shifter" before "pedal").
    if (contains(name, "handbrake") || contains(name, "hand brake")) return generic(Role::Handbrake);
    if (contains(name, "shifter") || contains(name, "sequential") || contains(name, "gearbox")) return generic(Role::Shifter);
    if (contains(name, "pedal")) return generic(Role::Pedals);
    if (contains(name, "wheel") || contains(name, "racing")) return generic(Role::Base);
    if (is_gamepad) return generic(Role::Gamepad);
    if (contains(name, "button") || contains(name, " box")) return generic(Role::ButtonBox);
    return generic(Role::Generic);
}

const char *role_name(Role r) {
    switch (r) {
    case Role::Base: return TXR("Volant (base et jante)");
    case Role::Pedals: return TXR("Pédalier");
    case Role::Shifter: return TXR("Levier de vitesses");
    case Role::Handbrake: return TXR("Frein à main");
    case Role::ButtonBox: return TXR("Boîtier de boutons");
    case Role::Gamepad: return TXR("Manette");
    default: return TXR("Périphérique");
    }
}

std::string chosen(const std::string &saved, const std::string &guid) {
    const std::string key = guid + ":";
    for (size_t at = 0; at < saved.size();) {
        size_t end = saved.find(',', at);
        if (end == std::string::npos) end = saved.size();
        if (saved.compare(at, key.size(), key) == 0) return saved.substr(at + key.size(), end - at - key.size());
        at = end + 1;
    }
    return "";
}

std::string choose(const std::string &saved, const std::string &guid, const std::string &id) {
    std::string out;
    const std::string key = guid + ":";
    for (size_t at = 0; at < saved.size();) {
        size_t end = saved.find(',', at);
        if (end == std::string::npos) end = saved.size();
        if (end > at && saved.compare(at, key.size(), key) != 0) out += (out.empty() ? "" : ",") + saved.substr(at, end - at);
        at = end + 1;
    }
    if (!id.empty()) out += (out.empty() ? "" : ",") + key + id;
    return out;
}

} // namespace app::wheels
