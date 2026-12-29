/* The shake check at wake: a shake wakes the board from off only if the gyro then sees a real
 * back-and-forth shake (src/logic/shake_check.h), not a knock or a drop.
 *
 * The IMU's accelerometer watch (imu_dev_arm_wake) wakes the board from System OFF on any jump
 * above CONFIG_BRINGUP_SHAKE_WAKE_MG. Right after that wake, at SYS_INIT(APPLICATION, 0), before
 * the heartbeat LED, BLE, the shells' threads and the recorder start, this turns the gyro on
 * (104 Hz, +/-2000 dps, polled by raw registers, the IMU driver not started yet) and watches for
 * up to CONFIG_BRINGUP_SHAKE_WINDOW_MS. Fewer than CONFIG_BRINGUP_SHAKE_REVERSALS reversals
 * faster than CONFIG_BRINGUP_SHAKE_RAD_S_X10 / 10 rad/s on one axis: straight back to off
 * (power_enter_off), counted in RAM kept across System OFF for `power wakes`.
 *
 * Not checked, boots as before: any start that is not a wake from System OFF, the button held
 * or latched at the wake, no wake-up event latched in the IMU (the button woke it), and
 * CONFIG_BRINGUP_SHAKE_WAKE_MG 0. Fails open, boots and says why, when the IMU does not answer,
 * the gyro gives no data, or the running image is an MCUboot test image not confirmed yet
 * (going back to off would make MCUboot revert it at the next wake).
 *
 * RESETREAS is left as it is: power.c logs it and starts a recording on wake.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/retained_mem.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#if defined(CONFIG_NRF_GRTC_TIMER)
#include <zephyr/drivers/timer/nrf_grtc_timer.h>
#endif

#include <hal/nrf_gpio.h>
#include <soc_nrf_common.h>

#include "imu_dev.h"
#include "power.h"
#include "rec_format.h"
#include "shake_check.h"
#include "shake_wake.h"
#include "wake_fmt.h"

#if DT_NODE_EXISTS(DT_ALIAS(sw0))

#define IMU_NODE      DT_ALIAS(imu0)
#define RETAINED_NODE DT_NODELABEL(wake_retained)

/* LSM6DS3TR-C gyro turn-on from power-down (AN5130): 70 ms, then one 104 Hz period. Samples
 * before this are dropped.
 */
#define GYRO_SETTLE_MS 80
/* No gyro sample for this long, or the window plus this without a verdict: fail open. */
#define GYRO_LATE_MS   300

static struct wake_stats before; /* rejected wakes before this start */
static struct wake_start start;

/* --- The rejected-wake counts, kept across System OFF ---------------------------------- */

#define WAKE_LOG_MAGIC 0x53484B32u /* "SHK2" */

struct wake_log {
	uint32_t magic;
	struct wake_stats stats;
	uint32_t crc; /* rec_crc32 of the bytes before it */
};

#if DT_NODE_HAS_STATUS_OKAY(RETAINED_NODE)
static const struct device *const retained = DEVICE_DT_GET(RETAINED_NODE);

static uint32_t wake_log_crc(const struct wake_log *log)
{
	return rec_crc32((const uint8_t *)log, offsetof(struct wake_log, crc));
}

static struct wake_stats wake_log_load(void)
{
	struct wake_log log;

	if (!device_is_ready(retained) ||
	    retained_mem_read(retained, 0, (uint8_t *)&log, sizeof log) != 0 ||
	    log.magic != WAKE_LOG_MAGIC || log.crc != wake_log_crc(&log)) {
		return (struct wake_stats){0};
	}
	return log.stats;
}

static void wake_log_store(const struct wake_stats *stats)
{
	struct wake_log log;

	memset(&log, 0, sizeof log); /* padding too, for the crc */
	log.magic = WAKE_LOG_MAGIC;
	log.stats = *stats;
	log.crc = wake_log_crc(&log);
	if (device_is_ready(retained)) {
		(void)retained_mem_write(retained, 0, (const uint8_t *)&log, sizeof log);
	}
}
#else
/* No retained RAM on this board: the counts only last until the next start. */
static struct wake_log volatile_log;

static struct wake_stats wake_log_load(void)
{
	return volatile_log.stats;
}

static void wake_log_store(const struct wake_stats *stats)
{
	volatile_log.stats = *stats;
}
#endif

void shake_wake_arm_retries(int n)
{
	struct wake_stats stats = wake_log_load();

	wake_stats_arm_retries(&stats, n);
	wake_log_store(&stats);
}

void shake_wake_lines(char *rejected, size_t rejected_cap, char *start_line, size_t start_cap)
{
	(void)wake_rejected_format(rejected, rejected_cap, &before);
	(void)wake_start_format(start_line, start_cap, &start);
}

/* --- The check ------------------------------------------------------------------------- */

#if DT_NODE_EXISTS(IMU_NODE) && DT_NODE_HAS_COMPAT(IMU_NODE, st_lsm6dsl)

/* Milliseconds since the wake, as near as the board can tell: the GRTC counts from when
 * MCUboot started it (a wake from System OFF resets it), the kernel's uptime only from this
 * image's start. Uptime if the GRTC looks like it was not reset.
 */
static uint32_t ms_since_wake(void)
{
#if defined(CONFIG_NRF_GRTC_TIMER) && defined(CONFIG_TIMER_HAS_64BIT_CYCLE_COUNTER)
	if (z_nrf_grtc_timer_startup_value_get() < 10ULL * CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC) {
		return (uint32_t)k_cyc_to_ms_floor64(k_cycle_get_64());
	}
#endif
	return (uint32_t)k_uptime_get();
}

static const struct gpio_dt_spec btn = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
#define BTN_PSEL NRF_DT_GPIOS_TO_PSEL(DT_ALIAS(sw0), gpios)

/* USR held now, or pressed since the latch was last cleared (power_enter_off clears it just
 * before System OFF, nothing else here does). Set up by button_woke().
 */
static bool usr_pressed(void)
{
	return wake_usr_pressed(gpio_pin_get_dt(&btn), nrf_gpio_pin_latch_get(BTN_PSEL));
}

/* The button pressed at the wake, or still held: a button wake. The GPIO latch shows a press
 * that has already been let go, if the wake kept it. Leaves the pin as an input with its
 * pull-up and SENSE low, so the latch also catches a tap during the check.
 */
static bool button_woke(void)
{
	if (nrf_gpio_pin_latch_get(BTN_PSEL) != 0) {
		return true;
	}
	if (!gpio_is_ready_dt(&btn) || gpio_pin_configure_dt(&btn, GPIO_INPUT) != 0) {
		return true; /* can't tell: boot */
	}
	nrf_gpio_cfg_sense_set(BTN_PSEL, NRF_GPIO_PIN_SENSE_LOW);
	k_busy_wait(50); /* the pull-up settles */
	return usr_pressed();
}

enum check_result {
	CHECK_SHAKE,
	CHECK_NO_SHAKE,
	CHECK_USR, /* USR pressed during the check: a button wake */
	CHECK_FAILED, /* fail open; *why says what went wrong */
};

/* Runs the gyro until the shake rule decides. *first_ms: wake to the first settled sample;
 * *took_ms: from that sample to the decision.
 */
static enum check_result run_check(int *reversals, uint32_t *first_ms, uint32_t *took_ms,
				   const char **why)
{
	const struct shake_cfg cfg = {
		.rad_s = CONFIG_BRINGUP_SHAKE_RAD_S_X10 / 10.0f,
		.reversals = CONFIG_BRINGUP_SHAKE_REVERSALS,
		.window_ms = CONFIG_BRINGUP_SHAKE_WINDOW_MS,
	};
	struct shake_state s;
	enum shake_verdict v = SHAKE_MORE;
	bool started = false;
	int64_t t_on;
	int64_t t0 = 0;
	int64_t last = 0;
	uint32_t fed_ms = 0;

	*reversals = 0;
	*first_ms = 0;
	*took_ms = 0;
	if (imu_dev_gyro_start() != 0) {
		*why = "gyro not answering";
		return CHECK_FAILED;
	}
	t_on = k_uptime_get();
	last = t_on + GYRO_SETTLE_MS;
	while (v == SHAKE_MORE) {
		uint8_t raw[6];
		float g[3];
		int got;
		int64_t now;

		if (usr_pressed()) {
			return CHECK_USR;
		}
		got = imu_dev_gyro_read(raw);
		now = k_uptime_get();
		if (got < 0) {
			*why = "gyro read error";
			return CHECK_FAILED;
		}
		if (got == 0 || now - t_on < GYRO_SETTLE_MS) {
			if (now - last > GYRO_LATE_MS) {
				*why = "no gyro data";
				return CHECK_FAILED;
			}
			if (started && now - t0 > CONFIG_BRINGUP_SHAKE_WINDOW_MS + GYRO_LATE_MS) {
				*why = "gyro check timed out";
				return CHECK_FAILED;
			}
			k_msleep(1);
			continue;
		}
		gyro_2000dps_rad_s(raw, g);
		if (!started) {
			/* The window counts from here; dt from the running total, in whole ms. */
			started = true;
			t0 = now;
			*first_ms = ms_since_wake();
			shake_reset(&s, &cfg);
			v = shake_feed(&s, g, 0);
		} else {
			uint32_t at = (uint32_t)(now - t0);

			v = shake_feed(&s, g, at - fed_ms);
			fed_ms = at;
		}
		last = now;
		k_msleep(7); /* the next sample is about 9.6 ms after this one */
	}
	*reversals = shake_reversals(&s);
	*took_ms = fed_ms;
	return v == SHAKE_YES ? CHECK_SHAKE : CHECK_NO_SHAKE;
}

static void unchecked(const char *why)
{
	(void)imu_dev_gyro_stop(); /* about 0.45 mA until imu_dev_get otherwise */
	printk("power: shake check skipped, %s, starting anyway\n", why);
	start = (struct wake_start){.how = WAKE_BY_SHAKE_UNCHECKED, .skipped = why};
}

/* A wake from System OFF that the button did not cause. Returns only to start the board. */
static void check_shake_wake(struct wake_stats *rejected)
{
	int reversals;
	uint32_t first_ms;
	uint32_t took_ms;
	const char *why = NULL;
	bool latched = false;
	enum check_result r;

	if (imu_dev_wake_latched(&latched) != 0) {
		unchecked("IMU not answering");
		return;
	}
	if (!latched) {
		start.how = WAKE_BY_BUTTON;
		return;
	}
	/* A test image (uploaded over BLE, booted once on trial) is confirmed only once BLE is
	 * up (main.c). A reset before that, a wake from off included, makes MCUboot swap the
	 * previous image back: never go back to off unconfirmed.
	 */
#if defined(CONFIG_MCUBOOT_IMG_MANAGER)
	if (!boot_is_img_confirmed()) {
		unchecked("firmware update not confirmed yet");
		return;
	}
#endif /* no MCUboot image management: the image counts as confirmed */
	r = run_check(&reversals, &first_ms, &took_ms, &why);
	if (r == CHECK_FAILED) {
		unchecked(why);
		return;
	}
	if (r == CHECK_NO_SHAKE && usr_pressed()) {
		r = CHECK_USR; /* a tap in the last sample's gap */
	}
	if (r == CHECK_USR) {
		(void)imu_dev_gyro_stop();
		printk("power: shake check stopped, USR pressed\n");
		start.how = WAKE_BY_BUTTON;
		return;
	}
	printk("power: shake check took %u ms to the first gyro sample\n", (unsigned int)first_ms);
	if (r == CHECK_SHAKE) {
		(void)imu_dev_gyro_stop();
		printk("power: shake check passed, %d reversals in %u ms\n", reversals,
		       (unsigned int)took_ms);
		start = (struct wake_start){.how = WAKE_BY_SHAKE, .reversals = reversals,
					    .took_ms = took_ms, .first_ms = first_ms};
		return;
	}
	printk("power: shake check failed, %d reversals, back to off\n", reversals);
	wake_stats_reject(rejected, reversals, first_ms);
	wake_log_store(rejected);
	power_enter_off();
}
#endif

static int shake_wake_init(void)
{
	const bool from_off = (NRF_RESET->RESETREAS & RESET_RESETREAS_OFF_Msk) != 0;
	struct wake_stats rejected = wake_log_load();

	start.how = WAKE_BY_RESET;
	if (from_off) {
		start.how = WAKE_BY_BUTTON;
#if DT_NODE_EXISTS(IMU_NODE) && DT_NODE_HAS_COMPAT(IMU_NODE, st_lsm6dsl)
		if (CONFIG_BRINGUP_SHAKE_WAKE_MG > 0 && !button_woke()) {
			check_shake_wake(&rejected); /* returns only to start */
		}
#endif
	}
	/* Started: the counts so far are for `power wakes`, the next ones start from zero. */
	before = rejected;
	wake_log_store(&(struct wake_stats){0});
	return 0;
}

/* First of the application's init, before the static threads (heartbeat, power, BLE). */
SYS_INIT(shake_wake_init, APPLICATION, 0);

#endif
