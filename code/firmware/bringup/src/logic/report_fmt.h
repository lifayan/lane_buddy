/* Report lines and summary for the bring-up checks. Plain C, no Zephyr headers. */
#ifndef REPORT_FMT_H
#define REPORT_FMT_H

#include <stddef.h>

enum check_result { CHECK_PASS, CHECK_FAIL, CHECK_SKIP, CHECK_WAIT };

struct report_tally {
	int pass, fail, skip, wait;
};

const char *report_tag(enum check_result r);
void report_tally_add(struct report_tally *t, enum check_result r);

/* "[TAG] name    detail" with the name left-aligned in 8 columns. snprintf semantics. */
int report_format_line(char *out, size_t len, enum check_result r, const char *name,
		       const char *detail);

/* "P passed, F failed" plus ", S skipped" and ", W waiting" when non-zero. snprintf semantics. */
int report_format_summary(char *out, size_t len, const struct report_tally *t);

#endif
