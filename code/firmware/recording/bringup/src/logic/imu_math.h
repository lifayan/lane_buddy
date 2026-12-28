/* At-rest acceleration rule for the IMU check. Plain C, no Zephyr headers. */
#ifndef IMU_MATH_H
#define IMU_MATH_H

#include <stdbool.h>
#include <stddef.h>

#define IMU_G         9.80665f
#define IMU_TOLERANCE 0.15f

/* True when |a| is within IMU_G +/- 15 %. Writes |a| to *mag_out. */
bool imu_at_rest(float ax, float ay, float az, float *mag_out);

/* Failure detail for an out-of-range |a|. snprintf semantics. */
int imu_format_fail(char *out, size_t len, float mag);

#endif
