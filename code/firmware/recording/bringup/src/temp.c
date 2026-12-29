/* Shell command:  temp   "temp imu 24.1 C, chip 25.0 C", "?" for a sensor that failed */
#include "temp.h"

#include <errno.h>
#include <math.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/shell/shell.h>

#include "clock_temp_fmt.h"
#include "imu_dev.h"

/* The die temperature of a sensor that is ready. */
static float die_temp(const struct device *dev)
{
	struct sensor_value v;

	if (sensor_sample_fetch_chan(dev, SENSOR_CHAN_DIE_TEMP) != 0 ||
	    sensor_channel_get(dev, SENSOR_CHAN_DIE_TEMP, &v) != 0) {
		return NAN;
	}
	return (float)sensor_value_to_double(&v);
}

static float imu_temp(void)
{
	float c = NAN;
#if DT_NODE_EXISTS(DT_ALIAS(imu0))
	const struct device *imu;
	char why[48];

	/* Held over the read only: the sampler waits at most one two-byte transfer. */
	imu_dev_lock();
	imu = imu_dev_get(why, sizeof(why));
	if (imu != NULL) {
		c = die_temp(imu);
	}
	imu_dev_unlock();
#endif
	return c;
}

static float chip_temp(void)
{
#if DT_HAS_COMPAT_STATUS_OKAY(nordic_nrf_temp)
	const struct device *dev = DEVICE_DT_GET_ONE(nordic_nrf_temp);

	if (device_is_ready(dev)) {
		return die_temp(dev);
	}
#endif
	return NAN;
}

int temp_read(float *imu_c, float *chip_c)
{
	*imu_c = imu_temp();
	*chip_c = chip_temp();
	return isnan(*imu_c) && isnan(*chip_c) ? -EIO : 0;
}

static int cmd_temp(const struct shell *sh, size_t argc, char **argv)
{
	char line[64];
	float imu, chip;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	(void)temp_read(&imu, &chip); /* a failed sensor shows as "?" */
	temp_format(line, sizeof(line), imu, chip);
	shell_print(sh, "%s", line);
	return 0;
}

SHELL_CMD_ARG_REGISTER(temp, NULL, "IMU and chip temperature", cmd_temp, 1, 0);
