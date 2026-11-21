/* BLE check: the radio starts and advertises as <prefix>-XXXX, visible in a phone scanner. */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/kernel.h>

#include "ble_name.h"
#include "checks.h"

static bool advertising;
static char name[24];

bool check_ble_present(void)
{
	return IS_ENABLED(CONFIG_BT);
}

enum check_result check_ble_run(char *detail, size_t len)
{
	bt_addr_le_t id = {0};
	size_t count = 1;
	int err;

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

	bt_id_get(&id, &count);
	if (count == 0) {
		snprintf(detail, len, "no identity address");
		return CHECK_FAIL;
	}
	ble_name_format(name, sizeof(name), CONFIG_BRINGUP_BLE_NAME_PREFIX, id.a.val);
	(void)bt_set_name(name);

	const struct bt_data ad[] = {
		BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_NO_BREDR),
		BT_DATA(BT_DATA_NAME_COMPLETE, name, strlen(name)),
	};

	/* Advertise from the identity address, so the phone shows the address the name came from. */
	err = bt_le_adv_start(BT_LE_ADV_NCONN_IDENTITY, ad, ARRAY_SIZE(ad), NULL, 0);
	if (err != 0 && err != -EALREADY) {
		snprintf(detail, len, "adv start error %d", err);
		return CHECK_FAIL;
	}
	advertising = true;

	snprintf(detail, len, "advertising as %s", name);
	return CHECK_PASS;
}
