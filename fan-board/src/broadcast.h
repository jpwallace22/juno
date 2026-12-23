#pragma once
// What the board broadcasts. No chip code: tested on the Mac against the Bluetooth library's own encoder
// (test/test_broadcast).
#include "fanlink.h"
#include "nimble/nimble/host/include/host/ble_hs_adv.h"

namespace broadcast {

/// Kept for the whole run: the library's saved copy points at it.
inline fanlink::Broadcast data;

/// The broadcast: discoverable, and the report. hublink.cpp gives it to ble_gap_adv_set_fields, whose saved
/// copy is what the library rebuilds the broadcast from when a connection fails halfway. Left empty, that
/// made the hub impossible to find on 2026-12-21 (firmware/src/ble_advert.h).
inline ble_hs_adv_fields fields() {
    ble_hs_adv_fields f{};
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.mfg_data = data.data();
    f.mfg_data_len = data.size();
    return f;
}

}  // namespace broadcast
