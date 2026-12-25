#pragma once

#include <cstdint>

namespace rt {

// Revision A, private solo layouts only. The race-start camera task runs the
// game's keyframe interpreter (handler 0x65b4). 0x50149c is the current
// keyframe, 0x5014a0 the tick. Each intro fly-by ends on a hold keyframe and
// then loops at 3600 ticks. The arcade never waits for that loop: its
// countdown calls the subroutine 0x6ac4, which clears the task's active bit
// and installs the player's view, and the handler stays 0x65b4. The imported
// slot skips that call, so this hook performs the same transfer.
//
// The handoff must be one-shot and must leave the arcade's own state behind:
// - release on any tick at or after 411 while the hold keyframe is current,
//   whatever the view index (0x5014a4) became meanwhile;
// - run 0x6ac4 once as the task handler, then restore 0x65b4 with the task
//   inactive, as after the arcade call;
// - never re-arm the intro. If anything resumes an intro script after the
//   finish line, release again instead of replaying the fly-by.
// Crash, replay and finish cameras install other scripts and are untouched.
namespace course_camera {
inline constexpr uint32_t task = 0x50d980, active = 0x80000000;
inline constexpr uint32_t play_script = 0x65b4, release_to_player = 0x6ac4;
inline constexpr uint32_t keyframe = 0x40, release_tick = 411;
// Intro scripts reachable from the race-start tables at 0x6c98 and 0x6ca8:
// hold keyframe at +0x100, loop marker at +0x180.
inline constexpr uint32_t intros[] = {0x02806b78, 0x02806d04, 0x02806e90, 0x0280701c};
inline bool hold(uint32_t frame) {
    for (auto start : intros)
        if (frame == start + 4 * keyframe) return true;
    return false;
}
inline bool intro(uint32_t frame) {
    // Starting a script parks the pointer one keyframe before its first one.
    for (auto start : intros)
        if (frame >= start - keyframe && frame <= start + 6 * keyframe &&
            (frame - (start - keyframe)) % keyframe == 0) return true;
    return false;
}
} // namespace course_camera

template<class Board> void course_camera_tick(Board &board) {
    using namespace course_camera;
    const unsigned phase = board.read_byte(0x5010a0);
    if ((phase != 22 && phase != 23) || board.read_dword(0x501270) != task) return;
    const uint32_t handler = board.read_dword(task + 12), flags = board.read_dword(task);
    if (handler == release_to_player) {
        // 0x6ac4 has run: leave the task idle on its interpreter, as the arcade does.
        if (!(flags & active)) board.write_dword(task + 12, play_script);
        return;
    }
    if (handler != play_script || !(flags & active)) return;
    const uint32_t frame = board.read_dword(0x50149c);
    const bool release = phase == 22 ? hold(frame) && board.read_dword(0x5014a0) >= release_tick
                                     : intro(frame); // never replay the fly-by at the finish
    if (release) board.write_dword(task + 12, release_to_player);
}

} // namespace rt
