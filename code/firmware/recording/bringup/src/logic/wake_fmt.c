#include "wake_fmt.h"

#include <stdio.h>

/* 70 mdps per LSB, in rad/s. */
#define GYRO_2000DPS_RAD_S_PER_LSB (0.070f * 3.14159265f / 180.0f)

void gyro_2000dps_rad_s(const uint8_t raw[6], float g[3])
{
	for (int axis = 0; axis < 3; axis++) {
		int16_t v = (int16_t)(uint16_t)(raw[2 * axis] | (raw[2 * axis + 1] << 8));

		g[axis] = (float)v * GYRO_2000DPS_RAD_S_PER_LSB;
	}
}

bool wake_usr_pressed(int pin_level, uint32_t latch)
{
	return pin_level != 0 || latch != 0;
}

void wake_stats_reject(struct wake_stats *w, int reversals, uint32_t first_ms)
{
	if (w->rejected < UINT16_MAX) {
		w->rejected++;
	}
	w->last_reversals = (uint8_t)(reversals < 0           ? 0
				      : reversals > UINT8_MAX ? UINT8_MAX
							      : reversals);
	w->last_first_ms = (uint16_t)(first_ms > UINT16_MAX ? UINT16_MAX : first_ms);
}

void wake_stats_arm_retries(struct wake_stats *w, int n)
{
	if (n > 0) {
		uint32_t sum = (uint32_t)w->arm_retries + (uint32_t)n;

		w->arm_retries = (uint16_t)(sum > UINT16_MAX ? UINT16_MAX : sum);
	}
}

int wake_rejected_format(char *out, size_t cap, const struct wake_stats *w)
{
	char retries[32] = "";

	if (w->arm_retries > 0) {
		(void)snprintf(retries, sizeof retries, ", %u arm retries",
			       (unsigned int)w->arm_retries);
	}
	if (w->rejected == 0) {
		return snprintf(out, cap, "power: no wakes rejected since the last start%s",
				retries);
	}
	return snprintf(out, cap,
			"power: %u wake%s rejected since the last start, last %u reversals, first "
			"gyro sample after %u ms%s",
			(unsigned int)w->rejected, w->rejected == 1 ? "" : "s",
			(unsigned int)w->last_reversals, (unsigned int)w->last_first_ms, retries);
}

int wake_start_format(char *out, size_t cap, const struct wake_start *s)
{
	switch (s->how) {
	case WAKE_BY_SHAKE:
		return snprintf(out, cap,
				"power: started by a shake, %d reversals in %u ms, first gyro sample "
				"after %u ms",
				s->reversals, (unsigned int)s->took_ms, (unsigned int)s->first_ms);
	case WAKE_BY_SHAKE_UNCHECKED:
		return snprintf(out, cap, "power: started by a shake, not checked (%s)",
				s->skipped != NULL ? s->skipped : "?");
	case WAKE_BY_BUTTON:
		return snprintf(out, cap, "power: started by the button");
	case WAKE_BY_RESET:
	default:
		return snprintf(out, cap, "power: started by power-up or reset");
	}
}
