/* Deferred start of the board's imu0 sensor, shared by the imu check and the recorder. */
#include "imu_dev.h"

#include <stdio.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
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

#if DT_NODE_HAS_COMPAT(IMU_NODE, st_lsm6dsl)
/* LSM6DS3TR-C / LSM6DSL registers for the wake-on-shake set-up. */
#define REG_DRDY_PULSE_CFG_G 0x0B
#define REG_INT1_CTRL        0x0D
#define REG_CTRL1_XL         0x10
#define REG_CTRL2_G          0x11
#define REG_CTRL3_C          0x12
#define REG_CTRL6_C          0x15
#define REG_WAKE_UP_SRC      0x1B
#define REG_STATUS           0x1E
#define REG_OUTX_L_G         0x22
#define REG_TAP_CFG          0x58
#define REG_WAKE_UP_THS      0x5B
#define REG_WAKE_UP_DUR      0x5C
#define REG_MD1_CFG          0x5E

#define CTRL3_C_SW_RESET     0x01
#define XL_26HZ_8G           0x2C /* ODR_XL 26 Hz, FS_XL +/-8 g */
#define XL_LOW_POWER         0x10 /* CTRL6_C XL_HM_MODE: high-performance off */
#define TAP_CFG_WAKE_LATCHED 0x81 /* INTERRUPTS_ENABLE, LIR */
#define MD1_INT1_WU          0x20
#define WAKE_THS_MG_PER_LSB  125  /* full scale / 64 at +/-8 g */
#define WAKE_UP_SRC_WU_IA    0x08
#define STATUS_GDA           0x02
#define CTRL3_C_BDU_IF_INC   0x44 /* block data update, address auto-increment */
#define G_104HZ_2000DPS      0x4C /* ODR_G 104 Hz, FS_G +/-2000 dps (70 mdps/LSB) */

static const struct i2c_dt_spec imu_i2c = I2C_DT_SPEC_GET(IMU_NODE);

/* Registers back to their defaults: a wake-on-shake set-up survives System OFF (the IMU stays
 * powered), and the driver's own start-up (BOOT) does not clear it.
 */
static void soft_reset(void)
{
	if (i2c_reg_write_byte_dt(&imu_i2c, REG_CTRL3_C, CTRL3_C_SW_RESET) == 0) {
		k_msleep(1); /* reset takes about 50 us */
	}
}

int imu_dev_arm_wake(uint32_t threshold_mg)
{
	static const struct gpio_dt_spec int1 = GPIO_DT_SPEC_GET(IMU_NODE, irq_gpios);
	static const uint8_t regs[][2] = {
		{REG_INT1_CTRL, 0x00},           /* no data-ready on INT1 */
		{REG_DRDY_PULSE_CFG_G, 0x00},
		{REG_CTRL2_G, 0x00},             /* gyro off */
		{REG_CTRL1_XL, XL_26HZ_8G},
		{REG_CTRL6_C, XL_LOW_POWER},
		{REG_WAKE_UP_DUR, 0x00},
		{REG_TAP_CFG, TAP_CFG_WAKE_LATCHED},
		{REG_MD1_CFG, MD1_INT1_WU},
	};
	uint8_t ths = (uint8_t)CLAMP(DIV_ROUND_UP(threshold_mg, WAKE_THS_MG_PER_LSB), 1, 63);
	uint8_t src;
	int err = 0;

	imu_dev_lock();
	for (size_t i = 0; i < ARRAY_SIZE(regs) && err == 0; i++) {
		err = i2c_reg_write_byte_dt(&imu_i2c, regs[i][0], regs[i][1]);
	}
	err = err ?: i2c_reg_write_byte_dt(&imu_i2c, REG_WAKE_UP_THS, ths);
	/* The rate change itself can look like a jump: let it pass, then clear the latch. */
	for (int tries = 0; err == 0 && tries < 10; tries++) {
		k_msleep(100);
		err = i2c_reg_read_byte_dt(&imu_i2c, REG_WAKE_UP_SRC, &src);
		if (err == 0 && gpio_pin_get_dt(&int1) == 0) {
			imu_dev_unlock();
			return 0;
		}
	}
	imu_dev_unlock();
	return err != 0 ? -EIO : -EBUSY;
}

int imu_dev_wake_latched(bool *latched)
{
	uint8_t src;

	if (!i2c_is_ready_dt(&imu_i2c) ||
	    i2c_reg_read_byte_dt(&imu_i2c, REG_WAKE_UP_SRC, &src) != 0) {
		return -EIO;
	}
	*latched = (src & WAKE_UP_SRC_WU_IA) != 0;
	return 0;
}

int imu_dev_gyro_start(void)
{
	if (i2c_reg_write_byte_dt(&imu_i2c, REG_CTRL3_C, CTRL3_C_BDU_IF_INC) != 0 ||
	    i2c_reg_write_byte_dt(&imu_i2c, REG_CTRL2_G, G_104HZ_2000DPS) != 0) {
		return -EIO;
	}
	return 0;
}

int imu_dev_gyro_stop(void)
{
	return i2c_reg_write_byte_dt(&imu_i2c, REG_CTRL2_G, 0x00) == 0 ? 0 : -EIO;
}

int imu_dev_gyro_read(uint8_t raw[6])
{
	uint8_t status;

	if (i2c_reg_read_byte_dt(&imu_i2c, REG_STATUS, &status) != 0) {
		return -EIO;
	}
	if ((status & STATUS_GDA) == 0) {
		return 0;
	}
	return i2c_burst_read_dt(&imu_i2c, REG_OUTX_L_G, raw, 6) == 0 ? 1 : -EIO;
}
#else
static void soft_reset(void)
{
}

int imu_dev_arm_wake(uint32_t threshold_mg)
{
	ARG_UNUSED(threshold_mg);
	return -ENOTSUP;
}

int imu_dev_wake_latched(bool *latched)
{
	ARG_UNUSED(latched);
	return -ENOTSUP;
}

int imu_dev_gyro_start(void)
{
	return -ENOTSUP;
}

int imu_dev_gyro_stop(void)
{
	return -ENOTSUP;
}

int imu_dev_gyro_read(uint8_t raw[6])
{
	ARG_UNUSED(raw);
	return -ENOTSUP;
}
#endif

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
		soft_reset();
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
		/* A software reset (after a shake wake) keeps the last output, taken in another
		 * range: wait for two fresh samples and drop the first read.
		 */
		k_msleep(2 * 1000 / IMU_DEFAULT_HZ + 5);
		(void)sensor_sample_fetch(dev);
	}
	imu_dev_unlock();
	return dev;
}

#endif
