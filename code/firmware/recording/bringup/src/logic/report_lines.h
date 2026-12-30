/* The `report` shell lines and the `swim saving` line of `swim report`. Plain C, no Zephyr
 * headers. The web page and the app parse these exact formats (shared cases in
 * code/bt-web/test/protocol-cases.json).
 */
#ifndef REPORT_LINES_H
#define REPORT_LINES_H

#include <stddef.h>
#include <stdint.h>

#include "report_store.h"

/* "2026-12-29T09:31:00Z" (UTC), or "time unknown" for s < 0. snprintf semantics. */
int report_time_format(char *out, size_t cap, int64_t s);

/* "report 7: 2026-12-29T09:31:00Z, complete, 12 lengths, 600 m": the time (or "time unknown"),
 * the status (complete, incomplete or in progress), m->lengths, and metres (whole when whole,
 * else one decimal; the caller computes it with the swim report's own rule), or "pool unset"
 * instead of the metres when m->pool_m <= 0. snprintf semantics.
 */
int report_list_format(char *out, size_t cap, const struct report_meta *m, float metres);

/* "report end 3 reports, 241 free", or "report end 3 reports, full" when free is 0. */
int report_end_format(char *out, size_t cap, int count, int free);

/* "report temp imu 24.1 C (start 27.8, end 23.6), chip 25.0 C (start 28.4, end 24.2)": the
 * median, first and last reading per sensor ("?" where a sensor has none), or
 * "report temp none" when neither has a reading. snprintf semantics.
 */
int report_temp_format(char *out, size_t cap, const struct report_temps *t);

/* A `report temps` reading: "report temp 1: 30.5 s, imu 25.0 C, chip 34.2 C", i counting from
 * 1, t_ds in tenths of a second (one decimal), each sensor one decimal or "?" for a NAN.
 * snprintf semantics.
 */
int report_reading_format(char *out, size_t cap, int i, uint32_t t_ds, float imu_c,
			  float chip_c);

/* "report temps end 66": the last line of `report temps`, with the readings listed. */
int report_temps_end_format(char *out, size_t cap, int count);

/* "report 7 pool 50 m" (one decimal when not whole), or "report 7 pool unset" for m <= 0. */
int report_pool_format(char *out, size_t cap, uint32_t number, float pool_m);

/* "report 7 deleted". */
int report_deleted_format(char *out, size_t cap, uint32_t number);

/* "report: error, <reason>" for a store error about report number: -EBUSY "report 7 is in
 * progress", -ENOENT "no report 9", -ENOSPC "report storage full", -EAGAIN (the report changed
 * while `report show` read it) "report changed, run report show again", else "flash error
 * (<err>)".
 * number 0 (an error about no one report, as in `report list`): "flash error (<err>)" for any
 * error but -ENOSPC.
 */
int report_error_format(char *out, size_t cap, int err, uint32_t number);

/* The `swim report` line after `swim pool`: "swim saving report 7" for a report number > 0,
 * "swim not saved, report storage full" for -ENOSPC, "swim not saved, report storage error"
 * for any other negative value (a write failed and the saving stopped).
 */
int report_saving_format(char *out, size_t cap, int number);
/* What `swim report` says of report number (> 0) once a write to it failed with err, kept being
 * the lengths the store took before: still number when it ran out of space with a part kept
 * (the report stays, incomplete); -ENOSPC when nothing was kept; -EIO for any other error. */
int report_saving_failed(int number, int err, unsigned int kept);

#endif
