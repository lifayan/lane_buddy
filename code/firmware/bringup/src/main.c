/* lapbuddy bring-up firmware: run the read-only checks at boot and print the report, then
 * confirm the running image for MCUboot once BLE is up.
 */
#include <stdbool.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/sys/printk.h>

#include "checks.h"

/* An image uploaded over BLE boots once on trial. Confirm it only when BLE advertises again,
 * because BLE is the only way to upload the next image without a debugger. If the new image
 * crashes or never gets BLE up, MCUboot swaps the previous one back at the next reset.
 */
static void confirm_image(void)
{
	char detail[96];

	if (boot_is_img_confirmed()) {
		return;
	}
	if (!check_ble_present() || check_ble_run(detail, sizeof(detail)) != CHECK_PASS) {
		printk("dfu: image NOT confirmed (BLE not up), the next reset goes back to the "
		       "previous image\n");
		return;
	}
	if (boot_write_img_confirmed() != 0) {
		printk("dfu: confirming the image failed\n");
		return;
	}
	printk("dfu: new image confirmed\n");
}

int main(void)
{
	checks_run_all(true, report_out_printk, NULL);
	confirm_image();
	return 0;
}
