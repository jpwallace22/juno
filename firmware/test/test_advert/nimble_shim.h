#pragma once
/* Stands in, on the Mac, for the three NimBLE headers that need the chip: its generated settings
 * (syscfg.h), its operating system (os.h) and its private header (ble_hs_priv.h). */
#define H_SYSCFG_
#define _OS_H
#define H_BLE_HS_PRIV_
#define MYNEWT_VAL(x)                         MYNEWT_VAL_##x
#define MYNEWT_VAL_ENC_ADV_DATA               0
#define MYNEWT_VAL_BLE_MULTI_ADV_INSTANCES    0
#define MYNEWT_VAL_BLE_LL_CFG_FEAT_LL_PRIVACY 0
#define MYNEWT_VAL_BLE_LL_CFG_FEAT_LL_EXT_ADV 0
#define NIMBLE_BLE_ADVERTISE                  1
#include <errno.h>
#include <stdint.h>
#include <string.h>
struct os_mbuf;
/* Values from host/ble_hs.h and nimble/hci_common.h. */
#define BLE_HS_EAGAIN            1
#define BLE_HS_EINVAL            3
#define BLE_HS_EMSGSIZE          4
#define BLE_HS_ENOENT            5
#define BLE_HS_ENOTSUP           8
#define BLE_HS_EBADDATA          10
#define BLE_HCI_MAX_ADV_DATA_LEN 31
#define BLE_HS_DBG_ASSERT(x)     ((void)(x))
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
/* Byte order helpers: the Mac and the hub are both little-endian. */
#define htole16(x) (x)
#define htole32(x) (x)
#define le16toh(x) (x)
#define le32toh(x) (x)
static inline uint16_t get_le16(const void* b) {
    uint16_t v;
    memcpy(&v, b, 2);
    return v;
}
static inline uint32_t get_le32(const void* b) {
    uint32_t v;
    memcpy(&v, b, 4);
    return v;
}
static inline void put_le16(void* b, uint16_t x) { memcpy(b, &x, 2); }
static inline void put_le32(void* b, uint32_t x) { memcpy(b, &x, 4); }
#include "nimble/nimble/host/include/host/ble_uuid.h"
int ble_uuid_flat(const ble_uuid_t* uuid, void* dst);
int ble_uuid_to_mbuf(const ble_uuid_t* uuid, struct os_mbuf* om);
int os_mbuf_append(struct os_mbuf* om, const void* data, uint16_t len);
int ble_hs_hci_util_read_adv_tx_pwr(int8_t* out);
