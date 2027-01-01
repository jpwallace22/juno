// The board must stay findable after a failed connection, as the hub must (firmware/test/test_advert): the
// library rebuilds the broadcast from its saved copy, encoded here with its own encoder.
#include <unity.h>

#include <algorithm>  // the standard ones first: the shim defines min
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "../../../firmware/test/test_advert/nimble_shim.h"
#include "nimble/nimble/host/include/host/ble_hs_adv.h"
int ble_hs_adv_set_fields(const struct ble_hs_adv_fields* f, uint8_t* dst, uint8_t* len, uint8_t max);
}
#include "../../src/broadcast.h"

void setUp() {}
void tearDown() {}

static ble_hs_adv_fields saved;
static void save(const fanlink::Report& r) {
    broadcast::data = fanlink::broadcast(r);
    const ble_hs_adv_fields f = broadcast::fields();
    std::memcpy(&saved, &f, sizeof saved);
}
static void overwriteStack() {  // anything the saved copy points to must not have lived there
    volatile uint8_t junk[2048];
    for (auto& b : junk) b = 0xA5;
}

void test_the_report_is_on_air_and_survives_a_retry() {
    fanlink::Report r;
    r.millivolts = 13256, r.shunt = -1234, r.boot = 0xA1B2C3D4, r.lastPress = 258, r.autoLight = r.sensor = true;
    save(r);
    overwriteStack();
    uint8_t packet[31];
    uint8_t len = 0;
    TEST_ASSERT_EQUAL(0, ble_hs_adv_set_fields(&saved, packet, &len, sizeof packet));
    // Flags, then manufacturer data: 23 of the 31 bytes. The name and service go in the scan response.
    const uint8_t head[] = {0x02, 0x01, 0x06, 0x13, 0xFF};
    TEST_ASSERT_EQUAL(sizeof head + fanlink::kBroadcastSize, len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(head, packet, sizeof head);
    TEST_ASSERT_TRUE(fanlink::readBroadcast(packet + sizeof head, len - sizeof head) == r);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_the_report_is_on_air_and_survives_a_retry);
    return UNITY_END();
}
