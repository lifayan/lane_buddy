#include <stdio.h>

#include "report_fmt.h"

const char *report_tag(enum check_result r)
{
	switch (r) {
	case CHECK_PASS:
		return "PASS";
	case CHECK_FAIL:
		return "FAIL";
	case CHECK_SKIP:
		return "SKIP";
	case CHECK_WAIT:
		return "WAIT";
	}
	return "????";
}

void report_tally_add(struct report_tally *t, enum check_result r)
{
	switch (r) {
	case CHECK_PASS:
		t->pass++;
		break;
	case CHECK_FAIL:
		t->fail++;
		break;
	case CHECK_SKIP:
		t->skip++;
		break;
	case CHECK_WAIT:
		t->wait++;
		break;
	}
}

int report_format_line(char *out, size_t len, enum check_result r, const char *name,
		       const char *detail)
{
	return snprintf(out, len, "[%s] %-8s %s", report_tag(r), name, detail);
}

/* Appends at offset n without writing past len; returns the new would-be length. */
static int append_count(char *out, size_t len, int n, const char *word, int count)
{
	size_t at = (size_t)n < len ? (size_t)n : len;

	return n + snprintf(out + at, len - at, ", %d %s", count, word);
}

int report_format_summary(char *out, size_t len, const struct report_tally *t)
{
	int n = snprintf(out, len, "%d passed, %d failed", t->pass, t->fail);

	if (t->skip) {
		n = append_count(out, len, n, "skipped", t->skip);
	}
	if (t->wait) {
		n = append_count(out, len, n, "waiting", t->wait);
	}
	return n;
}
