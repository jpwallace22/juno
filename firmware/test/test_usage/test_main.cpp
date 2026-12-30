// Space Beam's data usage: reading Starlink's answers, when to ask, and the page (fixtures/starlink-usage.json has the
// real answer's shape with made-up amounts).
#include <unity.h>

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#include "space_beam_page.h"
#include "starlink_account.h"

using namespace hub;
using namespace hub::usage;

void setUp() {}
void tearDown() {}

static std::string answer;
constexpr int64_t kDec4 = 1796342400, kDay_ = 86400;  // 2026-12-04 00:00 UTC

static Month month(int64_t now) {
    std::string why;
    const auto m = readMonth(answer, now, why);
    TEST_ASSERT_TRUE_MESSAGE(m.has_value(), why.c_str());
    return *m;
}

void test_this_month() {
    const Month m = month(kDec4 + 21 * kDay_ + 3600);  // the 25th
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 37.6, m.gb);      // without the 1.5 GB of low-speed data
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 300, m.limitGB);
    TEST_ASSERT_EQUAL(13, m.pct);
    TEST_ASSERT_EQUAL(22, m.days.size());  // up to today, not the days still to come
    TEST_ASSERT_EQUAL(31, m.length);
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 20.975, m.high);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.75f, m.days[8]);
    TEST_ASSERT_EQUAL_STRING("Dec 4", m.from.c_str());
    TEST_ASSERT_EQUAL_STRING("Jan 4", m.to.c_str());
    TEST_ASSERT_TRUE(m.startsAt == kDec4 && m.endsAt == kDec4 + 31 * kDay_);
}

void test_months_start_at_midnight_utc() {
    TEST_ASSERT_EQUAL_STRING("Nov 4", month(kDec4 - 1).from.c_str());
    TEST_ASSERT_EQUAL(1, month(kDec4).days.size());
}

void test_wrong_answers() {
    std::string why;
    TEST_ASSERT_FALSE(readMonth(answer, kDec4 + 60 * kDay_, why).has_value());  // no month for today
    TEST_ASSERT_FALSE(why.empty());
    TEST_ASSERT_FALSE(readMonth("<html>", kDec4, why).has_value());
    TEST_ASSERT_FALSE(readMonth("{}", kDec4, why).has_value());
    TEST_ASSERT_FALSE(readLine("{}").has_value());
    TEST_ASSERT_TRUE(readAccess("<html>").empty() && readAccess("{}").empty());
}

void test_line_and_access() {
    const auto l =
        readLine(R"({"content":{"results":[{"accountReferenceId":"ACC-1","x":{"serviceLineNumber":"SL-2"}}]}})");
    TEST_ASSERT_TRUE(l && l->account == "ACC-1" && l->line == "SL-2");
    TEST_ASSERT_EQUAL_STRING("abc", readAccess(R"({"accessToken":"abc"})").c_str());
}

void test_sign_in() {
    const char* whole = "Starlink.Com.Access.V1=chunks-2; Starlink.Com.Access.V1C1=aa=; Starlink.Com.Access.V1C2=bb";
    TEST_ASSERT_EQUAL_STRING(whole, signInFrom(std::string("x=1; Starlink.Com.Sso=no; ") + whole + "; y=2\n").c_str());
    TEST_ASSERT_EQUAL_STRING("Starlink.Com.Access.V1=zz", signInFrom("Starlink.Com.Access.V1=zz").c_str());
    TEST_ASSERT_TRUE(signInFrom("Starlink.Com.Access.V1=chunks-2; Starlink.Com.Access.V1C1=aa").empty());  // half of it
    TEST_ASSERT_TRUE(signInFrom("Starlink.Com.Sso=abc").empty() && signInFrom("hello").empty() &&
                     signInFrom("").empty());
    TEST_ASSERT_EQUAL_STRING("Starlink.Com.Access.V1=n",
                             replacement({{"a", "b"}, {"Starlink.Com.Access.V1", "n"}}).c_str());
    TEST_ASSERT_TRUE(replacement({{"Starlink.Com.Access.V1C1", "n"}}).empty());
}

void test_when_to_ask() {
    Asking a;
    Millis t = kMinute;
    TEST_ASSERT_TRUE(a.due(t, true) && !a.due(t, false));  // only while Space Beam is online
    a.answered(t);
    TEST_ASSERT_FALSE(a.due(t + 14 * kMinute, true));
    TEST_ASSERT_TRUE(a.due(t + 15 * kMinute, true));
    a.failed(t);
    TEST_ASSERT_TRUE(a.due(t + 5 * kMinute, true) && !a.ended());
    a.refused(t);
    TEST_ASSERT_TRUE(a.due(t + kMinute, true) && !a.ended());  // once could be Starlink's trouble
    a.refused(t);
    TEST_ASSERT_TRUE(a.ended() && !a.due(t + 5 * kHour, true) && a.due(t + 6 * kHour, true));
    a.failed(t);
    TEST_ASSERT_TRUE(a.ended());  // no answer says nothing about the sign-in
    a.signedIn();
    TEST_ASSERT_TRUE(!a.ended() && a.due(t, true));
}

void test_page() {
    setenv("TZ", "UTC0", 1), tzset();
    constexpr Millis now = 10 * kDay;
    constexpr int64_t epoch = kDec4 + 21 * kDay_ + 14 * 3600 + 14 * 60;
    VanState v;
    SpaceBeamPage p = makeSpaceBeamPage(v, now, epoch);
    TEST_ASSERT_TRUE(p.state.state.word == "–" && p.on == "–" && p.used == "–" && p.limit.empty() && p.days.empty());

    juno::starlink::Summary s;
    s.state = juno::starlink::State::online;
    s.latencyMs = 25, s.dishUptimeS = 6 * 3600 + 12 * 60, s.downlinkBps = 1.2e6, s.upFraction = 0.997;
    s.obstructedFraction = 0.004, s.powerNowW = 23, s.powerAvgW = 24, s.powerMinW = 19, s.powerMaxW = 31;
    s.dropouts = {{"Obstructed", 3, 14}, {"No schedule", 1, 4}};
    v.dish = s, v.dishAt = now, v.usage = month(epoch), v.usageAt = now;
    p = makeSpaceBeamPage(v, now, epoch);
    TEST_ASSERT_TRUE(p.state.state.word == "Online" && p.state.state.line == "25 ms");
    TEST_ASSERT_TRUE(p.on == "6h 12m" && p.speed == "1.2 Mbps" && p.up == "99.7%" && p.obstructed == "0.4%");
    TEST_ASSERT_TRUE(p.watts == "23" && p.wattsAvg == "avg 24 W" && p.wattsRange == "low 19, high 31 W");
    TEST_ASSERT_EQUAL_STRING("since 8:02 AM", p.since.c_str());
    TEST_ASSERT_TRUE(p.drops.size() == 2 && p.drops[0].how == "3 times, 14 s" && p.drops[1].how == "1 time, 4 s");
    TEST_ASSERT_TRUE(p.used == "37.6" && p.limit == "/ 300 GB" && p.highest == "high 21.0 GB");
    TEST_ASSERT_TRUE(p.from == "Dec 4" && p.resets == "Resets Jan 4" && !p.usageOld && p.usageAge.empty());

    // The dish off: its readings go; the data used stays, with its age.
    v.dish.reset(), v.dishLost = true, v.usageAt = now - 2 * kHour;
    p = makeSpaceBeamPage(v, now, epoch);
    TEST_ASSERT_TRUE(p.state.state.word == "Offline" && p.state.state.line.empty() && p.on == "–" && p.watts == "–");
    TEST_ASSERT_TRUE(p.drops.empty() && p.since.empty() && p.used == "37.6" && p.usageOld && p.usageAge == "2h ago");
}

int main() {
    std::ifstream f(STARLINK_USAGE_PATH);
    std::stringstream ss;
    ss << f.rdbuf();
    answer = ss.str();
    UNITY_BEGIN();
    RUN_TEST(test_this_month);
    RUN_TEST(test_months_start_at_midnight_utc);
    RUN_TEST(test_wrong_answers);
    RUN_TEST(test_line_and_access);
    RUN_TEST(test_sign_in);
    RUN_TEST(test_when_to_ask);
    RUN_TEST(test_page);
    return UNITY_END();
}
