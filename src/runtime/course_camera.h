#pragma once

#include <cstdint>

namespace rt {

// Revision A, private solo layouts only. The imported slot's fly-by loops at
// 3600 ticks. Transfer control to the game's own view selector once the intro
// reaches its stationary chase pose. Simply changing the mode would interpret
// absolute camera coordinates as car-relative offsets for the next view.
template<class Board> void course_camera_tick(Board &board) {
    constexpr uint32_t task = 0x50d980, active = 0x80000000;
    constexpr uint32_t play_script = 0x65b4, release_to_player = 0x6ac4;
    const unsigned phase = board.read_byte(0x5010a0);
    if ((phase != 22 && phase != 23) || board.read_dword(0x501270) != task) return;
    const uint32_t handler = board.read_dword(task + 12);
    if (phase == 22 && handler != play_script) return;
    const auto script = board.read_dword(0x50149c);
    if (script != 0x02806c78 && script != 0x02806f90 && script != 0x0280711c) return;
    const uint32_t flags = board.read_dword(task);
    if (phase == 22) {
        if ((flags & active) && board.read_dword(0x5014a0) == 411 && board.read_dword(0x5014a4) == 1)
            board.write_dword(task + 12, release_to_player);
    } else if (handler == release_to_player && !(flags & active)) {
        // The finish switches to absolute coordinates. Resume the parked
        // player-relative script so the victory orbit stays on this course.
        board.write_dword(task + 12, play_script);
        board.write_byte(0x501747, 1);
        board.write_dword(0x5014a4, 1);
        board.write_dword(task, flags | active);
    }
}

} // namespace rt
