#include "notifications_page.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "ble_link.h"
#include "problem_watch.h"
#include "settings.h"
#include "theme.h"
#include "uplink.h"
#include "uptime.h"

namespace hub::notifypage {

namespace {
using namespace theme;

// The heater page's frame (docs/DESIGN.md): the left column the dashboard's width.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kBottom = 480 - kG;
constexpr int kLeftW = 300, kRightX = kM + kLeftW + kG, kRightW = 800 - kM - kRightX;
constexpr int kTestH = 64, kRightH = kBottom - kTop - kG - kTestH;
constexpr int kGroupH = 49, kRowH = 66;
constexpr size_t kMaxGroups = 12, kMaxRows = 6;  // room to grow; the left list scrolls past 8

struct Group {
    std::string id, title;
    std::vector<problems::Entry> kinds;
};

std::function<void()> back;
ui::StatusBar bar;
lv_obj_t *list, *right, *rightTitle, *testLabel;
struct GroupButton {
    lv_obj_t *box, *dot, *title, *status;
} groupButtons[kMaxGroups];
struct Row {
    lv_obj_t *box, *name, *sw;
    std::string key;
} rows[kMaxRows];

std::vector<Group> groups;
size_t selected = 0;
Millis testNoteUntil = 0;

std::vector<Group> grouped(const std::vector<problems::Entry>& entries) {
    std::vector<Group> out;
    for (const auto& e : entries) {
        auto it = std::find_if(out.begin(), out.end(), [&](const Group& g) { return g.id == e.group; });
        if (it == out.end()) out.push_back({e.group, e.groupTitle, {e}});
        else it->kinds.push_back(e);
    }
    return out;
}

lv_obj_t* box(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

void render();

// Taps redraw at once (the screen's own refresh is once a second, too slow to answer a tap).
void onGroup(lv_event_t* e) {
    selected = size_t(uintptr_t(lv_event_get_user_data(e)));
    render();
}

void onSwitch(lv_event_t* e) {
    const Row& r = rows[size_t(uintptr_t(lv_event_get_user_data(e)))];
    settings::setNotify(r.key, lv_obj_has_state(r.sw, LV_STATE_CHECKED), "the hub screen");
    render();
}

void onTest(lv_event_t*) {
    // Through the server; while it's out of reach (Space Beam off), over Bluetooth to the phone.
    const bool sent = uplink::requestTestNotification() || ble::requestTestNotification();
    ui::text(testLabel, sent ? "Sent" : "No phone in reach");
    testNoteUntil = nowMs() + 3 * kSecond;
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBack) {
    back = std::move(onBack);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Notifications", forest(), [](lv_event_t*) { if (back) back(); });

    // Left: the devices, a column of buttons (scrolls if the catalogue outgrows it).
    list = ui::panel(scr, kM, kTop, kLeftW, kBottom - kTop);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(list, 8, 0);
    lv_obj_set_style_pad_row(list, 2, 0);
    for (size_t i = 0; i < kMaxGroups; i++) {
        GroupButton& g = groupButtons[i];
        g.box = box(list);
        lv_obj_set_size(g.box, kLeftW - 2 - 16, kGroupH);
        lv_obj_set_style_radius(g.box, size::cardRadius - 6, 0);
        lv_obj_set_style_bg_color(g.box, cardEdge(), 0);
        lv_obj_set_style_bg_opa(g.box, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(g.box, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_add_flag(g.box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(g.box, onGroup, LV_EVENT_CLICKED, (void*)uintptr_t(i));
        g.dot = box(g.box);
        lv_obj_set_size(g.dot, 10, 10);
        lv_obj_set_style_radius(g.dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(g.dot, LV_OPA_COVER, 0);
        lv_obj_align(g.dot, LV_ALIGN_LEFT_MID, 14, 0);
        g.title = ui::label(g.box, font::body(), ink(), "");
        lv_obj_align(g.title, LV_ALIGN_LEFT_MID, 36, 0);
        g.status = ui::label(g.box, font::detail(), muted(), "");
        lv_obj_align(g.status, LV_ALIGN_RIGHT_MID, -14, 0);
        lv_obj_add_flag(g.box, LV_OBJ_FLAG_HIDDEN);
    }

    // Right: the selected device's switches, then the test button.
    right = ui::panel(scr, kRightX, kTop, kRightW, kRightH);
    rightTitle = ui::label(right, font::title(), forest(), "");
    ui::onBaseline(rightTitle, 20, 28);
    for (size_t i = 0; i < kMaxRows; i++) {
        Row& r = rows[i];
        r.box = box(right);
        lv_obj_set_pos(r.box, 20, 38 + int(i) * kRowH);
        lv_obj_set_size(r.box, kRightW - 2 - 40, kRowH);
        lv_obj_set_style_border_side(r.box, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_color(r.box, cardEdge(), 0);
        lv_obj_set_style_border_width(r.box, i ? 1 : 0, 0);
        r.name = ui::label(r.box, font::body(), ink(), "");
        lv_obj_align(r.name, LV_ALIGN_LEFT_MID, 0, 0);
        r.sw = lv_switch_create(r.box);
        lv_obj_set_size(r.sw, 64, 36);
        lv_obj_align(r.sw, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_style_bg_color(r.sw, cardEdge(), LV_PART_MAIN);
        lv_obj_set_style_bg_color(r.sw, cardEdge(), LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(r.sw, forest(), LV_PART_INDICATOR | LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(r.sw, ink(), LV_PART_KNOB);
        lv_obj_add_event_cb(r.sw, onSwitch, LV_EVENT_VALUE_CHANGED, (void*)uintptr_t(i));
        lv_obj_add_flag(r.box, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_t* test = box(scr);
    lv_obj_set_pos(test, kRightX, kBottom - kTestH);
    lv_obj_set_size(test, kRightW, kTestH);
    lv_obj_set_style_radius(test, size::cardRadius, 0);
    lv_obj_set_style_bg_color(test, cardEdge(), 0);
    lv_obj_set_style_bg_opa(test, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(test, LV_OPA_70, LV_STATE_PRESSED);
    ui::pressable(test, 4);
    lv_obj_add_flag(test, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(test, onTest, LV_EVENT_CLICKED, nullptr);
    testLabel = ui::label(test, font::heading(), ink(), "Send test notification");
    lv_obj_center(testLabel);
}

void apply(const ui::Status& s) {
    bar.apply(s);
    if (testNoteUntil && nowMs() > testNoteUntil) {
        testNoteUntil = 0;
        ui::text(testLabel, "Send test notification");
    }
    render();
}

namespace {
/// The groups and the selected group's switches, from the catalogue and the settings.
void render() {
    groups = grouped(problems::entries());
    const std::set<std::string> off = settings::notifyOff();
    if (selected >= groups.size()) selected = 0;

    for (size_t i = 0; i < kMaxGroups; i++) {
        GroupButton& b = groupButtons[i];
        ui::shown(b.box, i < groups.size());
        if (i >= groups.size()) continue;
        const Group& g = groups[i];
        size_t on = 0;
        for (const auto& k : g.kinds) on += !off.count(k.key);
        char status[16];
        if (on == g.kinds.size()) snprintf(status, sizeof status, "All on");
        else snprintf(status, sizeof status, "%u of %u", unsigned(on), unsigned(g.kinds.size()));
        ui::text(b.title, g.title);
        ui::text(b.status, status);
        ui::bgColour(b.dot, ui::deviceColour(g.id));
        const lv_opa_t opa = i == selected ? LV_OPA_COVER : LV_OPA_TRANSP;
        if (lv_obj_get_style_bg_opa(b.box, LV_PART_MAIN) != opa) lv_obj_set_style_bg_opa(b.box, opa, 0);
    }

    if (groups.empty()) return;
    const Group& g = groups[selected];
    std::string title = g.title;
    for (char& c : title) c = char(toupper(c));
    ui::text(rightTitle, title);
    ui::textColour(rightTitle, ui::deviceColour(g.id));
    for (size_t i = 0; i < kMaxRows; i++) {
        Row& r = rows[i];
        ui::shown(r.box, i < g.kinds.size());
        if (i >= g.kinds.size()) continue;
        r.key = g.kinds[i].key;
        ui::text(r.name, g.kinds[i].name);
        const bool on = !off.count(r.key);
        if (on != lv_obj_has_state(r.sw, LV_STATE_CHECKED)) {
            if (on) lv_obj_add_state(r.sw, LV_STATE_CHECKED);
            else lv_obj_clear_state(r.sw, LV_STATE_CHECKED);
        }
    }
}
}  // namespace

}  // namespace hub::notifypage
