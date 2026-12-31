#pragma once
#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

/// The coming days' sun, by the hour, from the iPhone (docs/MESSAGES.md, "Weather"). The sun's height gives away where the van is, so it
/// stays in here: never in a log, a snapshot, the history or anything for the server (scripts/rules).
namespace hub {

class Forecast {
public:
    static constexpr size_t kMost = 240;  // hours: 10 days
    struct Hour {
        int cloud = 0;    // %
        float sun = 0;    // the sine of its height, averaged over the hour; 0 at night
        bool ok = false;  // false: outside what's known
    };

    /// Nothing if it isn't a whole, believable one; then `why` says so.
    static std::unique_ptr<Forecast> read(JsonObjectConst message, std::string& why);
    /// As it was saved. Nothing if it's from another version, or damaged.
    static std::unique_ptr<Forecast> load(const void* data, size_t n);

    Hour at(int64_t when) const;  // Unix seconds
    int hoursLeft(int64_t now) const;
    uint32_t got() const { return got_; }  // when Apple gave it, Unix seconds
    size_t hours() const { return hours_; }

private:
    bool believable() const;

    // Saved as it lies here: a change of shape needs a new version.
    static constexpr uint32_t kVersion = 1;
    uint32_t version_ = kVersion;
    uint32_t from_ = 0, got_ = 0;
    uint32_t hours_ = 0;
    uint8_t cloud_[kMost] = {}, sun_[kMost] = {};  // %, and the sine × 100
};

/// Flash is written only when nobody waits, and never at the cost of the settings and the fan's state that share it.
constexpr size_t kFlashEntry = 32;           // bytes: how `nvs` counts
constexpr size_t kFlashKeepFree = 4 * 1024;  // bytes
enum class SaveForecast { wait, now, noRoom };
SaveForecast saveForecast(bool pressUnderWay, size_t freeEntries);

}  // namespace hub
