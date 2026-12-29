// Pictures per second really shown: new pictures only, a repeated one is not counted.
#pragma once
#include "imgui.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace app {

class FrameCounter {
    std::uint64_t since_ = 0, last_ = 0;
    unsigned count_ = 0;
    int value_ = 0;
public:
    static constexpr std::uint64_t kPeriod = 500'000'000; // two readings a second: steady enough to read
    static constexpr std::uint64_t kPause = 1'000'000'000;

    void picture(std::uint64_t now) {
        if (!since_ || now - last_ > kPause) { // first picture, or back from a load or a pause
            since_ = last_ = now;
            count_ = 0;
            value_ = 0;
            return;
        }
        last_ = now;
        ++count_;
        if (const std::uint64_t spent = now - since_; spent >= kPeriod) {
            value_ = int(double(count_) * 1e9 / double(spent) + 0.5);
            since_ = now;
            count_ = 0;
        }
    }
    int value() const { return value_; } // 0: not measured yet
};

// Bottom right: the arcade's counters are at the top, the music at the bottom left.
inline void draw_frame_counter(int value) {
    const auto *view = ImGui::GetMainViewport();
    const float size = std::max(28.f, view->Size.y * 0.06f), margin = size * 0.4f;
    char text[24];
    if (value > 0) std::snprintf(text, sizeof text, "%d FPS", value);
    else std::snprintf(text, sizeof text, "- FPS");
    ImGui::PushFont(nullptr, size);
    const ImVec2 box = ImGui::CalcTextSize(text);
    const ImVec2 b{view->Pos.x + view->Size.x - margin, view->Pos.y + view->Size.y - margin};
    const ImVec2 a{b.x - box.x - margin, b.y - box.y - margin * 0.5f};
    auto *draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(a, b, IM_COL32(5, 14, 20, 200), size * 0.2f);
    draw->AddText({a.x + margin * 0.5f, a.y + margin * 0.25f}, IM_COL32(255, 255, 255, 255), text);
    ImGui::PopFont();
}

} // namespace app
