// The hub's real pages (src/ui and every page) on the Mac: LVGL, a clock and a finger.
// What a tap, a hold and a slide do, how soon it shows, and what happens when a device doesn't do it.
// Controls are found by what they say, not where they are, so a new look has to pass the same tests.
// SHOTS=<folder> also saves pictures of the pages (PPM).
#include <lvgl.h>
#include <unity.h>

#include <algorithm>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "ble_link.h"
#include "dashboard_page.h"
#include "fan_page_view.h"
#include "heater_page.h"
#include "level_page.h"
#include "log.h"
#include "notifications_page.h"
#include "press_messages.h"
#include "problem_watch.h"
#include "requests.h"
#include "settings.h"
#include "settings_page.h"
#include "space_beam_view.h"
#include "theme.h"
#include "uplink.h"

using namespace hub;
using std::string;

// ---- The clock, the finger and the screen

static uint32_t clockMs = 1000;
int64_t esp_timer_get_time() { return int64_t(clockMs) * 1000; }

void log::info(const char*, ...) {}

static lv_point_t finger;
static bool down = false;
static uint16_t pixels[800 * 480];

static void run(int ms) {
    for (int i = 0; i < ms; i += 5) clockMs += 5, lv_timer_handler();
}

static void each(lv_obj_t* o, const std::function<void(lv_obj_t*)>& f) {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    f(o);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) each(lv_obj_get_child(o, i), f);
}
static std::vector<bool> redrawn(800 * 480);  // the pixels LVGL has been asked to redraw
/// The page's, then what's over it (a graph's pill).
static void eachShown(const std::function<void(lv_obj_t*)>& f) { each(lv_screen_active(), f), each(lv_layer_top(), f); }
/// The visible labels that say exactly this, in the order they were made.
static std::vector<lv_obj_t*> labels(const string& s) {
    std::vector<lv_obj_t*> found;
    eachShown([&](lv_obj_t* o) {
        if (lv_obj_check_type(o, &lv_label_class) && s == lv_label_get_text(o)) found.push_back(o);
    });
    return found;
}
static bool says(const string& s) { return !labels(s).empty(); }
/// What a tap on this label lands on: the nearest clickable thing around it.
static lv_obj_t* control(const string& s, size_t nth = 0) {
    TEST_ASSERT_TRUE_MESSAGE(says(s), ("nothing says " + s).c_str());
    for (lv_obj_t* o : labels(s)) {  // the state box can say "Manual" too, and isn't one
        while (o && !lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) o = lv_obj_get_parent(o);
        if (o && o != lv_screen_active() && nth-- == 0) return o;
    }
    TEST_FAIL_MESSAGE(("not a control: " + s).c_str());
    return nullptr;
}
static lv_area_t area(lv_obj_t* o) {
    lv_obj_update_layout(o);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    return a;
}
static void touch(lv_obj_t* o, int percentAcross = 50) {
    const lv_area_t a = area(o);
    finger = {a.x1 + (a.x2 - a.x1) * percentAcross / 100, (a.y1 + a.y2) / 2};
    down = true;
    run(40);
}
static void lift() { down = false, run(40); }
static void tap(const string& s, size_t nth = 0) { touch(control(s, nth)), lift(); }

static void shot(const char* name) {
    const char* dir = getenv("SHOTS");
    if (!dir) return;
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    FILE* f = fopen((string(dir) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6 800 480 255\n");
    for (uint16_t p : pixels) {
        const uint8_t c[3] = {uint8_t((p >> 11) * 255 / 31), uint8_t(((p >> 5) & 63) * 255 / 63),
                              uint8_t((p & 31) * 255 / 31)};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

static lv_obj_t *dashboardScreen, *heaterScreen, *fanScreen, *settingsScreen, *notifyScreen, *levelScreen, *beamScreen;
static int backs = 0, opened = 0;

// ---- The heater: what it's doing, and what the page sent

static HeaterPage heater;
static Series heaterDay;
static std::vector<string> sent;
static HeaterTarget target;  // as the hub keeps it (src/requests.cpp)
static PressList presses;

/// What the screen task does once a second (src/display.cpp).
static void refreshHeater() { heater.want = target.want(), heaterpage::apply(heater, {}, clockMs); }
requests::Taken requests::heater(const string& json) {
    JsonDocument d;
    deserializeJson(d, json);
    const HeaterWant w = readHeaterCommand(d.as<JsonVariantConst>());
    sent.push_back(json);
    const string id = "p" + std::to_string(sent.size()) + "t" + std::to_string(clockMs);
    presses.take(id, PressList::Dev::heater, HeaterTarget::partsOf(w), target.ask(w), clockMs);
    return {id, target.want()};
}
std::optional<PressList::Press> requests::how(const string& id) { return presses.find(id); }
/// The devices' task: everything wanted is met, or fails.
static void deliver(bool ok = true, const string& why = "heater-not-responding") {
    const uint8_t all = target.drop();
    ok ? presses.met(PressList::Dev::heater, all) : presses.failed(PressList::Dev::heater, all, why);
}
static void expectSent(std::vector<string> want) {
    TEST_ASSERT_EQUAL_MESSAGE(want.size(), sent.size(), sent.empty() ? "nothing sent" : sent.back().c_str());
    for (size_t i = 0; i < want.size(); i++) TEST_ASSERT_EQUAL_STRING(want[i].c_str(), sent[i].c_str());
}
static void openHeater(bool on, bool thermostat = true) {
    target.drop();
    heater = {};
    heater.inside.value = "64°", heater.inside.heard = true;
    if (heaterDay.known())
        heater.inside.left = "low 58°, high 71°", heater.inside.right = "today", heater.insideDay = heaterDay;
    heater.known = true, heater.on = on, heater.thermostat = thermostat;
    heater.status.machineState = on ? 1 : 0, heater.status.thermostatMode = thermostat;
    heater.status.setTemp = 70, heater.status.gear = 3, heater.supply = "13.3 V";
    heater.setTemp = 70, heater.gear = 3, heater.lowest = 45, heater.highest = 73;
    lv_screen_load(heaterScreen);
    refreshHeater(), run(300);
}

// ---- The fan

static fan::View fanNow;
static std::vector<fan::Request> asked;
// ---- Settings, and what the notifications page asks of the hub

static std::set<string> offKeys;
static std::vector<string> switched;
std::set<string> settings::notifyOff() { return offKeys; }
void settings::setNotify(const string& key, bool on, const char*) {
    switched.push_back(key + (on ? " on" : " off"));
    on ? void(offKeys.erase(key)) : void(offKeys.insert(key));
}
bool uplink::requestTestNotification() { return true; }
bool ble::requestTestNotification() { return true; }
static std::vector<problems::Entry> kinds;
std::vector<problems::Entry> problems::entries() { return kinds; }

static settingspage::Now now;
static std::vector<int> sleeps;
static int levels = 0;
static bool tiltReads = true;
static void refreshSettings() { settingspage::apply(now, {}); }
static void openSettings() {
    now = {2, 2, true, 6 * 86400, "good", "0.6.0"};
    sleeps.clear(), levels = 0, tiltReads = true, opened = 0;
    lv_screen_load(settingsScreen);
    refreshSettings(), run(100);
}

fan::View requests::fan(const fan::Request& q) {
    asked.push_back(q);
    if (q.mode) {
        fanNow.mode = *q.mode, fanNow.running = *q.mode == fan::Mode::manual || *q.mode == fan::Mode::automatic;
        fanNow.lidOpen = *q.mode != fan::Mode::off, fanNow.speed = fanNow.running ? 5 : 0;
    }
    if (q.speed) fanNow.mode = fan::Mode::manual, fanNow.speed = *q.speed, fanNow.running = fanNow.lidOpen = true;
    if (q.airOut) fanNow.airOut = *q.airOut;
    if (q.lidOpen) fanNow.lidOpen = *q.lidOpen;
    if (q.setTemp) fanNow.setTemp = *q.setTemp;
    if (q.timerMin) fanNow.timerLeftS = *q.timerMin * 60;
    return fanNow;
}
static Series fanDay;
static void refreshFan() { fanpage::apply(fanNow, clockMs, fanDay, heater.inside, {}, clockMs); }
static void openFan(fan::Mode m, int speed = 0) {
    fanNow = {};
    fanNow.known = fanNow.reachable = true, fanNow.mode = m, fanNow.speed = speed, fanNow.running = speed > 0;
    fanNow.lidOpen = m != fan::Mode::off, fanNow.setTemp = 72;
    lv_screen_load(fanScreen);
    refreshFan(), run(300);
    asked.clear();
}

void setUp() {
    down = false, run(50);
    deliver();
    // whatever the last test left waiting is over
    heaterpage::reset(), deliver(), refreshHeater(), fanpage::reset();
    sent.clear(), asked.clear(), backs = 0;
}
void tearDown() { down = false, run(50); }

// ---- Pressing

/// The filled part shrinks `px` a side while it's down, over 80 ms, and comes back.
static void pressesIn(lv_obj_t* b, int px) {
    auto in = [&] { return -int(lv_obj_get_style_transform_width(b, LV_PART_MAIN)); };
    TEST_ASSERT_EQUAL(0, in());
    touch(b);
    TEST_ASSERT_TRUE_MESSAGE(in() < px, "it eases, not jumps");
    run(150);
    TEST_ASSERT_EQUAL(px, in());
    TEST_ASSERT_EQUAL(px, -int(lv_obj_get_style_transform_height(b, LV_PART_MAIN)));
    lift(), run(150);
    TEST_ASSERT_EQUAL(0, in());
}
void test_buttons_press_in() {
    openHeater(false);
    pressesIn(control("Turn on"), 4);
    pressesIn(control(theme::icon::minus), 3);
    openHeater(true, false);
    pressesIn(control("4"), 3);
    openFan(fan::Mode::manual, 6);
    pressesIn(control("Air in"), 3);
    pressesIn(control(theme::icon::plus, 1), 3);
    pressesIn(control("Vent"), 3);
}

void test_dashboard_cards_open() {
    lv_screen_load(dashboardScreen);
    run(50);
    for (const char* s : {"Heater", "Fan", "Space Beam"}) {
        lv_obj_t* c = control(s);
        const lv_color_t before = lv_obj_get_style_bg_color(c, LV_PART_MAIN);
        opened = 0;
        touch(c);
        TEST_ASSERT_FALSE_MESSAGE(lv_color_eq(before, lv_obj_get_style_bg_color(c, LV_PART_MAIN)),
                                  "changes under the finger");
        TEST_ASSERT_EQUAL_MESSAGE(0, lv_obj_get_style_transform_width(c, LV_PART_MAIN), "cards don't press in");
        TEST_ASSERT_EQUAL_MESSAGE(0, opened, "opens on letting go");
        lift();
        TEST_ASSERT_EQUAL(1, opened);
        TEST_ASSERT_TRUE(lv_color_eq(before, lv_obj_get_style_bg_color(c, LV_PART_MAIN)));
    }
}

// ---- The heater page

void test_power_shows_before_the_heater_answers() {
    openHeater(false);
    tap("Turn on"), refreshHeater();
    TEST_ASSERT_TRUE(says("Turn off"));
    run(5000), refreshHeater();
    TEST_ASSERT_TRUE_MESSAGE(says("Turn off"), "while the command is on its way");
    deliver();
    expectSent({R"({"on":true,"thermostat":true})"});
    heater.on = true, refreshHeater();
    TEST_ASSERT_TRUE(says("Turn off"));
}

void test_power_on_keeps_manual() {
    openHeater(false, false);
    tap("Turn on"), deliver();
    expectSent({R"({"on":true,"thermostat":false})"});
    heater.on = true, refreshHeater();
}

void test_failure_rolls_back_with_the_reason() {
    openHeater(false);
    tap("Turn on"), refreshHeater();
    deliver(false), refreshHeater();
    TEST_ASSERT_TRUE(says("Turn on"));
    TEST_ASSERT_TRUE(says("No response"));
    tap("Turn on"), refreshHeater();
    TEST_ASSERT_FALSE_MESSAGE(says("No response"), "the next tap clears it");
    deliver(), heater.on = true, refreshHeater();
}

void test_the_reason_goes_once_the_heater_does_something_else() {
    openHeater(false);
    tap("Turn on"), refreshHeater(), deliver(false), refreshHeater();
    TEST_ASSERT_TRUE(says("Off") && says("No response"));
    heater.on = true, heater.status.machineState = 1, refreshHeater();  // from the phone, say
    TEST_ASSERT_TRUE(says("Heating") && says("to 70°") && !says("No response"));
}

void test_the_box_says_starting_until_the_heater_does() {
    openHeater(false);
    tap("Turn on");
    TEST_ASSERT_TRUE(says("Starting…") && says("to 70°"));
    deliver(), heater.on = true, heater.status.machineState = 1, refreshHeater();
    TEST_ASSERT_TRUE(says("Heating"));
    tap("Turn off");
    TEST_ASSERT_TRUE(says("Stopping…"));
    deliver(), heater.on = false, heater.status.machineState = 2, heater.coolingDown = true, refreshHeater();
    TEST_ASSERT_TRUE(says("Cooling") && says("Cooling down"));
}

void test_nothing_changed_rolls_back() {
    openHeater(false);
    tap("Turn on"), refreshHeater(), deliver(false, "no change"), refreshHeater();
    TEST_ASSERT_TRUE(says("Turn on") && says("No change"));
}

/// Someone else's press, from the phone say, shows here too.
void test_what_anyone_asked_for_shows() {
    openHeater(false);
    target.ask({true, true, 72, std::nullopt}), refreshHeater();
    TEST_ASSERT_TRUE(says("Turn off") && says("Starting…") && says("72°"));
    target.drop(), refreshHeater();
    TEST_ASSERT_TRUE(says("Turn on") && says("70°"));
}

void test_cooling_down_still_turns_on() {
    openHeater(false);
    heater.coolingDown = true, refreshHeater();
    TEST_ASSERT_TRUE(says("Cooling down"));
    tap("Cooling down"), refreshHeater();
    TEST_ASSERT_TRUE(says("Turn off"));
    deliver();
    expectSent({R"({"on":true,"thermostat":true})"});
    heater.on = true, heater.coolingDown = false, refreshHeater();
}

void test_the_last_tap_wins() {
    openHeater(true);
    tap("Manual"), refreshHeater();
    tap("Thermostat"), refreshHeater();
    tap("Manual"), refreshHeater();
    TEST_ASSERT_TRUE(target.want().thermostat == false && !target.want().on);
    deliver(), heater.thermostat = false, refreshHeater();
    TEST_ASSERT_TRUE(says("4"));
}

/// The pill: the first thing in the switch's panel, behind the buttons.
static lv_obj_t* pill(const char* side) { return lv_obj_get_child(lv_obj_get_parent(control(side)), 0); }
static bool under(const char* side) { return area(pill(side)).x1 == area(control(side)).x1; }

void test_the_mode_slides_and_shows_its_controls() {
    openHeater(true);
    TEST_ASSERT_TRUE(under("Thermostat"));
    lv_obj_t* p = pill("Manual");
    const int from = area(p).x1, to = area(control("Manual")).x1;
    tap("Manual"), refreshHeater();
    TEST_ASSERT_TRUE_MESSAGE(says("4") && !says("70°"), "the gears at once");
    run(60);
    const int mid = area(p).x1;
    TEST_ASSERT_TRUE_MESSAGE(mid > from && mid < to, "on its way");
    run(200);
    TEST_ASSERT_EQUAL(to, area(p).x1);
    deliver(false), refreshHeater(), run(300);
    TEST_ASSERT_TRUE_MESSAGE(under("Thermostat") && says("70°"), "and slides back if it didn't happen");
}

void test_taps_show_without_waiting_for_the_refresh() {
    openHeater(false);
    tap("Turn on");
    TEST_ASSERT_TRUE(says("Turn off"));
    tap(theme::icon::plus);
    TEST_ASSERT_TRUE(says("71°"));
    tap("Manual");
    TEST_ASSERT_TRUE(says("4") && !says("71°"));
    tap("Thermostat");
    touch(control(theme::icon::minus)), run(1000);
    TEST_ASSERT_FALSE_MESSAGE(says("71°") || says("70°"), "while holding too");
    lift();
}

void test_leaving_sends_the_temperature() {
    openHeater(true);
    tap(theme::icon::plus), tap(theme::icon::plus), tap("Heater");
    heaterpage::reset();  // what the screen task does on leaving
    deliver();
    expectSent({R"({"temp":72})"});
    refreshHeater(), run(2000), refreshHeater(), deliver();
    expectSent({R"({"temp":72})"});
}

void test_gear() {
    openHeater(true, false);
    tap("5"), refreshHeater(), deliver();
    expectSent({R"({"gear":5})"});
    heater.gear = 5, refreshHeater();
}

void test_temperature_taps_go_out_as_one() {
    openHeater(true);
    for (int i = 0; i < 2; i++) tap(theme::icon::plus), refreshHeater();
    TEST_ASSERT_TRUE(says("72°"));
    run(1000), refreshHeater(), deliver();
    expectSent({});
    run(600), refreshHeater(), deliver();
    expectSent({R"({"temp":72})"});
    heater.setTemp = 72, refreshHeater();
    TEST_ASSERT_TRUE(says("72°"));
}

void test_holding_repeats_to_the_end_of_the_range_and_sends_once() {
    openHeater(true);
    touch(control(theme::icon::plus));
    run(4000), refreshHeater(), deliver();
    TEST_ASSERT_TRUE_MESSAGE(says("73°"), "stops at the highest");
    expectSent({});
    lift(), run(1600), refreshHeater(), deliver();
    expectSent({R"({"temp":73})"});
    heater.setTemp = 73, refreshHeater();
    tap(theme::icon::plus), refreshHeater();
    TEST_ASSERT_TRUE_MESSAGE(says("74°"), "a tap goes on: the heater decides");
    run(1600), refreshHeater(), deliver(false), refreshHeater();
    TEST_ASSERT_TRUE(says("73°"));
}

void test_sliding_off_lets_go() {
    openHeater(true);
    touch(control(theme::icon::minus));
    run(500), refreshHeater();
    TEST_ASSERT_TRUE(says("69°") || says("68°"));
    const bool one = says("69°");
    finger.y = 60, run(1000), refreshHeater();
    TEST_ASSERT_TRUE(says(one ? "69°" : "68°"));
    lift();
    run(1600), refreshHeater(), deliver(false), refreshHeater();
}

void test_never_heard_sends_nothing() {
    openHeater(false);
    heater = {}, refreshHeater();
    tap(theme::icon::plus), tap("Manual"), refreshHeater();
    run(2000), refreshHeater(), deliver();
    expectSent({});
}

void test_back() {
    openHeater(true);
    tap("Heater");
    TEST_ASSERT_EQUAL(1, backs);
}

// ---- The fan page

void test_fan_mode_is_instant() {
    openFan(fan::Mode::off);
    tap("Manual");
    TEST_ASSERT_EQUAL(1, asked.size());
    TEST_ASSERT_TRUE(asked[0].mode && *asked[0].mode == fan::Mode::manual);
    TEST_ASSERT_TRUE_MESSAGE(says("5"), "without waiting for the next refresh");
    run(250);
    TEST_ASSERT_TRUE(under("Manual"));
}

static lv_obj_t* slider() {  // the one wide clickable thing with nothing in it
    lv_obj_t* found = nullptr;
    each(lv_screen_active(), [&](lv_obj_t* o) {
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_get_child_count(o) && area(o).y2 - area(o).y1 == 55)
            found = o;
    });
    TEST_ASSERT_NOT_NULL(found);
    return found;
}

void test_fan_slider_follows_and_sends_on_letting_go() {
    openFan(fan::Mode::vent);
    touch(slider(), 35);
    TEST_ASSERT_TRUE(says("4"));
    TEST_ASSERT_EQUAL(0, asked.size());
    touch(slider(), 85);
    TEST_ASSERT_TRUE(says("9"));
    refreshFan();
    TEST_ASSERT_TRUE_MESSAGE(says("9"), "a refresh doesn't take it back");
    TEST_ASSERT_EQUAL(0, asked.size());
    lift();
    TEST_ASSERT_EQUAL(1, asked.size());
    TEST_ASSERT_EQUAL(9, asked[0].speed.value_or(0));
    run(250);
    TEST_ASSERT_TRUE_MESSAGE(under("Manual"), "from Vent it's Manual now");
}

void test_fan_slider_is_dead_in_auto() {
    openFan(fan::Mode::automatic, 3);
    touch(slider(), 85), lift();
    TEST_ASSERT_EQUAL(0, asked.size());
    TEST_ASSERT_TRUE(says("3"));
}

void test_fan_steps_send_on_letting_go() {
    openFan(fan::Mode::automatic, 3);
    touch(control(theme::icon::plus)), run(1000);
    TEST_ASSERT_EQUAL(0, asked.size());
    TEST_ASSERT_FALSE(says("72°"));
    lift();
    TEST_ASSERT_EQUAL(1, asked.size());
    TEST_ASSERT_TRUE(asked[0].setTemp.value_or(0) > 73);
    TEST_ASSERT_TRUE(says(std::to_string(*asked[0].setTemp) + "°"));
}

void test_fan_mode_change_lets_go_of_a_held_button() {
    openFan(fan::Mode::automatic, 3);
    touch(control(theme::icon::plus)), run(600);
    fanNow.mode = fan::Mode::off, fanNow.speed = 0, fanNow.running = false;
    refreshFan();
    const size_t n = asked.size();
    TEST_ASSERT_EQUAL_MESSAGE(1, n, "what it had come to goes out at once");
    run(2000), lift();
    TEST_ASSERT_EQUAL(n, asked.size());
}

void test_fan_dead_controls_are_dimmed_and_ignore_taps() {
    openFan(fan::Mode::off);
    for (const char* s : {"Air in", "Lid open"}) {
        const lv_opa_t o = lv_obj_get_style_opa(lv_obj_get_parent(control(s)), LV_PART_MAIN);
        TEST_ASSERT_TRUE(o > 80 && o < 100);
        tap(s);
    }
    tap(theme::icon::plus, 0), tap(theme::icon::plus, 1);
    TEST_ASSERT_EQUAL(0, asked.size());
}

void test_fan_leaving_forgets_a_held_step() {
    openFan(fan::Mode::automatic, 3);
    touch(control(theme::icon::plus)), run(600);
    fanpage::reset();
    lift();
    TEST_ASSERT_EQUAL(0, asked.size());
}

// ---- Settings

void test_settings_says_what_is_set() {
    openSettings();
    for (const char* s :
         {"Notifications", "2 off", "2 min", "Set as level", "Up 6 days", "Wi-Fi good", "Firmware 0.6.0"})
        TEST_ASSERT_TRUE_MESSAGE(says(s), s);
    tap("Notifications");
    TEST_ASSERT_EQUAL(1, opened);
    tap("Settings");
    TEST_ASSERT_EQUAL(1, backs);
}

void test_sleep_shows_at_once_and_saves_on_letting_go() {
    openSettings();
    touch(control(theme::icon::plus)), run(420);  // held: one step
    TEST_ASSERT_TRUE_MESSAGE(says("5 min"), "it steps under the finger");
    refreshSettings();
    TEST_ASSERT_TRUE_MESSAGE(says("5 min"), "a refresh doesn't take it back");
    TEST_ASSERT_EQUAL(0, sleeps.size());
    lift();
    TEST_ASSERT_EQUAL(1, sleeps.size());
    TEST_ASSERT_EQUAL(5, sleeps[0]);
    now.sleepMin = 5, refreshSettings();
    touch(control(theme::icon::plus)), run(4000), lift();
    TEST_ASSERT_TRUE_MESSAGE(says("Never"), "stops at the end");
    TEST_ASSERT_EQUAL(2, sleeps.size());
    TEST_ASSERT_EQUAL(0, sleeps[1]);
    now.sleepMin = 1, refreshSettings();
    tap(theme::icon::minus);
    TEST_ASSERT_EQUAL_MESSAGE(2, sleeps.size(), "nothing changed, nothing saved");
}

void test_level_takes_a_second_tap() {
    openSettings();
    tap("Set as level");
    TEST_ASSERT_EQUAL(0, levels);
    TEST_ASSERT_TRUE(says("Tap to confirm") && says("Replaces the one you set before"));
    tap("Tap to confirm");
    TEST_ASSERT_EQUAL(1, levels);
    TEST_ASSERT_TRUE(says("Set"));
    run(3100), refreshSettings();
    TEST_ASSERT_TRUE(says("Set as level"));
}

void test_level_is_forgotten_after_5s_or_on_leaving() {
    openSettings();
    tap("Set as level"), run(4000), refreshSettings();
    TEST_ASSERT_TRUE(says("Tap to confirm"));
    run(1500), refreshSettings();
    TEST_ASSERT_TRUE(says("Set as level"));
    tap("Set as level"), settingspage::reset(), refreshSettings();
    tap("Set as level");
    TEST_ASSERT_EQUAL(0, levels);
    settingspage::reset();
}

void test_level_without_a_reading_says_so() {
    openSettings(), tiltReads = false;
    tap("Set as level"), tap("Tap to confirm");
    TEST_ASSERT_TRUE(says("No reading"));
    settingspage::reset();
}

void test_notification_switches() {
    lv_screen_load(notifyScreen);
    notifypage::apply({}), run(100);
    TEST_ASSERT_TRUE(says("Battery low"));
    lv_obj_t* sw = nullptr;
    each(lv_screen_active(), [&](lv_obj_t* o) {
        if (!sw && lv_obj_check_type(o, &lv_switch_class)) sw = o;
    });
    TEST_ASSERT_NOT_NULL(sw);
    switched.clear();
    touch(sw), lift();
    TEST_ASSERT_EQUAL(1, switched.size());
    TEST_ASSERT_EQUAL_STRING("batteryLow off", switched[0].c_str());
    offKeys = {"fridgeWarm", "fanFault"};
    notifypage::apply({}), run(300), shot("notifications");
}

// ---- Level

static LevelPage leaning(double headUp, double rearUp) {
    LevelPage p;
    p.known = true, p.plan = planLevel({headUp, rearUp});
    p.headLevel = std::fabs(headUp) < kLevelDeg, p.endsLevel = std::fabs(rearUp) < kLevelDeg;
    auto say = [](double d) {
        char s[16];
        snprintf(s, sizeof s, "%.1f°", std::fabs(d));
        return string(s);
    };
    p.headWord = p.headLevel  ? "Level"
                 : headUp > 0 ? "Head up"
                              : "Head down",
    p.headValue = p.headLevel ? "" : say(headUp);
    p.endsWord = p.endsLevel  ? "Level"
                 : rearUp > 0 ? "Nose down"
                              : "Nose up",
    p.endsValue = p.endsLevel ? "" : say(rearUp);
    if (p.headLevel && p.endsLevel) p.plan = {};
    return p;
}
void test_level_page() {
    lv_screen_load(levelScreen);
    const LevelPage p = leaning(0.9, 0.3);
    levelpage::apply(p, {}), run(50);
    size_t cards = 0;
    for (int n : p.plan.layers) cards += n > 0;
    TEST_ASSERT_EQUAL(cards, labels("high").size());
    TEST_ASSERT_TRUE(says("0.9°") && says("Nose down") && says("Driver"));
    shot("level");
    levelpage::apply(leaning(-4.2, -2.1), {}), run(50), shot("level-steep");
    levelpage::apply(leaning(0, 0), {}), run(50);
    TEST_ASSERT_EQUAL(0, labels("high").size());
    TEST_ASSERT_EQUAL_MESSAGE(4, labels("Level").size(), "the title, both ways and the big one");
    shot("level-done");
    LevelPage none;
    none.headWord = none.endsWord = "–";
    levelpage::apply(none, {}), run(50);
    TEST_ASSERT_TRUE(says("Driver") && labels("–").size() == 2);
    shot("level-none");
}

// ---- What the dashboard shows

constexpr int64_t kNow = 1797285120;  // Dec 14 2026, 21:52 UTC
static void spaceBeam(VanState& v, juno::starlink::State state) {
    juno::starlink::Summary s;
    s.state = state;
    s.latencyMs = 25, s.dishUptimeS = 6 * 3600 + 12 * 60, s.downlinkBps = 1.2e6, s.upFraction = 0.997;
    s.obstructedFraction = 0.004, s.powerNowW = 23, s.powerAvgW = 24, s.powerMinW = 19, s.powerMaxW = 31;
    s.dropouts = {{"Obstructed", 3, 14}, {"No schedule", 1, 4}};
    v.dish = s, v.dishAt = clockMs, v.dishLost = false;
    usage::Month m;
    m.gb = 37.6, m.limitGB = 300, m.pct = 13, m.length = 31, m.high = 10.1, m.from = "Dec 4", m.to = "Jan 4";
    m.startsAt = 1796342400;
    m.days = {0.5, 0, 2.2, 0.8, 0, 0, 0, 0, 0, 1, 3.7, 2.9, 10.1, 2.2, 1.9, 0.3, 3.9, 1.2, 0.3, 3.4, 2.4, 1.2};
    v.usage = m, v.usageAt = clockMs;
}
static Dashboard van() {
    VanState v;
    const Millis t = clockMs;
    spaceBeam(v, juno::starlink::State::online);
    juno::redodo::Reading b;
    b.volts = 13.21, b.amps = -4.0, b.socPercent = 78, b.remainingAh = 218.4, b.capacityAh = 280, b.cellTempC = 20;
    v.battery = b, v.batteryAt = t;
    Air a{890, 22, 47};
    v.air = a, v.airAt = t;
    juno::velit::Status h;
    h.machineState = 1, h.thermostatMode = true, h.setTemp = 70, h.fahrenheit = true;
    v.heater = h, v.heaterAt = t;
    juno::velit::Sensors s;
    s.roomTemp = 64;
    v.heaterSensors = s;
    juno::bthome::Reading f;
    f.temperatureC = 2.7;
    v.fridge = f, v.fridgeAt = t;
    v.solar.emplace(), v.solar->pvW = 148, v.solarAt = t;
    v.propaneTrustedMM = 150, v.propaneAt = v.propaneTrustedAt = t;
    fan::View w;
    w.known = w.reachable = w.running = w.lidOpen = true, w.mode = fan::Mode::automatic, w.speed = 3, w.setTemp = 72,
    w.watts = 8;
    v.fan = w, v.fanAt = t;
    Day day;
    for (int i = 0; i < 48; i++) {
        day.inside.points.push_back(int16_t(62 + 6 * std::sin(i / 7.0))),
            day.battery.points.push_back(int16_t(80 + 8 * std::sin(i / 9.0)));
        day.solar.points.push_back(int16_t(std::max(0.0, 180 * std::sin(i / 15.0)))),
            day.fridge.points.push_back(int16_t(370 + 15 * std::sin(i / 2.0)));
    }
    day.solar.lo = 0, day.solar.hi = 180;
    day.solarToday.top = 210, day.solarWh = 400;
    for (int i = 0; i < 32; i++)  // sun from 8 to 5
        day.solarToday.points.push_back(int16_t(std::max(0.0, 190 * std::sin((i - 6) / 18.0 * 3.14159))));
    day.inside.lo = 58, day.inside.hi = 71, day.battery.lo = 71, day.battery.hi = 88, day.fridge.lo = 351,
    day.fridge.hi = 392;
    day.endsAt(kNow);
    return makeDashboard(v, t, {}, day);
}
void test_dashboard_pictures() {
    lv_screen_load(dashboardScreen);
    ui::Status s;
    Dashboard d = van();
    page::apply(d, s), run(50);
    TEST_ASSERT_TRUE(says("Heating") && says("to 70°") && says("Running") && says("Auto 72°") && says("64°"));
    TEST_ASSERT_EQUAL(1, labels("today").size());
    shot("dashboard");
    // The low and high sit beside the temperature, and still fit beside three digits.
    auto beside = [](const char* temperature, const char* range) {
        const lv_area_t t = area(labels(temperature).at(0)), a = area(labels(range).at(0));
        TEST_ASSERT_TRUE(a.x1 > t.x2 && a.x2 <= 298 && a.y1 > t.y1 && a.y2 <= 204);
    };
    beside("64°", "high 71°\nlow 58°");
    Dashboard hot = d;
    hot.inside.value = "102°", hot.inside.range = "high 104°\nlow 88°";
    page::apply(hot, s), run(50), beside("102°", "high 104°\nlow 88°"), shot("dashboard-hot");
    page::apply(d, s), run(50), beside("64°", "high 71°\nlow 58°");
    // When the battery runs out, in each state of the design (docs/DESIGN.md).
    const auto runsOut = [&](const char* name, const char* words, Tone tone) {
        Dashboard x = d;
        x.battery.right = words, x.battery.rightTone = tone, x.battery.endless = !*words;
        page::apply(x, s), run(50), shot(name);
        if (*words) TEST_ASSERT_TRUE(says(words));
        TEST_ASSERT_EQUAL(!*words, says(theme::icon::endless));
    };
    runsOut("dashboard-endless", "", Tone::normal);
    runsOut("dashboard-runs-out", "Fri 3 PM", Tone::normal);
    runsOut("dashboard-runs-out-72h", "Thu 3 AM", Tone::warn);
    runsOut("dashboard-runs-out-24h", "Tue 3 AM", Tone::bad);
    runsOut("dashboard-runs-out-unknown", "–", Tone::normal);
    // The backdrops: low and critical, full, an old reading, the sun so far, and a new day.
    Dashboard x = d;
    x.battery.value = "8", x.battery.meter = 8, x.battery.tone = Tone::bad, x.battery.range = "8% to 31%";
    x.propane.value = "12", x.propane.meter = 12, x.propane.tone = Tone::warn;
    page::apply(x, s), run(50), shot("dashboard-low");
    x = d;
    x.battery.value = "100", x.battery.meter = 100, x.battery.range = "62% to 100%";
    std::fill(x.day.solarToday.points.begin() + 14, x.day.solarToday.points.end(), kUnknown);
    page::apply(x, s), run(50), shot("dashboard-full");
    const lv_area_t percent = area(labels("%").at(0)), range = area(labels("62% to 100%").at(0));
    TEST_ASSERT_TRUE_MESSAGE(range.y2 < percent.y1 + 6, "at 100% the day's range is over the %, not on it");
    x = d;
    for (Cell* c : {&x.inside, &x.battery, &x.solar, &x.fridge, &x.propane}) c->stale = true, c->age = "2h";
    std::fill(x.day.solarToday.points.begin(), x.day.solarToday.points.end(), kUnknown);  // just after midnight
    for (Series* y : {&x.day.inside, &x.day.fridge}) std::fill(y->points.end() - 4, y->points.end(), kUnknown);
    page::apply(x, s), run(50), shot("dashboard-old");
    TEST_ASSERT_EQUAL_MESSAGE(4, labels("2h").size(), "every card's old reading says its age; Inside only fades");
    page::apply(d, s), run(50);
    // The battery's volts and amps end before it starts, at the widest either gets.
    Dashboard charging = d;
    charging.battery.left = "13.63 V    +113 A", charging.battery.right = "Wed 12 AM";
    page::apply(charging, s), run(50), shot("dashboard-charging");
    auto drawn = [](lv_obj_t* l) {
        lv_point_t size;
        lv_text_get_size(&size, lv_label_get_text(l), theme::font::body(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return size.x;
    };
    lv_obj_t *amps = labels(charging.battery.left.c_str()).at(0), *out = labels(charging.battery.right.c_str()).at(0);
    const int gap = area(out).x2 + 1 - drawn(out) - (area(amps).x1 + drawn(amps));
    TEST_ASSERT_GREATER_THAN(8, gap);
    page::apply(d, s), run(50);
    d.heater.state.fault = true, d.heater.state.look = DeviceState::Look::off, d.heater.state.word = "Off";
    d.heater.state.line = "", d.heater.state.note = "Fault 14: CO exceeded";
    d.fan.stale = true, d.fan.age = "14m", d.air.stale = true, d.air.right = "14m ago";
    VanState cut;
    spaceBeam(cut, juno::starlink::State::obstructed), d.spaceBeam = makeDashboard(cut, clockMs).spaceBeam;
    d.battery.warning = "Protection: cell over-voltage", d.fridge.stale = true, d.fridge.age = "2h";
    page::apply(d, s), run(50), shot("dashboard-trouble");
    page::apply(makeDashboard(VanState{}, clockMs), s), run(50), shot("dashboard-never");
    page::apply(van(), s);
}

void test_space_beam_page() {
    lv_screen_load(beamScreen);
    constexpr int64_t now = 1798208040;  // Dec 25
    VanState v;
    spaceBeam(v, juno::starlink::State::online);
    auto show = [&](const char* name) { beampage::apply(makeSpaceBeamPage(v, clockMs, now), {}), run(50), shot(name); };
    show("beam");
    TEST_ASSERT_TRUE(says("Online") && says("25 ms") && says("37.6") && says("/ 300 GB") && says("Resets Jan 4"));
    TEST_ASSERT_TRUE(says("6h 12m") && says("3 times, 14 s") && !says("Sign-in expired"));
    v.signInEnded = true, clockMs += 3 * 3600 * 1000, v.dishAt = clockMs;
    show("beam-ended");
    TEST_ASSERT_TRUE(says("Sign-in expired") && says("3h ago") && says("37.6"));
    v.signInEnded = false, v.dish.reset(), v.dishLost = true;
    show("beam-offline");
    TEST_ASSERT_TRUE(says("Offline") && says("3h ago") && !says("25 ms") && !says("Obstructed:"));
    v = {}, v.dishLost = true;
    show("beam-never");
    TEST_ASSERT_TRUE(!says("Resets Jan 4") && !says("/ 300 GB"));
    backs = 0, tap("Space Beam");
    TEST_ASSERT_EQUAL(1, backs);
}

// ---- A finger on a graph

/// Puts the finger at a place on the screen, or moves it there.
static void fingerAt(int x, int y) { finger = {x, y}, down = true, run(40); }
/// The visible labels that end like this: a pill's time or day.
static bool someEnds(const string& tail) {
    bool found = false;
    eachShown([&](lv_obj_t* o) {
        if (!lv_obj_check_type(o, &lv_label_class)) return;
        const string s = lv_label_get_text(o);
        found |= s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
    });
    return found;
}
static void showDashboard() {
    ui::GraphTouch::clear();
    lv_screen_load(dashboardScreen);
    page::apply(van(), {}), run(50);
}

void test_a_card_turns_into_its_graph_and_back() {
    setenv("TZ", "PST8", 1), tzset();
    showDashboard();
    struct {
        const char *name, *shot;
        int x, y, right;
    } cards[] = {{"Inside", "touch-inside", 160, 150, 298},
                 {"Battery", "touch-battery", 160, 380, 295},
                 {"Solar", "touch-solar", 430, 260, 534},
                 {"Fridge", "touch-fridge", 670, 260, 772}};
    for (const auto& c : cards) {
        opened = 0;
        TEST_ASSERT_FALSE_MESSAGE(says("Now"), c.name);
        fingerAt(c.x, c.y);
        TEST_ASSERT_TRUE_MESSAGE(says("Now"), "its times show");
        TEST_ASSERT_TRUE_MESSAGE(someEnds(" AM") || someEnds(" PM"), "and the reading's");
        shot(c.shot);
        fingerAt(c.right + 60, c.y);  // past its end, off the card: still its last reading
        TEST_ASSERT_TRUE_MESSAGE(says("1:52 PM"), c.name);
        TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(c.right, area(labels("1:52 PM").at(0)).x2, "the pill stays on the card");
        lift(), run(4000);
        TEST_ASSERT_TRUE_MESSAGE(says("1:52 PM"), "stays a while");
        run(1500);
        TEST_ASSERT_FALSE_MESSAGE(says("1:52 PM") || says("Now"), "gone after 5 s");
        TEST_ASSERT_EQUAL(0, opened);
    }
    // Held still, it stays; the 5 s start when the finger lifts.
    fingerAt(670, 260), run(8000);
    TEST_ASSERT_TRUE(says("Now"));
    lift();
}

void test_a_touch_elsewhere_clears_the_graph_and_still_works() {
    showDashboard();
    fingerAt(670, 260), lift();
    TEST_ASSERT_TRUE(says("Now"));
    fingerAt(430, 260), lift();  // Solar instead: one at a time
    TEST_ASSERT_EQUAL(1, labels("Now").size());
    TEST_ASSERT_TRUE(says("Fridge") && area(labels("Now").at(0)).x2 < 560);
    opened = 0, tap("Heater");
    TEST_ASSERT_FALSE(says("Now"));
    TEST_ASSERT_EQUAL_MESSAGE(1, opened, "the tap that clears it isn't lost");
    fingerAt(430, 420), lift();  // Propane has no graph
    TEST_ASSERT_FALSE(says("Now"));
}

void test_a_card_without_readings_ignores_the_finger() {
    showDashboard();
    page::apply(makeDashboard(VanState{}, clockMs), {}), run(50);
    for (int x : {160, 430, 670}) {
        fingerAt(x, 260), lift();
        TEST_ASSERT_FALSE(says("Now"));
    }
    // The readings go while a finger is on them.
    page::apply(van(), {}), run(50), fingerAt(670, 260);
    TEST_ASSERT_TRUE(says("Now"));
    page::apply(makeDashboard(VanState{}, clockMs), {}), run(50);
    TEST_ASSERT_FALSE(says("Now"));
    lift(), showDashboard();
}

void test_a_finger_on_the_pages_graphs() {
    fanDay = {};
    for (int i = 0; i < 48; i++)
        fanDay.points.push_back(i > 25 && i < 31 ? kUnknown : i < 13 ? 0 : i < 17 ? 40 : i < 34 ? 80 : 60);
    fanDay.endsAt = heaterDay.endsAt = kNow;
    openFan(fan::Mode::manual, 6);
    fingerAt(20 + 278 * 32 / 47, 380);
    TEST_ASSERT_TRUE(says("Speed 8"));
    fingerAt(20 + 278 * 28 / 47, 380), shot("touch-fan");  // slides, into a gap
    TEST_ASSERT_TRUE(says("–") && !says("Speed 8") && someEnds(" AM"));
    lift(), run(5100);
    TEST_ASSERT_FALSE(someEnds(" AM"));

    openHeater(true);
    fingerAt(20 + 278 * 30 / 47, 380), shot("touch-heater");
    TEST_ASSERT_TRUE(someEnds(" AM"));
    lift(), expectSent({});

    lv_screen_load(beamScreen);
    VanState v;
    spaceBeam(v, juno::starlink::State::online);
    beampage::apply(makeSpaceBeamPage(v, clockMs, kNow), {}), run(50);
    const int from = area(labels("Dec 4").at(0)).x1, across = 428;
    fingerAt(from + across * 25 / 62, 260), shot("touch-beam");
    TEST_ASSERT_TRUE(says("10.1 GB") && says("Dec 16"));
    fingerAt(790, 260);
    TEST_ASSERT_TRUE_MESSAGE(says("1.2 GB") && says("Dec 25"), "the days to come: the latest one");
    v.usage.reset(), beampage::apply(makeSpaceBeamPage(v, clockMs, kNow), {}), run(50);
    TEST_ASSERT_FALSE(says("Dec 25"));
    lift();
    fanDay = {};
}

/// The most of the screen a step of a finger across a graph redraws, in pixels.
static long worstStep(int x0, int x1, int y) {
    fingerAt(x0, y);
    long worst = 0;
    for (int x = x0; x <= x1; x += 9) {
        redrawn.assign(redrawn.size(), false);
        fingerAt(x, y);
        worst = std::max(worst, long(std::count(redrawn.begin(), redrawn.end(), true)));
    }
    lift(), run(5200);
    return worst;
}
/// The hub takes about 0.24 s to redraw the whole screen (384,000 pixels), so a step has to stay near the finger.
void test_a_finger_on_a_graph_redraws_only_around_it() {
    std::vector<std::pair<const char*, long>> worst;
    showDashboard(), run(100);
    worst.push_back({"Inside", worstStep(25, 290, 150)});
    worst.push_back({"Battery", worstStep(35, 290, 380)});
    worst.push_back({"Solar", worstStep(345, 530, 260)});
    worst.push_back({"Fridge", worstStep(580, 770, 260)});
    openHeater(true), run(100);
    worst.push_back({"heater page", worstStep(25, 290, 380)});
    fanDay = heaterDay;
    openFan(fan::Mode::manual, 6), run(100);
    worst.push_back({"fan page", worstStep(25, 290, 380)});
    fanDay = {};
    lv_screen_load(beamScreen);
    VanState v;
    spaceBeam(v, juno::starlink::State::online);
    beampage::apply(makeSpaceBeamPage(v, clockMs, kNow), {}), run(100);
    worst.push_back({"Space Beam", worstStep(345, 630, 260)});
    for (const auto& [name, px] : worst) {
        const string said = string(name) + ": " + std::to_string(px) + " pixels";
        TEST_MESSAGE(said.c_str());
        TEST_ASSERT_GREATER_THAN_MESSAGE(0, px, name);  // it followed the finger
    }
    for (const auto& [name, px] : worst) TEST_ASSERT_LESS_THAN_MESSAGE(384000 / 10, px, name);
}

/// They share one buffer for their points (ui.cpp, linePoints), which is only right while LVGL copies them.
void test_graphs_drawn_together_keep_their_own_lines() {
    showDashboard(), run(100);
    lv_obj_invalidate(lv_screen_active()), run(100);
    const std::vector<uint16_t> together(std::begin(pixels), std::end(pixels));
    // Then each card by itself, in the other order: in the same one, each could draw the line before its own both times.
    const std::pair<const char*, lv_area_t> cards[] = {{"Fridge", {560, 191, 787, 324}},
                                                       {"Solar", {322, 191, 549, 324}},
                                                       {"Battery", {12, 288, 311, 469}},
                                                       {"Inside", {12, 46, 311, 277}}};
    for (const auto& [name, card] : cards) {
        for (int y = card.y1; y <= card.y2; y++) std::fill_n(pixels + y * 800 + card.x1, lv_area_get_width(&card), 0);
        lv_obj_invalidate_area(lv_screen_active(), &card), run(100);
        TEST_ASSERT_TRUE_MESSAGE(std::equal(together.begin(), together.end(), std::begin(pixels)), name);
    }
}

/// LVGL's pool is 256 KB on the hub; every page is built at startup and stays. Half of it is this Mac's wider pointers.
void test_the_pages_fit_in_lvgls_pool() {
    lv_mem_monitor_t m;
    lv_mem_monitor(&m);
    char s[80];
    snprintf(s, sizeof s, "at most %u KB used of %u", unsigned(m.max_used / 1024), unsigned(m.total_size / 1024));
    TEST_MESSAGE(s);
    TEST_ASSERT_TRUE_MESSAGE(m.max_used < m.total_size * 85 / 100, s);
}

void test_pictures() {
    for (int i = 0; i < 48; i++) heaterDay.points.push_back(int16_t(64 + 6 * std::sin(i / 7.0)));
    heaterDay.lo = 58, heaterDay.hi = 71;
    openHeater(true), shot("heater");
    openHeater(true, false), shot("heater-manual");
    openHeater(false), shot("heater-off");
    openFan(fan::Mode::manual, 6), shot("fan-manual");
    openFan(fan::Mode::automatic, 3), shot("fan-auto");
    openFan(fan::Mode::off), shot("fan-off");
    openSettings(), shot("settings");
    tap("Set as level"), run(200), shot("settings-armed"), settingspage::reset();
}

int main() {
    lv_init();
    lv_tick_set_cb([] { return clockMs; });
    lv_display_t* d = lv_display_create(800, 480);
    lv_display_set_buffers(d, pixels, nullptr, sizeof pixels, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, [](lv_display_t* disp, const lv_area_t*, uint8_t*) { lv_display_flush_ready(disp); });
    lv_display_add_event_cb(
        d,
        [](lv_event_t* e) {
            const auto* a = static_cast<const lv_area_t*>(lv_event_get_param(e));
            for (int y = a->y1; y <= a->y2; y++)
                for (int x = a->x1; x <= a->x2; x++) redrawn[y * 800 + x] = true;
        },
        LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_indev_t* in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, [](lv_indev_t*, lv_indev_data_t* data) {
        data->point = finger, data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    });
    dashboardScreen = lv_obj_create(nullptr), heaterScreen = lv_obj_create(nullptr), fanScreen = lv_obj_create(nullptr);
    page::build(dashboardScreen,
                {[] { opened++; }, [] { opened++; }, [] { opened++; }, [] { opened++; }, [] { opened++; }});
    heaterpage::build(heaterScreen, [] { backs++; });
    fanpage::build(fanScreen, [] { backs++; });

    settingsScreen = lv_obj_create(nullptr), notifyScreen = lv_obj_create(nullptr),
    levelScreen = lv_obj_create(nullptr);
    settingspage::build(settingsScreen, {[] { backs++; }, [] { opened++; }, [](int m) { sleeps.push_back(m); },
                                         [] { return levels += tiltReads, tiltReads; }});
    kinds = {{"batteryLow", "battery", "Battery", "Battery low"},
             {"batteryFault", "battery", "Battery", "Protection"},
             {"fridgeWarm", "fridge", "Fridge", "Fridge warm"},
             {"fanFault", "fan", "Fan", "Fan fault"}};
    notifypage::build(notifyScreen, [] { backs++; });
    levelpage::build(levelScreen, [] { backs++; });
    beamScreen = lv_obj_create(nullptr);
    beampage::build(beamScreen, [] { backs++; });

    UNITY_BEGIN();
    RUN_TEST(test_buttons_press_in);
    RUN_TEST(test_dashboard_cards_open);
    RUN_TEST(test_power_shows_before_the_heater_answers);
    RUN_TEST(test_power_on_keeps_manual);
    RUN_TEST(test_failure_rolls_back_with_the_reason);
    RUN_TEST(test_nothing_changed_rolls_back);
    RUN_TEST(test_what_anyone_asked_for_shows);
    RUN_TEST(test_cooling_down_still_turns_on);
    RUN_TEST(test_the_last_tap_wins);
    RUN_TEST(test_the_mode_slides_and_shows_its_controls);
    RUN_TEST(test_gear);
    RUN_TEST(test_taps_show_without_waiting_for_the_refresh);
    RUN_TEST(test_leaving_sends_the_temperature);
    RUN_TEST(test_temperature_taps_go_out_as_one);
    RUN_TEST(test_holding_repeats_to_the_end_of_the_range_and_sends_once);
    RUN_TEST(test_sliding_off_lets_go);
    RUN_TEST(test_never_heard_sends_nothing);
    RUN_TEST(test_back);
    RUN_TEST(test_fan_mode_is_instant);
    RUN_TEST(test_fan_slider_follows_and_sends_on_letting_go);
    RUN_TEST(test_fan_slider_is_dead_in_auto);
    RUN_TEST(test_fan_steps_send_on_letting_go);
    RUN_TEST(test_fan_mode_change_lets_go_of_a_held_button);
    RUN_TEST(test_fan_dead_controls_are_dimmed_and_ignore_taps);
    RUN_TEST(test_fan_leaving_forgets_a_held_step);
    RUN_TEST(test_pictures);
    RUN_TEST(test_settings_says_what_is_set);
    RUN_TEST(test_sleep_shows_at_once_and_saves_on_letting_go);
    RUN_TEST(test_level_takes_a_second_tap);
    RUN_TEST(test_level_is_forgotten_after_5s_or_on_leaving);
    RUN_TEST(test_level_without_a_reading_says_so);
    RUN_TEST(test_notification_switches);
    RUN_TEST(test_level_page);
    RUN_TEST(test_dashboard_pictures);
    RUN_TEST(test_space_beam_page);
    RUN_TEST(test_a_card_turns_into_its_graph_and_back);
    RUN_TEST(test_a_touch_elsewhere_clears_the_graph_and_still_works);
    RUN_TEST(test_a_card_without_readings_ignores_the_finger);
    RUN_TEST(test_a_finger_on_the_pages_graphs);
    RUN_TEST(test_a_finger_on_a_graph_redraws_only_around_it);
    RUN_TEST(test_graphs_drawn_together_keep_their_own_lines);
    RUN_TEST(test_the_reason_goes_once_the_heater_does_something_else);
    RUN_TEST(test_the_box_says_starting_until_the_heater_does);
    RUN_TEST(test_the_pages_fit_in_lvgls_pool);
    return UNITY_END();
}
