/* Deferred start of the board's imu0 sensor, shared by the imu check and the recorder. */
#include "imu_dev.h"

#include <stdio.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

#define IMU_NODE DT_ALIAS(imu0)

static K_MUTEX_DEFINE(imu_lock);

void imu_dev_lock(void)
{
	(void)k_mutex_lock(&imu_lock, K_FOREVER);
}

void imu_dev_unlock(void)
{
	(void)k_mutex_unlock(&imu_lock);
}

#if DT_NODE_EXISTS(IMU_NODE)

/* LSM6DS3TR-C turn-on time is up to 35 ms after power-up; wait a little longer. */
#define IMU_BOOT_WAIT_MS 50
#define IMU_DEFAULT_HZ 104

int imu_dev_set_rate(const struct device *dev, uint16_t hz)
{
	const struct sensor_value v = {.val1 = hz};
	int err = sensor_attr_set(dev, SENSOR_CHAN_ACCEL_XYZ, SENSOR_ATTR_SAMPLING_FREQUENCY, &v);

	return err != 0 ? err
			: sensor_attr_set(dev, SENSOR_CHAN_GYRO_XYZ, SENSOR_ATTR_SAMPLING_FREQUENCY,
					  &v);
}

const struct device *imu_dev_get(char *err, size_t len)
{
	const struct device *dev = DEVICE_DT_GET(IMU_NODE);
	static bool rate_set;
	int ret;

	imu_dev_lock();
	/* Boards that mark the IMU zephyr,deferred-init start it here, once the sensor has had
	 * time to boot. Zephyr records a failed start in init_res (positive errno), whether the
	 * start happened at boot or here.
	 */
	if (!dev->state->initialized) {
		k_msleep(IMU_BOOT_WAIT_MS);
		(void)device_init(dev);
	}
	if (!device_is_ready(dev)) {
		imu_dev_unlock();
		snprintf(err, len, "not ready (init -%u, power rail?)", dev->state->init_res);
		return NULL;
	}
	/* The board leaves both rates to runtime, so the recorder can change them. */
	if (!rate_set) {
		ret = imu_dev_set_rate(dev, IMU_DEFAULT_HZ);
		if (ret != 0) {
			imu_dev_unlock();
			snprintf(err, len, "rate error %d", ret);
			return NULL;
		}
		rate_set = true;
	}
	imu_dev_unlock();
	return dev;
}

#endif
