/* Battery check (XIAO): the LiPo voltage, read through the board's switched 2:1 divider on
 * AIN7 (P1.14). The divider is powered only while measuring (vbat_pwr, P1.15), so it does not
 * drain the battery. PASS when the voltage is within 3.0-4.3 V.
 *
 * SWIM reads its battery through the nPM1300 instead; that check comes with the PMIC
 * (design doc, Phase 2). The board describes the divider in devicetree as vbat_sense.
 */
#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/kernel.h>

#include "checks.h"

#define VBAT_NODE DT_NODELABEL(vbat_sense)

bool check_battery_present(void)
{
	return DT_NODE_EXISTS(VBAT_NODE);
}

#if DT_NODE_EXISTS(VBAT_NODE)

#define VBAT_MIN_MV 3000
#define VBAT_MAX_MV 4300
/* Seeed's example waits this long after switching the divider on. */
#define SETTLE_MS 100

static const struct adc_dt_spec ch = ADC_DT_SPEC_GET(VBAT_NODE);
static const struct device *const pwr = DEVICE_DT_GET(DT_NODELABEL(vbat_pwr));

/* Battery voltage in mV, or a negative error. */
static int read_mv(int32_t *mv)
{
	uint16_t raw;
	struct adc_sequence seq = {.buffer = &raw, .buffer_size = sizeof raw};
	int err, err2;

	if (!adc_is_ready_dt(&ch) || !device_is_ready(pwr)) {
		return -ENODEV;
	}
	err = adc_channel_setup_dt(&ch);
	if (err != 0) {
		return err;
	}
	err = regulator_enable(pwr);
	if (err != 0) {
		return err;
	}
	k_msleep(SETTLE_MS);
	(void)adc_sequence_init_dt(&ch, &seq);
	err = adc_read_dt(&ch, &seq);
	err2 = regulator_disable(pwr);
	if (err != 0) {
		return err;
	}
	if (err2 != 0) {
		return err2;
	}
	*mv = (int16_t)raw < 0 ? 0 : raw; /* single-ended: a slightly negative reading is 0 */
	err = adc_raw_to_millivolts_dt(&ch, mv);
	if (err != 0) {
		return err;
	}
	/* Undo the divider: the pin sees output / full of the battery voltage. */
	*mv = (int32_t)((int64_t)*mv * DT_PROP(VBAT_NODE, full_ohms) /
			DT_PROP(VBAT_NODE, output_ohms));
	return 0;
}

enum check_result check_battery_run(char *detail, size_t len)
{
	int32_t mv;
	int err = read_mv(&mv);

	if (err != 0) {
		snprintf(detail, len, "ADC error %d", err);
		return CHECK_FAIL;
	}
	snprintf(detail, len, "%d.%02d V%s", (int)(mv / 1000), (int)(mv % 1000 / 10),
		 mv < VBAT_MIN_MV ? ", low or no battery" : mv > VBAT_MAX_MV ? ", too high" : "");
	return mv >= VBAT_MIN_MV && mv <= VBAT_MAX_MV ? CHECK_PASS : CHECK_FAIL;
}

#else

enum check_result check_battery_run(char *detail, size_t len)
{
	snprintf(detail, len, "not on this board");
	return CHECK_SKIP;
}

#endif
