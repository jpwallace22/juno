#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core_time.h"
#include "velit.h"

/// What's wanted of the heater, and which frame to send next to get it there (docs/HUB.md, "Commands"). A part that's
/// met, or that didn't take, is let go: a heater changed later by its own remote is left alone. No Bluetooth, no clock.
namespace hub {

/// Any combination; what's missing isn't asked for.
struct HeaterWant {
    std::optional<bool> on, thermostat;
    std::optional<int> temp, gear;
    bool any() const { return on || thermostat || temp || gear; }
};

class HeaterTarget {
public:
    enum Part : uint8_t { kPower = 1, kMode = 2, kTemp = 4, kGear = 8 };
    static uint8_t partsOf(const HeaterWant& w);

    /// Someone asked. The parts it takes over from whoever asked before: those it names, and with "off" the mode it was
    /// being started in.
    uint8_t ask(const HeaterWant& w);
    HeaterWant want() const;
    bool empty() const { return want().any() == false; }

    struct Frame {
        uint8_t parts = 0;
        std::vector<uint8_t> bytes;
    };
    /// What to send now; nothing while the part before it is still being waited for.
    std::optional<Frame> next() const;
    void sent(uint8_t parts, Millis now);

    /// What a reading settles; these are let go.
    struct Settled {
        uint8_t met = 0, failed = 0;
    };
    Settled read(const juno::velit::Status& s, Millis now);
    /// It can't be reached: lets go of everything, and says what that was.
    uint8_t drop();

private:
    /// It reports its old state for about 3 s after a frame.
    static constexpr Millis kTakesWithin = 8 * kSecond;
    struct Wanted {
        int value = 0;
        std::optional<Millis> sentAt;
        /// Another value was sent and hasn't shown yet, so the reading is no proof that this one stands.
        bool doubt = false;
    };
    std::array<std::optional<Wanted>, 4> parts_;  // power, mode, temperature, gear: the order they're sent in
    bool modeFromStart_ = false;

    void set(size_t part, int value);
};

}  // namespace hub
