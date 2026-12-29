/* The time of day, set by the page or app at each connect (`clock set`) and kept from uptime.
 * Lost at power-off: there is no clock battery.
 */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

/* UTC Unix seconds, or -1 when not set since power-on. */
int64_t clock_now(void);

/* -EINVAL for a time before CLOCK_MIN_UNIX (logic/clock_temp_fmt.h). */
int clock_set(int64_t s);

#endif
