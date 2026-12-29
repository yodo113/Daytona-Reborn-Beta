#pragma once

#include "runtime/m2_board.h"
#include "runtime/race_request.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace rt {

enum class SoloStartup { Compatibility, Direct };

// Revision A desktop. Compatibility drives the original menu via board signals.
// Direct hands the choices to the race initializer at a frame boundary.
class PcSolo {
public:
    using Course = RaceCourse;
    enum class Status { Starting, Racing, WrongCourse, TimedOut, WrongMode, WrongTransmission };

    explicit PcSolo(Course course, RaceTransmission transmission = RaceTransmission::Automatic,
                    RaceMode mode = RaceMode::Normal)
        : course_(course), transmission_(transmission), mode_(mode) {}

    // The cabinet's GAME MODE (test menu, settings byte 0x1c), i.e. the race
    // length. Laps Beginner / Advanced / Expert, from the guest's own table:
    // 0 Normal 8/4/2, 1 Grand Prix 20/10/5, 2 Endurance 80/40/20. In link
    // play the guest gives every slave the master's mode over the comm board;
    // each cabinet still writes the same value. Set from the launcher.
    static inline unsigned game_length = 0;

    // Rewrites only the race length in a valid settings block (link play
    // through TCP keeps the cabinet's other test-menu settings).
    template <class Board> static void apply_game_length(Board &board) {
        auto &settings = board.io().eeprom;
        if ((unsigned(settings[8]) | (unsigned(settings[9]) << 8)) != crc(settings)) return;
        store(board, settings);
    }

    template <class Board> static void configure(Board &board, unsigned local_seat = 0,
                                                SoloStartup path = SoloStartup::Compatibility) {
        auto &settings = board.io().eeprom;
        constexpr uint32_t factory = 0x239d60;
        bool valid = true;
        for (unsigned i = 0; i < 8; ++i) valid &= settings[i] == board.read_byte(factory + i);
        valid &= (unsigned(settings[8]) | (unsigned(settings[9]) << 8)) == crc(settings);
        if (!valid)
            for (unsigned i = 0; i < settings.size(); ++i) settings[i] = board.read_byte(factory + i);
        settings[0x0b] = uint8_t(std::min(local_seat, 2u));  // SINGLE, MASTER or SLAVE
        if (local_seat) settings[0x0c] = uint8_t(local_seat - 1);
        if (path == SoloStartup::Compatibility) {
            settings[0x10] = 26; // coin assignment 27, FREE PLAY (zero-based)
            settings[0x14] = 1;
        }
        store(board, settings);
    }

    template <class Board> static void store(Board &board, std::array<uint8_t, 128> &settings) {
        settings[0x1c] = uint8_t(std::min(game_length, 2u)); // GAME MODE
        const auto checksum = crc(settings);
        settings[8] = uint8_t(checksum);
        settings[9] = uint8_t(checksum >> 8);
        auto &backup = board.backup_ram();
        std::copy(settings.begin(), settings.end(), backup.begin());
        std::copy(settings.begin(), settings.end(), backup.begin() + settings.size());
    }

    template <class Board> Inputs input(Board &board) {
        Inputs input{};
        const int mode = board.read_byte(mode_address);
        const int step = mode == selection ? board.read_byte(selection_step) : 0;
        if (mode != last_mode_ || step != last_step_) {
            last_mode_ = mode;
            last_step_ = step;
            step_age_ = 0;
        }
        ++step_age_;
        ++age_;
        // A state can be entered before its input gate is open. Present a
        // short edge until the guest acknowledges it by leaving that state.
        const bool confirm = step_age_ >= 30 && (step_age_ - 30) % 24 < 5;
        if (mode == attract && confirm) input.in0 &= 0xef; // Start
        if (mode == selection && step == course_input) {
            constexpr uint8_t steer[] = {0x80, 0xb0, 0xe0};
            input.steer = steer[unsigned(course_)];
            if (confirm) input.accel = 0xe0;
        }
        if (mode == selection && step == gearbox_input) {
            // Proven ordinary board-input stimulus; retain automatic by default.
            input.steer = transmission_ == RaceTransmission::Manual ? 0xe0 : 0x80;
            if (mode_ == RaceMode::TimeAttack) input.in0 &= 0xef; // hold Start during pedal confirmation
            if (confirm) input.accel = 0xe0;
        }
        return input;
    }

    // Only for a fresh, unlinked Revision A solo session. The first attract tick
    // installs the demo task. Wait for its slot and verify the entire signature
    // before writing anything. A mismatched boot times out without injecting input.
    template <class Board> Inputs direct_input(Board &board) {
        ++age_;
        if (queued_) return {};
        const int mode = board.read_byte(mode_address);
        const bool ready = last_mode_ == attract && mode == attract;
        last_mode_ = mode;
        if (!ready || board.read_byte(next_mode) != attract) return {};

        // The guest disables the attract task at 0x2fac. Skipping this step
        // leaves the demonstration driver in control of the player's car.
        constexpr uint32_t task_slot = 0x501258, demo_task = 0x50de00;
        constexpr uint32_t demo_handler = 0x226f88, active = 0x80000000u;
        if (board.read_dword(task_slot) != demo_task ||
            board.read_dword(demo_task + 12) != demo_handler) return {};
        const uint32_t flags = board.read_dword(demo_task);
        if (!(flags & active)) return {};
        if (course_ != Course::Beginner && !upload_course_atlas(board)) return {};

        board.write_dword(demo_task, flags & ~active);
        board.write_byte(0x5fe5cc, 1); // session bookkeeping normally started at 0x2c70
        // Revision A hands off at logical tick 611 for all twelve solo choices.
        // Restore the animation and opponent clock before grid setup, keeping
        // the real host ticks, player input and actual race countdown untouched.
        board.write_dword(0x5010b0, 611);
        board.write_byte(course_address, guest_course[unsigned(course_)]);
        board.write_byte(transmission_address, transmission_ == RaceTransmission::Manual ? 1 : 0);
        board.write_dword(time_attack_address, mode_ == RaceMode::TimeAttack ? 1u : 0u);
        board.write_byte(selection_step, 0);
        // Publish last. The dispatch at 0x1960 runs the original grid, timer,
        // camera and race setup (19 -> 20 -> 21). Never force Racing (22).
        board.write_byte(next_mode, prepare_grid);
        queued_ = true;
        return {};
    }

    template <class Board> Status status(Board &board) const {
        if (board.read_byte(mode_address) == race) {
            if (board.read_byte(course_address) != guest_course[unsigned(course_)]) return Status::WrongCourse;
            const auto expected_mode = mode_ == RaceMode::TimeAttack ? 1u : 0u;
            if (board.read_dword(time_attack_address) != expected_mode) return Status::WrongMode;
            const auto expected_transmission = transmission_ == RaceTransmission::Manual ? 1u : 0u;
            return board.read_byte(transmission_address) == expected_transmission
                ? Status::Racing : Status::WrongTransmission;
        }
        return age_ >= 1500 ? Status::TimedOut : Status::Starting;
    }

    // Only meaningful after a confirmed start. Leave the finish and results
    // visible, but never reveal a subsequent cabinet entry/selection screen.
    template <class Board> static bool back_to_menu(Board &board) { return board.read_byte(mode_address) < race; }
    // The circuit the guest has loaded (RaceCourse as int), -1 for none of the three.
    template <class Board> static int course(Board &board) {
        const uint8_t loaded = board.read_byte(course_address);
        for (int i = 0; i < 3; ++i)
            if (guest_course[i] == loaded) return i;
        return -1;
    }
    template <class Board> static bool in_attract(Board &board) { return board.read_byte(mode_address) == attract; }
    template <class Board> static bool in_race(Board &board) { return board.read_byte(mode_address) == race; }

private:
    // Direct start skips the course-select upload. The boot sheet already
    // covers Beginner (also used by imported layouts). Replace only the
    // selected course's words, preserving the common sheet and GPU tracking.
    template <class Board> bool upload_course_atlas(Board &board) const {
        const auto course = unsigned(course_);
        const uint32_t source = board.read_dword(0x15a0 + 4 * guest_course[course]);
        if (source != 0x02200000u + course * 0x100000u) return false;

        // Revision A packs 512 words per row. The first 768 rows are on
        // sheet 0. The bottom quarter alternates between sheets along
        // successively narrower mip strips, starting on sheet 1.
        uint32_t index = 0;
        const auto copy_words = [&](unsigned count, unsigned sheet) {
            const uint32_t base = sheet ? 0x12400000u : 0x12000000u;
            for (const auto end = index + count; index < end; ++index)
                board.write_dword(base + 4 * index, board.read_word(source + 2 * index));
        };
        copy_words(768 * 512, 0);
        for (unsigned level = 0; level <= 8; ++level) {
            const unsigned height = std::max(1u, 128u >> level);
            for (unsigned row = 0; row < height; ++row) {
                for (unsigned strip = 0; strip < level; ++strip)
                    copy_words(256u >> strip, 1 - (strip & 1));
                copy_words(512u >> level, 1 - (level & 1));
            }
        }
        return true;
    }

    static uint16_t crc(const std::array<uint8_t, 128> &settings) {
        uint16_t value = 0;
        for (size_t i = 10; i < settings.size(); ++i) {
            value ^= uint16_t(unsigned(settings[i]) << 8);
            for (int bit = 0; bit < 8; ++bit)
                value = uint16_t((unsigned(value) << 1) ^ ((value & 0x8000) ? 0x1021 : 0));
        }
        return value;
    }

    // Mode dispatch at 0x1994 and selection sub-dispatch at 0x301c.
    static constexpr uint32_t mode_address = 0x5010a0, selection_step = 0x5010f8, course_address = 0x501460;
    static constexpr uint32_t time_attack_address = 0x501a80; // committed mode used by race dispatch
    static constexpr uint32_t transmission_address = 0x501464; // committed gearbox selection
    static constexpr uint8_t guest_course[] = {0, 2, 1}; // short, long, medium
    static constexpr uint32_t next_mode = 0x5010a4;
    static constexpr int attract = 3, selection = 18, prepare_grid = 19, race = 22;
    bool queued_ = false;
    static constexpr int course_input = 1, gearbox_input = 7;
    Course course_;
    RaceTransmission transmission_;
    RaceMode mode_;
    int last_mode_ = -1, last_step_ = -1;
    unsigned step_age_ = 0, age_ = 0;
};

} // namespace rt
