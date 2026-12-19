/* Blinks led0 at 1 Hz so a running board is visible at a glance, fast (5 Hz) while the motion
 * recorder records. Built only if the board has led0.
 */
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#include "heartbeat.h"
#include "rec.h"

#if DT_NODE_EXISTS(DT_ALIAS(led0))

static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

static void heartbeat(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	if (!gpio_is_ready_dt(&led) || gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE) != 0) {
		return;
	}
	for (;;) {
		gpio_pin_toggle_dt(&led);
		k_msleep(rec_is_recording() ? 100 : 500);
	}
}

K_THREAD_DEFINE(heartbeat_tid, 512, heartbeat, NULL, NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO,
		0, 0);

void heartbeat_stop(void)
{
	k_thread_suspend(heartbeat_tid);
	(void)gpio_pin_configure_dt(&led, GPIO_DISCONNECTED);
}

#else

void heartbeat_stop(void)
{
}

#endif
