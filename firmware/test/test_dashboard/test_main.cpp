// The screen's view model: what each tile says and how it's toned, from the hub's state.
#include <unity.h>

#include <algorithm>
#include <ctime>
#include <string>

#include "dashboard.h"
#include "graph_touch.h"
#include "sample.h"

using namespace hub;

void setUp() {}
void tearDown() {}

static const Millis kNow = 10 * kMinute;

static VanState withBattery(int soc, double amps, Millis at = kNow) {
    VanState v;
    juno::redodo::Reading b;
    b.socPercent = soc;
    b.volts = 13.21;
    b.amps = amps;
    b.remainingAh = 280.0 * soc / 100;
    b.capacityAh = 280;
    v.battery = b;
    v.batteryAt = at;
    return v;
}

void test_nothing_heard_shows_dashes() {
    const Dashboard d = makeDashboard(VanState{}, kNow);
    for (const Cell* c : {&d.battery, &d.inside, &d.solar, &d.fridge, &d.propane, &d.air}) {
        TEST_ASSERT_EQUAL_STRING("–", c->value.c_str());
        TEST_ASSERT_FALSE(c->heard);
        TEST_ASSERT_TRUE(c->age.empty() && c->left.empty() && c->right.empty());
        TEST_ASSERT_EQUAL(-1, c->meter);
    }
    TEST_ASSERT_EQUAL_STRING("–", d.spaceBeam.state.word.c_str());
    TEST_ASSERT_FALSE(d.spaceBeam.heard);
    for (const StateCard* c : {&d.heater, &d.fan}) {
        TEST_ASSERT_EQUAL_STRING("–", c->state.word.c_str());
        TEST_ASSERT_TRUE(!c->heard && c->state.look == DeviceState::Look::unknown);
    }
}

void test_battery_card() {
    Dashboard d = makeDashboard(withBattery(78, -4.0), kNow + 12 * kSecond);
    TEST_ASSERT_EQUAL_STRING("78", d.battery.value.c_str());
    TEST_ASSERT_EQUAL_STRING("%", d.battery.unit.c_str());
    TEST_ASSERT_EQUAL(78, d.battery.meter);
    TEST_ASSERT_TRUE(d.battery.tone == Tone::good);
    TEST_ASSERT_EQUAL_STRING("13.21 V    −4.0 A", d.battery.left.c_str());
    TEST_ASSERT_EQUAL_STRING_MESSAGE("–", d.battery.right.c_str(), "no answer yet to when it runs out");
    TEST_ASSERT_TRUE(d.battery.age.empty());  // live: no age (the filled dot says so)
    TEST_ASSERT_TRUE(d.battery.heard && !d.battery.stale);

    TEST_ASSERT_EQUAL_STRING("13.21 V    +99.9 A", makeDashboard(withBattery(50, 99.9), kNow).battery.left.c_str());
    TEST_ASSERT_EQUAL_STRING("13.21 V    +113 A", makeDashboard(withBattery(50, 113.1), kNow).battery.left.c_str());
    TEST_ASSERT_TRUE(makeDashboard(withBattery(35, 0), kNow).battery.tone == Tone::warn);
    TEST_ASSERT_TRUE(makeDashboard(withBattery(10, 0), kNow).battery.tone == Tone::bad);
}

// When it runs out (readings::runsOut), at the card's right end. Its colour is its own: 86 % can be running out tonight.
void test_battery_card_says_when_it_runs_out() {
    VanState v = withBattery(86, -4.0);
    const auto card = [&](readings::RunsOut r) { return v.runsOut = r, makeDashboard(v, kNow).battery; };
    Cell c = card({true});
    TEST_ASSERT_TRUE(c.endless && c.right.empty() && c.rightTone == Tone::normal);
    readings::RunsOut at;
    at.text = "Fri 3 PM", c = card(at);
    TEST_ASSERT_EQUAL_STRING("Fri 3 PM", c.right.c_str());
    TEST_ASSERT_TRUE(!c.endless && c.rightTone == Tone::normal && c.tone == Tone::good);
    at.level = readings::Level::low, c = card(at);
    TEST_ASSERT_TRUE(c.rightTone == Tone::warn && c.tone == Tone::good);
    at.level = readings::Level::critical, c = card(at);
    TEST_ASSERT_TRUE(c.rightTone == Tone::bad && c.tone == Tone::good);
}

// A reading that missed its schedule keeps its value and is marked stale, with its age.
// The schedule is the hub's (readings::fresh): idle, the battery is visited every 5 min.
void test_stale_reading_keeps_its_value_with_its_age() {
    const Dashboard d = makeDashboard(withBattery(78, -4.0), kNow + 12 * kMinute);
    TEST_ASSERT_EQUAL_STRING("78", d.battery.value.c_str());
    TEST_ASSERT_TRUE(d.battery.stale);
    TEST_ASSERT_EQUAL_STRING("12m", d.battery.age.c_str());

    // The air is read every 5 s: 40 s late is stale, shown as 1m (never seconds).
    VanState a;
    a.air.emplace();
    a.airAt = kNow;
    TEST_ASSERT_EQUAL_STRING("1m", makeDashboard(a, kNow + 40 * kSecond).air.age.c_str());
    TEST_ASSERT_EQUAL_STRING("3h", makeDashboard(withBattery(78, -4.0), kNow + 3 * 60 * kMinute).battery.age.c_str());
    TEST_ASSERT_EQUAL_STRING("2d", makeDashboard(withBattery(78, -4.0), kNow + 49 * 60 * kMinute).battery.age.c_str());
    // 5 min is still on time.
    TEST_ASSERT_FALSE(makeDashboard(withBattery(78, -4.0), kNow + 5 * kMinute).battery.stale);
    TEST_ASSERT_TRUE(makeDashboard(withBattery(78, -4.0), kNow + 5 * kMinute).battery.age.empty());  // on schedule
}

// A dish the hub can't reach is "Offline", with no old numbers; one not asked yet is a dash.
void test_unreachable_dish_is_offline() {
    VanState v;
    TEST_ASSERT_EQUAL_STRING("–", makeDashboard(v, kNow).spaceBeam.state.word.c_str());
    v.dishLost = true;
    const Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("Offline", d.spaceBeam.state.word.c_str());
    TEST_ASSERT_TRUE(d.spaceBeam.left.empty());
    // Not "on" in the history: the "on for 24 h" notification counts known states.
    TEST_ASSERT_EQUAL(0xFF, takeSample(v, kNow).dishState);
}

void test_heater_card() {
    VanState v;
    juno::velit::Status h;
    h.machineState = 1;  // running
    h.thermostatMode = true;
    h.setTemp = 68;
    v.heater = h;
    v.heaterAt = kNow;
    Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("Heating", d.heater.state.word.c_str());
    TEST_ASSERT_EQUAL_STRING("to 68°", d.heater.state.line.c_str());
    TEST_ASSERT_TRUE(d.heater.heard && !d.heater.stale);

    v.heater->fault = 5;
    d = makeDashboard(v, kNow);
    TEST_ASSERT_TRUE(d.heater.state.fault);
    TEST_ASSERT_EQUAL_STRING("Fault 5: Ignition sensor", d.heater.state.note.c_str());
    d = makeDashboard(v, kNow + 14 * kMinute);
    TEST_ASSERT_TRUE(d.heater.stale);
    TEST_ASSERT_EQUAL_STRING("14m", d.heater.age.c_str());
}

void test_inside_uses_the_heaters_room_sensor_and_its_day() {
    VanState v;
    juno::velit::Sensors s;
    s.roomTemp = 66;
    v.heaterSensors = s;
    juno::velit::Status h;
    h.fahrenheit = true;
    v.heater = h;
    v.heaterAt = kNow;
    Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("66°", d.inside.value.c_str());
    TEST_ASSERT_TRUE(d.inside.left.empty() && d.inside.right.empty() && d.inside.range.empty());  // no history yet

    Day day;
    day.inside.lo = 61, day.inside.hi = 79;
    d = makeDashboard(v, kNow, {}, day);
    TEST_ASSERT_EQUAL_STRING("low 61°, high 79°", d.inside.left.c_str());
    TEST_ASSERT_EQUAL_STRING("today", d.inside.right.c_str());
    TEST_ASSERT_EQUAL_STRING("high 79°\nlow 61°", d.inside.range.c_str());
}

void test_fridge_card() {
    VanState v;
    juno::bthome::Reading f;
    f.temperatureC = 2.7;  // 36.9 °F
    v.fridge = f;
    v.fridgeAt = kNow;
    Day day;
    day.fridge.lo = 351, day.fridge.hi = 392;  // tenths
    Dashboard d = makeDashboard(v, kNow, {}, day);
    TEST_ASSERT_EQUAL_STRING("36.9°", d.fridge.value.c_str());
    TEST_ASSERT_TRUE(d.fridge.tone == Tone::normal);
    TEST_ASSERT_EQUAL_STRING("low 35°  high 39°", d.fridge.left.c_str());
    v.fridge->temperatureC = 6;  // 42.8 °F: warm
    TEST_ASSERT_TRUE(makeDashboard(v, kNow).fridge.tone == Tone::bad);
    v.fridge->temperatureC = -2;  // freezing
    TEST_ASSERT_TRUE(makeDashboard(v, kNow).fridge.tone == Tone::warn);
}

void test_co2_in_plain_words() {
    VanState v;
    v.airAt = kNow;
    struct Case {
        int ppm;
        const char* word;
        const char* detail;
        Tone tone;
    };
    for (const Case& c : {Case{420, "Fresh", "420 ppm", Tone::normal}, Case{850, "Good", "850 ppm", Tone::normal},
                          Case{1100, "Stuffy", "1100 ppm", Tone::warn}, Case{1600, "Poor", "1600 ppm", Tone::warn},
                          Case{2400, "Bad", "2400 ppm", Tone::bad}}) {
        v.air = Air{c.ppm, 22, 40};
        const Dashboard d = makeDashboard(v, kNow);
        TEST_ASSERT_EQUAL_STRING(c.word, d.air.value.c_str());
        TEST_ASSERT_EQUAL_STRING(c.detail, d.air.left.c_str());
        TEST_ASSERT_TRUE(d.air.tone == c.tone);
        TEST_ASSERT_EQUAL_STRING("40% humidity", d.air.right.c_str());
    }
    // Another sensor than the temperature beside it, so it says its own age.
    TEST_ASSERT_EQUAL_STRING("14m ago", makeDashboard(v, kNow + 14 * kMinute).air.right.c_str());
}

// Beside the battery's chart: today's low and high charge (none until the hub has history).
void test_battery_day_low_and_high() {
    TEST_ASSERT_TRUE(makeDashboard(withBattery(78, -4.0), kNow).battery.range.empty());
    Day day;
    day.battery.lo = 62, day.battery.hi = 99;
    const Dashboard d = makeDashboard(withBattery(78, -4.0), kNow, {}, day);
    TEST_ASSERT_EQUAL_STRING("62% to 99%", d.battery.range.c_str());
}

// Waking the screen starts watching before the dish is read again: the last minute's "Online" stays solid meanwhile.
void test_waking_the_screen_keeps_space_beam_online() {
    VanState v;
    juno::starlink::Summary s;
    s.state = juno::starlink::State::online;
    v.dish = s, v.dishAt = kNow - kMinute;
    const auto beam = makeDashboard(v, kNow).spaceBeam;
    TEST_ASSERT_EQUAL_STRING("Online", beam.state.word.c_str());
    TEST_ASSERT_FALSE(beam.stale);
}

// The dish: latency, then how long it has been on; its power on the right.
void test_dish_on_for() {
    TEST_ASSERT_EQUAL_STRING("12m", onFor(12 * 60 + 30).c_str());
    TEST_ASSERT_EQUAL_STRING("6h 12m", onFor(6 * 3600 + 12 * 60).c_str());
    TEST_ASSERT_EQUAL_STRING("2d 3h", onFor(2 * 86400 + 3 * 3600 + 59 * 60).c_str());
    VanState v;
    juno::starlink::Summary s;
    s.state = juno::starlink::State::online;
    s.latencyMs = 28, s.powerNowW = 23, s.dishUptimeS = 6 * 3600 + 12 * 60;
    v.dish = s;
    v.dishAt = kNow;
    Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("28 ms    6h 12m", d.spaceBeam.left.c_str());
    TEST_ASSERT_EQUAL_STRING("23 W", d.spaceBeam.right.c_str());
    TEST_ASSERT_TRUE(d.spaceBeam.used.empty() && d.spaceBeam.limit.empty());

    // The data used is beside the state, whether or not the dish is on; under a long word instead.
    usage::Month m;
    m.gb = 37.61, m.limitGB = 300;
    v.usage = m, v.usageAt = kNow;
    d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("37.6", d.spaceBeam.used.c_str());
    TEST_ASSERT_EQUAL_STRING("/ 300 GB", d.spaceBeam.limit.c_str());
    v.dish->state = juno::starlink::State::obstructed;
    d = makeDashboard(v, kNow);
    TEST_ASSERT_TRUE(d.spaceBeam.used.empty());
    TEST_ASSERT_EQUAL_STRING("37.6 GB", d.spaceBeam.right.c_str());
    v.dish.reset(), v.dishLost = true;
    TEST_ASSERT_EQUAL_STRING("37.6", makeDashboard(v, kNow).spaceBeam.used.c_str());
}

// The graph is the last 24 hours, oldest first, whatever the time; the low and high are since midnight.
void test_day_series() {
    std::vector<Sample> hist;  // newest first
    const int32_t now = 5000;
    for (int32_t m = 0; m < 120; m++) {  // the last two hours, one sample a minute
        Sample s{};
        s.upMin = now - m;
        s.batterySoc = int16_t(90 - m / 30);  // 90 now, 87 two hours ago
        s.fridgeDeciF = m == 5 ? kUnknown : 370;
        s.solarW = s.solarYieldDaWh = kUnknown;
        s.co2Ppm = int16_t(800 + m);
        hist.push_back(s);
    }
    auto at = [&](size_t i, Sample& out) { return i < hist.size() ? (out = hist[i], true) : false; };
    DaySpan today;
    today.from = now - 44, today.minutes = 24 * 60;  // it's a quarter to one in the morning
    const Series b = daySeries(at, hist.size(), now, today, &Sample::batterySoc);
    TEST_ASSERT_EQUAL(48, int(b.points.size()));
    TEST_ASSERT_EQUAL(kUnknown, b.points[0]);   // 24 h ago: before the history starts
    TEST_ASSERT_EQUAL(kUnknown, b.points[43]);  // 2.5 h ago
    TEST_ASSERT_EQUAL(87, b.points[44]);        // before midnight, and still drawn
    TEST_ASSERT_EQUAL(89, b.points[46]);        // 30–60 min ago
    TEST_ASSERT_EQUAL(90, b.points[47]);        // the last 30 min
    TEST_ASSERT_EQUAL(89, b.lo);                // 87 was yesterday
    TEST_ASSERT_EQUAL(90, b.hi);
    const Day day = dayOf(at, hist.size(), now, today);
    TEST_ASSERT_EQUAL(370, day.fridge.lo);
    TEST_ASSERT_TRUE(!day.solar.known() && !day.solar.drawn() && !day.solarWh);
    TEST_ASSERT_EQUAL(800, day.air.lo);
    TEST_ASSERT_EQUAL(844, day.air.hi);
    // Until the hub knows the time: the graph, and no low or high.
    const Series c = daySeries(at, hist.size(), now, DaySpan{}, &Sample::batterySoc);
    TEST_ASSERT_TRUE(c.drawn() && !c.known());
    TEST_ASSERT_EQUAL(90, c.points[47]);
}

// The solar card's background: 5 AM to 9 PM, nothing of yesterday's, as high as the week's best.
void test_solar_today() {
    const int32_t midnight = 20000;
    DaySpan today;
    today.from = midnight, today.minutes = 24 * 60, today.fiveAm = midnight + 5 * 60;
    std::vector<Sample> hist;  // newest first
    auto at = [&](size_t i, Sample& out) { return i < hist.size() ? (out = hist[i], true) : false; };
    // Up to `now`, minutes after midnight, back to three days ago: 100 W all day today, 300 W at noon two days ago.
    auto upTo = [&](int32_t now) {
        hist.clear();
        for (int32_t m = now; m > -3 * 24 * 60; m--) {
            Sample s{};
            s.upMin = midnight + m;
            s.solarW = m == 12 * 60 - 2 * 24 * 60 ? 300 : m >= 9 * 60 && m < 9 * 60 + 30 ? kUnknown : 100;
            hist.push_back(s);
        }
        return solarToday(at, hist.size(), today);
    };
    auto known = [](const SolarToday& s) {
        return int(std::count_if(s.points.begin(), s.points.end(), [](int16_t p) { return p != kUnknown; }));
    };
    TEST_ASSERT_EQUAL_MESSAGE(0, known(upTo(0)), "cleared at midnight");
    TEST_ASSERT_EQUAL_MESSAGE(0, known(upTo(4 * 60 + 59)), "nothing before 5 AM");
    TEST_ASSERT_EQUAL_MESSAGE(1, known(upTo(5 * 60)), "then it starts at the left");
    const SolarToday noon = upTo(12 * 60);
    TEST_ASSERT_EQUAL(32, int(noon.points.size()));
    TEST_ASSERT_EQUAL(100, noon.points[0]);
    TEST_ASSERT_EQUAL_MESSAGE(kUnknown, noon.points[8], "a gap stays one");
    TEST_ASSERT_EQUAL(100, noon.points[14]);
    TEST_ASSERT_EQUAL_MESSAGE(kUnknown, noon.points[15], "still to come");
    TEST_ASSERT_EQUAL(300, noon.top);
    TEST_ASSERT_EQUAL_MESSAGE(31, known(upTo(23 * 60 + 59)), "the whole day stays until midnight");
    // A week of almost nothing isn't drawn as sun. No history, and no time.
    for (Sample& s : hist) s.solarW = 3;
    TEST_ASSERT_EQUAL(kSolarTopLeast, solarToday(at, hist.size(), today).top);
    TEST_ASSERT_EQUAL(0, known(solarToday(at, 0, today)));
    TEST_ASSERT_TRUE(solarToday(at, hist.size(), DaySpan{}).points.empty());
}

void test_solar_card_shows_the_hubs_total() {
    VanState v;
    v.solar.emplace();
    v.solar->pvW = 0, v.solar->yieldWh = 0, v.solarAt = kNow;  // the charger has started its count again
    Day day;
    day.solarWh = 370;
    TEST_ASSERT_EQUAL_STRING("370 Wh today", makeDashboard(v, kNow, {}, day).solar.right.c_str());
    day.solarWh = 1240;
    TEST_ASSERT_EQUAL_STRING("1.2 kWh today", makeDashboard(v, kNow, {}, day).solar.right.c_str());
    TEST_ASSERT_EQUAL_STRING("", makeDashboard(v, kNow).solar.right.c_str());  // the hub doesn't know the time yet
}

void test_propane_as_percent_and_pounds() {
    VanState v;
    v.propaneTrustedAt = kNow;
    v.propaneTrustedMM = 165.2;  // 60 % of the way from empty (38) to full (250)
    Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("60", d.propane.value.c_str());
    TEST_ASSERT_EQUAL_STRING("%", d.propane.unit.c_str());
    TEST_ASSERT_EQUAL(60, d.propane.meter);
    TEST_ASSERT_EQUAL_STRING("6.3 lb", d.propane.right.c_str());
    TEST_ASSERT_TRUE(d.propane.tone == Tone::good);
    v.propaneTrustedMM = 70;  // 15 %
    TEST_ASSERT_TRUE(makeDashboard(v, kNow).propane.tone == Tone::warn);
    v.propaneTrustedMM = 20;  // below the empty mark: 0 %, not negative
    d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("0", d.propane.value.c_str());
    TEST_ASSERT_TRUE(d.propane.tone == Tone::bad);
    v.propaneTrustedMM = 300;  // above the full mark: 100 %
    TEST_ASSERT_EQUAL_STRING("100", makeDashboard(v, kNow).propane.value.c_str());
}

void test_propane_uses_the_hubs_full_mark() {
    VanState v;
    v.propaneTrustedAt = kNow;
    v.propaneTrustedMM = 134;  // half of a tank measured full at 230 mm
    PropaneTank tank;
    tank.fullMM = 230;
    TEST_ASSERT_EQUAL_STRING("50", makeDashboard(v, kNow, tank).propane.value.c_str());
}

void test_heater_page() {
    TEST_ASSERT_FALSE(makeHeaterPage(VanState{}, kNow).known);
    VanState v;
    juno::velit::Status h;
    h.machineState = 1, h.thermostatMode = false, h.gear = 3, h.setTemp = 70, h.fahrenheit = true;
    v.heater = h, v.heaterAt = kNow;
    juno::velit::Sensors s;
    s.roomTemp = 87, s.supplyVolts = 13.3;
    v.heaterSensors = s;
    const HeaterPage p = makeHeaterPage(v, kNow);
    TEST_ASSERT_TRUE(p.known && p.on && !p.thermostat && p.fahrenheit);
    TEST_ASSERT_EQUAL(3, p.gear);
    TEST_ASSERT_EQUAL(70, p.setTemp);
    TEST_ASSERT_EQUAL(1, p.status.machineState);
    TEST_ASSERT_TRUE(p.warning.empty());
    TEST_ASSERT_EQUAL_STRING("13.3 V", p.supply.c_str());
    TEST_ASSERT_EQUAL_STRING("87°", p.inside.value.c_str());
    TEST_ASSERT_FALSE(p.coolingDown);
    v.heater->machineState = 2;
    TEST_ASSERT_TRUE(makeHeaterPage(v, kNow).coolingDown);
}

/// Holding - or + stops at the ends of what the heater takes: 37 and below is Celsius to it, so 29 set it to 84.
void test_holding_the_heaters_temperature_stops_at_its_range() {
    VanState v;
    juno::velit::Status h;
    h.setTemp = 70, h.fahrenheit = true;
    v.heater = h, v.heaterAt = kNow;
    HeaterPage p = makeHeaterPage(v, kNow);
    TEST_ASSERT_TRUE(p.goesOn(41, -1) && p.goesOn(98, 1));
    TEST_ASSERT_FALSE(p.goesOn(40, -1) || p.goesOn(99, 1) || p.goesOn(38, -1));
    TEST_ASSERT_TRUE(p.goesOn(40, 1) && p.goesOn(99, -1) && p.goesOn(38, 1));  // back from an end
    v.heater->setTemp = 20, v.heater->fahrenheit = false;
    p = makeHeaterPage(v, kNow);
    TEST_ASSERT_TRUE(p.goesOn(5, -1) && p.goesOn(36, 1));
    TEST_ASSERT_FALSE(p.goesOn(4, -1) || p.goesOn(37, 1));
}

// ---- A finger on a graph (graph_touch.h)

void test_the_reading_under_a_finger() {
    using namespace graph;
    TEST_ASSERT_EQUAL(0, pointAt(-0.2, 48));
    TEST_ASSERT_EQUAL(24, pointAt(0.5, 48));
    TEST_ASSERT_EQUAL(47, pointAt(1.3, 48));
    TEST_ASSERT_EQUAL(-1, pointAt(0.5, 0));
    TEST_ASSERT_EQUAL(12, dayAt(12.5 / 31, 31, 22));
    TEST_ASSERT_EQUAL_MESSAGE(21, dayAt(0.95, 31, 22), "the days to come: the latest one");
    TEST_ASSERT_EQUAL(-1, dayAt(0.5, 31, 0));
}

void test_what_the_pill_says() {
    using namespace graph;
    TEST_ASSERT_EQUAL_STRING("58°", reading(Shows::degrees, 58).c_str());
    TEST_ASSERT_EQUAL_STRING("38°", reading(Shows::tenthsOfDegrees, 377).c_str());
    TEST_ASSERT_EQUAL_STRING("86%", reading(Shows::percent, 86).c_str());
    TEST_ASSERT_EQUAL_STRING("148 W", reading(Shows::watts, 148).c_str());
    TEST_ASSERT_EQUAL_STRING("Speed 8", reading(Shows::tenthsOfSpeed, 80).c_str());
    TEST_ASSERT_EQUAL_STRING("–", reading(Shows::watts, kUnknown).c_str());
    TEST_ASSERT_EQUAL_STRING("10.1 GB", data(10.1).c_str());

    const char* tz = getenv("TZ");
    const std::string before = tz ? tz : "";
    setenv("TZ", "PST8", 1), tzset();
    constexpr int64_t end = 1797285120;  // Dec 14 2026, 1:52 PM there
    TEST_ASSERT_EQUAL_STRING("1:52 PM", timeOf(47, 48, end).c_str());
    TEST_ASSERT_EQUAL_STRING("1:52 PM", timeOf(0, 48, end).c_str());
    TEST_ASSERT_EQUAL_STRING("5:11 AM", timeOf(30, 48, end).c_str());
    TEST_ASSERT_EQUAL_STRING("7 PM", hourAgo(18, end).c_str());
    TEST_ASSERT_EQUAL_STRING("Now", hourAgo(0, end).c_str());
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", timeOf(30, 48, 0).c_str(), "no clock, no time");
    TEST_ASSERT_EQUAL_STRING("", hourAgo(18, 0).c_str());
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Dec 4", dayOf(0, 1796342400).c_str(), "Starlink's day, not the van's");
    TEST_ASSERT_EQUAL_STRING("Jan 3", dayOf(30, 1796342400).c_str());
    TEST_ASSERT_EQUAL_STRING("", dayOf(3, 0).c_str());
    before.empty() ? unsetenv("TZ") : setenv("TZ", before.c_str(), 1);
    tzset();
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_heard_shows_dashes);
    RUN_TEST(test_battery_card);
    RUN_TEST(test_battery_card_says_when_it_runs_out);
    RUN_TEST(test_battery_day_low_and_high);
    RUN_TEST(test_waking_the_screen_keeps_space_beam_online);
    RUN_TEST(test_dish_on_for);
    RUN_TEST(test_stale_reading_keeps_its_value_with_its_age);
    RUN_TEST(test_unreachable_dish_is_offline);
    RUN_TEST(test_heater_card);
    RUN_TEST(test_inside_uses_the_heaters_room_sensor_and_its_day);
    RUN_TEST(test_fridge_card);
    RUN_TEST(test_day_series);
    RUN_TEST(test_solar_today);
    RUN_TEST(test_solar_card_shows_the_hubs_total);
    RUN_TEST(test_co2_in_plain_words);
    RUN_TEST(test_propane_as_percent_and_pounds);
    RUN_TEST(test_propane_uses_the_hubs_full_mark);
    RUN_TEST(test_heater_page);
    RUN_TEST(test_holding_the_heaters_temperature_stops_at_its_range);
    RUN_TEST(test_the_reading_under_a_finger);
    RUN_TEST(test_what_the_pill_says);
    return UNITY_END();
}
