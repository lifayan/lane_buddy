#include <math.h>
#include <stdio.h>

#include "imu_math.h"

#define IMU_MIN (IMU_G * (1.0f - IMU_TOLERANCE))
#define IMU_MAX (IMU_G * (1.0f + IMU_TOLERANCE))

bool imu_at_rest(float ax, float ay, float az, float *mag_out)
{
	float mag = sqrtf(ax * ax + ay * ay + az * az);

	*mag_out = mag;
	return mag >= IMU_MIN && mag <= IMU_MAX;
}

int imu_format_fail(char *out, size_t len, float mag)
{
	return snprintf(out, len, "|a| %.2f m/s2 outside %.2f-%.2f, keep board still and run: test imu",
			(double)mag, (double)IMU_MIN, (double)IMU_MAX);
}
