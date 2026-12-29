/* The board's imu0 sensor, started on first use and shared by the imu check and the recorder. */
#ifndef IMU_DEV_H
#define IMU_DEV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/device.h>

/* Starts the sensor if its board defers it (waits 50 ms for it to boot, then device_init) with
 * accelerometer and gyro at 104 Hz. NULL, with the reason in err, when it is not ready.
 * Only call it on boards with imu0.
 */
const struct device *imu_dev_get(char *err, size_t len);

/* Sets accelerometer and gyro to the same output rate (one the driver knows, e.g. 52, 104). */
int imu_dev_set_rate(const struct device *dev, uint16_t hz);

/* LSM6DS3TR-C only (st,lsm6dsl): leaves the sensor watching for a strong shake while the
 * board is off. Gyro off, accelerometer at 26 Hz in low-power mode, and the wake-up event
 * (a change between two samples above threshold_mg on any axis, 125 mg steps) latched high
 * on INT1. Returns 0 once INT1 is low and armed, -ENOTSUP on other sensors, -EIO on a bus
 * error, -EBUSY when INT1 will not go low (the board is moving). The next imu_dev_get()
 * undoes all of it with a software reset.
 */
int imu_dev_arm_wake(uint32_t threshold_mg);

/* LSM6DS3TR-C only, by raw register access with the driver not started (the shake check at
 * wake, src/shake_wake.c). Each returns -ENOTSUP on other sensors and -EIO on a bus error.
 *
 * imu_dev_wake_latched: whether the wake-up event armed by imu_dev_arm_wake() has latched
 * (WAKE_UP_SRC WU_IA). Reading it clears the latch and lets INT1 go low.
 * imu_dev_gyro_start: gyro on at 104 Hz, +/-2000 dps, block data update on; the
 * accelerometer is left as it is.
 * imu_dev_gyro_stop: gyro back to power-down (CTRL2_G 0), the accelerometer left as it is.
 * imu_dev_gyro_read: 1 with a new gyro sample's OUTX_L_G..OUTZ_H_G in raw, 0 when none is
 * ready yet (STATUS_REG GDA).
 */
int imu_dev_wake_latched(bool *latched);
int imu_dev_gyro_start(void);
int imu_dev_gyro_stop(void);
int imu_dev_gyro_read(uint8_t raw[6]);

/* Held by whoever is using the sensor (the imu check, or the recorder while it records), so
 * the two never drive it at the same time. Recursive, like every k_mutex.
 */
void imu_dev_lock(void);
void imu_dev_unlock(void);

#endif
