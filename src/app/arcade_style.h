// The menus' look, after the arcade of 1993: the game's title
// screen (white band, chequers, waving flags) over the blue of its car, and
// big raised buttons. Drawn with ImGui only: no picture, nothing of the ROM.
//
// The settings' widgets keep ImGui's signatures (Checkbox, Combo, SliderInt,
// Button...) so that a page reads the same; each one is a full-width row with
// its name at the left and its control at the right: a switch that slides, a
// choice with two arrows and one dash per value, or a slider with a round
// knob. explain() after a row gives its explanation: the first sentence under
// the name, all of it in the panel at the right for the row under the mouse
// or the keyboard's focus.
#pragma once

#include "app/i18n.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>

namespace app::arcade {

inline constexpr ImU32 kInk = IM_COL32(12, 13, 18, 255), kWhite = IM_COL32(255, 255, 255, 255);
inline constexpr ImU32 kSkyTop = IM_COL32(12, 91, 224, 255), kSkyBottom = IM_COL32(5, 42, 128, 255);
inline constexpr ImU32 kPlate = IM_COL32(10, 63, 159, 255), kPlateHot = IM_COL32(16, 76, 184, 255);
inline constexpr ImU32 kEdge = IM_COL32(63, 134, 238, 255), kWell = IM_COL32(3, 25, 77, 255), kWellEdge = IM_COL32(125, 184, 255, 255);
inline constexpr ImU32 kPale = IM_COL32(224, 237, 255, 255), kDash = IM_COL32(61, 111, 196, 255);
inline constexpr ImU32 kYellow = IM_COL32(255, 210, 30, 255), kOrange = IM_COL32(255, 138, 28, 255);
inline constexpr ImU32 kRed = IM_COL32(232, 38, 28, 255), kGreen = IM_COL32(15, 174, 60, 255), kBlue = IM_COL32(28, 109, 240, 255);
inline constexpr ImU32 kGreyText = IM_COL32(51, 54, 61, 255);

// A colour under the current alpha (a disabled item, a fading window).
inline ImU32 tint(ImU32 c, float alpha = 1.f) { return ImGui::GetColorU32(c, alpha); }

inline void fill(ImDrawList *d, ImVec2 a, ImVec2 b, ImU32 top, ImU32 bottom, float round) {
    const int from = d->VtxBuffer.Size;
    d->AddRectFilled(a, b, tint(kWhite), round);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(d, from, d->VtxBuffer.Size, a, {a.x, b.y}, top, bottom);
}

struct Paint { ImU32 top, bottom, base, text; };
inline constexpr Paint kYellowPaint{IM_COL32(255, 226, 84, 255), IM_COL32(255, 171, 18, 255), IM_COL32(154, 74, 0, 255), kInk};
inline constexpr Paint kRedPaint{IM_COL32(248, 78, 56, 255), IM_COL32(192, 20, 16, 255), IM_COL32(109, 5, 5, 255), kWhite};
inline constexpr Paint kWhitePaint{IM_COL32(255, 255, 255, 255), IM_COL32(188, 196, 210, 255), IM_COL32(93, 102, 117, 255), kInk};
inline constexpr Paint kBluePaint{IM_COL32(70, 144, 255, 255), IM_COL32(20, 82, 196, 255), IM_COL32(7, 41, 110, 255), kWhite};
inline constexpr Paint kGreenPaint{IM_COL32(40, 176, 80, 255), IM_COL32(7, 119, 40, 255), IM_COL32(3, 64, 26, 255), kWhite};

// A raised button's body: its thickness below, the light on its top edge. A
// pressed one goes down. Returns how far the label goes down with it.
inline float key(ImDrawList *d, ImVec2 a, ImVec2 b, const Paint &p, float round, float depth, float edge, bool hot, bool held) {
    const float down = held ? depth * 0.75f : 0.f;
    if (depth > 0) d->AddRectFilled({a.x, a.y + depth}, {b.x, b.y + depth}, tint(p.base), round);
    a.y += down, b.y += down;
    d->AddRectFilled(a, b, tint(kInk), round);
    const ImVec2 i{a.x + edge, a.y + edge}, j{b.x - edge, b.y - edge};
    const float inner = std::max(0.f, round - edge);
    fill(d, i, j, p.top, p.bottom, inner);
    const float light = std::max(2.f, (j.y - i.y) * 0.07f);
    d->PushClipRect(i, {j.x, i.y + light + inner * 0.35f}, true);
    d->AddRect({i.x + light * 0.5f, i.y + light * 0.5f}, {j.x - light * 0.5f, j.y + inner}, tint(IM_COL32(255, 255, 255, 150)), inner, 0, light);
    d->PopClipRect();
    if (hot) d->AddRectFilled(i, j, tint(IM_COL32(255, 255, 255, 46)), inner);
    return down;
}

inline bool focused() { return ImGui::IsItemFocused() && ImGui::GetIO().NavVisible; }

// The keyboard's or the gamepad's place: white, then dark, around the item.
inline void focus_ring(ImDrawList *d, ImVec2 a, ImVec2 b, float round, float s) {
    const float o = 5 * s;
    d->AddRect({a.x - o, a.y - o}, {b.x + o, b.y + o}, tint(kWhite), round + o, 0, 4.5f * s);
}

// `text` in `room`: smaller when it is a little too long, on two lines when
// it is a lot. Left at `x`, centred on `cy`; centred on x too if `middle`.
inline void label(ImDrawList *d, ImFont *font, float size, float x, float cy, ImU32 color, const char *text, float room, bool middle = false) {
    const char *end = ImGui::FindRenderedTextEnd(text);
    ImGui::PushFont(font, size);
    ImVec2 t = ImGui::CalcTextSize(text, end);
    float wrap = 0;
    if (t.x > room) {
        const float ratio = room / t.x;
        ImGui::PopFont();
        const bool two = ratio < 0.8f && std::find(text, end, ' ') != end;
        size *= two ? std::clamp(ratio * 1.75f, 0.5f, 0.82f) : std::max(0.4f, ratio * 0.995f);
        ImGui::PushFont(font, size);
        if (two) wrap = room;
        t = ImGui::CalcTextSize(text, end, false, wrap);
    }
    if (wrap > 0 && middle) { // each line centred by itself
        float y = cy - t.y * 0.5f;
        for (const char *line = text; line < end;) {
            const char *stop = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), line, end, wrap);
            if (stop == line) stop = end;
            const float w = ImGui::CalcTextSize(line, stop).x;
            d->AddText({x - w * 0.5f, y}, color, line, stop);
            y += ImGui::GetFontSize();
            for (line = stop; line < end && (*line == ' ' || *line == '\n');) ++line;
        }
    } else d->AddText(nullptr, 0, {middle ? x - t.x * 0.5f : x, cy - t.y * 0.5f}, color, text, end, wrap);
    ImGui::PopFont();
}

inline void chequers(ImDrawList *d, ImVec2 a, ImVec2 b, float cell) {
    d->AddRectFilled(a, b, tint(kWhite));
    d->PushClipRect(a, b, true);
    for (int row = 0; a.y + row * cell < b.y - 0.5f; ++row)
        for (float x = a.x + (row & 1 ? cell : 0); x < b.x; x += 2 * cell)
            d->AddRectFilled({x, a.y + row * cell}, {x + cell, a.y + (row + 1) * cell}, tint(IM_COL32(17, 17, 17, 255)));
    d->PopClipRect();
}

// A flag in the wind, `phase` its place in the wave; `squares`: chequered with white.
inline void flag(ImDrawList *d, ImVec2 p, float w, float h, ImU32 color, bool squares, float s, float phase) {
    constexpr int slices = 24;
    const auto at = [&](float u, float v) {
        // held at the left, freer and freer towards the other end
        const float free = 0.25f + 0.75f * u, turn = u * 6.2832f - phase;
        const float wave = std::sin(turn) * -h * 0.17f * free - u * h * 0.10f + std::sin(phase * 0.43f) * u * h * 0.06f;
        return ImVec2(p.x + (u * w * (1 - 0.03f * std::cos(turn)) + (1 - v) * h * 0.25f) * s, p.y + (v * h + wave) * s);
    };
    const auto flags = d->Flags;
    d->Flags &= ~ImDrawListFlags_AntiAliasedFill; // no seams between the slices
    for (int row = 0; row < (squares ? 3 : 1); ++row)
        for (int i = 0; i < slices; ++i) {
            const float v0 = squares ? row / 3.f : 0, v1 = squares ? (row + 1) / 3.f : 1;
            const float u0 = float(i) / slices, u1 = float(i + 1) / slices;
            const bool white = squares && ((i * 4 / slices + row) & 1);
            d->AddQuadFilled(at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1), tint(white ? kWhite : color));
        }
    d->Flags = flags;
    ImVec2 edge[2 * slices + 2];
    for (int i = 0; i <= slices; ++i) edge[i] = at(float(i) / slices, 0), edge[2 * slices + 1 - i] = at(float(i) / slices, 1);
    d->AddPolyline(edge, 2 * slices + 2, tint(color), ImDrawFlags_Closed, 1.2f * s);
}

inline void flags(ImDrawList *d, ImVec2 p, float s) {
    const float t = float(std::fmod(ImGui::GetTime(), 3600.)) * 4.6f;
    flag(d, {p.x, p.y + 32 * s}, 54, 26, kGreen, false, s, t);
    flag(d, {p.x + 32 * s, p.y + 9 * s}, 58, 28, kRed, false, s, t + 1.9f);
    flag(d, {p.x + 68 * s, p.y + 27 * s}, 52, 26, IM_COL32(255, 200, 30, 255), false, s, t + 3.6f);
    flag(d, {p.x + 30 * s, p.y + 50 * s}, 58, 28, kBlue, true, s, t + 5.1f);
}

// Speed: rows of small squares shot from the flags towards the name, dense at
// the head, thinning out behind, gone before its middle. `p` as for the
// flags; drawn under the letters.
inline void flag_trails(ImDrawList *d, ImVec2 p, float s) {
    struct Source { float x, y; ImU32 color; };
    constexpr Source sources[] = {{94, 18, kRed}, {122, 38, IM_COL32(255, 200, 30, 255)}, {92, 64, kBlue}, {60, 46, kGreen}};
    constexpr int trails = 14, squares = 11;
    const double now = ImGui::GetTime();
    for (int k = 0; k < trails; ++k) {
        const Source &from = sources[k % 4];
        const double beat = now / (.85 + .13 * (k % 5)) + k * .381966;
        const float along = float(beat - std::floor(beat));
        const float seed = std::fmod(float(std::fmod(std::floor(beat), 997.)) * .618034f + k * .37f, 1.f); // another row each time
        const float y = std::round((from.y + (seed - .5f) * 44) / 6) * 6;
        for (int i = 0; i < squares; ++i) {
            const float u = along * 1.35f - i * (.018f + .0026f * i);
            if (u <= 0 || u >= 1) continue;
            const float x = std::round((from.x + u * 330) / 3) * 3, size = i < 4 ? 6.f : i < 8 ? 4.5f : 3.f;
            const float alpha = std::min(1.f, u * 8) * std::min(1.f, 1.6f * (1 - u)) * (1 - i * .08f);
            d->AddRectFilled({p.x + x * s, p.y + (y - size / 2) * s}, {p.x + (x + size) * s, p.y + (y + size / 2) * s}, tint(from.color, alpha));
        }
    }
}

// The top of every menu: 160 units high.
inline constexpr float kBanner = 160.f;
// Returns where the band's free room starts (x), after the name of the game.
inline float banner(ImDrawList *d, ImVec2 p, float width, float s, float margin, ImFont *font) {
    d->AddRectFilled(p, {p.x + width, p.y + 146 * s}, tint(kWhite));
    chequers(d, p, {p.x + width, p.y + 24 * s}, 12 * s);
    float y = p.y + 146 * s;
    for (const auto &[h, c] : {std::pair{4.f, kBlue}, {4.f, kOrange}, {6.f, kYellow}}) {
        d->AddRectFilled({p.x, y}, {p.x + width, y + h * s}, tint(c));
        y += h * s;
    }
    flag_trails(d, {p.x + margin, p.y + 34 * s}, s);
    flags(d, {p.x + margin, p.y + 34 * s}, s);
    float x = p.x + margin + 148 * s;
    ImGui::PushFont(font, 88 * s);
    const float top = p.y + 85 * s - ImGui::GetFontSize() * 0.5f;
    for (const auto &[word, c] : {std::pair{"DAYTONA ", kInk}, {"REBORN", kRed}}) {
        d->AddText({x, top}, tint(c), word);
        x += ImGui::CalcTextSize(word).x;
    }
    ImGui::PopFont();
    return x + 30 * s;
}

inline void sky(ImDrawList *d, ImVec2 a, ImVec2 b, float alpha = 1.f) {
    const ImU32 top = tint(kSkyTop, alpha), bottom = tint(kSkyBottom, alpha);
    d->AddRectFilledMultiColor(a, b, top, top, bottom, bottom);
}

// ---- The controls themselves, wherever they stand

inline void arrow(ImDrawList *d, ImVec2 c, float half, int side, const Paint &p, float s, bool hot, bool held) {
    const float down = key(d, {c.x - half, c.y - half - 2 * s}, {c.x + half, c.y + half - 2 * s}, p, half * 0.5f, 5 * s, 2 * s, hot, held);
    const float r = half * 0.46f, y = c.y - 2 * s + down;
    d->AddTriangleFilled({c.x + side * r * 0.95f, y}, {c.x - side * r * 0.75f, y - r * 1.15f}, {c.x - side * r * 0.75f, y + r * 1.15f}, tint(kInk));
}

// The choice between its two arrows, one dash per value. `side`: the arrow
// under the mouse (-1, 1; 0: none). `big`: white, the headline's type.
inline void choice(ImDrawList *d, ImVec2 a, ImVec2 b, ImFont *font, float size, const char *value, int index, int count,
                   int side, bool held, float s, bool big = false) {
    const float h = b.y - a.y, half = h * 0.35f, inset = h * 0.5f;
    d->AddRectFilled(a, b, tint(big ? kWhite : kWell), 20 * s);
    d->AddRect(a, b, tint(big ? kYellow : kWellEdge), 20 * s, 0, 3 * s);
    const float cy = (a.y + b.y) * 0.5f;
    arrow(d, {a.x + inset, cy}, half, -1, kYellowPaint, s, side < 0, side < 0 && held);
    arrow(d, {b.x - inset, cy}, half, 1, kYellowPaint, s, side > 0, side > 0 && held);
    const float left = a.x + inset + half + 10 * s, right = b.x - inset - half - 10 * s, mid = (left + right) * 0.5f;
    const bool dashes = count > 1 && (right - left) / count > 11 * s; // not for a long list
    label(d, font, size, mid, cy - (dashes ? h * 0.08f : 0), tint(big ? kInk : kWhite), value, right - left, true);
    if (!dashes) return;
    const float gap = 7 * s, w = std::min((big ? 34.f : 26.f) * s, (right - left + gap) / count - gap), t = (big ? 10.f : 8.f) * s;
    float x = mid - (count * (w + gap) - gap) * 0.5f;
    const float y = b.y - h * 0.25f;
    for (int i = 0; i < count; ++i, x += w + gap)
        d->AddRectFilled({x, y}, {x + w, y + t}, tint(i == index ? (big ? kRed : kYellow) : big ? IM_COL32(180, 186, 198, 255) : kDash), t * 0.5f);
}

// Off at the left on white, on at the right on green; the word says it too.
// `t`: 0 off to 1 on, the knob's travel.
inline constexpr float kSwitchW = 136, kSwitchH = 62;
inline void slide_switch(ImDrawList *d, ImVec2 a, ImFont *font, bool on, float t, float s, bool on_white) {
    const ImVec2 b{a.x + kSwitchW * s, a.y + kSwitchH * s};
    const float r = kSwitchH * 0.5f * s, o = 4 * s;
    if (!on_white) d->AddRectFilled({a.x - o, a.y - o}, {b.x + o, b.y + o}, tint(kWhite), r + o);
    d->AddRectFilled(a, b, tint(kInk), r);
    const float e = 5 * s;
    const ImVec2 i{a.x + e, a.y + e}, j{b.x - e, b.y - e};
    if (on) fill(d, i, j, IM_COL32(11, 141, 49, 255), IM_COL32(23, 192, 74, 255), r - e);
    else fill(d, i, j, IM_COL32(214, 218, 226, 255), kWhite, r - e);
    const float knob = r - e - 3 * s, cy = (a.y + b.y) * 0.5f;
    const float from = i.x + 3 * s + knob, to = j.x - 3 * s - knob, x = from + (to - from) * t;
    const float word_l = on ? i.x + 6 * s : x + knob, word_r = on ? x - knob : j.x - 6 * s;
    label(d, font, 25 * s, (word_l + word_r) * 0.5f, cy, tint(on ? kWhite : kGreyText), on ? TX("OUI") : TX("NON"), word_r - word_l - 3 * s, true);
    d->AddCircleFilled({x, cy + 2 * s}, knob + s, tint(IM_COL32(0, 0, 0, 90)), 40);
    d->AddCircleFilled({x, cy}, knob, tint(on ? IM_COL32(205, 209, 218, 255) : IM_COL32(64, 68, 79, 255)), 40);
    d->AddCircleFilled({x - s, cy - 2 * s}, knob * 0.86f, tint(on ? IM_COL32(236, 238, 243, 255) : IM_COL32(102, 107, 119, 255)), 40);
    d->AddCircleFilled({x - 3 * s, cy - 5 * s}, knob * 0.55f, tint(on ? kWhite : IM_COL32(139, 144, 156, 255)), 40);
}

inline float travel(ImGuiID id, bool on) { // the knob slides, about a tenth of a second
    float *t = ImGui::GetStateStorage()->GetFloatRef(id ^ 0x5157u, on ? 1.f : 0.f);
    const float step = ImGui::GetIO().DeltaTime * 9.f;
    *t = on ? std::min(1.f, *t + step) : std::max(0.f, *t - step);
    return *t;
}

// Which arrow the mouse is on, for a choice drawn in a..b.
inline int arrow_under_mouse(ImVec2 a, ImVec2 b, bool hovered) {
    if (!hovered) return 0;
    const float x = ImGui::GetIO().MousePos.x;
    return x < a.x || x > b.x ? 0 : x < a.x + (b.y - a.y) ? -1 : x > b.x - (b.y - a.y) ? 1 : 0;
}

// Left and right on the focused item change its value instead of moving.
inline int side_keys() {
    if (!ImGui::IsItemFocused() || !ImGui::GetIO().NavVisible) return 0;
    const auto pressed = [](std::initializer_list<ImGuiKey> keys) {
        for (auto k : keys)
            if (ImGui::IsKeyPressed(k, true)) return true;
        return false;
    };
    const int step = pressed({ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight}) -
                     pressed({ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft});
    if (step) ImGui::NavMoveRequestCancel();
    return step;
}

// ---- The settings' rows

struct Sheet {
    ImFont *title = nullptr, *text = nullptr;
    float s = 1;        // 1 at 1080 lines
    bool panel = false; // the explanations' panel at the right is there
    // the last row, whose name is drawn once its explanation is known
    ImDrawList *list = nullptr;
    ImVec2 at{}, after{};
    float room = 0, height = 0;
    ImU32 name_color = 0, note_color = 0;
    std::string name;
    ImGuiID row = 0;
    // the explained one
    ImGuiID chosen = 0;
    std::string help_name, help_text, over_name, over_text;
    std::function<void(ImDrawList *, ImVec2, ImVec2)> picture; // of the explained row, under its explanation
};
inline Sheet sheet;

inline void flush(const char *note = nullptr) {
    auto &q = sheet;
    if (!q.list) return;
    auto *d = std::exchange(q.list, nullptr);
    const float cy = q.at.y + q.height * 0.5f;
    if (!note || !*note) {
        label(d, q.text, 32 * q.s, q.at.x, cy, q.name_color, q.name.c_str(), q.room);
        return;
    }
    label(d, q.text, 32 * q.s, q.at.x, cy - 19 * q.s, q.name_color, q.name.c_str(), q.room);
    std::string line = note;
    ImGui::PushFont(q.text, 26 * q.s);
    if (ImGui::CalcTextSize(line.c_str()).x > q.room) {
        const char *b = line.c_str(), *cut = b;
        ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), q.room - 26 * q.s, 0, b, b + line.size(), &cut);
        line.resize(size_t(cut - b));
        while (!line.empty() && (line.back() == ' ' || line.back() == ',' || line.back() == ':')) line.pop_back();
        line += "...";
    }
    d->AddText({q.at.x, cy + 6 * q.s}, q.note_color, line.c_str());
    ImGui::PopFont();
}

inline void begin(ImFont *title, ImFont *text, float s, bool panel, bool new_page) {
    auto &q = sheet;
    q.title = title, q.text = text, q.s = s, q.panel = panel, q.list = nullptr, q.row = 0;
    q.over_name.clear(), q.over_text.clear(), q.picture = nullptr;
    if (new_page) q.chosen = 0, q.help_name.clear(), q.help_text.clear();
}

// Something outside the rows explains itself in the panel for this frame.
inline void describe(const char *name, const std::string &text) { sheet.over_name = name, sheet.over_text = text; }

// The explanations are written for lines of a fixed width: joined again,
// except after the end of a sentence.
inline std::string reflow(const char *text) {
    std::string out;
    for (const char *p = text; *p; ++p) {
        size_t lead = out.size();
        while (lead > 0 && (out[lead - 1] & 0xC0) == 0x80) --lead;
        const bool wide = lead > 0 && (unsigned char)out[lead - 1] >= 0xE3; // no spaces in Chinese or Japanese
        const char last = out.empty() ? '.' : out.back();
        out += *p == '\n' && last != '.' && last != ':' && last != '\n' && !wide ? ' ' : *p;
    }
    return out;
}

inline void explain(const char *format, ...) IM_FMTARGS(1);
inline void explain(const char *format, ...) {
    auto &q = sheet;
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    std::string text(size_t(std::max(0, std::vsnprintf(nullptr, 0, format, again))), '\0');
    va_end(again);
    std::vsnprintf(text.data(), text.size() + 1, format, args);
    va_end(args);
    const std::string all = reflow(text.c_str());
    if (!q.panel || !q.row) {
        flush();
        ImGui::TextDisabled("%s", all.c_str());
        return;
    }
    if (q.row == q.chosen) q.help_text += (q.help_text.empty() ? "" : "\n") + all;
    size_t end = all.size();
    for (const char *stop : {". ", ".\n", "\n", "\xe3\x80\x82"}) end = std::min(end, all.find(stop));
    std::string first = all.substr(0, end);
    if (!first.empty() && first.back() == ':') first.pop_back();
    flush(first.c_str());
}

// The row's plate and its one item, for the mouse, the keys and the gamepad.
// After a row: a square picture of its choice, under its explanation.
inline void picture(std::function<void(ImDrawList *, ImVec2, ImVec2)> draw) {
    if (sheet.panel && sheet.row && sheet.row == sheet.chosen) sheet.picture = std::move(draw);
}

struct Row { ImVec2 a, b; bool pressed, hovered, held, lit; ImGuiID id; };
inline Row row(const char *name, float control) {
    flush();
    auto &q = sheet;
    const float s = q.s, w = std::max(ImGui::GetContentRegionAvail().x, 200 * s), h = 92 * s;
    Row r;
    r.a = ImGui::GetCursorScreenPos(), r.b = {r.a.x + w, r.a.y + h};
    r.pressed = ImGui::InvisibleButton(name, {w, h}, ImGuiButtonFlags_EnableNav);
    r.id = ImGui::GetItemID(), r.hovered = ImGui::IsItemHovered(), r.held = ImGui::IsItemActive();
    const bool here = r.hovered || focused();
    // The last row stays lit for the mouse; the keys show where they really are.
    r.lit = here || (q.panel && q.chosen == r.id && !ImGui::GetIO().NavVisible);
    if (here || !q.chosen) q.chosen = r.id;
    if (q.chosen == r.id) q.help_name.assign(name, ImGui::FindRenderedTextEnd(name)), q.help_text.clear();
    auto *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(r.a, r.b, tint(r.lit ? kWhite : kPlate), 20 * s);
    d->AddRect(r.a, r.b, tint(r.lit ? kYellow : kEdge), 20 * s, 0, (r.lit ? 6 : 3) * s);
    q.list = d, q.at = {r.a.x + 28 * s, r.a.y}, q.height = h, q.room = w - control - 28 * s - 44 * s;
    q.name_color = tint(r.lit ? kInk : kWhite), q.note_color = tint(r.lit ? kGreyText : kPale);
    q.name.assign(name, ImGui::FindRenderedTextEnd(name)), q.row = r.id;
    return r;
}

inline bool Checkbox(const char *name, bool *value) {
    const float s = sheet.s;
    const Row r = row(name, (kSwitchW + 24) * s);
    bool changed = r.pressed;
    if (const int step = side_keys(); step && *value != (step > 0)) changed = true;
    if (changed) *value = !*value, ImGui::MarkItemEdited(r.id);
    slide_switch(ImGui::GetWindowDrawList(), {r.b.x - (kSwitchW + 26) * s, r.a.y + (92 - kSwitchH) * 0.5f * s}, sheet.text,
                 *value, travel(r.id, *value), s, r.lit);
    return changed;
}

inline bool Combo(const char *name, int *current, const char *const items[], int count) {
    const float s = sheet.s, w = std::min(390 * s, ImGui::GetContentRegionAvail().x * 0.5f);
    const Row r = row(name, w);
    const ImVec2 a{r.b.x - w - 12 * s, r.a.y + 9 * s}, b{r.b.x - 12 * s, r.b.y - 9 * s};
    const int side = arrow_under_mouse(a, b, r.hovered);
    int step = side_keys();
    if (r.pressed) step = ImGui::GetIO().MousePos.x < a.x && r.hovered && !focused() ? 0 : side ? side : 1;
    if (step) *current = (*current + step + count) % count, ImGui::MarkItemEdited(r.id);
    const int shown = std::clamp(*current, 0, count - 1);
    choice(ImGui::GetWindowDrawList(), a, b, sheet.text, 28 * s, items[shown], shown, count, side, r.held, s);
    return step != 0;
}

// `t` in 0..1; true when it changed. `step`: one press of left or right.
inline bool rail(const char *name, float &t, float step, const std::function<std::string(float)> &text) {
    const float s = sheet.s, full = ImGui::GetContentRegionAvail().x;
    const float w = std::min(300 * s, full * 0.3f), words = std::min(190 * s, full * 0.2f);
    const Row r = row(name, w + words + 40 * s);
    const float cy = (r.a.y + r.b.y) * 0.5f, x1 = r.b.x - words - 40 * s, x0 = x1 - w, mouse = ImGui::GetIO().MousePos.x;
    const float before = t;
    bool *drag = ImGui::GetStateStorage()->GetBoolRef(r.id ^ 0x5158u);
    if (ImGui::IsItemClicked()) *drag = mouse > x0 - 30 * s && mouse < x1 + 30 * s;
    if (!r.held) *drag = false;
    if (*drag && ImGui::IsMouseDown(0)) t = std::clamp((mouse - x0) / w, 0.f, 1.f);
    if (const int side = side_keys()) t = std::clamp(t + side * step, 0.f, 1.f);
    auto *d = ImGui::GetWindowDrawList();
    const float half = 11 * s, x = x0 + w * t;
    d->AddRectFilled({x0 - half, cy - half}, {x1 + half, cy + half}, tint(kWell), half);
    if (t > 0) {
        const int from = d->VtxBuffer.Size;
        d->AddRectFilled({x0 - half + 3 * s, cy - half + 3 * s}, {x, cy + half - 3 * s}, tint(kWhite), half - 3 * s);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(d, from, d->VtxBuffer.Size, {x0, cy}, {x1, cy}, kOrange, kYellow);
    }
    d->AddRect({x0 - half, cy - half}, {x1 + half, cy + half}, tint(r.lit ? kInk : kWellEdge), half, 0, 3 * s);
    d->AddCircleFilled({x, cy + 4 * s}, 28 * s, tint(IM_COL32(0, 0, 0, 80)), 48);
    d->AddCircleFilled({x, cy}, 27 * s, tint(kInk), 48);
    d->AddCircleFilled({x, cy}, 23 * s, tint(IM_COL32(176, 182, 194, 255)), 48);
    d->AddCircleFilled({x - s, cy - 2 * s}, 20 * s, tint(IM_COL32(222, 225, 232, 255)), 48);
    d->AddCircleFilled({x - 4 * s, cy - 6 * s}, 12 * s, tint(kWhite), 48);
    label(d, sheet.text, 30 * s, r.b.x - 16 * s - words * 0.5f, cy, tint(r.lit ? kInk : kWhite), text(t).c_str(), words - 12 * s, true);
    if (t == before) return false;
    ImGui::MarkItemEdited(r.id);
    return true;
}

inline std::string written(const char *format, ...) IM_FMTARGS(1);
inline std::string written(const char *format, ...) {
    char out[128];
    va_list args;
    va_start(args, format);
    std::vsnprintf(out, sizeof out, format, args);
    va_end(args);
    return out;
}

inline bool SliderInt(const char *name, int *value, int lo, int hi, const char *format = "%d", ImGuiSliderFlags = 0) {
    const int range = hi - lo, was = *value;
    float t = std::clamp(float(*value - lo) / range, 0.f, 1.f);
    const float step = range > 20 ? 5.f / range : 1.f / range;
    const auto exact = [&](float v) { return lo + int(std::lround(v * range)); };
    // A label may change with the value at the caller's: shown at the next frame.
    if (rail(name, t, step, [&](float v) { return written(format, exact(v)); })) *value = exact(t);
    return *value != was;
}

inline bool SliderFloat(const char *name, float *value, float lo, float hi, const char *format = "%.2f") {
    float t = std::clamp((*value - lo) / (hi - lo), 0.f, 1.f);
    if (!rail(name, t, 0.05f, [&](float v) { return written(format, double(lo + v * (hi - lo))); })) return false;
    *value = lo + t * (hi - lo);
    return true;
}

// A list too long or too changing for the arrows: ImGui's own, in a row.
inline bool BeginCombo(const char *name, const char *shown) {
    flush();
    auto &q = sheet;
    const float s = q.s, w = ImGui::GetContentRegionAvail().x, control = std::min(520 * s, w * 0.55f);
    const ImVec2 a = ImGui::GetCursorScreenPos(), b{a.x + w, a.y + 92 * s};
    auto *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(a, b, tint(kPlate), 20 * s);
    d->AddRect(a, b, tint(kEdge), 20 * s, 0, 3 * s);
    label(d, q.text, 32 * s, a.x + 28 * s, (a.y + b.y) * 0.5f, tint(kWhite), name, w - control - 60 * s);
    ImGui::Dummy({w, 92 * s});
    const ImVec2 after = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({b.x - control - 14 * s, a.y + (92 * s - ImGui::GetFrameHeight()) * 0.5f});
    ImGui::SetNextItemWidth(control);
    ImGui::PushID(name);
    const bool open = ImGui::BeginCombo("##list", shown);
    // The open combo switches the current window to the popup.
    if (!open) ImGui::PopID();
    q.row = 0, q.after = after;
    if (!open) ImGui::SetCursorScreenPos(after);
    return open;
}
inline void EndCombo() {
    ImGui::EndCombo();
    ImGui::PopID();
    ImGui::SetCursorScreenPos(sheet.after);
}

inline bool Button(const char *name, ImVec2 size = {0, 0}, const Paint &paint = kWhitePaint) {
    flush();
    auto &q = sheet;
    const float s = q.s;
    ImGui::PushFont(q.text, 28 * s);
    const float need = ImGui::CalcTextSize(name, nullptr, true).x + 48 * s;
    ImGui::PopFont();
    const float w = std::min(size.x < 0 ? ImGui::GetContentRegionAvail().x : std::max(size.x, need), ImGui::GetContentRegionAvail().x), h = 62 * s;
    const bool pressed = ImGui::InvisibleButton(name, {w, h + 7 * s}, ImGuiButtonFlags_EnableNav);
    const ImVec2 a = ImGui::GetItemRectMin(), b{a.x + w, a.y + h};
    auto *d = ImGui::GetWindowDrawList();
    const float down = key(d, a, b, paint, 18 * s, 7 * s, 3 * s, ImGui::IsItemHovered(), ImGui::IsItemActive());
    label(d, q.text, 28 * s, (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f + down, tint(paint.text), name, w - 28 * s, true);
    if (focused()) focus_ring(d, a, b, 18 * s, s);
    q.row = 0;
    return pressed;
}

// The panel at the right: the chosen row's name, its whole explanation, and
// the picture of its choice if it has one.
inline void help(ImDrawList *d, ImVec2 a, ImVec2 b) {
    auto &q = sheet;
    flush();
    const float s = q.s, pad = 30 * s;
    d->AddRectFilled(a, b, tint(kWhite), 26 * s);
    d->AddRectFilled(a, {b.x, a.y + 26 * s}, tint(kYellow), 26 * s, ImDrawFlags_RoundCornersTop);
    d->AddRectFilled({a.x, a.y + 18 * s}, {b.x, a.y + 28 * s}, tint(kWhite));
    const bool over = !q.over_name.empty();
    const std::string &name = over ? q.over_name : q.help_name, &about = over ? q.over_text : q.help_text;
    if (name.empty()) return;
    const float room = b.x - a.x - 2 * pad;
    if (!over && q.picture) {
        const float side = std::floor(std::min(room, (b.y - a.y) * 0.52f)), x = std::floor((a.x + b.x - side) / 2);
        b.y = std::floor(b.y - pad - side);
        d->AddRectFilled({x - 6 * s, b.y - 6 * s}, {x + side + 6 * s, b.y + side + 6 * s}, tint(kInk), 8 * s);
        q.picture(d, {x, b.y}, {x + side, b.y + side});
        b.y -= 6 * s;
    }
    float y = a.y + 44 * s;
    ImGui::PushFont(q.title, 42 * s);
    ImVec2 t = ImGui::CalcTextSize(name.c_str(), nullptr, false, room);
    d->AddText(nullptr, 0, {a.x + pad, y}, tint(kInk), name.c_str(), nullptr, room);
    ImGui::PopFont();
    y += t.y + 14 * s;
    float size = 28 * s; // the longest explanations: a little smaller, never under 22
    for (;; size -= s) {
        ImGui::PushFont(q.text, size);
        t = ImGui::CalcTextSize(about.c_str(), nullptr, false, room);
        const bool fits = y + t.y < b.y - pad * 0.6f || size <= 22 * s;
        if (fits) {
            d->PushClipRect(a, b, true);
            d->AddText(nullptr, 0, {a.x + pad, y}, tint(kInk), about.c_str(), nullptr, room);
            d->PopClipRect();
        }
        ImGui::PopFont();
        if (fits) break;
    }
}

} // namespace app::arcade
