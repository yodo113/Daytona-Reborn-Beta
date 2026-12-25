#include "runtime/video.h"

#include <algorithm>
#include <cstdio>

int main() {
    std::vector<uint8_t> tiles(0x10000), chars(0x80000), palette(0x4000, 0xff), xlat(0xc000, 0xff);
    rt::VideoMem mem{palette.data(), xlat.data(), nullptr, nullptr, nullptr};
    rt::Video video(tiles.data(), chars.data());
    video.set_external_3d(true, true);
    video.set_hud_edges(true);

    // The connected lap list crosses the old 130-line cutoff at lap five.
    // Use a solid foreground character instead of relying on game data.
    std::fill_n(chars.begin(), 32, uint8_t(0x11));
    for (int row = 5; row < 25; ++row) tiles[2 * (64 * row + 5) + 1] = 0x80;
    video.tile_memory_w();
    video.character_memory_w();

    int errors = 0;
    for (int margin : {0, 93, 200, 435, 776}) {
        video.set_wide_margin(margin);
        auto draw = [&](const rt::HudLayout &layout) {
            video.set_hud_layout(layout, true);
            video.frame_start();
            video.screen_update({}, 0, mem);
        };
        auto pixel = [&](int x, int y) {
            return x >= 0 && x < video.width() && y >= 0 && y < rt::Video::H &&
                   video.foreground_layer().at(size_t(y) * video.width() + x) != 0;
        };
        draw({});
        if (!pixel(42, 50) || !pixel(42, 190) || (margin && pixel(42 + margin, 50))) {
            std::printf("Lap list left its edge with margin %d\n", margin);
            ++errors;
        }
        rt::HudLayout moved;
        moved.anchors[rt::HudLayout::Times] = {rt::HudLayout::units, rt::HudLayout::units};
        draw(moved);
        const auto off = moved.offset(rt::HudLayout::Times, margin, true);
        if (!pixel(42 + margin + off.x, 190 + off.y) || pixel(42, 50)) {
            std::printf("Custom lap list clipped or duplicated with margin %d\n", margin);
            ++errors;
        }
    }
    return errors ? 1 : 0;
}
