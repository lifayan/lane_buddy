/* IMU check: the board's imu0 sensor answers, reads about 1 g at rest, and raises data-ready. */
#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

#include "checks.h"
#include "imu_dev.h"
#include "imu_math.h"
#include "rec.h"

#define IMU_NODE DT_ALIAS(imu0)

bool check_imu_present(void)
{
	return DT_NODE_EXISTS(IMU_NODE);
}

#if DT_NODE_EXISTS(IMU_NODE)

static K_SEM_DEFINE(drdy, 0, 1);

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

static enum check_result run(char *detail, size_t len)
{
	static const struct sensor_trigger trig = {
		.type = SENSOR_TRIG_DATA_READY,
		.chan = SENSOR_CHAN_ACCEL_XYZ,
	};
	const struct device *dev;
	struct sensor_value a[3];
	float mag;
	bool got;
	int err;

	dev = imu_dev_get(detail, len);
	if (dev == NULL) {
		return CHECK_FAIL;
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

enum check_result check_imu_run(char *detail, size_t len)
{
	enum check_result r;

	/* The recorder holds the sensor while it records; don't touch it then. */
	imu_dev_lock();
	if (rec_is_recording()) {
		snprintf(detail, len, "busy: recording");
		r = CHECK_SKIP;
	} else {
		r = run(detail, len);
	}
	imu_dev_unlock();
	return r;
}

#else

enum check_result check_imu_run(char *detail, size_t len)
{
	snprintf(detail, len, "not on this board");
	return CHECK_SKIP;
}

#endif
