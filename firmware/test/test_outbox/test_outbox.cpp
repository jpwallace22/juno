// What an app is still owed over Bluetooth, and in which order (outbox.h).
#include <unity.h>

#include "outbox.h"

using namespace hub;
using What = Outbox::What;

void setUp() {}
void tearDown() {}

namespace {
Outbox::Chunks chunks(size_t n) { return Outbox::Chunks(n, {1, 2, 3}); }

/// Sends what's next whole, in one chunk, and says which it was.
std::optional<What> sendOne(Outbox& o, std::string* json = nullptr) {
    auto n = o.next();
    if (!n) return std::nullopt;
    if (json) *json = n->json;
    o.begin(n->what, chunks(1), 0);
    return o.took(0);
}
}  // namespace

void test_order() {
    Outbox o;
    o.want(What::kinds), o.want(What::day), o.want(What::settings), o.want(What::snapshot);
    o.add(What::problems, "p"), o.add(What::leveling, "l"), o.add(What::answer, "a"), o.add(What::reply, "w");
    for (const What w : {What::reply, What::answer, What::leveling, What::problems, What::snapshot, What::settings,
                         What::day, What::kinds})
        TEST_ASSERT_TRUE(sendOne(o) == w);
    TEST_ASSERT_FALSE(sendOne(o).has_value());
}

void test_ten_snapshots_become_one() {
    Outbox o;
    for (int i = 0; i < 10; i++) o.want(What::snapshot);
    std::string json = "?";
    TEST_ASSERT_TRUE(sendOne(o, &json) == What::snapshot);
    TEST_ASSERT_EQUAL_STRING("", json.c_str());  // written now, not when it was asked for
    TEST_ASSERT_FALSE(sendOne(o).has_value());
}

void test_one_due_while_its_last_is_sent_goes_again() {
    Outbox o;
    o.want(What::snapshot);
    const auto n = o.next();
    o.begin(n->what, chunks(2), 0);
    o.want(What::snapshot);
    o.took(0), o.took(0);
    TEST_ASSERT_TRUE(sendOne(o) == What::snapshot);
}

void test_no_answer_is_dropped_and_only_the_latest_leveling_is_kept() {
    Outbox o;
    o.add(What::answer, "1"), o.add(What::answer, "2"), o.add(What::answer, "3");
    o.add(What::leveling, "old"), o.add(What::leveling, "new");
    TEST_ASSERT_EQUAL(3, o.waiting(What::answer));
    std::string json;
    for (const char* want : {"1", "2", "3", "new"}) {
        TEST_ASSERT_TRUE(sendOne(o, &json).has_value());
        TEST_ASSERT_EQUAL_STRING(want, json.c_str());
    }
    TEST_ASSERT_FALSE(sendOne(o).has_value());
}

void test_a_message_that_has_begun_is_finished_first() {
    Outbox o;
    o.want(What::day);
    o.begin(o.next()->what, chunks(3), 0);
    TEST_ASSERT_FALSE(o.took(10).has_value());
    o.add(What::answer, "a");
    TEST_ASSERT_FALSE(o.next().has_value());
    TEST_ASSERT_FALSE(o.took(20).has_value());
    TEST_ASSERT_TRUE(o.took(30) == What::day);
    TEST_ASSERT_TRUE(sendOne(o) == What::answer);
    TEST_ASSERT_EQUAL(30, o.longest());
}

void test_problems_wait_until_the_last_chunk_has_gone() {
    Outbox o;
    o.add(What::problems, "1"), o.add(What::problems, "2");
    o.begin(o.next()->what, chunks(2), 0);
    TEST_ASSERT_EQUAL(2, o.waiting(What::problems));
    o.took(0);
    TEST_ASSERT_EQUAL(2, o.waiting(What::problems));
    o.took(0);
    TEST_ASSERT_EQUAL(1, o.waiting(What::problems));
    sendOne(o);
    TEST_ASSERT_EQUAL(0, o.waiting(What::problems));
}

void test_stuck_only_while_nothing_is_taken() {
    Outbox o;
    TEST_ASSERT_EQUAL(0, o.stuckFor(99'000));  // nothing to send
    o.want(What::day);
    o.begin(o.next()->what, chunks(3), 1000);
    TEST_ASSERT_EQUAL(9000, o.stuckFor(10'000));
    o.took(10'000);
    TEST_ASSERT_EQUAL(2000, o.stuckFor(12'000));
    o.unstick(15'000);
    TEST_ASSERT_EQUAL(1000, o.stuckFor(16'000));
}

void test_a_message_that_cannot_be_sent_is_not_in_the_way() {
    Outbox o;
    o.want(What::day), o.want(What::kinds);
    o.begin(o.next()->what, {}, 0);  // too big: no chunks
    TEST_ASSERT_TRUE(sendOne(o) == What::kinds);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_order);
    RUN_TEST(test_ten_snapshots_become_one);
    RUN_TEST(test_one_due_while_its_last_is_sent_goes_again);
    RUN_TEST(test_no_answer_is_dropped_and_only_the_latest_leveling_is_kept);
    RUN_TEST(test_a_message_that_has_begun_is_finished_first);
    RUN_TEST(test_problems_wait_until_the_last_chunk_has_gone);
    RUN_TEST(test_stuck_only_while_nothing_is_taken);
    RUN_TEST(test_a_message_that_cannot_be_sent_is_not_in_the_way);
    return UNITY_END();
}
