/* BLE check: the radio starts and advertises as <prefix>-XXXX, connectable, with the `test`
 * shell reachable over the Nordic UART Service (NUS). After a phone disconnects the board
 * advertises again, so it can always be found.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/kernel.h>

#include <bluetooth/services/nus.h>
#include <shell/shell_bt_nus.h>

#include "ble_name.h"
#include "checks.h"

static bool advertising;
static bool nus_ready;
static struct bt_conn *current_conn;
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

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err != 0) {
		return;
	}
	/* Connectable advertising stops when a central connects. */
	advertising = false;
	current_conn = bt_conn_ref(conn);
	shell_bt_nus_enable(conn);
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(reason);
	shell_bt_nus_disable();
	if (current_conn != NULL) {
		bt_conn_unref(current_conn);
		current_conn = NULL;
	}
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
};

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
