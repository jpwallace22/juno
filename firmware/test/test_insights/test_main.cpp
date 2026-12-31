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
};

/// Lives through hours of a van and learns from each, as the hub does.
struct Life {
    Van van;
    UseModel use;
    uint32_t hour = kDay0;
    void live(int hours, std::function<Van::Hour(int hourOfDay)> how) {
        for (int i = 0; i < hours; i++, hour++) {
            const int32_t from = int32_t(van.rows.size());
            van.add(how(int(hour % 24)));
            use.learn(hour, int(hour % 24), seenHour(van, van.rows.size(), from));
        }
    }
    float whAhead(int hours) const {
        float wh = 0;
        for (int i = 0; i < hours; i++) wh += use.at(i, int((hour + uint32_t(i)) % 24));
        return wh;
    }
    RunOut ends(float percent, const Forecast& f) const {
        return lookAhead(&f, panels(), 1, use, {percent, kFullAh * percent / 100, kFullAh}, countsDownTo(percent, 10),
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
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 0).bulk);
    TEST_ASSERT_TRUE(seenHour(v, v.rows.size(), 60).bulk);
    v.rows[70].chargerState = 4;  // held back for one minute
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 60).bulk);
    // From before the state was kept: the level says.
    for (auto& s : v.rows) s.chargerState = 0xFF;
    TEST_ASSERT_TRUE(seenHour(v, v.rows.size(), 60).bulk);
    v.rows[70].batterySoc = 99;
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 60).bulk);
}

void test_an_hour_with_gaps_doesnt_count() {
    Van v;
    v.add({});
    for (int i = 0; i < 10; i++) v.rows[size_t(i)].batteryDeciA = kUnknown;
    TEST_ASSERT_TRUE(seenHour(v, v.rows.size(), 0).counts());
    v.rows[10].solarW = kUnknown;
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 0).counts());
    TEST_ASSERT_FALSE(seenHour(v, v.rows.size(), 600).counts());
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

void test_only_the_total_counts() {
    Van v;
    v.add({.rest = 60, .beam = 30, .fan = 20, .speed = 5});
    TEST_ASSERT_FLOAT_WITHIN(1, 110, seenHour(v, v.rows.size(), 0).total);
    for (auto& s : v.rows) s.dishDeciW = s.fanDeciW = s.fanSpeed = kUnknown, s.dishState = 0xFF;  // older rows
    TEST_ASSERT_FLOAT_WITHIN(1, 110, seenHour(v, v.rows.size(), 0).total);
}

/// Broken cloud: the charger's watts and the battery's amps are read a moment apart, and are off either way from minute to minute.
void test_readings_out_of_step_even_out() {
    Van v;
    v.add({.rest = 80, .solar = 200});
    for (size_t i = 0; i < v.rows.size(); i++) v.rows[i].solarW = int16_t(200 + (i % 2 ? 150 : -150));
    TEST_ASSERT_FLOAT_WITHIN(2, 80, seenHour(v, v.rows.size(), 0).total);
    for (auto& s : v.rows) s.solarW = 50;  // all one way
    TEST_ASSERT_FLOAT_WITHIN(.1f, 0, seenHour(v, v.rows.size(), 0).total);
}

void test_an_empty_van_by_day_and_night() {
    const auto fridge = [](int h) { return Van::Hour{.rest = h >= 9 && h < 17 ? 38.f : 13.f}; };
    Life l;
    for (int day = 0; day < 6; day++) {
        l.live(24, fridge);
        TEST_ASSERT_FLOAT_WITHIN(30, 8 * 38 + 16 * 13, l.whAhead(24));
    }
    l.live(9, fridge);
    TEST_ASSERT_FLOAT_WITHIN(30, 8 * 38 + 16 * 13, l.whAhead(24));  // at any time of day
}

/// What one odd thing adds to the next 10 days, living in it for 10 days before.
static float adds(int fromHour, int hours, std::function<void(Van::Hour&)> odd) {
    Life with, without;
    with.live(240 + fromHour, living), without.live(240 + fromHour + hours, living);
    with.live(hours, [&](int h) {
        auto x = living(h);
        odd(x);
        return x;
    });
    return with.whAhead(240) - without.whAhead(240);
}
void test_one_odd_hour_moves_it_a_bit() {
    const float rice = adds(18, 1, [](auto& x) { x.burstMin = 10; });  // 100 Wh
    const float fan = adds(18, 1, [](auto& x) { x.fan = 27, x.speed = 8; });
    const float tv = adds(19, 3, [](auto& x) { x.rest += 60; });
    printf("added to the next 10 days: rice cooker %.0f Wh, an hour of fan %.0f, an evening of TV %.0f\n", double(rice),
           double(fan), double(tv));
    TEST_ASSERT_TRUE(rice > 50 && rice <= 550);
    TEST_ASSERT_TRUE(fan > 13 && fan <= 180);
    TEST_ASSERT_TRUE(tv > 90 && tv < 4.5f * 180);
}

/// The fan was once taken to run for 10 days from its first minute.
void test_a_switch_changes_nothing_until_its_hour_is_over() {
    Life l;
    l.live(240, standing);
    const float before = l.whAhead(240);
    l.van.add({.rest = 20, .beam = 20, .fan = 27, .speed = 8});
    l.van.rows.resize(l.van.rows.size() - 59);  // one minute of it
    const HourSeen h = seenHour(l.van, l.van.rows.size(), int32_t(l.van.rows.size()) - 1);
    TEST_ASSERT_FALSE(h.counts());
    TEST_ASSERT_EQUAL_FLOAT(before, l.whAhead(240));
    l.live(1, standing);  // and one minute of an hour isn't seen in it
    TEST_ASSERT_FLOAT_WITHIN(5, before, l.whAhead(240));
}

void test_an_evening_of_tv_in_the_sun() {
    Life l;
    l.live(240 + 19, standing);
    const auto sunny = weather(l.hour, 240, [](int) { return 0; });
    TEST_ASSERT_EQUAL(int(RunOut::Kind::never), int(l.ends(80, *sunny).kind));
    l.live(3, [](int) { return Van::Hour{.rest = 90}; });
    TEST_ASSERT_EQUAL(int(RunOut::Kind::never), int(l.ends(75, *sunny).kind));
}

void test_the_fan_every_night() {
    const auto night = [](int h) {
        const bool on = h >= 21 || h < 7;
        return Van::Hour{.rest = 20, .fan = on ? 27.f : 0.f, .speed = on ? 8 : 0};
    };
    Life l;
    l.live(120, standing), l.live(7 * 24, night);
    float nights = 0, days = 0;
    for (int i = 24; i < 48; i++) (i % 24 >= 21 || i % 24 < 7 ? nights : days) += l.use.at(i, i % 24);
    TEST_ASSERT_TRUE(nights > 10 * 20 + 270 * 2 / 3 && nights < 10 * 20 + 270 * 1.1f);
    TEST_ASSERT_FLOAT_WITHIN(60, 14 * 20, days);
}

void test_heavy_days_and_rain() {
    Life l;
    l.live(240, living);
    const float usual = l.whAhead(72);
    const auto f = weather(l.hour + 72, 240, [](int) { return 100; });
    l.live(72, [](int h) {
        auto x = living(h);
        if (h >= 8 && h < 23) x.rest += 80;
        return x;
    });
    TEST_ASSERT_TRUE(l.whAhead(72) > usual + 3 * 15 * 80 * .6f);
    TEST_ASSERT_EQUAL(int(RunOut::Kind::at), int(l.ends(90, *f).kind));
}

/// How much of a change is expected of the next 24 hours, after living it from 8 AM for so long.
static float caughtUp(int hours, std::function<Van::Hour(int)> how) {
    Life l;
    l.live(14 * 24 + 8, standing), l.live(hours, how);
    float before = 0, after = 0;
    for (int h = 0; h < 24; h++) {
        const Van::Hour a = standing(h), b = how(h);
        before += a.rest, after += b.rest + b.beam + b.fan;
    }
    return 100 * (l.whAhead(24) - before) / (after - before);
}
void test_it_catches_up_in_a_day() {
    const float half = caughtUp(12, living), day = caughtUp(24, living), two = caughtUp(48, living);
    printf("moved in: %.0f %% after 12 h, %.0f after a day, %.0f after two\n", double(half), double(day), double(two));
    TEST_ASSERT_TRUE(half >= 60);
    // And from then on at any time of day: it once fell back each morning, taking a quiet night for leaving.
    for (int h = 24; h <= 96; h++) {
        const float c = caughtUp(h, living);
        TEST_ASSERT_TRUE_MESSAGE(c >= 85 && c <= 100, std::to_string(h).c_str());
    }
}
void test_a_nights_fan_is_known_by_morning() {
    const auto night = [](int h) { return Van::Hour{.rest = 20, .fan = h >= 21 || h < 7 ? 27.f : 0.f}; };
    const float morning = caughtUp(24, night), evening = caughtUp(36, night), third = caughtUp(72, night);
    printf("fan at night: %.0f %% the next morning, %.0f that evening, %.0f after three nights\n", double(morning),
           double(evening), double(third));
    TEST_ASSERT_TRUE(morning >= 80 && evening >= 80 && third >= 88);
}

void test_moving_in_and_leaving() {
    const float lived = 15 * 110 + 9 * 25, empty = 24 * 20;
    Life l;
    l.live(14 * 24, standing), l.live(72, living);
    printf("moved in 3 days ago: %.0f of %.0f Wh a day; ", double(l.whAhead(24)), double(lived));
    TEST_ASSERT_FLOAT_WITHIN(lived * .2f, lived, l.whAhead(24));
    l.live(4 * 24, living), l.live(72, standing);
    printf("left 3 days ago: %.0f of %.0f\n", double(l.whAhead(24)), double(empty));
    TEST_ASSERT_FLOAT_WITHIN(lived * .2f, empty, l.whAhead(24));  // of the change
    for (int h = 0; h < 48; h++) TEST_ASSERT_TRUE(l.use.at(h, h % 24) >= 0);
}

void test_hours_missed() {
    Life l;
    l.live(12, standing);
    TEST_ASSERT_FALSE(l.use.known());  // not a day yet
    l.live(12, standing);
    TEST_ASSERT_TRUE(l.use.known());
    l.live(5 * 24, living);
    l.live(12, [](int) { return Van::Hour{.rest = 300}; });
    const float after = l.whAhead(24);
    l.hour += 100;  // off for four days: what was unusual then has mostly passed
    l.live(1, living);
    TEST_ASSERT_TRUE(l.whAhead(24) < after - 300);
    // An hour of the day never seen is as the others are.
    UseModel m;
    for (uint32_t h = 0; h < 48; h++)
        if (h % 24 != 5) m.learn(kDay0 + h, int(h % 24), HourSeen{.good = 60, .total = 40});
    TEST_ASSERT_FLOAT_WITHIN(.1f, 40, m.at(0, 5));
    // The clocks changing: an hour of the day twice, or none.
    m.learn(kDay0 + 48, 1, HourSeen{.good = 60, .total = 40}),
        m.learn(kDay0 + 49, 1, HourSeen{.good = 60, .total = 40});
    m.learn(kDay0 + 50, 3, HourSeen{.good = 60, .total = 40});
    TEST_ASSERT_FLOAT_WITHIN(.1f, 40, m.at(0, 2));
    m.learn(kDay0 + 50, 3, HourSeen{.good = 60, .total = 900});  // no hour counts twice
    TEST_ASSERT_FLOAT_WITHIN(.1f, 40, m.at(0, 3));
}

// MARK: Playing it forward

/// The design's worked example: 90 % at 6 PM.
static RunOut example(bool fan, std::function<int(int)> cloud) {
    UseModel m;
    for (int h = 0; h < 24; h++) m.usual[h] = (h >= 8 && h < 23 ? 90 : 20) + (fan ? 35 : 0), m.days[h] = 1;
    const auto f = weather(kDay0 + 18, 240, cloud);
    return lookAhead(f.get(), panels(), 1, m, {90, .9f * kFullAh, kFullAh}, 10, int64_t(kDay0 + 18) * 3600, 18).runOut;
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
    const BatteryNow b{80, .8f * kFullAh, kFullAh};
    const int64_t now = int64_t(l.hour) * 3600;
    const auto kind = [&](const Forecast* f, const PanelModel& p, const UseModel& u, int64_t at) {
        return int(lookAhead(f, p, 1, u, b, 10, at, 0).runOut.kind);
    };
    const auto f = weather(l.hour, 240, [](int) { return 0; });
    const int unknown = int(RunOut::Kind::unknown), never = int(RunOut::Kind::never);
    TEST_ASSERT_EQUAL(never, kind(f.get(), panels(), l.use, now));
    TEST_ASSERT_EQUAL(unknown, kind(nullptr, panels(), l.use, now));
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), PanelModel{}, l.use, now));
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), panels(), UseModel{}, now));
    TEST_ASSERT_EQUAL(never, kind(f.get(), panels(), l.use, now + 120 * 3600));    // 5 days left
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), panels(), l.use, now + 121 * 3600));  // less
    TEST_ASSERT_EQUAL(unknown, kind(f.get(), panels(), l.use, now + 300 * 3600));  // none
    // Running out inside a short one is still said.
    const auto shortOne = weather(l.hour, 48, [](int) { return 100; });
    const auto r = lookAhead(shortOne.get(), panels(), 1, l.use, {15, .15f * kFullAh, kFullAh}, 10, now, 0).runOut;
    TEST_ASSERT_EQUAL(int(RunOut::Kind::at), int(r.kind));
}

void test_what_it_will_be_in_the_morning() {
    Life l;
    l.live(72 + 20, standing);
    const auto f = weather(l.hour, 240, [](int) { return 0; });
    const int64_t now = int64_t(l.hour) * 3600;
    const auto o = lookAhead(f.get(), panels(), 1, l.use, {80, .8f * kFullAh, kFullAh}, 10, now, 20,
                             {now + 12 * 3600, now + 60 * 3600, now + 400 * 3600});
    TEST_ASSERT_FLOAT_WITHIN(.5f, 80 - 12 * 20 / 35.84f, *o.percentThen[0]);
    TEST_ASSERT_TRUE(*o.percentThen[1] > 85);         // two sunny days on, at 8 AM again
    TEST_ASSERT_FALSE(o.percentThen[2].has_value());  // past the forecast
    TEST_ASSERT_FLOAT_WITHIN(10, 24 * 20, o.usedWh);
    TEST_ASSERT_FLOAT_WITHIN(5, 400 * 2.36f, o.madeWh);
}

void test_it_holds_steady() {
    SteadyRunOut s;
    const RunOut never{RunOut::Kind::never, 10, 0}, at{RunOut::Kind::at, 10, 100 * 3600 + 1200};
    int64_t t = 1000;
    TEST_ASSERT_TRUE(s.feed(never, t));                                                   // the first one at once
    for (int i = 0; i < 60; i++) TEST_ASSERT_FALSE(s.feed(i % 9 ? at : never, t += 60));  // wavering
    TEST_ASSERT_FALSE(s.feed(never, t += 60));
    for (int i = 0; i < 10; i++) TEST_ASSERT_FALSE(s.feed(at, t += 60));
    TEST_ASSERT_TRUE(s.feed(at, t += 60));
    TEST_ASSERT_EQUAL(100 * 3600, s.shown().at);                                    // to the hour
    TEST_ASSERT_FALSE(s.feed({RunOut::Kind::at, 10, 100 * 3600 + 2400}, t += 60));  // 40 min
    TEST_ASSERT_TRUE(s.feed({RunOut::Kind::at, 10, 102 * 3600}, t += 60));
}

/// It once counted back from today to 1970 a day at a time: a moment on a Mac, and a hub that never started.
void test_a_hub_that_has_learned_nothing_yet_is_as_quick() {
    const auto f = weather(kDay0, 240, [](int) { return 50; });
    const auto began = std::chrono::steady_clock::now();
    for (uint32_t h = kDay0; h < kDay0 + 24; h++) {
        UseModel m;
        lookAhead(f.get(), panels(), 1, m, {80, .8f * kFullAh, kFullAh}, 10, int64_t(h) * 3600, int(h % 24));
        m.learn(h, int(h % 24), {});
        m.learn(h + 1, int((h + 1) % 24), HourSeen{.good = 60, .total = 20});
    }
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
    printf("24 fresh starts: %d ms\n", int(ms));
    TEST_ASSERT_TRUE(ms < 100);
}

// MARK: Kept

template <typename T>
static std::unique_ptr<T> back(const T& v, size_t n = sizeof(T)) {
    const char* why = nullptr;
    auto l = loadLearned<T>(&v, n, why);
    TEST_ASSERT_TRUE((l == nullptr) == (why != nullptr));  // it always says why
    return l;
}
void test_saved_and_back() {
    Life l;
    l.live(60, living);
    LearnedPanels p;
    p.model = panels(), p.firstMeasured = 77;
    LearnedUse u;
    u.model = l.use, u.expectedPct = 62;
    printf("learned: %u bytes of panels, %u of use\n", unsigned(sizeof p), unsigned(sizeof u));
    TEST_ASSERT_TRUE(sizeof p + sizeof u < 500);
    TEST_ASSERT_EQUAL(77, back(p)->firstMeasured);
    TEST_ASSERT_EQUAL_FLOAT(u.model.usual[12], back(u)->model.usual[12]);
    Life again;
    again.hour = l.hour, again.use = back(u)->model;
    TEST_ASSERT_EQUAL_FLOAT(l.whAhead(24), again.whAhead(24));
    TEST_ASSERT_TRUE(back(p, sizeof p - 1) == nullptr);
    TEST_ASSERT_TRUE(back(u, sizeof u - 1) == nullptr);
    std::vector<uint8_t> blank(sizeof u + sizeof p, 0xFF);
    const char* why = nullptr;
    TEST_ASSERT_TRUE(loadLearned<LearnedUse>(blank.data(), sizeof u, why) == nullptr);
    TEST_ASSERT_TRUE(loadLearned<LearnedPanels>(blank.data(), sizeof p, why) == nullptr);
    u.model.usual[3] = NAN;
    TEST_ASSERT_TRUE(back(u) == nullptr);
    u.model.usual[3] = 1, u.model.lastHour = UINT32_MAX - 5;
    TEST_ASSERT_TRUE(back(u) == nullptr);
    u.model.lastHour = 500000;
    TEST_ASSERT_TRUE(back(u) != nullptr);
}

/// Every change to how use is predicted once cost the panels' measurements, and the owner a walk to the van.
void test_one_changing_leaves_the_other() {
    LearnedPanels p;
    p.model = panels();
    LearnedUse u;
    u.version++;
    TEST_ASSERT_TRUE(back(u) == nullptr);
    TEST_ASSERT_TRUE(back(p)->model.known());
    u.version--, p.version++;
    TEST_ASSERT_TRUE(back(u) != nullptr);
    TEST_ASSERT_TRUE(back(p) == nullptr);
}

void test_it_asks_for_the_days_before_it_began() {
    LearnedPanels l;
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

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_full_battery_teaches_nothing);
    RUN_TEST(test_an_hour_with_gaps_doesnt_count);
    RUN_TEST(test_panels_by_cloud);
    RUN_TEST(test_a_low_sun_makes_less_than_its_share);
    RUN_TEST(test_a_sun_higher_than_ever_measured);
    RUN_TEST(test_todays_haze_lasts_the_day);
    RUN_TEST(test_only_the_total_counts);
    RUN_TEST(test_readings_out_of_step_even_out);
    RUN_TEST(test_an_empty_van_by_day_and_night);
    RUN_TEST(test_one_odd_hour_moves_it_a_bit);
    RUN_TEST(test_a_switch_changes_nothing_until_its_hour_is_over);
    RUN_TEST(test_an_evening_of_tv_in_the_sun);
    RUN_TEST(test_the_fan_every_night);
    RUN_TEST(test_heavy_days_and_rain);
    RUN_TEST(test_it_catches_up_in_a_day);
    RUN_TEST(test_a_nights_fan_is_known_by_morning);
    RUN_TEST(test_moving_in_and_leaving);
    RUN_TEST(test_hours_missed);
    RUN_TEST(test_the_worked_example);
    RUN_TEST(test_the_sun_or_days_of_rain);
    RUN_TEST(test_ten_percent_is_empty_and_then_nothing_is);
    RUN_TEST(test_nothing_behind_it_is_a_dash);
    RUN_TEST(test_what_it_will_be_in_the_morning);
    RUN_TEST(test_it_holds_steady);
    RUN_TEST(test_a_hub_that_has_learned_nothing_yet_is_as_quick);
    RUN_TEST(test_saved_and_back);
    RUN_TEST(test_one_changing_leaves_the_other);
    RUN_TEST(test_it_asks_for_the_days_before_it_began);
    return UNITY_END();
}
