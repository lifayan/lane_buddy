#include "swim_cfg.h"

#include <math.h>
#include <stdio.h>

bool swim_pool_parse(const char *s, float *m)
{
	long tenths = 0;
	int digits = 0;

	for (; *s >= '0' && *s <= '9'; s++) {
		if (++digits > 4) {
			return false;
		}
		tenths = tenths * 10 + (*s - '0');
	}
	if (digits == 0) {
		return false;
	}
	tenths *= 10;
	if (*s == '.') {
		s++;
		if (*s < '0' || *s > '9') {
			return false;
		}
		tenths += *s++ - '0';
	}
	if (*s != '\0' || tenths < (long)(SWIM_POOL_MIN_M * 10) ||
	    tenths > (long)(SWIM_POOL_MAX_M * 10)) {
		return false;
	}
	*m = (float)tenths / 10.0f;
	return true;
}

int swim_pool_format(char *out, size_t cap, float m)
{
	long t = lrintf(m * 10);

	if (!(m > 0) || t <= 0) {
		return snprintf(out, cap, "swim pool unset");
	}
	if (t % 10 == 0) {
		return snprintf(out, cap, "swim pool %ld m", t / 10);
	}
	return snprintf(out, cap, "swim pool %ld.%ld m", t / 10, t % 10);
}

bool swim_clock_valid(float f)
{
	return f >= SWIM_CLOCK_MIN && f <= SWIM_CLOCK_MAX;
}

float swim_clock_factor(uint32_t samples, uint32_t duration_ms, uint16_t nominal_hz)
{
	float f;

	if (duration_ms < SWIM_CLOCK_MIN_MS || nominal_hz == 0) {
		return 0.0f;
	}
	f = (float)((double)samples * 1000.0 / ((double)duration_ms * nominal_hz));
	return swim_clock_valid(f) ? f : 0.0f;
}
