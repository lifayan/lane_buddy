/* The `clock` and `temp` shell lines, and the time `clock set` takes. Plain C, no Zephyr
 * headers. The web page and the app parse these exact formats.
 */
#ifndef CLOCK_TEMP_FMT_H
#define CLOCK_TEMP_FMT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* An earlier time (November 2023) is a clock that was never set, not a real one. */
#define CLOCK_MIN_UNIX 1700000000

/* UTC Unix seconds, digits only, at least CLOCK_MIN_UNIX. Sets *s only when it returns true. */
bool clock_parse(const char *str, int64_t *s);

/* "clock 1767000000", or "clock unset" for s < 0. snprintf semantics. */
int clock_format(char *out, size_t cap, int64_t s);

/* "24.1", "-0.5" or "?" for a NAN, one decimal. Through whole tenths, so -0.04 is "0.0",
 * not "-0.0". */
void temp_degrees(char out[16], float c);

/* "temp imu 24.1 C, chip 25.0 C", one decimal; "?" for a NAN. snprintf semantics. */
int temp_format(char *out, size_t cap, float imu_c, float chip_c);

#endif
