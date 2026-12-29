// What a number of players on this PC takes, drawn beside that choice: the
// PC, a screen each and what each one drives with (local_pair.h, local_duo.h).
#pragma once

#include "app/home_stage.h"

namespace app::stage {

namespace desk {
using namespace arcade;

inline void outlined(ImDrawList *d, ImVec2 a, ImVec2 b, ImU32 fill, float round, float line) {
    d->AddRectFilled({a.x - line, a.y - line}, {b.x + line, b.y + line}, tint(kInk), round + line);
    d->AddRectFilled(a, b, tint(fill), round);
}

// Each `w` wide around `c`.
inline void gamepad(ImDrawList *d, ImVec2 c, float w) {
    const float u = w / 100, line = 3 * u;
    for (const bool ink : {true, false}) { // the outline, then the body
        const float grow = ink ? line : 0;
        const ImU32 color = tint(ink ? kInk : IM_COL32(238, 242, 250, 255));
        for (const float side : {-1.f, 1.f}) {
            const ImVec2 top{c.x + side * 28 * u, c.y - 4 * u}, end{c.x + side * 37 * u, c.y + 22 * u};
            d->AddCircleFilled(top, 20 * u + grow, color, 32);
            d->AddCircleFilled(end, 10 * u + grow, color, 24);
            const float out = 20 * u + grow, in = 10 * u + grow;
            const ImVec2 grip[] = {{top.x - out * .99f, top.y + 2 * u}, {top.x + out * .99f, top.y + 2 * u}, {end.x + in, end.y}, {end.x - in, end.y}};
            d->AddConvexPolyFilled(grip, 4, color);
        }
        d->AddRectFilled({c.x - 28 * u, c.y - 24 * u - grow}, {c.x + 28 * u, c.y + 10 * u + grow}, color);
    }
    const ImU32 dark = tint(IM_COL32(44, 50, 66, 255));
    d->AddRectFilled({c.x - 36 * u, c.y - 11 * u}, {c.x - 20 * u, c.y - 5 * u}, dark, u);
    d->AddRectFilled({c.x - 31 * u, c.y - 16 * u}, {c.x - 25 * u, c.y}, dark, u);
    const ImU32 buttons[] = {kYellow, kRed, kGreen, kBlue};
    const ImVec2 places[] = {{0, -8}, {8, 0}, {0, 8}, {-8, 0}};
    for (int k = 0; k < 4; ++k) d->AddCircleFilled({c.x + (28 + places[k].x) * u, c.y + (places[k].y - 8) * u}, 3.6f * u, tint(buttons[k]), 16);
    for (const float x : {-12.f, 12.f}) d->AddCircleFilled({c.x + x * u, c.y + 3 * u}, 7 * u, dark, 24);
}

inline void wheel(ImDrawList *d, ImVec2 c, float w) {
    const float r = w * .42f, thick = w * .15f;
    d->AddCircle(c, r, tint(kInk), 48, thick + w * .05f);
    d->AddCircle(c, r, tint(IM_COL32(58, 64, 82, 255)), 48, thick);
    for (const float t : {0.f, 1.5708f, 3.1416f}) // three spokes
        d->AddLine(c, {c.x + std::cos(t) * r * .85f, c.y + std::sin(t) * r * .85f}, tint(IM_COL32(204, 212, 228, 255)), w * .12f);
    d->AddCircleFilled(c, w * .13f, tint(kInk), 24);
    d->AddCircleFilled(c, w * .09f, tint(kYellow), 24);
    d->AddLine({c.x, c.y - r - thick * .5f}, {c.x, c.y - r + thick * .5f}, tint(kRed), w * .07f); // the mark at the top
}

inline void keyboard(ImDrawList *d, ImVec2 c, float w) {
    const float h = w * .42f, key = w * .092f;
    outlined(d, {c.x - w / 2, c.y - h / 2}, {c.x + w / 2, c.y + h / 2}, IM_COL32(238, 242, 250, 255), w * .05f, w * .03f);
    const ImU32 dark = tint(IM_COL32(44, 50, 66, 255));
    for (int row = 0; row < 3; ++row)
        for (int k = 0; k < 9; ++k) {
            const float x = c.x + (float(k) - 4) * key, y = c.y - h * .28f + float(row) * key * 1.05f;
            if (row == 2 && k > 1 && k < 7) continue;
            d->AddRectFilled({x - key * .38f, y - key * .38f}, {x + key * .38f, y + key * .38f}, dark, key * .12f);
        }
    const float y = c.y - h * .28f + 2 * key * 1.05f;
    d->AddRectFilled({c.x - 2.38f * key, y - key * .38f}, {c.x + 2.38f * key, y + key * .38f}, dark, key * .12f);
}

inline void tower(ImDrawList *d, ImVec2 a, ImVec2 b, float s) {
    const float w = b.x - a.x;
    outlined(d, a, b, IM_COL32(52, 58, 76, 255), 8 * s, 4 * s);
    d->AddRectFilled({a.x + w * .12f, a.y + w * .14f}, {b.x - w * .12f, a.y + w * .26f}, tint(IM_COL32(24, 28, 40, 255)), 2 * s);
    d->AddCircleFilled({a.x + w * .5f, a.y + w * .46f}, w * .07f, tint(kGreen), 16);
    for (float y = a.y + w * .72f; y < b.y - w * .16f; y += w * .13f) d->AddLine({a.x + w * .18f, y}, {b.x - w * .18f, y}, tint(IM_COL32(24, 28, 40, 255)), w * .05f);
}

// A race on it: the road running away, and the game's own car once it is there.
inline void screen(ImDrawList *d, ImVec2 a, ImVec2 b, int player, Cars &cars, double time, float s, ImFont *font) {
    const float w = b.x - a.x, h = b.y - a.y, bezel = 8 * s, horizon = a.y + h * .42f, mid = (a.x + b.x) / 2;
    outlined(d, {a.x - bezel, a.y - bezel}, {b.x + bezel, b.y + bezel}, IM_COL32(32, 36, 50, 255), 8 * s, 3 * s);
    d->PushClipRect(a, b, true);
    d->AddRectFilledMultiColor(a, {b.x, horizon}, tint(IM_COL32(30, 120, 240, 255)), tint(IM_COL32(30, 120, 240, 255)), tint(IM_COL32(176, 220, 255, 255)), tint(IM_COL32(176, 220, 255, 255)));
    d->AddRectFilled({a.x, horizon}, b, tint(IM_COL32(52, 148, 60, 255)));
    const auto road = [&](float depth, float x) { return ImVec2{mid + x * w * (.03f + .60f * depth), horizon + (b.y - horizon) * depth}; }; // depth: 0 far to 1 near
    const auto strip = [&](float from, float to, float x0, float x1, ImU32 c) {
        d->AddQuadFilled(road(from, x0), road(from, x1), road(to, x1), road(to, x0), tint(c));
    };
    strip(0, 1, -1.08f, 1.08f, kWhite);
    strip(0, 1, -1, 1, IM_COL32(88, 92, 104, 255));
    const float run = float(std::fmod(time * 2.2 + player * .37, 1));
    for (int k = 0; k < 6; ++k) { // lines coming at the driver
        const float near_z = 1 + (float(k) - run) * .9f, far_z = near_z + .45f;
        if (far_z <= 1) continue;
        for (const float x : {-.34f, .34f}) strip(1 / far_z, 1 / std::max(1.f, near_z), x - .025f, x + .025f, kYellow);
    }
    const float sway = float(std::sin(time * .9 + player * 2.1)) * .13f, focal = w * .92f;
    cars.draw(d, {mid, horizon - h * .05f}, focal, player != 1, 0, sway, {-.5f, -.8f, .9f});
    d->PopClipRect();
    const float r = std::min(26 * s, h * .2f); // whose it is
    const ImVec2 c{a.x + r * .75f, a.y + r * .75f};
    d->AddCircleFilled(c, r + 4 * s, tint(kInk), 32);
    d->AddCircleFilled(c, r, tint(kYellow), 32);
    const char digit[] = {char('0' + player), 0};
    label(d, font, r * 1.5f, c.x, c.y, tint(kInk), digit, 2 * r, true);
}
} // namespace desk

inline void draw_players(ImDrawList *d, ImVec2 a, ImVec2 b, int players, const char *title, const char *text, Cars &cars, double time, float s, ImFont *display, ImFont *body) {
    using namespace desk;
    const float w = b.x - a.x, h = b.y - a.y, pad = 34 * s;
    if (w < 200 * s || h < 300 * s) return;
    d->AddRectFilled(a, b, tint(IM_COL32(6, 48, 127, 255)), 26 * s);
    d->AddRect(a, b, tint(kWellEdge), 26 * s, 0, 4 * s);
    label(d, display, 46 * s, (a.x + b.x) / 2, a.y + 54 * s, tint(kYellow), title, w - 2 * pad, true);
    // The words at the bottom, as large as they fit.
    const float room = w - 2 * pad;
    ImVec2 t;
    float size = 30 * s;
    for (;; size -= s) {
        ImGui::PushFont(body, size);
        t = ImGui::CalcTextSize(text, nullptr, false, room);
        const bool fits = t.y <= h * .24f || size <= 26 * s;
        if (fits) d->AddText(nullptr, 0, {a.x + pad, b.y - 26 * s - t.y}, tint(kWhite), text, nullptr, room);
        ImGui::PopFont();
        if (fits) break;
    }
    const float top = a.y + 104 * s, bottom = b.y - 44 * s - t.y, tall = bottom - top;
    const float tower_w = std::min(110 * s, w * .13f), from = a.x + pad + tower_w + 34 * s, cell = (b.x - pad - from) / float(players);
    const float sw = std::min({cell - 30 * s, tall * .50f * 16 / 9, 470 * s}), sh = sw * 9 / 16;
    const float hands = std::min({cell * .62f, tall * .30f * 1.6f, 150 * s}); // the width of a gamepad
    const float cables = bottom - hands * .66f - 26 * s, screens = std::max(top + 8 * s, (top + cables - 36 * s - sh) / 2);
    const float below = tower_w * .35f, tower_h = std::min(tower_w * 1.9f, cables + below - top - 50 * s); // its name fits above
    const ImVec2 pc{a.x + pad, cables + below - tower_h}, pc_end{pc.x + tower_w, cables + below};
    for (int k = players; k-- > 0;) { // a cable each, under the ones before
        const float x = from + cell * (float(k) + .5f), y = cables + float(k - players + 1) * 9 * s;
        const ImVec2 line[] = {{pc_end.x, y}, {x, y}, {x, screens + sh}};
        d->AddPolyline(line, 3, tint(kInk), 0, 9 * s);
        d->AddPolyline(line, 3, tint(kOrange), 0, 5 * s);
    }
    tower(d, pc, pc_end, s);
    label(d, display, 34 * s, (pc.x + pc_end.x) / 2, pc.y - 30 * s, tint(kWhite), "PC", tower_w, true);
    for (int k = 0; k < players; ++k) {
        const float x = from + cell * (float(k) + .5f);
        outlined(d, {x - sw * .16f, screens + sh + 20 * s}, {x + sw * .16f, screens + sh + 28 * s}, IM_COL32(32, 36, 50, 255), 3 * s, 3 * s); // its foot
        screen(d, {x - sw / 2, screens}, {x + sw / 2, screens + sh}, k + 1, cars, time, s, display);
        const float y = bottom - hands * .33f;
        const auto either = [&](float at) { d->AddLine({at + 6 * s, y - hands * .24f}, {at - 6 * s, y + hands * .24f}, tint(kPale), 4 * s); };
        if (players == 1) { // any of them
            gamepad(d, {x - hands * 1.05f, y}, hands), wheel(d, {x, y}, hands * .66f), keyboard(d, {x + hands * 1.05f, y}, hands);
            either(x - hands * .46f), either(x + hands * .46f);
        } else if (players == 3 && k == 0) { // the first one leaves the gamepads to the others
            const float one = std::min(hands, cell * .42f);
            wheel(d, {x - one * .55f, y}, one * .80f), keyboard(d, {x + one * .62f, y}, one * .86f);
            either(x);
        } else gamepad(d, {x, y}, hands);
    }
}

} // namespace app::stage
