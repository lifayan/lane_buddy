/* BLE advertising name rule. Plain C, no Zephyr headers. */
#ifndef BLE_NAME_H
#define BLE_NAME_H

#include <stddef.h>
#include <stdint.h>

/* "<prefix>-XXXX" from the last 4 hex digits of the address. addr is little-endian
 * (addr[0] is the least significant byte), as Zephyr stores bt_addr_t. snprintf semantics.
 */
int ble_name_format(char *out, size_t len, const char *prefix, const uint8_t addr[6]);

#endif
