/* BLE check: the radio starts and advertises as <prefix>-XXXX, connectable, with the `test`
 * shell reachable over the Nordic UART Service (NUS). After a phone disconnects the board
 * advertises again, so it can always be found. On each connection it asks for a faster link
 * (CONFIG_BRINGUP_BLE_LINK_TUNING) and keeps track of the link it got (ble_link.h).
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/ring_buffer.h>

#include <bluetooth/services/nus.h>
#include <shell/shell_bt_nus.h>

#include "ble_link.h"
#include "ble_name.h"
#include "checks.h"

static bool advertising;
static bool nus_ready;
static struct bt_conn *current_conn;
/* The link of current_conn: BT_GAP_LE_PHY_* (transmit side) and interval in 1.25 ms units. */
static uint8_t link_phy;
static uint16_t link_interval;
static char name[24];
static struct bt_data ad[2];

static const struct bt_data sd[] = {
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NUS_VAL),
};

static int adv_start(void)
{
	int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_2, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

	if (err == 0 || err == -EALREADY) {
		advertising = true;
		return 0;
	}
	return err;
}

static void adv_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (adv_start() != 0) {
		printk("ble: advertising restart failed\n");
	}
}

static K_WORK_DEFINE(adv_work, adv_work_handler);

/* Best effort: when the central refuses, the link stays as it was, only slower. */
static void request_fast_link(struct bt_conn *conn)
{
	(void)bt_conn_le_phy_update(conn, BT_CONN_LE_PHY_PARAM_2M);
	(void)bt_conn_le_data_len_update(conn, BT_LE_DATA_LEN_PARAM_MAX);
	/* 7.5-15 ms, sent by the host when its connection-parameter timer runs out (5 s). */
	(void)bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(6, 12, 0, 400));
}

/* The SDK's NUS shell transport (shell_bt_nus.c); its header doesn't declare it. */
extern struct shell_transport shell_transport_bt_nus;

/* The Bluetooth host drops the "sent" callback of a notification still in flight when the link
 * goes, and the transport only clears tx_busy and wakes the shell from that callback. Without
 * this, a disconnect in the middle of a reply leaves the shell thread waiting forever, and no
 * later connection gets an answer until a reset. Call after shell_bt_nus_disable(): with no
 * connection the transport discards the rest of the reply.
 */
static void nus_shell_release(void)
{
	const struct shell_bt_nus *nus = shell_transport_bt_nus.ctx;

	atomic_set(&nus->ctrl_blk->tx_busy, 0);
	if (nus->ctrl_blk->handler != NULL) {
		nus->ctrl_blk->handler(SHELL_TRANSPORT_EVT_TX_RDY, nus->ctrl_blk->context);
	}
}

/* Drops what the last connection left unsent. Call before shell_bt_nus_enable(): until then the
 * transport doesn't touch the buffer.
 */
static void nus_shell_drop_unsent(void)
{
	const struct shell_bt_nus *nus = shell_transport_bt_nus.ctx;

	ring_buf_reset(nus->tx_ringbuf);
}

static void connected(struct bt_conn *conn, uint8_t err)
{
	struct bt_conn_info info;

	if (err != 0) {
		return;
	}
	/* Connectable advertising stops when a central connects. */
	advertising = false;
	link_phy = BT_GAP_LE_PHY_1M;
	link_interval = 0;
	if (bt_conn_get_info(conn, &info) == 0) {
		link_phy = info.le.phy->tx_phy;
		link_interval = (uint16_t)(info.le.interval_us / 1250);
	}
	current_conn = bt_conn_ref(conn);
	nus_shell_drop_unsent();
	shell_bt_nus_enable(conn);
	if (IS_ENABLED(CONFIG_BRINGUP_BLE_LINK_TUNING)) {
		request_fast_link(conn);
	}
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(reason);
	shell_bt_nus_disable();
	nus_shell_release();
	if (current_conn != NULL) {
		bt_conn_unref(current_conn);
		current_conn = NULL;
	}
}

static void le_param_updated(struct bt_conn *conn, uint16_t interval, uint16_t latency,
			     uint16_t timeout)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(latency);
	ARG_UNUSED(timeout);
	link_interval = interval;
}

static void le_phy_updated(struct bt_conn *conn, struct bt_conn_le_phy_info *param)
{
	ARG_UNUSED(conn);
	link_phy = param->tx_phy;
}

/* The connection object is free again: advertising can restart. */
static void recycled(void)
{
	if (name[0] != '\0') {
		k_work_submit(&adv_work);
	}
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
	.connected = connected,
	.disconnected = disconnected,
	.recycled = recycled,
	.le_param_updated = le_param_updated,
	.le_phy_updated = le_phy_updated,
};

struct bt_conn *ble_link_conn(void)
{
	struct bt_conn *conn = current_conn;

	/* NULL as well when the connection is being torn down (its count already 0). */
	return conn != NULL ? bt_conn_ref(conn) : NULL;
}

int ble_link_describe(char *out, size_t cap)
{
	struct bt_conn *conn = ble_link_conn();
	const char *phy;
	unsigned int us = link_interval * 1250u;
	int n;

	if (conn == NULL) {
		return -ENOTCONN;
	}
	switch (link_phy) {
	case BT_GAP_LE_PHY_2M:
		phy = "2M";
		break;
	case BT_GAP_LE_PHY_CODED:
		phy = "coded";
		break;
	default:
		phy = "1M";
		break;
	}
	if (us % 1000 == 0) {
		n = snprintf(out, cap, "%s, MTU %u, %u ms", phy, bt_gatt_get_mtu(conn), us / 1000);
	} else if (us % 100 == 0) {
		n = snprintf(out, cap, "%s, MTU %u, %u.%u ms", phy, bt_gatt_get_mtu(conn), us / 1000,
			     us % 1000 / 100);
	} else {
		n = snprintf(out, cap, "%s, MTU %u, %u.%02u ms", phy, bt_gatt_get_mtu(conn),
			     us / 1000, us % 1000 / 10);
	}
	bt_conn_unref(conn);
	return n;
}

bool check_ble_present(void)
{
	return IS_ENABLED(CONFIG_BT);
}

enum check_result check_ble_run(char *detail, size_t len)
{
	bt_addr_le_t id = {0};
	size_t count = 1;
	int err;

	if (current_conn != NULL) {
		snprintf(detail, len, "connected, advertising paused");
		return CHECK_PASS;
	}
	if (advertising) {
		snprintf(detail, len, "advertising as %s", name);
		return CHECK_PASS;
	}

	if (!bt_is_ready()) {
		err = bt_enable(NULL);
		if (err == -EALREADY) {
			/* Zephyr keeps the "enabling" flag after a failed bt_enable, so a retry
			 * can't work and must not be reported as a later, unrelated error.
			 */
			snprintf(detail, len, "bt_enable failed earlier, reset the board to retry");
			return CHECK_FAIL;
		}
		if (err != 0) {
			snprintf(detail, len, "bt_enable error %d", err);
			return CHECK_FAIL;
		}
	}

	if (!nus_ready) {
		err = shell_bt_nus_init();
		if (err != 0) {
			snprintf(detail, len, "BLE shell (NUS) init error %d", err);
			return CHECK_FAIL;
		}
		nus_ready = true;
	}

	bt_id_get(&id, &count);
	if (count == 0) {
		snprintf(detail, len, "no identity address");
		return CHECK_FAIL;
	}
	ble_name_format(name, sizeof(name), CONFIG_BRINGUP_BLE_NAME_PREFIX, id.a.val);
	(void)bt_set_name(name);

	ad[0] = (struct bt_data)BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR));
	ad[1] = (struct bt_data)BT_DATA(BT_DATA_NAME_COMPLETE, name, strlen(name));

	err = adv_start();
	if (err != 0) {
		snprintf(detail, len, "adv start error %d", err);
		return CHECK_FAIL;
	}

	snprintf(detail, len, "advertising as %s", name);
	return CHECK_PASS;
}
