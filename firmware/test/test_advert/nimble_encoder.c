/* The Bluetooth library's own advertising-packet encoder (NimBLE ble_hs_adv.c, the file the hub runs),
 * built for the Mac. Only what needs the chip is replaced: the generated settings, and the library's
 * private header (FreeRTOS, the radio). Nothing here is Juno's. */
#include "nimble_shim.h"

#include "nimble/nimble/host/src/ble_hs_adv.c"

/* ble_uuid.c's ble_uuid_flat for the one kind Juno uses: the 16 bytes as stored. */
int ble_uuid_flat(const ble_uuid_t *uuid, void *dst) {
    if (uuid->type != BLE_UUID_TYPE_128) return BLE_HS_EINVAL;
    memcpy(dst, ((const ble_uuid128_t *)uuid)->value, 16);
    return 0;
}
/* Used by the encoder only for fields Juno never sets. */
int ble_uuid_to_mbuf(const ble_uuid_t *uuid, struct os_mbuf *om) { (void)uuid, (void)om; return BLE_HS_EINVAL; }
int ble_uuid_init_from_buf(ble_uuid_any_t *uuid, const void *buf, size_t len) { (void)uuid, (void)buf, (void)len; return BLE_HS_EINVAL; }
int os_mbuf_append(struct os_mbuf *om, const void *data, uint16_t len) { (void)om, (void)data, (void)len; return BLE_HS_EINVAL; }
int ble_hs_hci_util_read_adv_tx_pwr(int8_t *out) { (void)out; return BLE_HS_EINVAL; }
