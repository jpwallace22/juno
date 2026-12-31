// When the battery runs out: the panels, the use, and playing them forward. Every day here is invented, and worked out by hand.
#include <unity.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

#include "run_out.h"

using namespace hub;

void setUp() {}
void tearDown() {}

constexpr uint32_t kDay0 = 20'000 * 24;  // an hour of Unix time that starts a day, UTC here
constexpr float kFullAh = 280;

// A short winter day: the sine of the sun's height by the hour.
static float sunAt(int h) {
    static const float x[8] = {.10f, .25f, .38f, .45f, .45f, .38f, .25f, .10f};
    return h >= 8 && h < 16 ? x[h - 8] : 0;
}
static std::unique_ptr<Forecast> weather(uint32_t fromHour, int hours, std::function<int(int day)> cloud) {
    JsonDocument d;
    d["from"] = int64_t(fromHour) * 3600, d["got"] = int64_t(fromHour) * 3600;
    for (int i = 0; i < hours; i++) {
        const int h = int((fromHour + uint32_t(i)) % 24);
        d["cloud"].add(cloud(int((fromHour + uint32_t(i) - kDay0) / 24)));
        d["sun"].add(int(std::lround(sunAt(h) * 100)));
    }
    std::string why;
    auto f = Forecast::read(d.as<JsonObjectConst>(), why);
    TEST_ASSERT_TRUE_MESSAGE(f != nullptr, why.c_str());
    return f;
}
/// 400 W with the sun straight up and a clear sky, 300, 180 and 70 with more and more cloud, at any height.
static PanelModel panels() {
    PanelModel p;
    for (int i = 0; i < PanelModel::kSteps; i++) p.perSun[i] = 400, p.sunHours[i] = 1;
    const float cloud[] = {1, .75f, .45f, .175f};
    for (int b = 0; b < PanelModel::kBands; b++) p.byCloud[b] = cloud[b], p.cloudHours[b] = 1;
    return p;
}

/// Minutes of history, made hour by hour. Its first minute is minute 0, at the start of an hour.
struct Van {
    std::vector<Sample> rows;  // oldest first
    struct Hour {
        float rest = 20, beam = 0, fan = 0;
        int speed = 0;
        float solar = 0;
        uint8_t charger = 3;
        int burstMin = 0;  // minutes of 600 W on top, from minute 20
    };
    void add(const Hour& h) {
        for (int m = 0; m < 60; m++) {
            Sample s{};
            s.upMin = int32_t(rows.size());
            s.batterySoc = 80, s.batteryCentiV = 1300, s.fridgeDeciF = s.propaneMM = s.heaterRoom = kUnknown;
            s.solarYieldDaWh = s.dishLatencyMs = s.co2Ppm = kUnknown;
            const float use = h.rest + h.beam + h.fan + (m >= 20 && m < 20 + h.burstMin ? 600 : 0);
            s.solarW = int16_t(h.solar), s.batteryDeciA = int16_t(std::lround((h.solar - use) / 13.0f * 10));
            s.chargerState = h.solar > 0 ? h.charger : 0;
            s.dishState = h.beam > 0 ? 0 : 0xFF, s.dishDeciW = h.beam > 0 ? int16_t(h.beam * 10) : kUnknown;
            s.fanSpeed = int16_t(h.speed), s.fanMode = h.speed ? 3 : 0, s.fanDeciW = int16_t(h.fan * 10);
            rows.push_back(s);
        }
    }
    bool operator()(size_t i, Sample& s) const {
        if (i >= rows.size()) return false;
        s = rows[rows.size() - 1 - i];
        return true;
    }
    UseNow now(const UseModel& m, int32_t min) const { return useAt(*this, rows.size(), min, m.fanFactor); }
};

/// Lives through hours of a van and learns from each, as the hub does.
struct Life {
    Van van;
    UseModel use;
    uint32_t hour = kDay0;
    void live(int hours, std::function<Van::Hour(int hourOfDay)> how) {
        for (int i = 0; i < hours; i++, hour++) {
            const int32_t from = int32_t(van.rows.size());
            const UseNow before = van.now(use, from - 1);
            van.add(how(int(hour % 24)));
            learnFanJumps(van, van.rows.size(), from, use);
            use.learn(hour, int(hour % 24), seenHour(van, van.rows.size(), from, use.fanFactor), before);
        }
    }
    UseNow now() const { return van.now(use, int32_t(van.rows.size()) - 1); }
    float whAhead(int hours) const {
        const UseModel::Ahead a(use, now());
        float wh = 0;
        for (int i = 0; i < hours; i++) wh += a.at(i, hour + uint32_t(i), int((hour + uint32_t(i)) % 24)).all();
        return wh;
    }
    RunOut ends(float percent, const Forecast& f) const {
        const UseModel::Ahead a(use, now());
        return lookAhead(&f, panels(), 1, a, {percent, kFullAh * percent / 100, kFullAh}, countsDownTo(percent, 10),
                         int64_t(hour) * 3600, int(hour % 24))
            .runOut;
    }
};
static Van::Hour standing(int) { return {.rest = 20}; }
static Van::Hour living(int h) {
    const bool up = h >= 8 && h < 23;
    return {.rest = up ? 80.f : 25.f, .beam = up ? 30.f : 0.f};
}

// MARK: The panels

void test_a_full_battery_teaches_nothing() {
    Van v;
    v.add({.solar = 25, .charger = 5});  // floating: it makes only what's used
    v.add({.solar = 180, .charger = 3});
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 0, 1).bulk);
    TEST_ASSERT_TRUE(seenHour(v, v.rows.size(), 60, 1).bulk);
    v.rows[70].chargerState = 4;  // held back for one minute
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 60, 1).bulk);
    // From before the state was kept: the level says.
    for (auto& s : v.rows) s.chargerState = 0xFF;
    TEST_ASSERT_TRUE(seenHour(v, v.rows.size(), 60, 1).bulk);
    v.rows[70].batterySoc = 99;
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 60, 1).bulk);
}

void test_an_hour_with_gaps_doesnt_count() {
    Van v;
    v.add({});
    for (int i = 0; i < 10; i++) v.rows[size_t(i)].batteryDeciA = kUnknown;
    TEST_ASSERT_TRUE(seenHour(v, v.rows.size(), 0, 1).counts());
    v.rows[10].solarW = kUnknown;
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 0, 1).counts());
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 600, 1).counts());
}

void test_panels_by_cloud() {
    PanelModel p;
    TEST_ASSERT_FALSE(p.watts(.4f, 0).has_value());  // never a guess
    p.learn(1, .04f, 0);                             // too low a sun
    TEST_ASSERT_FALSE(p.known());
    p.learn(160, .4f, 10);
    TEST_ASSERT_FLOAT_WITHIN(.1f, 168, *p.watts(.42f, 24));
    TEST_ASSERT_FLOAT_WITHIN(.1f, 168, *p.watts(.42f, 100));  // cloud never measured: the worst there was
    p.learn(40, .4f, 100);
    TEST_ASSERT_FLOAT_WITHIN(.1f, 42, *p.watts(.42f, 80));
    TEST_ASSERT_FLOAT_WITHIN(.1f, 42, *p.watts(.42f, 60));  // the worst again
    for (int i = 0; i < 60; i++) p.learn(120, .4f, 10);     // a year on, dirty panels: it still learns
    TEST_ASSERT_FLOAT_WITHIN(4, 120, *p.watts(.4f, 10));
    TEST_ASSERT_FLOAT_WITHIN(.01f, 0, *p.watts(0, 10));
}

/// Flat panels, a low sun: far less than its height says. A straight line was 28 % off for a typical hour of the van's December.
void test_a_low_sun_makes_less_than_its_share() {
    PanelModel p;
    const auto real = [](float x, int cloud) { return 900 * x * x * (cloud > 75 ? .5f : 1); };
    for (int day = 0; day < 8; day++)
        for (float x : {.12f, .28f, .42f}) p.learn(real(x, day % 2 * 100), x, day % 2 * 100);
    for (int cloud : {0, 100})
        for (float x : {.12f, .28f, .42f})
            TEST_ASSERT_FLOAT_WITHIN(real(x, cloud) * .15f, real(x, cloud), *p.watts(x, cloud));
}

/// June, known only from December: no more than in proportion, so never what 440 W of panels can't make.
void test_a_sun_higher_than_ever_measured() {
    PanelModel p;
    for (int i = 0; i < 10; i++) p.learn(25, .15f, 0), p.learn(110, .35f, 0), p.learn(200, .45f, 0);
    const float june = *p.watts(.95f, 0);
    TEST_ASSERT_FLOAT_WITHIN(1, 200 / .45f * .95f, june);
    TEST_ASSERT_TRUE(june < 440);
    TEST_ASSERT_FLOAT_WITHIN(1, 25 / .15f * .05f, *p.watts(.05f, 0));  // and lower than ever
    p.learn(330, .95f, 0);                                             // until it's measured
    TEST_ASSERT_FLOAT_WITHIN(1, 330, *p.watts(.95f, 0));
    TEST_ASSERT_TRUE(p.watts(1.0f, 0).has_value());
}

void test_todays_haze_lasts_the_day() {
    PanelsToday t;
    t.hour(5, 50, 100);
    TEST_ASSERT_FLOAT_WITHIN(.01f, 1, t.factor(5));
    t.hour(5, 70, 100);
    TEST_ASSERT_FLOAT_WITHIN(.01f, .6f, t.factor(5));
    TEST_ASSERT_FLOAT_WITHIN(.01f, 1, t.factor(6));
}

// MARK: The use

void test_what_reports_its_watts_is_taken_at_its_word() {
    Van v;
    v.add({.rest = 60, .beam = 30, .fan = 20, .speed = 5});
    const HourSeen h = seenHour(v, v.rows.size(), 0, 1);
    TEST_ASSERT_FLOAT_WITHIN(1, 110, h.total);
    TEST_ASSERT_FLOAT_WITHIN(1, 30, h.beam);
    TEST_ASSERT_FLOAT_WITHIN(1, 20, h.fan);
    TEST_ASSERT_FLOAT_WITHIN(1, 60, h.rest);
    for (auto& s : v.rows) s.dishDeciW = kUnknown;  // on, but it doesn't say
    const HourSeen u = seenHour(v, v.rows.size(), 0, 1);
    TEST_ASSERT_EQUAL(60, u.beamOn);
    TEST_ASSERT_FLOAT_WITHIN(1, 90, u.rest);
}

/// Broken cloud: the charger's watts and the battery's amps are read a moment apart, and are off either way from minute to minute.
void test_readings_out_of_step_even_out() {
    Van v;
    v.add({.rest = 60, .beam = 20, .solar = 200});
    for (size_t i = 0; i < v.rows.size(); i++) v.rows[i].solarW = int16_t(200 + (i % 2 ? 150 : -150));
    const HourSeen h = seenHour(v, v.rows.size(), 0, 1);
    TEST_ASSERT_FLOAT_WITHIN(2, 80, h.total);
    TEST_ASSERT_FLOAT_WITHIN(2, 60, h.rest);
    for (auto& s : v.rows) s.solarW = 50;  // all one way: never less than what says it's running
    TEST_ASSERT_FLOAT_WITHIN(.1f, 0, seenHour(v, v.rows.size(), 0, 1).rest);
    TEST_ASSERT_FLOAT_WITHIN(.1f, 20, seenHour(v, v.rows.size(), 0, 1).total);
    TEST_ASSERT_TRUE(*useAt(v, v.rows.size(), 59, 1).rest >= 0);
}

void test_standing_empty() {
    Life l;
    l.live(72, standing);
    TEST_ASSERT_FLOAT_WITHIN(25, 480, l.whAhead(24));
    TEST_ASSERT_FLOAT_WITHIN(1, 20, *l.use.quietest());
    TEST_ASSERT_TRUE(l.use.livingNow() < .05f);
}

/// The fridge works harder by day. Going by the quietest hours alone came out 440 Wh a day short in the van's own December.
void test_an_empty_van_by_day_and_night() {
    const auto fridge = [](int h) { return Van::Hour{.rest = h >= 9 && h < 17 ? 38.f : 13.f}; };
    Life l;
    for (int day = 0; day < 6; day++) {
        l.live(24, fridge);
        if (day) TEST_ASSERT_FLOAT_WITHIN(60, 8 * 38 + 16 * 13, l.whAhead(24));
    }
    l.live(9, fridge);
    TEST_ASSERT_FLOAT_WITHIN(60, 8 * 38 + 16 * 13, l.whAhead(24));  // at any time of day
}

void test_the_first_evening_and_the_second_day() {
    Life l;
    l.live(72 + 17, standing);  // moved in at 5 PM
    const float before = l.whAhead(24);
    l.live(3, living);
    TEST_ASSERT_TRUE(l.whAhead(3) > 3 * 80);  // the evening goes on as it is
    TEST_ASSERT_TRUE(l.whAhead(24) > before + 200);
    l.live(24, living);
    // A day lived: tomorrow is taken to be like it. 15 h × 110 W and 9 h × 25 W.
    TEST_ASSERT_FLOAT_WITHIN(300, 1875, l.whAhead(24));
}

void test_a_heavy_day_after_a_light_one() {
    Life l;
    l.live(96, living);
    const float light = l.whAhead(24);
    l.live(14, [](int h) {
        auto x = living(h);
        if (h >= 8) x.rest = 200;
        return x;
    });
    TEST_ASSERT_TRUE(l.whAhead(6) > 6 * 110);
    TEST_ASSERT_TRUE(l.whAhead(24) > light * 1.2f);
}

void test_a_rice_cooker_isnt_for_ever() {
    Life quiet, rice;
    quiet.live(96 + 18, living), rice.live(96 + 17, living);
    rice.live(1, [](int h) {
        auto x = living(h);
        x.burstMin = 30;
        return x;
    });
    const float extra = rice.whAhead(24) - quiet.whAhead(24);
    TEST_ASSERT_TRUE_MESSAGE(extra < 300, std::to_string(extra).c_str());  // it used 300 Wh; no more than once again
}

void test_leaving() {
    Life l;
    l.live(120, living);
    const float lived = l.whAhead(24);
    l.live(24, standing);
    const float gone = l.whAhead(24);
    TEST_ASSERT_TRUE(gone < lived / 2);
    l.live(24, standing);
    TEST_ASSERT_FLOAT_WITHIN(100, 480, l.whAhead(24));
}

void test_the_next_trip_starts_from_the_last() {
    Life l;
    l.live(5 * 24, living), l.live(20 * 24, standing);
    TEST_ASSERT_FLOAT_WITHIN(100, 480, l.whAhead(24));
    TEST_ASSERT_TRUE(l.use.lived[12] > 60);  // three weeks empty didn't wash it out
    Life never;
    never.live(25 * 24, standing);
    l.live(12, standing), never.live(12, standing);
    l.live(6, living), never.live(6, living);
    // Space Beam apart: the one that has never seen it go off takes it to stay on.
    const auto rest = [](const Life& x) {
        const UseModel::Ahead a(x.use, x.now());
        float wh = 0;
        for (int i = 0; i < 24; i++) wh += a.at(i, x.hour + uint32_t(i), int((x.hour + uint32_t(i)) % 24)).rest;
        return wh;
    };
    printf("first evening, rest of the next 24 h: %.0f Wh on a second trip, %.0f on a first; it will be 1425\n",
           double(rest(l)), double(rest(never)));
    TEST_ASSERT_TRUE(rest(l) > rest(never) + 200);
}

void test_the_fan_left_on() {
    Life l;
    l.live(72, standing);
    const float off = l.whAhead(48);
    l.live(1, [](int) { return Van::Hour{.rest = 20, .fan = 35, .speed = 10}; });
    TEST_ASSERT_FLOAT_WITHIN(120, off + 48 * 35, l.whAhead(48));  // it has never been seen to go off
    l.live(1, standing);
    TEST_ASSERT_FLOAT_WITHIN(120, off, l.whAhead(48));
    TEST_ASSERT_FLOAT_WITHIN(.1f, 1, l.use.fanStretch);
    l.live(1, [](int) { return Van::Hour{.rest = 20, .fan = 35, .speed = 10}; });
    TEST_ASSERT_FLOAT_WITHIN(120, off + 35, l.whAhead(48));  // now it has: for an hour
}

void test_a_switch_counts_from_its_first_minute() {
    Life l;
    l.live(72, standing);
    l.live(3, [](int) { return Van::Hour{.rest = 20, .beam = 30}; });
    l.live(3, standing);
    const float off = l.whAhead(24);
    l.van.add({.rest = 20, .beam = 30});
    l.van.rows.resize(l.van.rows.size() - 59);  // one minute of it
    l.van.rows.back().dishDeciW = kUnknown;     // and it doesn't say its watts yet
    TEST_ASSERT_TRUE(l.now().beamOn);
    TEST_ASSERT_FLOAT_WITHIN(15, off + 3 * 30, l.whAhead(24));  // on for 3 h, as last time
}

void test_what_the_fans_watts_are_worth() {
    Life l;
    l.live(48, standing);
    for (int i = 0; i < 40; i++) {
        l.live(1, [](int) { return Van::Hour{.rest = 20 + 6, .fan = 30, .speed = 8}; });  // takes 36, says 30
        l.live(1, standing);
    }
    TEST_ASSERT_FLOAT_WITHIN(.08f, 1.2f, l.use.fanFactor);
    UseModel m;
    m.fanJump(50, 4), m.fanJump(400, 30),
        m.fanJump(-60, 30);  // too small to tell, and something else starting or stopping
    TEST_ASSERT_FLOAT_WITHIN(.001f, 1, m.fanFactor);
}

// MARK: Playing it forward

/// The design's worked example: 90 % at 6 PM.
static RunOut example(bool fan, std::function<int(int)> cloud) {
    UseModel m;
    m.lastHour = kDay0 - 1;
    for (int h = 0; h < 24; h++) {
        const bool up = h >= 8 && h < 23;
        m.restDeciW[(kDay0 - 24 + uint32_t(h)) % 48] = int16_t((up ? 90 : 20) * 10 + (fan ? 350 : 0));
    }
    m.miss[UseModel::yesterday] = 0;
    m.miss[UseModel::empty] = 1000;
    const UseModel::Ahead a(m, {});
    const auto f = weather(kDay0 + 18, 240, cloud);
    return lookAhead(f.get(), panels(), 1, a, {90, .9f * kFullAh, kFullAh}, 10, int64_t(kDay0 + 18) * 3600, 18).runOut;
}
static void runsOutAt(const RunOut& r, int day, int hour) {
    TEST_ASSERT_EQUAL(int(RunOut::Kind::at), int(r.kind));
    TEST_ASSERT_EQUAL(10, r.to);
    TEST_ASSERT_INT_WITHIN(3600, int64_t(kDay0 + uint32_t(day * 24 + hour)) * 3600, r.at);
}
void test_the_worked_example() {
    const auto clear = [](int) { return 0; };
    const auto wet = [](int day) { return day >= 1 && day <= 6 ? 100 : 40; };
    runsOutAt(example(false, clear), 5, 2);
    runsOutAt(example(true, clear), 2, 18);
    runsOutAt(example(false, wet), 2, 19);
    runsOutAt(example(true, wet), 1, 23);
}

void test_the_sun_or_days_of_rain() {
    Life l;
    l.live(72 + 18, standing);
    const auto sunny = weather(l.hour, 240, [](int) { return 10; });
    TEST_ASSERT_EQUAL(int(RunOut::Kind::never), int(l.ends(60, *sunny).kind));
    const auto rain = weather(l.hour, 240, [](int) { return 100; });
    TEST_ASSERT_EQUAL(int(RunOut::Kind::at), int(l.ends(60, *rain).kind));
}

void test_ten_percent_is_empty_and_then_nothing_is() {
    TEST_ASSERT_EQUAL(10, countsDownTo(10.5f, 10));
    TEST_ASSERT_EQUAL(0, countsDownTo(10, 10));
    TEST_ASSERT_EQUAL(0, countsDownTo(12, 0));  // no flipping at the line
    TEST_ASSERT_EQUAL(10, countsDownTo(12.5f, 0));
    Life l;
    l.live(72 + 18, standing);
    const auto dark = weather(l.hour, 240, [](int) { return 100; });
    const RunOut r = l.ends(8, *dark);  // 287 Wh at 20 W
    TEST_ASSERT_EQUAL(0, r.to);
    TEST_ASSERT_EQUAL(int(RunOut::Kind::at), int(r.kind));
    TEST_ASSERT_INT_WITHIN(3 * 3600, int64_t(l.hour) * 3600 + int64_t(14.3 * 3600), r.at);
    const auto sunny = weather(l.hour, 240, [](int) { return 0; });
    TEST_ASSERT_EQUAL(int(RunOut::Kind::never), int(l.ends(9, *sunny).kind));  // the sun is back first
}

void test_nothing_behind_it_is_a_dash() {
    Life l;
    l.live(72, standing);
    const UseModel::Ahead a(l.use, l.now());
    const BatteryNow b{80, .8f * kFullAh, kFullAh};
    const int64_t now = int64_t(l.hour) * 3600;
    const auto kind = [&](const Forecast* f, const PanelModel& p, const UseModel::Ahead& u, int64_t at) {
        return int(lookAhead(f, p, 1, u, b, 10, at, 0).runOut.kind);
    };
    const auto f = weather(l.hour, 240, [](int) { return 0; });
    const int unknown = int(RunOut::Kind::unknown), never = int(RunOut::Kind::never);
    TEST_ASSERT_EQUAL(never, kind(f.get(), panels(), a, now));
    TEST_ASSERT_EQUAL(unknown, kind(nullptr, panels(), a, now));
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), PanelModel{}, a, now));
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), panels(), UseModel::Ahead(UseModel{}, {}), now));
    TEST_ASSERT_EQUAL(never, kind(f.get(), panels(), a, now + 120 * 3600));    // 5 days left
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), panels(), a, now + 121 * 3600));  // less
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), panels(), a, now + 300 * 3600));  // none
    // Running out inside a short one is still said.
    const auto shortOne = weather(l.hour, 48, [](int) { return 100; });
    const auto r = lookAhead(shortOne.get(), panels(), 1, a, {15, .15f * kFullAh, kFullAh}, 10, now, 0).runOut;
    TEST_ASSERT_EQUAL(int(RunOut::Kind::at), int(r.kind));
}

void test_what_it_will_be_in_the_morning() {
    Life l;
    l.live(72 + 20, standing);
    const auto f = weather(l.hour, 240, [](int) { return 0; });
    const UseModel::Ahead a(l.use, l.now());
    const int64_t now = int64_t(l.hour) * 3600;
    const auto o = lookAhead(f.get(), panels(), 1, a, {80, .8f * kFullAh, kFullAh}, 10, now, 20, now + 12 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(.5f, 80 - 12 * 20 / 35.84f, *o.percentThen);
}

void test_it_holds_steady() {
    SteadyRunOut s;
    const RunOut never{RunOut::Kind::never, 10, 0}, at{RunOut::Kind::at, 10, 100 * 3600 + 1200};
    int64_t t = 1000;
    TEST_ASSERT_TRUE(s.feed(never, t, false));  // the first one at once
    for (int i = 0; i < 60; i++) TEST_ASSERT_FALSE(s.feed(i % 9 ? at : never, t += 60, false));  // wavering
    TEST_ASSERT_FALSE(s.feed(never, t += 60, false));
    for (int i = 0; i < 10; i++) TEST_ASSERT_FALSE(s.feed(at, t += 60, false));
    TEST_ASSERT_TRUE(s.feed(at, t += 60, false));
    TEST_ASSERT_EQUAL(100 * 3600, s.shown().at);                                           // to the hour
    TEST_ASSERT_FALSE(s.feed({RunOut::Kind::at, 10, 100 * 3600 + 2400}, t += 60, false));  // 40 min
    TEST_ASSERT_TRUE(s.feed({RunOut::Kind::at, 10, 102 * 3600}, t += 60, false));
    TEST_ASSERT_TRUE(s.feed(never, t += 60, true));  // switched something off
}

/// It once counted back from today to 1970 a day at a time: a moment on a Mac, and a hub that never started.
void test_a_hub_that_has_learned_nothing_yet_is_as_quick() {
    const auto f = weather(kDay0, 240, [](int) { return 50; });
    const auto began = std::chrono::steady_clock::now();
    for (uint32_t h = kDay0; h < kDay0 + 24; h++) {
        UseModel m;
        TEST_ASSERT_FALSE(m.dayAgo(h).has_value());
        UseNow now;
        now.known = true, now.rest = 20;
        const UseModel::Ahead a(m, now);
        TEST_ASSERT_TRUE(a.known());
        lookAhead(f.get(), panels(), 1, a, {80, .8f * kFullAh, kFullAh}, 10, int64_t(h) * 3600, int(h % 24));
        m.learn(h, int(h % 24), {}, now);
    }
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
    printf("24 fresh starts: %d ms\n", int(ms));
    TEST_ASSERT_TRUE(ms < 100);
}

// MARK: Kept

void test_saved_and_back() {
    Life l;
    l.live(60, living);
    Learned a;
    a.panels = panels(), a.use = l.use;
    std::vector<uint8_t> flash(sizeof a);
    std::memcpy(flash.data(), &a, sizeof a);
    printf("learned: %u bytes\n", unsigned(sizeof a));
    TEST_ASSERT_TRUE(sizeof a < 1024);
    const auto b = Learned::load(flash.data(), flash.size());
    TEST_ASSERT_TRUE(b != nullptr);
    TEST_ASSERT_EQUAL_FLOAT(a.use.lived[12], b->use.lived[12]);
    TEST_ASSERT_TRUE(Learned::load(flash.data(), flash.size() - 1) == nullptr);
    std::vector<uint8_t> blank(sizeof a, 0xFF);
    TEST_ASSERT_TRUE(Learned::load(blank.data(), blank.size()) == nullptr);
    a.use.lived[3] = NAN;
    TEST_ASSERT_TRUE(Learned::load(&a, sizeof a) == nullptr);
    a.use.lived[3] = 1, a.use.lastHour = UINT32_MAX - 5;
    TEST_ASSERT_TRUE(Learned::load(&a, sizeof a) == nullptr);
    a.use.lastHour = 500000, a.version++;
    TEST_ASSERT_TRUE(Learned::load(&a, sizeof a) == nullptr);
}

void test_it_asks_for_the_days_before_it_began() {
    Learned l;
    const uint32_t now = 1000;
    TEST_ASSERT_EQUAL(900, l.pastWantedFrom(900, now));
    TEST_ASSERT_EQUAL(1000 - 168, l.pastWantedFrom(100, now));  // no more than the history holds
    TEST_ASSERT_EQUAL(0, l.pastWantedFrom(now, now));           // no history
    l.firstMeasured = 999;                                      // this morning's sun: the days before it still count
    TEST_ASSERT_EQUAL(900, l.pastWantedFrom(900, now));
    TEST_ASSERT_EQUAL(999, l.pastEnds(now));             // and no hour counts twice
    TEST_ASSERT_EQUAL(0, l.pastWantedFrom(1000, 1200));  // a week on, none are left
    l.pastSeen = 1;
    TEST_ASSERT_EQUAL(0, l.pastWantedFrom(900, now));
}

void test_hours_missed_leave_no_stale_yesterday() {
    Life l;
    l.live(48, living);
    l.hour += 100;  // off for four days
    l.van.add(standing(0));
    l.use.learn(l.hour, 4, seenHour(l.van, l.van.rows.size(), int32_t(l.van.rows.size()) - 60, 1), {});
    TEST_ASSERT_FALSE(l.use.dayAgo(l.hour + 1).has_value());
    TEST_ASSERT_TRUE(l.use.dayAgo(l.hour + 24).has_value());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_full_battery_teaches_nothing);
    RUN_TEST(test_an_hour_with_gaps_doesnt_count);
    RUN_TEST(test_panels_by_cloud);
    RUN_TEST(test_a_low_sun_makes_less_than_its_share);
    RUN_TEST(test_a_sun_higher_than_ever_measured);
    RUN_TEST(test_todays_haze_lasts_the_day);
    RUN_TEST(test_what_reports_its_watts_is_taken_at_its_word);
    RUN_TEST(test_readings_out_of_step_even_out);
    RUN_TEST(test_standing_empty);
    RUN_TEST(test_an_empty_van_by_day_and_night);
    RUN_TEST(test_the_first_evening_and_the_second_day);
    RUN_TEST(test_a_heavy_day_after_a_light_one);
    RUN_TEST(test_a_rice_cooker_isnt_for_ever);
    RUN_TEST(test_leaving);
    RUN_TEST(test_the_next_trip_starts_from_the_last);
    RUN_TEST(test_the_fan_left_on);
    RUN_TEST(test_a_switch_counts_from_its_first_minute);
    RUN_TEST(test_what_the_fans_watts_are_worth);
    RUN_TEST(test_the_worked_example);
    RUN_TEST(test_the_sun_or_days_of_rain);
    RUN_TEST(test_ten_percent_is_empty_and_then_nothing_is);
    RUN_TEST(test_nothing_behind_it_is_a_dash);
    RUN_TEST(test_what_it_will_be_in_the_morning);
    RUN_TEST(test_it_holds_steady);
    RUN_TEST(test_a_hub_that_has_learned_nothing_yet_is_as_quick);
    RUN_TEST(test_saved_and_back);
    RUN_TEST(test_it_asks_for_the_days_before_it_began);
    RUN_TEST(test_hours_missed_leave_no_stale_yesterday);
    return UNITY_END();
}
