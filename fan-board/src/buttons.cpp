#include "buttons.h"

#include <esp_timer.h>

namespace buttons {

namespace {
using board::Button;

// VanTurtle's custom firmware specification; high presses. Beep (5) isn't used.
constexpr uint8_t kPins[][2] = {
    {board::kPower, 3}, {board::kFaster, 4}, {board::kSlower, 6}, {board::kDirection, 0}, {board::kAuto, 1}};
constexpr uint8_t kBeep = 5;
constexpr struct {
    const char* name{};
    Button b;
} kNames[] = {{"power", Button::power},    {"faster", Button::faster},
              {"slower", Button::slower},  {"direction", Button::direction},
              {"auto", Button::automatic}, {"hold", Button::hold},
              {"lid", Button::lid}};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
board::Presser presser;
esp_timer_handle_t timer;

/// Sets the pins as the presser says, and the timer for when it next has something to do.
void apply() {
    portENTER_CRITICAL(&mux);
    const uint32_t now = millis();
    const uint8_t held = presser.tick(now);
    for (const auto& [bit, pin] : kPins) digitalWrite(pin, held & bit ? HIGH : LOW);
    const auto due = presser.due(now);
    portEXIT_CRITICAL(&mux);
    digitalWrite(kLight, held ? LOW : HIGH);
    esp_timer_stop(timer);
    if (due) esp_timer_start_once(timer, std::max<uint32_t>(*due, 1) * 1000);
}

// ---- Timing the pins themselves (the self-test)

volatile int64_t rose[8], fell[8];
template <int Pin>
void IRAM_ATTR edge() {
    const int64_t now = esp_timer_get_time();
    if (digitalRead(Pin)) rose[Pin] = now;
    else fell[Pin] = now;
}
void watch(bool on) {
    for (int i = 0; i < 8; i++) {
        rose[i] = 0;
        fell[i] = 0;
    }
    void (*const each[])() = {edge<3>, edge<4>, edge<6>, edge<0>, edge<1>};
    for (int i = 0; i < 5; i++) {
        if (on) attachInterrupt(kPins[i][1], each[i], CHANGE);
        else detachInterrupt(kPins[i][1]);
    }
}
uint32_t next() { return lastDone() + 1; }

/// "pin 4 held 150.0 ms", for each pin that moved.
void say(Print& to, const char* name) {
    to.printf("  %-10s", name);
    for (const auto& [bit, pin] : kPins) {
        if (!rose[pin]) continue;
        if (fell[pin] > rose[pin]) to.printf("  pin %u held %.1f ms", pin, (fell[pin] - rose[pin]) / 1000.0);
        else to.printf("  pin %u STILL HELD", pin);
    }
    to.printf("\n");
}
}  // namespace

void begin() {
    for (const auto& [bit, pin] : kPins) digitalWrite(pin, LOW), pinMode(pin, OUTPUT), digitalWrite(pin, LOW);
    digitalWrite(kBeep, LOW), pinMode(kBeep, OUTPUT), digitalWrite(kBeep, LOW);
    const esp_timer_create_args_t args = {.callback = [](void*) { apply(); },
                                          .arg = nullptr,
                                          .dispatch_method = ESP_TIMER_TASK,
                                          .name = "buttons",
                                          .skip_unhandled_events = false};
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
}

board::Answer press(uint32_t number, Button b) {
    portENTER_CRITICAL(&mux);
    const board::Answer a = presser.press(number, b, millis());
    portEXIT_CRITICAL(&mux);
    if (a == board::Answer::pressing) apply();
    return a;
}

void set(const board::Timing& t) {
    portENTER_CRITICAL(&mux);
    presser.set(t);
    portEXIT_CRITICAL(&mux);
}

uint32_t lastDone() {
    portENTER_CRITICAL(&mux);
    const uint32_t n = presser.lastDone();
    portEXIT_CRITICAL(&mux);
    return n;
}

bool busy() {
    portENTER_CRITICAL(&mux);
    const bool b = presser.busy();
    portEXIT_CRITICAL(&mux);
    return b;
}

const char* pressNamed(const char* name) {
    for (const auto& n : kNames)
        if (!strcmp(n.name, name)) {
            switch (press(next(), n.b)) {
                case board::Answer::pressing: return "pressing";
                case board::Answer::busy: return "busy";
                default: return "refused";
            }
        }
    return "no such button";
}

void selfTest(Print& to) {
    to.printf("self-test: each button, timed at its pin\n");
    for (const auto& n : kNames) {
        watch(true);
        press(next(), n.b);
        while (busy()) delay(1);
        delay(20);
        say(to, n.name);
        watch(false);
    }
    // Ten in a row, each asked for the moment the last is done.
    watch(true);
    double shortest = 1e9, longest = 0, least = 1e9;
    int64_t from = 0, last = 0;
    for (int i = 0; i < 10; i++) {
        const uint32_t n = next();
        press(n, Button::faster);
        while (lastDone() != n) delay(1);
        delay(2);
        const double held = (fell[4] - rose[4]) / 1000.0;
        shortest = std::min(shortest, held), longest = std::max(longest, held);
        if (last) least = std::min(least, (rose[4] - last) / 1000.0);
        else from = rose[4];
        last = fell[4];
    }
    watch(false);
    to.printf("  ten in a row: %.2f s; held %.1f to %.1f ms, at least %.1f ms between\n", (last - from) / 1e6, shortest,
              longest, least);
    bool released = true;
    for (const auto& [bit, pin] : kPins) released = released && !digitalRead(pin);
    to.printf("self-test: %s\n", released ? "all released" : "A BUTTON IS STILL HELD");
}

void freezeTest(Print& to, bool hard) {
    while (busy()) delay(1);
    to.printf("freezing%s in the middle of a press\n", hard ? " hard" : "");
    to.flush();
    watch(true);
    press(next(), hard ? Button::hold : Button::faster);
    if (hard) {
        portDISABLE_INTERRUPTS();
        while (true) {}
    }
    const int64_t start = esp_timer_get_time();
    while (esp_timer_get_time() - start < 2'000'000) {}  // never yields, never comes back to loop()
    say(to, "faster");
    to.printf("staying frozen: the watchdog should restart the board\n");
    to.flush();
    while (true) {}
}

}  // namespace buttons
