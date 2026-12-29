/* Power off (System OFF), shared by the USR button / idle power-off and the shake check. */
#ifndef POWER_H
#define POWER_H

#include <zephyr/toolchain.h>

/* The end of every power-off: arms the IMU's shake watch (CONFIG_BRINGUP_SHAKE_WAKE_MG; if it
 * will not arm, cuts the IMU's power and leaves only the button), puts the external flash in
 * deep power-down, arms the button wake, clears the wake latches and enters System OFF.
 * The caller has already stopped BLE, the heartbeat and recording, or never started them.
 */
FUNC_NORETURN void power_enter_off(void);

#endif
