// The hub must stay findable after a failed connection (2026-12-21: the phone and watch couldn't find it).
//
// When a phone drops before its connection is set up, NimBLE (ble_gap_slave_adv_reattempt) rebuilds the
// broadcast from its own saved copy: the last ble_gap_adv_set_fields. These tests encode what the hub saves
// there with the library's real encoder, as that retry does.
#include <unity.h>

#include <cstring>
#include <string>

extern "C" {
#include "nimble_shim.h"
#include "nimble/nimble/host/include/host/ble_hs_adv.h"
int ble_hs_adv_set_fields(const struct ble_hs_adv_fields* f, uint8_t* dst, uint8_t* len, uint8_t max);
}
#include "../../src/ble_advert.h"

void setUp() {}
void tearDown() {}

// On air: flags (general discoverable, no classic Bluetooth), then the complete list of 128-bit services,
// Juno's, low byte first. 21 of the 31 bytes; the name goes in the scan response.
static const uint8_t kExpected[] = {0x02, 0x01, 0x06, 0x11, 0x07, 0x07, 0x6a, 0x42, 0x4a, 0x94, 0x30,
                                    0x87, 0x97, 0x86, 0x45, 0x1d, 0x0e, 0x01, 0x00, 0x2d, 0x7b};

// The library's saved copy: the struct's bytes, taken when the hub starts and used hours later.
static ble_hs_adv_fields saved;
static void save() {
    const ble_hs_adv_fields f = hub::advert::fields();
    std::memcpy(&saved, &f, sizeof saved);
}
static void overwriteStack() {  // anything the saved copy points to must not have lived there
    volatile uint8_t junk[2048];
    for (auto& b : junk) b = 0xA5;
}

void test_retry_still_broadcasts_junos_service() {
    save();
    overwriteStack();
    uint8_t packet[31];
    uint8_t len = 0;
    TEST_ASSERT_EQUAL(0, ble_hs_adv_set_fields(&saved, packet, &len, sizeof packet));
    TEST_ASSERT_EQUAL_MESSAGE(sizeof kExpected, len, "packet length after the retry (0: nothing for Juno to find)");
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kExpected, packet, sizeof kExpected);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_retry_still_broadcasts_junos_service);
    return UNITY_END();
}
