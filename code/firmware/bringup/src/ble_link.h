/* The BLE connection to the phone or Mac, for commands that talk to it directly (rec read).
 * Implemented in checks/ble.c.
 */
#ifndef BLE_LINK_H
#define BLE_LINK_H

#include <stddef.h>

struct bt_conn;

/* The current connection with a new reference (release it with bt_conn_unref), or NULL. */
struct bt_conn *ble_link_conn(void);

/* The link it got, e.g. "2M, MTU 247, 15 ms". snprintf semantics; -ENOTCONN when there is no
 * connection.
 */
int ble_link_describe(char *out, size_t cap);

#endif
