#pragma once
// What the hub broadcasts over Bluetooth so Juno can find it. No chip code: tested on the Mac against the
// Bluetooth library's own encoder (test_advert).
#include "nimble/nimble/host/include/host/ble_hs_adv.h"

namespace hub::advert {

/// Juno's service: what the phone and watch search for (docs/MESSAGES.md, "Over Bluetooth").
constexpr const char* kService = "7b2d0001-0e1d-4586-9787-30944a426a07";

/// "7b2d0001-…" as the library stores it: 16 bytes, lowest first.
constexpr ble_uuid128_t parse(const char* s) {
    ble_uuid128_t u{};
    u.u.type = BLE_UUID_TYPE_128;
    auto nibble = [](char c) -> uint8_t { return uint8_t(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10); };
    int at = 15;
    for (; *s && at >= 0; s += 2, at--) {
        if (*s == '-') s++;
        u.value[at] = uint8_t(nibble(s[0]) << 4 | nibble(s[1]));
    }
    return u;
}
/// Kept for the whole run: the library's saved copy points at it.
inline constexpr ble_uuid128_t kServiceId = parse(kService);

/// The broadcast: discoverable, and Juno's service. ble_link gives it to ble_gap_adv_set_fields, whose
/// saved copy is what the library rebuilds the broadcast from when a phone drops before its connection is
/// set up (ble_gap_slave_adv_reattempt). Without it that copy is empty, and the hub goes on air with only
/// its name: no phone or watch can find it until it restarts (2026-12-21).
inline ble_hs_adv_fields fields() {
    ble_hs_adv_fields f{};
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.uuids128 = &kServiceId;
    f.num_uuids128 = 1;
    f.uuids128_is_complete = 1;
    return f;
}

}  // namespace hub::advert
