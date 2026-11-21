/* IMU check: the board's imu0 sensor answers, reads about 1 g at rest, and raises data-ready. */
#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

#include "checks.h"
#include "imu_math.h"

#define IMU_NODE DT_ALIAS(imu0)

bool check_imu_present(void)
{
	return DT_NODE_EXISTS(IMU_NODE);
}

#if DT_NODE_EXISTS(IMU_NODE)

/* LSM6DS3TR-C turn-on time is up to 35 ms after power-up; wait a little longer. */
#define IMU_BOOT_WAIT_MS 50

static K_SEM_DEFINE(drdy, 0, 1);
static bool init_tried;
static int init_err;

static void on_drdy(const struct device *dev, const struct sensor_trigger *trig)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(trig);
	k_sem_give(&drdy);
}

static float to_f(const struct sensor_value *v)
{
	return (float)sensor_value_to_double(v);
}

enum check_result check_imu_run(char *detail, size_t len)
{
	static const struct sensor_trigger trig = {
		.type = SENSOR_TRIG_DATA_READY,
		.chan = SENSOR_CHAN_ACCEL_XYZ,
	};
	const struct device *dev = DEVICE_DT_GET(IMU_NODE);
	struct sensor_value a[3];
	float mag;
	bool got;
	int err;

	if (!device_is_ready(dev)) {
		/* Boards that mark the IMU zephyr,deferred-init start it here, once the sensor has
		 * had time to boot. For an IMU Zephyr already started, device_init() just fails.
		 */
		if (!init_tried) {
			init_tried = true;
			k_msleep(IMU_BOOT_WAIT_MS);
			init_err = device_init(dev);
		}
		if (!device_is_ready(dev)) {
			snprintf(detail, len, "not ready (init %d, power rail?)", init_err);
			return CHECK_FAIL;
		}
	}

	/* Wait for data-ready first: it proves INT1, and guarantees the read below is a real
	 * sample (straight after start-up the output registers still hold zeros).
	 */
	k_sem_reset(&drdy);
	err = sensor_trigger_set(dev, &trig, on_drdy);
	if (err != 0) {
		snprintf(detail, len, "trigger error %d", err);
		return CHECK_FAIL;
	}
	got = k_sem_take(&drdy, K_MSEC(1000)) == 0;
	/* Detach the handler so a re-run starts clean. */
	(void)sensor_trigger_set(dev, &trig, NULL);
	if (!got) {
		snprintf(detail, len, "no data-ready on INT1");
		return CHECK_FAIL;
	}

	err = sensor_sample_fetch_chan(dev, SENSOR_CHAN_ACCEL_XYZ);
	if (err == 0) {
		err = sensor_channel_get(dev, SENSOR_CHAN_ACCEL_XYZ, a);
	}
	if (err != 0) {
		snprintf(detail, len, "read error %d", err);
		return CHECK_FAIL;
	}

	if (!imu_at_rest(to_f(&a[0]), to_f(&a[1]), to_f(&a[2]), &mag)) {
		imu_format_fail(detail, len, mag);
		return CHECK_FAIL;
	}

	snprintf(detail, len, "%s |a| %.2f m/s2, INT1 ok", DT_NODE_FULL_NAME(IMU_NODE), (double)mag);
	return CHECK_PASS;
}

#else

enum check_result check_imu_run(char *detail, size_t len)
{
	snprintf(detail, len, "not on this board");
	return CHECK_SKIP;
}

#endif
