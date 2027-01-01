/* Power on and off with the USR button (sw0), and power off by itself when idle.
 *
 * Off is the nRF54L15's System OFF: everything stops until sw0 is pressed, or the board is
 * shaken hard (CONFIG_BRINGUP_SHAKE_WAKE_MG; the IMU then stays on in a low-power watch mode
 * and wakes the board on INT1), which starts it again from reset. A shake wake then stays on
 * only if the gyro sees a real back-and-forth shake (src/shake_wake.c, before anything visible
 * starts; `power wakes` shows the wakes it sent back to off). Before that the board saves
 * a running recording, disconnects BLE, stops the heartbeat LED, cuts the IMU's power (unless
 * it watches for a shake) and puts the external flash into deep power-down.
 *
 * A short press turns it off. It acts on the release: with the button still down, the wake-up
 * pin would wake the board at once. The press that woke the board is ignored (the button must
 * be seen released first). Idle means no recording and no BLE connection for
 * CONFIG_BRINGUP_IDLE_OFF_MIN minutes (0: never).
 *
 * With CONFIG_BRINGUP_REC_AUTOSTART_HZ set (off by default), a wake from off (USR or a shake)
 * starts a recording, unless storage is full of recordings not yet downloaded (rec_autostart).
 */
#include <stdio.h>

#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/hci_types.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/kernel.h>
#include <zephyr/pm/device.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/printk.h>

#include <hal/nrf_gpio.h>
#include <soc_nrf_common.h>

#include "ble_link.h"
#include "heartbeat.h"
#include "imu_dev.h"
#include "power.h"
#include "rec.h"
#include "shake_wake.h"
#include "swim_run.h"

#if DT_NODE_EXISTS(DT_ALIAS(sw0))

#define DEBOUNCE_MS   30
#define IDLE_CHECK_S  10
#define FLASH_NODE    DT_COMPAT_GET_ANY_STATUS_OKAY(jedec_spi_nor)
#define IMU_PWR_NODE  DT_NODELABEL(pdm_imu_pwr)
#define IMU_NODE      DT_ALIAS(imu0)
/* Re-arming the shake watch on a moving board: this many more tries, this far apart. */
#define ARM_RETRIES   3
#define ARM_RETRY_MS  1000

static const struct gpio_dt_spec btn = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static struct gpio_callback btn_cb;
static bool armed;   /* the button has been seen released since boot */
static bool pressed; /* a press is in progress (debounced, while armed) */

static K_SEM_DEFINE(off_req, 0, 1);
static const char *off_reason;
static int64_t idle_since;

static void request_off(const char *why)
{
	off_reason = why;
	k_sem_give(&off_req);
}

static void debounced(struct k_work *work)
{
	bool down = gpio_pin_get_dt(&btn) == 1;

	ARG_UNUSED(work);
	if (down) {
		pressed = armed;
	} else if (!armed) {
		armed = true; /* the release of the press that woke the board */
	} else if (pressed) {
		pressed = false;
		request_off("USR button");
	}
}

static K_WORK_DELAYABLE_DEFINE(debounce_work, debounced);

static void on_edge(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	(void)k_work_reschedule(&debounce_work, K_MSEC(DEBOUNCE_MS));
}

static bool busy(void)
{
	struct bt_conn *conn = ble_link_conn();

	if (conn != NULL) {
		bt_conn_unref(conn);
		return true;
	}
	return rec_is_recording();
}

static void power_off(void)
{
	struct bt_conn *conn;
	int err;

	printk("power: off (%s), press USR to turn on\n", off_reason);
	if (rec_is_recording()) {
		err = rec_stop();
		printk("power: recording %s\n", err == 0 ? "saved" : "saved with a flash error");
	}
	/* A recording that ended just before (this one, a shell's rec stop, a full partition):
	 * the swim analysis stores its bias and clock factor first.
	 */
	if (!swim_run_wait()) {
		printk("power: swim analysis not settled, its bias and clock are not stored\n");
	}
	conn = ble_link_conn();
	if (conn != NULL) {
		(void)bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_POWER_OFF);
		bt_conn_unref(conn);
		k_msleep(300); /* let the central hear it */
	}
	heartbeat_stop();
#if DT_NODE_EXISTS(IMU_NODE) && DT_NODE_HAS_PROP(IMU_NODE, irq_gpios)
	if (CONFIG_BRINGUP_SHAKE_WAKE_MG > 0) {
		char why[48];

		/* Started and soft-reset, so the watch is armed from the defaults. */
		(void)imu_dev_get(why, sizeof why);
	}
#endif
	power_enter_off();
}

void power_enter_off(void)
{
#if DT_NODE_EXISTS(IMU_NODE) && DT_NODE_HAS_PROP(IMU_NODE, irq_gpios)
	{
		const struct gpio_dt_spec irq = GPIO_DT_SPEC_GET(IMU_NODE, irq_gpios);
		bool shake = false;

		if (CONFIG_BRINGUP_SHAKE_WAKE_MG > 0) {
			int err = imu_dev_arm_wake(CONFIG_BRINGUP_SHAKE_WAKE_MG);
			int retries = 0;

			/* -EBUSY: the board is moving (INT1 won't stay low). Give it a few more
			 * seconds to settle.
			 */
			while (err == -EBUSY && retries < ARM_RETRIES) {
				k_msleep(ARM_RETRY_MS);
				retries++;
				err = imu_dev_arm_wake(CONFIG_BRINGUP_SHAKE_WAKE_MG);
			}
			if (retries > 0) {
				shake_wake_arm_retries(retries);
			}
			/* Still moving: keep the watch anyway (its registers are set, the wake
			 * latched as always). The board wakes straight back into the gyro check
			 * (src/shake_wake.c), which keeps it on only for a real shake. Each such
			 * wake still goes through System OFF and the whole check.
			 */
			shake = err == 0 || err == -EBUSY;
			printk("power: shake to wake %s\n",
			       err == 0	       ? "armed"
			       : err == -EBUSY ? "armed, the board is still moving"
					       : "unavailable");
		}
		if (shake) {
			/* INT1 goes high and stays high on a strong shake. */
			(void)gpio_pin_configure_dt(&irq, GPIO_INPUT);
			(void)gpio_pin_interrupt_configure_dt(&irq, GPIO_INT_LEVEL_ACTIVE);
		} else {
			/* Only the button may wake the board: INT1 would as soon as it is high (a
			 * sample ready) or floats once the IMU's power is cut.
			 */
			(void)gpio_pin_interrupt_configure_dt(&irq, GPIO_INT_DISABLE);
			(void)gpio_pin_configure_dt(&irq, GPIO_DISCONNECTED);
#if DT_NODE_EXISTS(IMU_PWR_NODE)
			(void)regulator_disable(DEVICE_DT_GET(IMU_PWR_NODE));
#endif
		}
	}
#elif DT_NODE_EXISTS(IMU_PWR_NODE)
	(void)regulator_disable(DEVICE_DT_GET(IMU_PWR_NODE));
#endif
#if DT_NODE_EXISTS(FLASH_NODE)
	if (device_is_ready(DEVICE_DT_GET(FLASH_NODE))) {
		(void)pm_device_action_run(DEVICE_DT_GET(FLASH_NODE), PM_DEVICE_ACTION_SUSPEND);
	}
#endif
	k_msleep(50); /* let the console finish printing */

	/* Wake on the button: input with its pull-up, level-sensitive. */
	(void)gpio_pin_configure_dt(&btn, GPIO_INPUT);
	(void)gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_LEVEL_ACTIVE);
	/* A latch bit left over from earlier edges (the IMU's data-ready ran at 104 Hz) would
	 * wake the board at once.
	 */
	nrf_gpio_pin_latch_clear(NRF_DT_GPIOS_TO_PSEL(DT_ALIAS(sw0), gpios));
#if DT_NODE_EXISTS(IMU_NODE) && DT_NODE_HAS_PROP(IMU_NODE, irq_gpios)
	nrf_gpio_pin_latch_clear(NRF_DT_GPIOS_TO_PSEL(IMU_NODE, irq_gpios));
#endif
	(void)hwinfo_clear_reset_cause();
	sys_poweroff();
}

/* Woken from off: start recording, unless that would replace a recording not yet downloaded. */
static void autostart(void)
{
	int err = rec_autostart(CONFIG_BRINGUP_REC_AUTOSTART_HZ);

	if (err == 0) {
		printk("rec: started on wake at %d Hz\n", CONFIG_BRINGUP_REC_AUTOSTART_HZ);
	} else if (err == -ENOSPC) {
		printk("rec: not started on wake, storage full (download or delete a recording)\n");
	} else {
		printk("rec: not started on wake (%d)\n", err);
	}
}

static void power_thread(void *p1, void *p2, void *p3)
{
	const int64_t idle_ms = (int64_t)CONFIG_BRINGUP_IDLE_OFF_MIN * 60 * 1000;
	const uint32_t why = NRF_RESET->RESETREAS;

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	/* With USB in, the XIAO's debugger wakes a board that has just turned off (DIF):
	 * on battery only, it stays off until USR or a shake.
	 */
	printk("power: on (%s)\n",
	       (why & RESET_RESETREAS_OFF_Msk) != 0      ? "woken by USR or a shake"
	       : (why & RESET_RESETREAS_DIF_Msk) != 0    ? "woken by the USB debugger"
	       : (why & RESET_RESETREAS_RESETPIN_Msk) != 0 ? "RESET button"
							   : "power-up or reset");
	(void)hwinfo_clear_reset_cause();

	if (CONFIG_BRINGUP_REC_AUTOSTART_HZ > 0 && (why & RESET_RESETREAS_OFF_Msk) != 0) {
		autostart();
	}

	if (!gpio_is_ready_dt(&btn) || gpio_pin_configure_dt(&btn, GPIO_INPUT) != 0) {
		printk("power: USR button not ready\n");
		return;
	}
	armed = gpio_pin_get_dt(&btn) == 0;
	gpio_init_callback(&btn_cb, on_edge, BIT(btn.pin));
	(void)gpio_add_callback_dt(&btn, &btn_cb);
	(void)gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_BOTH);

	idle_since = k_uptime_get();
	for (;;) {
		if (k_sem_take(&off_req, K_SECONDS(IDLE_CHECK_S)) == 0) {
			power_off();
		}
		if (busy()) {
			idle_since = k_uptime_get();
		} else if (idle_ms > 0 && k_uptime_get() - idle_since >= idle_ms) {
			off_reason = "idle";
			power_off();
		}
	}
}

/* Below the shells and BLE, above the heartbeat; it mostly sleeps. */
K_THREAD_DEFINE(power_tid, 1024, power_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(11), 0, 0);

static int cmd_off(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "power: turning off, press USR to turn on");
	request_off("shell");
	return 0;
}

static int cmd_info(const struct shell *sh, size_t argc, char **argv)
{
	int64_t idle_s = busy() ? 0 : (k_uptime_get() - idle_since) / 1000;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (CONFIG_BRINGUP_IDLE_OFF_MIN == 0) {
		shell_print(sh, "power: on, idle %u s, no idle power-off", (unsigned int)idle_s);
	} else {
		shell_print(sh, "power: on, idle %u s, off after %u min idle", (unsigned int)idle_s,
			    (unsigned int)CONFIG_BRINGUP_IDLE_OFF_MIN);
	}
	return 0;
}

static int cmd_wakes(const struct shell *sh, size_t argc, char **argv)
{
	char rejected[144];
	char start[112];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shake_wake_lines(rejected, sizeof rejected, start, sizeof start);
	shell_print(sh, "%s", rejected);
	shell_print(sh, "%s", start);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(power_cmds,
	SHELL_CMD_ARG(info, NULL, "Idle time and the power-off setting", cmd_info, 1, 0),
	SHELL_CMD_ARG(off, NULL, "Power off now (press USR to turn on)", cmd_off, 1, 0),
	SHELL_CMD_ARG(wakes, NULL, "Shake wakes sent back to off, and how this start came about",
		      cmd_wakes, 1, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(power, &power_cmds, "Power: power [info|off|wakes]", NULL);

#endif
