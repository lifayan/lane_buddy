/* The two temperature sensors: the IMU's die and the nRF54L15 chip's. Both read the chip they
 * sit on, not the water or the air.
 */
#ifndef TEMP_H
#define TEMP_H

/* Degrees C; NAN for a sensor that is missing or fails. Returns 0, or -EIO when both did.
 * Takes imu_dev_lock() for the IMU, so it may wait for the recorder's current sample.
 */
int temp_read(float *imu_c, float *chip_c);

#endif
