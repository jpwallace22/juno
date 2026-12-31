// The forecast the iPhone gives the hub: what's believed, what survives a restart, and what taking one costs in memory.
#include <unity.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <vector>

#include "forecast.h"
#include "framing.h"
#include "../signed_in.h"

// What plain allocations hold, and the most they ever held: on the hub that's internal RAM.
static std::atomic<long long> held{0}, most{0};
static void* counted(size_t n) {
    auto* p = static_cast<size_t*>(std::malloc(n + 16));
    if (!p) throw std::bad_alloc();
    p[0] = n;
    held += static_cast<long long>(n);
    if (held > most) most = held.load();
    return reinterpret_cast<char*>(p) + 16;
}
static void release(void* q) {
    if (!q) return;
    auto* p = reinterpret_cast<size_t*>(static_cast<char*>(q) - 16);
    held -= static_cast<long long>(p[0]);
    std::free(p);
}
void* operator new(size_t n) { return counted(n); }
void* operator new[](size_t n) { return counted(n); }
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, size_t) noexcept { release(p); }
void operator delete[](void* p, size_t) noexcept { release(p); }

using namespace hub;

void setUp() {}
void tearDown() {}

static JsonDocument example() {
    std::ifstream f("test/fixtures/insights.json");
    JsonDocument all, d;
    TEST_ASSERT_FALSE(deserializeJson(all, f));
    d.set(all["weather"]);
    return d;
}
static std::unique_ptr<Forecast> read(const JsonDocument& d) {
    std::string why;
    auto f = Forecast::read(d.as<JsonObjectConst>(), why);
    TEST_ASSERT_EQUAL(!f, !why.empty());
    return f;
}

void test_the_example_by_the_hour() {
    const auto d = example();
    const auto f = read(d);
    TEST_ASSERT_TRUE(f != nullptr);
    const int64_t from = d["from"];
    const size_t n = d["cloud"].size();
    TEST_ASSERT_EQUAL(n, f->hours());
    TEST_ASSERT_EQUAL_UINT32(d["got"].as<uint32_t>(), f->got());
    for (size_t i = 0; i < n; i++)
        for (int s : {0, 1800, 3599}) {
            const auto h = f->at(from + int64_t(i) * 3600 + s);
            TEST_ASSERT_TRUE(h.ok);
            TEST_ASSERT_EQUAL(d["cloud"][i].as<int>(), h.cloud);
            TEST_ASSERT_FLOAT_WITHIN(0.001f, d["sun"][i].as<float>() / 100, h.sun);
        }
    TEST_ASSERT_FALSE(f->at(from - 1).ok);
    TEST_ASSERT_FALSE(f->at(from + int64_t(n) * 3600).ok);  // no guess past its end
    TEST_ASSERT_EQUAL(n, f->hoursLeft(from));
    TEST_ASSERT_EQUAL(n, f->hoursLeft(from - 7200));
    TEST_ASSERT_EQUAL(1, f->hoursLeft(from + int64_t(n - 1) * 3600));
    TEST_ASSERT_EQUAL(0, f->hoursLeft(from + int64_t(n + 50) * 3600));
}

void test_what_isnt_a_forecast_is_refused_whole() {
    auto d = example();
    d["cloud"].add(50);  // one more than the sun has
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d["cloud"][3] = 101;
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d["sun"][3] = -1;
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d["sun"][3] = nullptr;
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d["sun"][3] = "7";
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d["from"] = 0;
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d.remove("got");
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d.remove("sun");
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example(), d["cloud"].to<JsonArray>(), d["sun"].to<JsonArray>();
    TEST_ASSERT_TRUE(read(d) == nullptr);
    d = example();
    while (d["cloud"].size() <= Forecast::kMost) d["cloud"].add(1), d["sun"].add(1);
    while (d["sun"].size() < d["cloud"].size()) d["sun"].add(1);
    TEST_ASSERT_TRUE(read(d) == nullptr);
}

void test_saved_and_back() {
    const auto d = example();
    const auto f = read(d);
    std::vector<uint8_t> flash(sizeof(Forecast));
    std::memcpy(flash.data(), f.get(), flash.size());
    const auto back = Forecast::load(flash.data(), flash.size());
    TEST_ASSERT_TRUE(back != nullptr);
    const int64_t noon = d["from"].as<int64_t>() + 5 * 3600;
    TEST_ASSERT_TRUE(back->at(noon).ok && back->at(noon).cloud == f->at(noon).cloud &&
                     back->at(noon).sun == f->at(noon).sun);
    TEST_ASSERT_EQUAL_UINT32(f->got(), back->got());

    TEST_ASSERT_TRUE(Forecast::load(flash.data(), 0) == nullptr);  // none saved
    TEST_ASSERT_TRUE(Forecast::load(flash.data(), flash.size() - 1) == nullptr);
    auto other = flash;
    other[0] ^= 0x40;  // another version
    TEST_ASSERT_TRUE(Forecast::load(other.data(), other.size()) == nullptr);
    std::vector<uint8_t> blank(sizeof(Forecast), 0xFF);
    TEST_ASSERT_TRUE(Forecast::load(blank.data(), blank.size()) == nullptr);
}

void test_flash_waits_for_presses_and_leaves_the_settings_room() {
    TEST_ASSERT_TRUE(saving(true, 500, sizeof(Forecast)) == Saving::wait);
    TEST_ASSERT_TRUE(saving(false, 500, sizeof(Forecast)) == Saving::now);
    const size_t reserve = kFlashKeepFree / kFlashEntry;
    TEST_ASSERT_TRUE(saving(false, reserve, sizeof(Forecast)) == Saving::noRoom);
    TEST_ASSERT_TRUE(saving(false, reserve + 25, sizeof(Forecast)) == Saving::now);  // about 600 bytes on top
}

/// Its JSON goes elsewhere (PSRAM on the hub); everything else is counted.
struct Elsewhere : ArduinoJson::Allocator {
    void* allocate(size_t n) override { return std::malloc(n); }
    void deallocate(void* p) override { std::free(p); }
    void* reallocate(void* p, size_t n) override { return std::realloc(p, n); }
};

void test_ten_days_arrive_in_under_5_KB_of_internal_ram() {
    static Elsewhere psram;
    LinkSession s(kKey, &psram);
    App app;
    signIn(s, app, R"({"t":"hello","client":"phone","n":"0123456789abcdef0123456789abcdef"})");
    std::string text;
    {
        auto d = example();
        d["cloud"].to<JsonArray>(), d["sun"].to<JsonArray>();
        for (size_t i = 0; i < Forecast::kMost; i++) d["cloud"].add(100), d["sun"].add(88);  // the longest there can be
        serializeJson(d, text);
    }
    const auto chunks = framing::split(1, app.sealed(text), 512);
    printf("240 hours: %u bytes in %u writes\n", unsigned(text.size()), unsigned(chunks.size()));
    TEST_ASSERT_TRUE(chunks.size() <= 5);

    framing::Reassembler rx;
    const long long before = held;
    most = before;
    {
        std::string whole;
        for (const auto& c : chunks) rx.add(c.data(), c.size(), whole);
        const auto r = s.onMessage(whole);
        TEST_ASSERT_TRUE(r.weather != nullptr);
        TEST_ASSERT_EQUAL(Forecast::kMost, r.weather->hours());
    }
    const long long peak = most - before;
    printf("at most %lld bytes while it arrives, %lld after\n", peak, held.load() - before);
    TEST_ASSERT_TRUE(peak < 5 * 1024);
}

void test_only_an_app_thats_signed_in() {
    std::string text;
    serializeJson(example(), text);
    LinkSession s(kKey);
    TEST_ASSERT_TRUE(s.onMessage(text).weather == nullptr);
    App app;
    signIn(s, app, R"({"t":"hello","client":"phone","n":"0123456789abcdef0123456789abcdef"})");
    TEST_ASSERT_TRUE(s.onMessage(text).weather == nullptr);  // not sealed
    const auto r = s.onMessage(app.sealed(text));
    TEST_ASSERT_TRUE(r.weather != nullptr);
    TEST_ASSERT_TRUE(r.settings.empty() && !r.runCommand && !r.weatherPast);
    auto gone = example();
    gone["past"] = true;
    text.clear(), serializeJson(gone, text);
    TEST_ASSERT_TRUE(s.onMessage(app.sealed(text)).weatherPast);
    const auto bad = s.onMessage(app.sealed(R"({"t":"weather","from":1,"got":2,"cloud":[5],"sun":[5]})"));
    TEST_ASSERT_TRUE(bad.weather == nullptr);
    TEST_ASSERT_EQUAL_STRING("weather refused: a time that can't be", bad.note.c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_example_by_the_hour);
    RUN_TEST(test_what_isnt_a_forecast_is_refused_whole);
    RUN_TEST(test_saved_and_back);
    RUN_TEST(test_flash_waits_for_presses_and_leaves_the_settings_room);
    RUN_TEST(test_ten_days_arrive_in_under_5_KB_of_internal_ram);
    RUN_TEST(test_only_an_app_thats_signed_in);
    return UNITY_END();
}
