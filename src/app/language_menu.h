// The language, chosen from the home's white band: a player who
// meets a language they cannot read finds their own by its flag and by its
// name in its own script, without any help. Same button in the settings.
#pragma once

#include "app/arcade_style.h"

#include <cstring>
#include <vector>

namespace app::arcade {

inline void star(ImDrawList *d, ImVec2 c, float r, ImU32 color, float turn = 0) {
    ImVec2 p[10];
    for (int i = 0; i < 10; ++i) {
        const float a = turn + i * 0.6283185f, q = i & 1 ? r * 0.382f : r;
        p[i] = {c.x + std::sin(a) * q, c.y - std::cos(a) * q};
    }
    d->AddConcavePolyFilled(p, 10, color);
}

// The flag of a language's country, 3 wide by 2 high, drawn here.
inline void language_flag(ImDrawList *d, const char *code, ImVec2 a, float h, float s) {
    const float w = h * 1.5f;
    const ImVec2 b{a.x + w, a.y + h};
    const auto box = [&](float x0, float y0, float x1, float y1, ImU32 c) {
        d->AddRectFilled({a.x + x0 * w, a.y + y0 * h}, {a.x + x1 * w, a.y + y1 * h}, tint(c));
    };
    const auto rows = [&](ImU32 x, ImU32 y, ImU32 z) { box(0, 0, 1, 1 / 3.f, x), box(0, 1 / 3.f, 1, 2 / 3.f, y), box(0, 2 / 3.f, 1, 1, z); };
    const auto columns = [&](ImU32 x, ImU32 y, ImU32 z) { box(0, 0, 1 / 3.f, 1, x), box(1 / 3.f, 0, 2 / 3.f, 1, y), box(2 / 3.f, 0, 1, 1, z); };
    const auto at = [&](float x, float y) { return ImVec2(a.x + x * w, a.y + y * h); };
    const auto is = [&](const char *c) { return std::strcmp(code, c) == 0; };
    if (is("fr")) columns(IM_COL32(0, 60, 150, 255), kWhite, IM_COL32(232, 40, 52, 255));
    else if (is("it")) columns(IM_COL32(0, 146, 70, 255), kWhite, IM_COL32(206, 43, 55, 255));
    else if (is("de")) rows(IM_COL32(20, 20, 20, 255), IM_COL32(221, 0, 0, 255), IM_COL32(255, 206, 0, 255));
    else if (is("ru")) rows(kWhite, IM_COL32(0, 57, 166, 255), IM_COL32(213, 43, 30, 255));
    else if (is("es")) {
        box(0, 0, 1, 1, IM_COL32(170, 21, 27, 255));
        box(0, 0.25f, 1, 0.75f, IM_COL32(241, 191, 0, 255));
    } else if (is("en")) { // the United States
        box(0, 0, 1, 1, kWhite);
        for (int i = 0; i < 13; i += 2) box(0, i / 13.f, 1, (i + 1) / 13.f, IM_COL32(178, 34, 52, 255));
        box(0, 0, 0.42f, 7 / 13.f, IM_COL32(50, 54, 110, 255));
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < (y & 1 ? 4 : 5); ++x)
                star(d, at(0.045f + (y & 1 ? 0.0412f : 0) + x * 0.0825f, 0.06f + y * 0.105f), h * 0.045f, tint(kWhite));
    } else if (is("pt")) { // Brazil: the translation is Brazilian
        box(0, 0, 1, 1, IM_COL32(0, 151, 57, 255));
        d->AddQuadFilled(at(0.5f, 0.09f), at(0.92f, 0.5f), at(0.5f, 0.91f), at(0.08f, 0.5f), tint(IM_COL32(254, 221, 0, 255)));
        d->AddCircleFilled(at(0.5f, 0.5f), h * 0.245f, tint(IM_COL32(1, 33, 105, 255)), 32);
        d->AddBezierQuadratic(at(0.345f, 0.45f), at(0.52f, 0.40f), at(0.655f, 0.58f), tint(kWhite), h * 0.055f);
    } else if (is("ja")) {
        box(0, 0, 1, 1, kWhite);
        d->AddCircleFilled(at(0.5f, 0.5f), h * 0.3f, tint(IM_COL32(188, 0, 45, 255)), 40);
    } else if (is("zh")) {
        const ImU32 gold = tint(IM_COL32(255, 222, 0, 255));
        box(0, 0, 1, 1, IM_COL32(222, 41, 16, 255));
        star(d, at(5 / 30.f, 5 / 20.f), h * 0.15f, gold);
        for (const ImVec2 q : {ImVec2(10, 2), ImVec2(12, 4), ImVec2(12, 7), ImVec2(10, 9)})
            star(d, at(q.x / 30, q.y / 20), h * 0.055f, gold, std::atan2(5 - q.x, q.y - 5));
    } else if (is("ko")) {
        const ImU32 red = tint(IM_COL32(205, 46, 58, 255)), blue = tint(IM_COL32(0, 71, 160, 255));
        box(0, 0, 1, 1, kWhite);
        const ImVec2 c = at(0.5f, 0.5f);
        const float r = h * 0.25f, tilt = std::atan2(2.f, 3.f), cs = std::cos(tilt), sn = std::sin(tilt), pi = 3.1415927f;
        d->PathArcTo(c, r, tilt - pi, tilt, 24), d->PathFillConvex(red);
        d->PathArcTo(c, r, tilt, tilt + pi, 24), d->PathFillConvex(blue);
        d->AddCircleFilled({c.x - cs * r / 2, c.y - sn * r / 2}, r / 2, red, 24);
        d->AddCircleFilled({c.x + cs * r / 2, c.y + sn * r / 2}, r / 2, blue, 24);
        // the four trigrams, one bit per bar from the inside: 1 whole, 0 cut
        const struct { float x, y; int bars; } signs[] = {{-1, -1, 7}, {1, 1, 0}, {1, -1, 2}, {-1, 1, 5}};
        for (const auto &t : signs) {
            const ImVec2 out{t.x * 0.832f, t.y * 0.5547f}, side{-out.y, out.x};
            for (int i = 0; i < 3; ++i) {
                const float far = h * (0.375f + i * 0.0625f), half = h * 0.125f, gap = (t.bars >> i & 1) ? 0 : h * 0.02f;
                const auto bar = [&](float from, float to) {
                    const ImVec2 m{c.x + out.x * far, c.y + out.y * far};
                    d->AddLine({m.x + side.x * from, m.y + side.y * from}, {m.x + side.x * to, m.y + side.y * to}, tint(IM_COL32(16, 16, 16, 255)), h * 0.042f);
                };
                if (gap > 0) bar(-half, -gap), bar(gap, half);
                else bar(-half, half);
            }
        }
    } else if (is("ar")) { // the Emirates: no writing to redraw
        rows(IM_COL32(0, 115, 47, 255), kWhite, IM_COL32(20, 20, 20, 255));
        box(0, 0, 0.25f, 1, IM_COL32(255, 0, 0, 255));
    }
    d->AddRect({a.x - 1.5f * s, a.y - 1.5f * s}, {b.x + 1.5f * s, b.y + 1.5f * s}, tint(kInk), 0, 0, 3 * s);
}

// The button in a..b (its flag, its name) and the list it opens, over or under
// it. Returns the code of the language picked, once, or null.
inline const char *language_menu(ImDrawList *d, ImVec2 a, ImVec2 b, ImFont *font, float s) {
    const auto &all = i18n::languages();
    const auto *now = &all.front();
    static const auto there = [&] { // their files, looked for once
        std::vector<char> found;
        for (const auto &l : all) found.push_back(i18n::available(l.code));
        return found;
    }();
    const int count = int(std::count(there.begin(), there.end(), 1));
    for (const auto &l : all)
        if (i18n::current() == l.code) now = &l;
    const char *picked = nullptr;
    ImGui::PushID("language");
    ImGui::SetCursorScreenPos(a);
    if (ImGui::InvisibleButton("##language", {b.x - a.x, b.y - a.y}, ImGuiButtonFlags_EnableNav)) ImGui::OpenPopup("##languages");
    {
        const float h = b.y - a.y, down = key(d, a, b, kWhitePaint, h * 0.28f, 8 * s, 4 * s, ImGui::IsItemHovered(), ImGui::IsItemActive());
        const float flag_h = h * 0.54f, cy = (a.y + b.y) / 2 + down, mark = 13 * s, x = b.x - 30 * s;
        language_flag(d, now->code, {a.x + 20 * s, cy - flag_h / 2}, flag_h, s);
        const float from = a.x + 38 * s + flag_h * 1.5f, room = x - mark - 14 * s - from;
        if (room > 60 * s) label(d, font, 34 * s, from, cy, tint(kInk), now->name, room);
        d->AddTriangleFilled({x - mark, cy - mark * 0.6f}, {x + mark, cy - mark * 0.6f}, {x, cy + mark * 0.8f}, tint(kInk));
        if (focused()) focus_ring(d, a, b, h * 0.28f, s);
    }

    const auto *view = ImGui::GetMainViewport();
    const float gap = 16 * s, pad = 30 * s, cell_h = 100 * s;
    const int columns = view->Size.x > 1180 * s ? 3 : 2, rows = (count + columns - 1) / columns;
    const float cell_w = std::min(370 * s, (view->Size.x - 2 * pad - 24 * s - (columns - 1) * gap) / columns);
    const ImVec2 size{columns * cell_w + (columns - 1) * gap + 2 * pad, rows * (cell_h + gap) - gap + 2 * pad};
    const bool above = a.y > view->Pos.y + view->Size.y / 2;
    const float left = std::clamp(b.x - size.x, view->Pos.x + 12 * s, std::max(view->Pos.x + 12 * s, view->Pos.x + view->Size.x - size.x - 12 * s));
    ImGui::SetNextWindowPos({left, above ? a.y - 18 * s - size.y : b.y + 26 * s});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 30 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 5 * s);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, kSkyBottom);
    ImGui::PushStyleColor(ImGuiCol_Border, kYellow);
    if (ImGui::BeginPopup("##languages", ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        auto *list = ImGui::GetWindowDrawList();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        int i = 0;
        for (const auto &l : all) {
            if (!there[size_t(&l - all.data())]) continue;
            const ImVec2 p{start.x + (i % columns) * (cell_w + gap), start.y + (i / columns) * (cell_h + gap)}, q{p.x + cell_w, p.y + cell_h};
            ++i;
            ImGui::SetCursorScreenPos(p);
            if (ImGui::InvisibleButton(l.code, {cell_w, cell_h}, ImGuiButtonFlags_EnableNav)) {
                if (&l != now) picked = l.code;
                ImGui::CloseCurrentPopup();
            }
            if (&l == now) ImGui::SetItemDefaultFocus();
            const float down = key(list, p, q, &l == now ? kYellowPaint : kWhitePaint, 22 * s, 8 * s, 4 * s, ImGui::IsItemHovered(), ImGui::IsItemActive());
            const float cy = (p.y + q.y) / 2 + down, flag_h = 56 * s;
            language_flag(list, l.code, {p.x + 24 * s, cy - flag_h / 2}, flag_h, s);
            label(list, font, 40 * s, p.x + 130 * s, cy, tint(kInk), l.name, cell_w - 150 * s);
            if (focused()) focus_ring(list, p, q, 22 * s, s);
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    ImGui::PopID();
    return picked;
}

} // namespace app::arcade
