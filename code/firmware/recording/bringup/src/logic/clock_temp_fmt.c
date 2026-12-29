#include "clock_temp_fmt.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

bool clock_parse(const char *str, int64_t *s)
{
	int64_t v = 0;
	int digits = 0;

	for (; *str >= '0' && *str <= '9'; str++) {
		if (++digits > 11) { /* far past any real date, and no overflow */
			return false;
		}
		v = v * 10 + (*str - '0');
	}
	if (*str != '\0' || v < CLOCK_MIN_UNIX) {
		return false;
	}
	*s = v;
	return true;
}

int clock_format(char *out, size_t cap, int64_t s)
{
	if (s < 0) {
		return snprintf(out, cap, "clock unset");
	}
	return snprintf(out, cap, "clock %" PRId64, s);
}

/* "24.1", "-0.5" or "?". Through whole tenths, so -0.04 is "0.0", not "-0.0". */
static void degrees(char out[16], float c)
{
	long t;

	if (!isfinite(c)) {
		snprintf(out, 16, "?");
		return;
	}
	t = lrintf(c * 10.0f);
	snprintf(out, 16, "%s%ld.%ld", t < 0 ? "-" : "", labs(t) / 10, labs(t) % 10);
}

int temp_format(char *out, size_t cap, float imu_c, float chip_c)
{
	char imu[16], chip[16];

	degrees(imu, imu_c);
	degrees(chip, chip_c);
	return snprintf(out, cap, "temp imu %s C, chip %s C", imu, chip);
}
