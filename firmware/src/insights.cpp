#include "insights.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <nvs.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <vector>

#include "clock.h"
#include "history.h"
#include "log.h"
#include "readings.h"
#include "requests.h"
#include "run_out.h"
#include "state.h"
#include "uptime.h"

namespace hub::insights {

namespace {
constexpr const char *kWeather = "weather", *kPanels = "panels", *kUse = "use";
constexpr int kSayAt = 20, kCheckAt = 8;  // local hours: what it expects the battery to be, and whether it was
constexpr int kLookDays[] = {0, 2, 4};    // the next morning, and mornings after that one
Preferences prefs;

/// An hour the panels were measured in, for the console only: with their figures these give the sun's height away.
struct PanelHour {
    uint32_t hour = 0;
    float expected = -1, made = 0;  // W; expected below 0: nothing to go by yet
};

/// What each part was expected to do in its next hour, less what it did, added up. Wh.
struct Misses {
    int hours = 0;
    float panels = 0, use = 0;
};

/// In PSRAM: a few KB that would go to internal RAM by themselves.
struct Kept {
    Forecast forecast, past;
    bool hasForecast = false;
    uint32_t replay = 0, replayEnd = 0;  // the next hour gone by to look at; 0: none
    LearnedPanels panels;
    LearnedUse use;
    PanelsToday today;
    std::array<PanelHour, 24> measured{};
    size_t measuredN = 0;
    Misses misses;
    SteadyRunOut answer;
    int to = kEmptyPct;
    const char* why = "nothing worked out yet";  // no answer
};
Kept* k = nullptr;

bool weatherUnsaved = false, panelsUnsaved = false, useUnsaved = false, noRoom = false, saidNoClock = false;
int saveMs = -1, runUs = -1, slowestUs = -1;
int32_t lastMinute = INT32_MIN;  // the history's, last looked at

auto at = [](size_t i, Sample& s) { return history::at(i, s); };

int64_t bootS() { return clock::epochForUptime(0); }
int32_t minuteOf(int64_t epoch) { return int32_t(std::floor(double(epoch - bootS()) / 60)); }
tm localAt(int64_t epoch) {
    const time_t t = time_t(epoch);
    tm l{};
    localtime_r(&t, &l);
    return l;
}
/// "Fri 01:00", or "Fri Jan 8 01:00" once a weekday alone could be this week's.
std::string dayAndHour(int64_t epoch) {
    char buf[32];
    const tm l = localAt(epoch);
    strftime(buf, sizeof buf, epoch - time(nullptr) < 6 * 86400 ? "%a %H:%M" : "%a %b %e %H:%M", &l);
    return buf;
}

size_t freeEntries() {
    nvs_stats_t s{};
    return nvs_get_stats(nullptr, &s) == ESP_OK ? s.available_entries : 0;
}

bool pressUnderWay() {
    if (requests::busy()) return true;
    std::lock_guard<std::mutex> lock(stateMu);
    return state.fan && state.fan->busy;
}

void save(const char* key, const void* data, size_t n, bool& unsaved, const char* what) {
    switch (saving(pressUnderWay(), freeEntries(), n)) {
        case Saving::wait: return;
        case Saving::noRoom:
            if (!noRoom) log::warn("insights: too little flash free to save %s: a restart loses it", what);
            noRoom = true, unsaved = false;
            return;
        case Saving::now: break;
    }
    const int64_t t = esp_timer_get_time();
    const bool ok = prefs.putBytes(key, data, n) == n;
    saveMs = int((esp_timer_get_time() - t) / 1000);
    unsaved = noRoom = false;
    if (!ok) log::error("insights: %s couldn't be saved: a restart loses it", what);
    else if (&unsaved == &weatherUnsaved) log::info("insights: weather saved in %d ms", saveMs);
}

std::vector<uint8_t> savedBytes(const char* key) {
    std::vector<uint8_t> data(prefs.getBytesLength(key));
    if (!data.empty()) prefs.getBytes(key, data.data(), data.size());
    return data;
}

template <typename T>
void loadInto(T& v, const char* key, const char* what) {
    const auto data = savedBytes(key);
    if (data.empty()) return;
    const char* why = nullptr;
    if (const auto l = loadLearned<T>(data.data(), data.size(), why)) v = *l;
    else log::warn("insights: what was learned of the %s is dropped, %s: learning it again", what, why);
}

/// The panels, from an hour the battery took all they gave.
void measurePanels(uint32_t hour, const HourSeen& seen, const Forecast& sky, bool gone) {
    const Forecast::Hour h = sky.at(int64_t(hour) * 3600);
    if (!h.ok || !seen.counts() || !seen.bulk || h.sun < PanelModel::kLowSun) return;
    PanelModel& p = k->panels.model;
    const auto expected = p.watts(h.sun, h.cloud);
    if (!p.known()) log::info("insights: the panels are measured for the first time");
    if (!gone && !k->panels.firstMeasured) k->panels.firstMeasured = hour;
    if (expected && !gone) {
        k->today.hour(localAt(int64_t(hour) * 3600).tm_yday, seen.solar, *expected);
        k->misses.panels += *expected - seen.solar;
    }
    k->measured[k->measuredN++ % k->measured.size()] = {hour, expected.value_or(-1), seen.solar};
    p.learn(seen.solar, h.sun, h.cloud);
    panelsUnsaved = true;
}

HourSeen seen(uint32_t hour) { return seenHour(at, history::count(), minuteOf(int64_t(hour) * 3600 + 59)); }

/// The hour just gone, or the next of those missed.
void learnHour(uint32_t hour) {
    UseModel& use = k->use.model;
    const int hourOfDay = localAt(int64_t(hour) * 3600).tm_hour;
    const HourSeen s = seen(hour);
    if (s.counts() && use.known()) k->misses.hours++, k->misses.use += use.at(0, hourOfDay) - s.total;
    if (k->hasForecast) measurePanels(hour, s, k->forecast, false);
    use.learn(hour, hourOfDay, s);
    useUnsaved = true;
}

/// One hour of the days gone by: the panels only. How the van was used then says nothing about living in it.
void replayHour() {
    measurePanels(k->replay, seen(k->replay), k->past, true);
    if (++k->replay < k->replayEnd) return;
    k->replay = 0;
    panelsUnsaved = true;
    log::info("insights: the days gone by looked at: the panels measured in %u hours so far", unsigned(k->measuredN));
}

uint32_t pastFrom(uint32_t hourNow) {
    int32_t oldest = 0;
    if (!history::oldest(oldest)) return 0;
    return k->panels.pastWantedFrom(uint32_t((bootS() + int64_t(oldest) * 60 + 3599) / 3600), hourNow);
}

const char* whyNot(int64_t now) {
    if (!k->hasForecast) return "no weather yet";
    if (!k->panels.model.known()) return "the panels haven't been measured yet";
    if (k->forecast.hoursLeft(now) < kNeverNeedsHours) return "too little weather left";
    return "too little known of what's used";
}

std::string words(const RunOut& r) {
    if (r.kind == RunOut::Kind::never) return "doesn't run out";
    if (r.kind == RunOut::Kind::unknown) return std::string("can't say: ") + k->why;
    return "reaches " + std::to_string(r.to) + " % at " + dayAndHour(r.at);
}

void morning(int64_t now, float percent) {
    LearnedUse& l = k->use;
    if (!l.expectedAt || now < l.expectedAt) return;
    if (now - l.expectedAt < 30 * 60) {
        const Misses& m = k->misses;
        log::info(
            "insights: battery %.0f %%, expected %.0f %%; over %d hours, each expected an hour ahead less what it was: "
            "panels %+.0f Wh, use %+.0f",
            percent, l.expectedPct, m.hours, m.panels, m.use);
    } else {
        log::warn("insights: the hub wasn't there at %02d:00 to check what it expected", kCheckAt);
    }
    l.expectedAt = 0, l.expectedPct = -1;
    k->misses = {};
    useUnsaved = true;
}

void work(int64_t now) {
    BatteryNow b;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        if (!state.battery || !readings::fresh(readings::Device::battery, state.batteryAt, nowMs())) return;
        b = {float(state.battery->socPercent), float(state.battery->remainingAh), float(state.battery->capacityAh)};
    }
    const int64_t began = esp_timer_get_time();
    LearnedUse& l = k->use;
    k->to = countsDownTo(b.percent, k->to);
    const tm local = localAt(now);
    const bool evening = local.tm_hour == kSayAt && !l.expectedAt;
    Outlook::Times mornings{};
    if (evening)
        for (size_t i = 0; i < mornings.size(); i++)
            mornings[i] = now - local.tm_min * 60 - local.tm_sec + (24 - kSayAt + kCheckAt + kLookDays[i] * 24) * 3600;
    const Outlook o = lookAhead(k->hasForecast ? &k->forecast : nullptr, k->panels.model,
                                k->today.factor(local.tm_yday), l.model, b, k->to, now, local.tm_hour, mornings);
    k->why = whyNot(now);
    runUs = int(esp_timer_get_time() - began), slowestUs = std::max(slowestUs, runUs);
    // What it rests on goes with it, or nobody can tell later why it said so. A day's totals only: by the hour they'd give the place away.
    const double weatherH = k->hasForecast ? double(now - k->forecast.got()) / 3600 : -1;
    if (k->answer.feed(o.runOut, now))
        log::info("insights: battery %s (%.0f %% now; next 24 h: use %.0f Wh, panels %.0f; weather %.0f h old)",
                  words(k->answer.shown()).c_str(), b.percent, o.usedWh, o.madeWh, weatherH);
    {
        const auto shown = readings::runsOut(k->answer.shown(), now, k->hasForecast ? k->forecast.got() : 0);
        std::lock_guard<std::mutex> lock(stateMu);
        state.runsOut = shown;
    }
    morning(now, b.percent);
    if (o.percentThen[0]) {
        l.expectedPct = *o.percentThen[0], l.expectedAt = uint32_t(mornings[0]), useUnsaved = true;
        std::string later;
        for (size_t i = 1; i < mornings.size(); i++)
            if (o.percentThen[i])
                later +=
                    ", " + std::to_string(int(std::lround(*o.percentThen[i]))) + " % at " + dayAndHour(mornings[i]);
        log::info("insights: battery %.0f %%, expected to be %.0f %% at %s%s", b.percent, l.expectedPct,
                  dayAndHour(mornings[0]).c_str(), later.c_str());
        log::info(
            "insights: next 24 h: use %.0f Wh, panels %.0f; the last 24 h %+.0f Wh from the usual; weather %.0f h old",
            o.usedWh, o.madeWh, l.model.lately() * 24, weatherH);
    }
}
}  // namespace

void begin() {
    void* p = heap_caps_malloc(sizeof(Kept), MALLOC_CAP_SPIRAM);
    if (!p) return log::error("insights: no memory: no telling when the battery runs out");
    k = new (p) Kept();
    prefs.begin("insights", false);
    if (const auto data = savedBytes(kWeather); !data.empty()) {
        if (const auto f = Forecast::load(data.data(), data.size())) k->forecast = *f, k->hasForecast = true;
        else log::warn("insights: the weather in flash can't be read: waiting for the phone's");
    }
    loadInto(k->panels, kPanels, "panels");
    loadInto(k->use, kUse, "use");
    if (prefs.isKey("learned")) prefs.remove("learned");  // both in one, as it was until 2027
    log::info("insights: rules: panels %u, use %u; the panels %s", unsigned(LearnedPanels::kVersion),
              unsigned(LearnedUse::kVersion), k->panels.model.known() ? "are measured" : "aren't measured yet");
}

void weather(const Forecast& f, const char* from) {
    if (!k) return;
    k->forecast = f, k->hasForecast = weatherUnsaved = true;
    lastMinute = INT32_MIN;  // the answer now, not at the next minute
    log::info("insights: weather from %s, %u hours", from, unsigned(f.hours()));
}

void pastWeather(const Forecast& f, const char* from) {
    if (!k) return;
    const auto now = uint32_t(time(nullptr) / 3600);
    const uint32_t since = pastFrom(now);
    if (!since) return log::info("insights: days gone by from %s, not needed", from);
    k->past = f, k->replay = since, k->replayEnd = k->panels.pastEnds(now);
    k->panels.pastSeen = 1;
    log::info("insights: days gone by from %s, %u hours", from, unsigned(f.hours()));
}

uint32_t weatherGot() { return k && k->hasForecast ? k->forecast.got() : 0; }

uint32_t weatherSince() { return k && clock::synced() ? pastFrom(uint32_t(time(nullptr) / 3600)) * 3600 : 0; }

void poll() {
    if (!k) return;
    if (!clock::synced()) {
        if (!saidNoClock && nowMs() > 10 * kMinute)
            saidNoClock = true,
            log::warn("insights: the time isn't known: no telling when the battery runs out until it is");
        return;
    }
    if (weatherUnsaved) return save(kWeather, &k->forecast, sizeof(Forecast), weatherUnsaved, "the weather");
    if (k->replay) return replayHour();
    const int64_t now = time(nullptr);
    Sample newest;
    if (!history::at(0, newest)) return;
    // Hours over, one each time round; the last only once its last minute is in.
    const auto hour = uint32_t(now / 3600);
    const uint32_t next = std::max(k->use.model.lastHour + 1, hour - uint32_t(UseModel::kCatchUpH));
    if (next < hour && newest.upMin >= minuteOf(int64_t(hour) * 3600 + 59)) return learnHour(next);
    if (panelsUnsaved) return save(kPanels, &k->panels, sizeof(LearnedPanels), panelsUnsaved, "the panels");
    if (useUnsaved) return save(kUse, &k->use, sizeof(LearnedUse), useUnsaved, "the use");
    if (newest.upMin == lastMinute) return;
    lastMinute = newest.upMin;
    work(now);
}

std::string describe() {
    if (!k) return "no memory for it";
    char buf[240];
    std::string out;
    const auto line = [&](const char* fmt, auto... a) {
        snprintf(buf, sizeof buf, fmt, a...);
        out += buf;
    };
    out = "battery " + words(k->answer.shown());
    {
        std::lock_guard<std::mutex> lock(stateMu);
        if (const auto& r = state.runsOut)
            out += "; screens show " + (r->never ? "the endless sign" : r->text) + ", " + readings::levelName(r->level);
        else out += "; screens show a dash";
    }
    if (!clock::synced()) return out + ", and the hub doesn't know the time";
    const int64_t now = time(nullptr);
    if (k->hasForecast)
        line("\n  weather %.1f h old, %d of %u hours left", double(now - k->forecast.got()) / 3600,
             k->forecast.hoursLeft(now), unsigned(k->forecast.hours()));
    const PanelModel& p = k->panels.model;
    const UseModel& u = k->use.model;
    out += "\n  panels, W for each unit of the sun's height (how much sun it rests on), from low to high:";
    for (int i = 0; i < PanelModel::kSteps; i++)
        if (p.sunHours[i] > 0) line("  %d: %.0f (%.1f)", i, p.perSun[i], p.sunHours[i]);
    out += "\n    times, by cloud:";
    for (int b = 0; b < PanelModel::kBands; b++)
        if (p.cloudHours[b] > 0) line("  %d-%d %% %.2f (%.1f)", b * 25, b * 25 + 25, p.byCloud[b], p.cloudHours[b]);
    line("; today x %.2f", k->today.factor(localAt(now).tm_yday));
    out += "\n  use, W as usual by hour of day:";
    for (size_t h = 0; h < 24; h++) line(" %.0f", u.usual[h]);
    float wh = 0;
    const int hourOfDay = localAt(now).tm_hour;
    for (int i = 0; i < 24; i++) wh += u.at(i, (hourOfDay + i) % 24);
    line("\n    the last 24 hours %+.0f W from that; expects %.0f W this hour, %.0f Wh in the next 24%s", u.lately(),
         u.at(0, hourOfDay), wh, u.known() ? "" : "; less than a day seen");
    if (k->measuredN) out += "\n  panels measured, W expected > made:";
    const size_t n = std::min(k->measuredN, k->measured.size());
    for (size_t i = 0; i < n; i++) {
        const PanelHour& h = k->measured[(k->measuredN - n + i) % k->measured.size()];
        out += "  " + dayAndHour(int64_t(h.hour) * 3600);
        if (h.expected >= 0) line(" %.0f > %.0f", h.expected, h.made);
        else line(" ? > %.0f", h.made);
    }
    line("\n  worked out in %.1f ms, at most %.1f; last save %d ms; settings' flash: %u bytes free", runUs / 1000.0,
         slowestUs / 1000.0, saveMs, unsigned(freeEntries() * kFlashEntry));
    if (weatherUnsaved || panelsUnsaved || useUnsaved) out += ", some not saved yet";
    return out;
}

}  // namespace hub::insights
