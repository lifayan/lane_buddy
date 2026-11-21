/* The ordered list of bring-up checks and the code that runs and reports them. */
#ifndef CHECKS_H
#define CHECKS_H

#include <stdbool.h>
#include <stddef.h>

#include "report_fmt.h"

struct check_def {
	const char *name;
	bool active; /* drives hardware or changes data: WAIT at boot, runs only on command */
	bool (*present)(void);
	enum check_result (*run)(char *detail, size_t len);
};

extern const struct check_def checks[];
extern const size_t checks_count;

/* Exact, case-sensitive match. NULL if there is no check with that name. */
const struct check_def *checks_find(const char *name);

/* Absent -> SKIP "not on this board"; active at boot -> WAIT; otherwise runs it.
 * Prints the report line and adds the result to *t (t may be NULL).
 */
enum check_result checks_run_one(const struct check_def *c, bool at_boot, struct report_tally *t);

/* Header line, every check in order, then the summary line. */
void checks_run_all(bool at_boot);

/* Each check file defines these two functions. */
#define CHECK_DECLARE(n)                                                                           \
	bool check_##n##_present(void);                                                            \
	enum check_result check_##n##_run(char *detail, size_t len)

CHECK_DECLARE(pmic);
CHECK_DECLARE(vio);
CHECK_DECLARE(lfxo);
CHECK_DECLARE(battery);
CHECK_DECLARE(imu);
CHECK_DECLARE(flash);
CHECK_DECLARE(ble);
CHECK_DECLARE(display);
CHECK_DECLARE(motor);
CHECK_DECLARE(button);

#endif
