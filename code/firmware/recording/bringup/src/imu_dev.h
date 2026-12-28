/* The board's imu0 sensor, started on first use and shared by the imu check and the recorder. */
#ifndef IMU_DEV_H
#define IMU_DEV_H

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

/* Held by whoever is using the sensor (the imu check, or the recorder while it records), so
 * the two never drive it at the same time. Recursive, like every k_mutex.
 */
void imu_dev_lock(void);
void imu_dev_unlock(void);

#endif
