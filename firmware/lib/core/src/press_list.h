#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "core_time.h"

/// The last presses for the heater and the fan, and how each ended (docs/MESSAGES.md, "Presses"). Every app and the hub's
/// screen see how a press went here. It empties when the hub restarts, and `from` says so.
namespace hub {

class PressList {
public:
    enum class Dev : uint8_t { heater, fan };
    enum class St : uint8_t { working, done, failed, overtaken, refused };
    struct Press {
        std::string id;  // pressId
        Dev dev = Dev::heater;
        St st = St::working;
        std::string why;    // failed, refused
        Millis taken = 0;   // uptime
        uint8_t left = 0;   // its parts that still stand and aren't met yet
        bool some = false;  // one of them was met
    };
    static constexpr size_t kKept = 12;

    /// It's being carried out. `parts`: what it names; `over`: what it takes over from the ones before it.
    void take(const std::string& id, Dev dev, uint8_t parts, uint8_t over, Millis now);
    void refuse(const std::string& id, Dev dev, const std::string& why, Millis now);
    void met(Dev dev, uint8_t parts);
    void failed(Dev dev, uint8_t parts, const std::string& why);

    const std::deque<Press>& all() const { return list_; }
    std::optional<Press> find(const std::string& id) const;
    bool working(Dev dev) const;
    /// Every press made after this is in the list, if it arrived. Uptime.
    Millis from() const { return from_; }
    /// Goes up with every change.
    uint32_t version() const { return version_; }
    /// Those that ended since the last call.
    std::vector<Press> ended();

private:
    std::deque<Press> list_;
    std::vector<Press> ended_;
    Millis from_ = 0;
    uint32_t version_ = 0;

    void end(Press& p, St st, const std::string& why = "");
    void add(Press p);
};

/// What a press goes by in the list: the first 12 letters and digits of its id, in lower case.
std::string pressId(const std::string& id);

}  // namespace hub
