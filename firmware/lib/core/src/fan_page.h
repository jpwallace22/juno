#pragma once
#include <optional>
#include <string>

#include "fan.h"
#include "sample.h"

/// The hub screen's fan page (docs/FAN-PLAN.md §2, approved mockups "Fan 2-5"): what it says in each mode, and
/// what its slider and -/+ buttons do before the hub is asked. No drawing here; tested in test/test_fan_page.
namespace hub {

/// "45m", "90m", "1h 40m", "2h": time left, rounded up to the minute; "Off" at 0.
std::string timerText(int leftS);
/// "Air out", "Air in", "Recirc" (lid closed), "Standby" (Auto, waiting); empty when Off or Vent.
std::string airText(const fan::View& v);

struct FanPage {
    bool known = false;            // the board has been heard: controls mean something
    bool stale = false;
    std::string age;               // once stale
    fan::Mode mode = fan::Mode::off;
    std::string hero, heroWord;    // the biggest thing: Auto's temperature, Manual's speed, or "Vent" / "Off"
    std::string readings, lid;     // the line under it: "Speed 3  Air out", "Lid open"
    std::string note;              // why the last request didn't happen; takes that line's place
    std::string watts, timerLeft;
    Series day;
    int speed = 0;                 // the slider: 0 stopped
    std::string set, timer;
    bool airOut = true, lidOpen = false;
    // What works now; the rest is dimmed (the slider: grey).
    bool canSpeed = false, canAir = false, canLid = false, canSet = false, canTimer = false;
};
FanPage makeFanPage(const std::optional<fan::View>& v, Millis at, Millis now, const Series& day = {});

/// The slider and the -/+ buttons, before the hub is asked: the slider asks when it's let go, the buttons once
/// they've been left alone for 1.5 s (as the heater's temperature).
class FanControls {
public:
    void drag(int speed) { drag_ = speed; }
    std::optional<fan::Request> release();
    void stepSet(int by, const fan::View& v, Millis now);
    void stepTimer(bool up, const fan::View& v, Millis now, bool big = false);
    std::optional<fan::Request> due(Millis now);  // call often
    fan::View over(fan::View v) const;            // the fan with what's not been asked yet on top
    void drop() { *this = {}; }                   // the page was left, or a mode was tapped

private:
    std::optional<int> drag_, set_, timerMin_;
    Millis pressedAt_ = 0;
};

}  // namespace hub
