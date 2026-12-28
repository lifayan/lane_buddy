/* The swim analysis's settings as the shell and the stored values see them: the pool length
 * and the IMU's clock factor. Plain C, no Zephyr headers.
 */
#ifndef SWIM_CFG_H
#define SWIM_CFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SWIM_POOL_MIN_M 5.0f
#define SWIM_POOL_MAX_M 100.0f
/* A clock factor outside this is a bad measurement, never a real IMU clock. */
#define SWIM_CLOCK_MIN 0.9f
#define SWIM_CLOCK_MAX 1.1f
/* The factor is measured only on recordings at least this long. */
#define SWIM_CLOCK_MIN_MS 60000u

/* A pool length in metres: digits with at most one decimal (50, 33.3), from 5 to 100.
 * Sets *m only when it returns true.
 */
bool swim_pool_parse(const char *s, float *m);

/* "swim pool 50 m" (one decimal when not whole, as the report has it), or "swim pool unset"
 * for m <= 0. snprintf semantics.
 */
int swim_pool_format(char *out, size_t cap, float m);

/* True for a usable clock factor (SWIM_CLOCK_MIN .. SWIM_CLOCK_MAX). */
bool swim_clock_valid(float f);

/* The IMU's real rate over its nominal one: samples / (duration s x nominal_hz). 0 when the
 * recording is shorter than SWIM_CLOCK_MIN_MS or the factor is not valid.
 */
float swim_clock_factor(uint32_t samples, uint32_t duration_ms, uint16_t nominal_hz);

#endif
