#include "graph_touch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "sample.h"

namespace hub::graph {

namespace {
constexpr int64_t kDayS = 24 * 3600;

std::string fmt(const char* f, double v) {
    char buf[24];
    snprintf(buf, sizeof buf, f, v);
    return buf;
}

/// `f` of a time, without strftime's leading zero.
std::string timeText(const char* f, int64_t at, bool utc = false) {
    const time_t t = time_t(at);
    struct tm parts;
    utc ? gmtime_r(&t, &parts) : localtime_r(&t, &parts);
    char buf[16];
    strftime(buf, sizeof buf, f, &parts);
    return buf[0] == '0' ? buf + 1 : buf;
}
}  // namespace

int pointAt(double across, size_t count) {
    if (!count) return -1;
    return std::clamp(int(std::lround(across * double(count - 1))), 0, int(count) - 1);
}

int dayAt(double across, int length, size_t days) {
    if (!days || length <= 0) return -1;
    return std::clamp(int(std::floor(across * length)), 0, int(days) - 1);
}

std::string reading(Shows shows, int16_t value) {
    if (value == kUnknown) return "–";
    switch (shows) {
        case Shows::degrees: return fmt("%.0f°", value);
        case Shows::tenthsOfDegrees: return fmt("%.0f°", value / 10.0);
        case Shows::percent: return fmt("%.0f%%", value);
        case Shows::watts: return fmt("%.0f W", value);
        case Shows::tenthsOfSpeed: return fmt("Speed %.0f", value / 10.0);
    }
    return "";
}

std::string data(double gb) { return fmt("%.1f GB", gb); }

std::string timeOf(int point, size_t count, int64_t endsAt) {
    if (!endsAt || count < 2) return "";
    return timeText("%I:%M %p", endsAt - (int64_t(count) - 1 - point) * kDayS / (int64_t(count) - 1));
}

std::string hourAgo(int hours, int64_t endsAt) {
    if (hours == 0) return "Now";
    return endsAt ? timeText("%I %p", endsAt - int64_t(hours) * 3600) : "";
}

std::string dayOf(int day, int64_t startsAt) {
    if (!startsAt) return "";
    const int64_t at = startsAt + day * kDayS;
    return timeText("%b ", at, true) + timeText("%d", at, true);
}

}  // namespace hub::graph
