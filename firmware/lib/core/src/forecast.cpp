#include "forecast.h"

#include <algorithm>
#include <cstring>
#include <type_traits>

namespace hub {

namespace {
constexpr uint32_t kHour = 3600, kLongAgo = 1'600'000'000;  // 2020: before it, a clock that isn't set

bool take(JsonArrayConst from, uint8_t* to) {
    for (JsonVariantConst v : from) {
        const int n = v.is<int>() ? v.as<int>() : -1;
        if (n < 0 || n > 100) return false;
        *to++ = uint8_t(n);
    }
    return true;
}
}  // namespace

std::unique_ptr<Forecast> Forecast::read(JsonObjectConst m, std::string& why) {
    const JsonArrayConst cloud = m["cloud"], sun = m["sun"];
    const size_t n = cloud.size();
    if (n == 0 || n > kMost || sun.size() != n) return why = "not the hours it should have", nullptr;
    auto f = std::make_unique<Forecast>();
    f->from_ = m["from"] | 0u, f->got_ = m["got"] | 0u, f->hours_ = uint32_t(n);
    if (!take(cloud, f->cloud_) || !take(sun, f->sun_)) return why = "a value that can't be", nullptr;
    if (!f->believable()) return why = "a time that can't be", nullptr;
    return f;
}

std::unique_ptr<Forecast> Forecast::load(const void* data, size_t n) {
    static_assert(std::is_trivially_copyable_v<Forecast>);
    if (n != sizeof(Forecast)) return nullptr;
    auto f = std::make_unique<Forecast>();
    std::memcpy(f.get(), data, n);
    if (f->version_ != kVersion || f->hours_ == 0 || f->hours_ > kMost || !f->believable()) return nullptr;
    return f;
}

bool Forecast::believable() const {
    for (size_t i = 0; i < hours_; i++)
        if (cloud_[i] > 100 || sun_[i] > 100) return false;
    return from_ > kLongAgo && got_ > kLongAgo;
}

Forecast::Hour Forecast::at(int64_t when) const {
    if (when < int64_t(from_)) return {};
    const int64_t i = (when - from_) / kHour;
    if (i >= int64_t(hours_)) return {};
    return {cloud_[i], float(sun_[i]) / 100, true};
}

int Forecast::hoursLeft(int64_t now) const {
    const int64_t s = int64_t(from_) + int64_t(hours_) * kHour - now;
    return s <= 0 ? 0 : int(std::min<int64_t>(s / kHour, hours_));
}

SaveForecast saveForecast(bool pressUnderWay, size_t freeEntries) {
    if (pressUnderWay) return SaveForecast::wait;
    // The new one goes in before the old one goes, with two entries of nvs's own.
    constexpr size_t needs = (sizeof(Forecast) + kFlashEntry - 1) / kFlashEntry + 2;
    return freeEntries >= needs + kFlashKeepFree / kFlashEntry ? SaveForecast::now : SaveForecast::noRoom;
}

}  // namespace hub
