/* The shake check's numbers at wake: raw gyro bytes to rad/s, the rejected-wake counts kept
 * across System OFF, and the `power wakes` lines. Plain C, no Zephyr headers.
 */
#ifndef WAKE_FMT_H
#define WAKE_FMT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* OUTX_L_G..OUTZ_H_G of an LSM6DS3TR-C at +/-2000 dps (little-endian int16, 70 mdps per
 * LSB) to rad/s, x y z.
 */
void gyro_2000dps_rad_s(const uint8_t raw[6], float g[3]);

/* Whether USR counts as pressed during the shake check: the pin reads pressed (pin_level 1,
 * from gpio_pin_get), the pin can't be read (negative: start rather than go back to off), or
 * the pin's GPIO latch caught a press already let go (latch non-zero).
 */
bool wake_usr_pressed(int pin_level, uint32_t latch);

/* Wakes the shake check sent back to off since the board last started. */
struct wake_stats {
	uint16_t rejected;      /* saturates at 65535 */
	uint8_t last_reversals; /* of the last rejected wake, up to 255 */
	uint16_t last_first_ms; /* its wake to first gyro sample, up to 65535 */
	uint16_t arm_retries;   /* re-arms of the shake watch that met a moving board, saturates */
};

/* Counts one more rejected wake, with its reversals and time to the first gyro sample. */
void wake_stats_reject(struct wake_stats *w, int reversals, uint32_t first_ms);

/* Counts n more retries of the shake watch's arming (n <= 0: none). */
void wake_stats_arm_retries(struct wake_stats *w, int n);

/* "power: 3 wakes rejected since the last start, last 1 reversals, first gyro sample after
 * 412 ms" ("1 wake", or "power: no wakes rejected since the last start"), then
 * ", N arm retries" when there were any. snprintf semantics.
 */
int wake_rejected_format(char *out, size_t cap, const struct wake_stats *w);

enum wake_by {
	WAKE_BY_RESET,           /* power-up, RESET, the USB debugger, a firmware update */
	WAKE_BY_BUTTON,          /* from off: USR, or no shake latched in the IMU */
	WAKE_BY_SHAKE,           /* from off: the shake check passed */
	WAKE_BY_SHAKE_UNCHECKED, /* from off on a shake, but the check could not run */
};

/* How this start came about. */
struct wake_start {
	enum wake_by how;
	int reversals;       /* WAKE_BY_SHAKE: on the best axis */
	uint32_t took_ms;    /* WAKE_BY_SHAKE: first gyro sample to the decision */
	uint32_t first_ms;   /* WAKE_BY_SHAKE: wake to the first gyro sample */
	const char *skipped; /* WAKE_BY_SHAKE_UNCHECKED: why */
};

/* "power: started by a shake, 4 reversals in 380 ms, first gyro sample after 410 ms",
 * "power: started by the button", "power: started by power-up or reset", or
 * "power: started by a shake, not checked (<skipped>)". snprintf semantics.
 */
int wake_start_format(char *out, size_t cap, const struct wake_start *s);

#endif
