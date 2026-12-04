#pragma once

#include "runtime/race_request.h"

#include <functional>
#include <string>

struct ImFont;

namespace app {

class HomeMenu {
public:
    enum Action { Stay, Play, Resume, Settings, Wheels, Quit, Cancel, DualScreen, Day, Night, MusicChanged };
    void init();
    void select(rt::StartRaceRequest request) {
        course_ = request.course;
        transmission_ = request.transmission;
        mode_ = request.mode;
    }
    Action draw(bool has_race, bool loading, bool night, const char *message, float opacity,
                const std::function<bool()> &preview, int local_seat, int &original_track);
    // The output actually in use, shown at the bottom right (HDR10 or SDR,
    // with why when HDR10 was asked for).
    void set_hdr(bool hdr, bool requested, const std::string &reason) {
        hdr_ = hdr;
        hdr_requested_ = requested;
        hdr_reason_ = reason;
    }
    rt::RaceCourse course() const { return course_; }
    rt::StartRaceRequest request() const { return {course_, transmission_, mode_}; }

private:
    enum class Screen { Ready, Loading, Paused };
    Screen screen_ = Screen::Ready;
    rt::RaceCourse course_ = rt::RaceCourse::Beginner;
    rt::RaceTransmission transmission_ = rt::RaceTransmission::Automatic;
    rt::RaceMode mode_ = rt::RaceMode::Normal;
    ImFont *display_ = nullptr, *body_ = nullptr;
    bool hdr_ = false, hdr_requested_ = false;
    std::string hdr_reason_;
};

// "HDR10", "SDR", or "SDR (why)" when HDR10 was asked for; translated.
const char *hdr10_status_text(bool active, bool requested, const std::string &reason);

} // namespace app
