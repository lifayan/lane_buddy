/* Shell command:  report list           one line per saved report, oldest first:
 *                                       "report 7: 2026-12-29T09:31:00Z, complete, 12 lengths,
 *                                       600 m" ("time unknown"; complete, incomplete or in
 *                                       progress; "pool unset" instead of the metres), then
 *                                       "report end 3 reports, 241 free" (or ", full")
 *                 report show <n>       that report's line, "report temp imu 24.1 C (start
 *                                       27.8, end 23.6), chip 25.0 C (start 28.4, end 24.2)" (or
 *                                       "report temp none"), then the `swim report` lines of
 *                                       that swim with its own pool: "swim position ...",
 *                                       "swim pool ...", one "swim len ..." per length,
 *                                       "swim end ..."
 *                 report delete <n>     "report 7 deleted"
 *                 report delete all     "report deleted all" (not one being recorded)
 *                 report pool <n> <m>   correct a saved report's pool (5 to 100 m, one decimal):
 *                 report pool <n> off   "report 7 pool 50 m" / "report 7 pool unset"
 * Errors are one line, "report: error, <reason>", the same over serial and BLE.
 *
 * Every store call holds report_store_lock (report_flash.h); the lines are printed holding it,
 * so a report being recorded cannot change midway (the swim analysis only defers its writes).
 * A report is read from the flash a length at a time: nothing but the totals is kept in RAM.
 */
#include <errno.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include "report_flash.h"
#include "report_lines.h"
#include "swim.h"
#include "swim_cfg.h"

#define SHOW_LINE_MAX SWIM_REPORT_LINE_MAX

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "report: error, %s", reason);
	return -EINVAL;
}

static int reply_store_error(const struct shell *sh, int err, uint32_t number)
{
	char line[64];

	report_error_format(line, sizeof(line), err, number);
	shell_print(sh, "%s", line);
	return -EINVAL;
}

/* A report number: digits only, 1 or more. */
static bool parse_number(const char *s, uint32_t *n)
{
	unsigned long v = 0;
	int digits = 0;

	for (; *s >= '0' && *s <= '9'; s++) {
		if (++digits > 9) {
			return false;
		}
		v = v * 10 + (unsigned long)(*s - '0');
	}
	if (digits == 0 || *s != '\0' || v == 0) {
		return false;
	}
	*n = (uint32_t)v;
	return true;
}

/* ---- totals, streamed from the flash ---- */

static int sum_one(int i, const struct swim_length *l, void *ctx)
{
	ARG_UNUSED(i);
	swim_report_sum_add(ctx, l);
	return 0;
}

struct metres_walk {
	const struct swim_report_sum *sum;
	float pool_m, metres;
};

static int metres_one(int i, const struct swim_length *l, void *ctx)
{
	struct metres_walk *w = ctx;

	ARG_UNUSED(i);
	w->metres += swim_report_metres(w->sum, l, w->pool_m);
	return 0;
}

/* The report's totals (the settled position's lengths); 0 or a store error. */
static int report_sum(struct report_store *rs, const struct report_meta *m,
		      struct swim_report_sum *sum)
{
	enum swim_pos pos = SWIM_POS_UNKNOWN;
	int n;

	swim_report_sum_init(sum, (enum swim_pos)m->pos, m->truncated);
	n = report_store_lengths(rs, m->number, &pos, sum_one, sum);
	sum->pos = pos;
	return n < 0 ? n : 0;
}

/* Its distance by the swim report's own rule, with its own pool: the end line's metres. */
static float report_metres(struct report_store *rs, const struct report_meta *m,
			   const struct swim_report_sum *sum)
{
	struct metres_walk w = {sum, m->pool_m, 0};
	enum swim_pos pos;

	if (m->pool_m > 0 && sum->n > 0) {
		(void)report_store_lengths(rs, m->number, &pos, metres_one, &w);
	}
	return w.metres;
}

/* ---- list ---- */

struct list_walk {
	const struct shell *sh;
	struct report_store *rs;
};

static int list_one(const struct report_meta *m, void *ctx)
{
	struct list_walk *w = ctx;
	struct swim_report_sum sum;
	char line[SHOW_LINE_MAX];
	float metres = 0;

	if (m->pool_m > 0 && report_sum(w->rs, m, &sum) == 0) {
		metres = report_metres(w->rs, m, &sum);
	}
	report_list_format(line, sizeof(line), m, metres);
	shell_print(w->sh, "%s", line);
	return 0;
}

static int cmd_list(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	struct list_walk w = {sh, rs};
	char line[64];
	int n;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	(void)report_store_lock(K_FOREVER);
	n = report_store_list(rs, list_one, &w);
	if (n >= 0) {
		report_end_format(line, sizeof(line), n, report_store_free(rs));
	}
	report_store_unlock();
	if (n < 0) {
		return reply_store_error(sh, n, 0);
	}
	shell_print(sh, "%s", line);
	return 0;
}

/* ---- show ---- */

struct show_walk {
	const struct shell *sh;
	const struct swim_report_sum *sum;
	float pool_m, metres;
	uint32_t dropped;
};

static int show_one(int i, const struct swim_length *l, void *ctx)
{
	struct show_walk *w = ctx;
	char line[SHOW_LINE_MAX];

	if (i >= w->sum->n) {
		return 1; /* never: the report cannot change while the lock is held */
	}
	(void)swim_report_stream_line(w->sum, i + 2, l, w->pool_m, 0, w->dropped, line,
				      sizeof(line));
	shell_print(w->sh, "%s", line);
	w->metres += swim_report_metres(w->sum, l, w->pool_m);
	return 0;
}

static int show_locked(const struct shell *sh, struct report_store *rs, uint32_t number)
{
	struct report_meta m;
	struct report_temps t;
	struct swim_report_sum sum;
	struct show_walk w;
	char line[SHOW_LINE_MAX];
	enum swim_pos pos;
	int err = report_store_meta(rs, number, &m);

	if (err == 0) {
		err = report_sum(rs, &m, &sum);
	}
	if (err == 0) {
		err = report_store_temps(rs, number, &t);
	}
	if (err != 0) {
		return reply_store_error(sh, err, number);
	}
	report_list_format(line, sizeof(line), &m, report_metres(rs, &m, &sum));
	shell_print(sh, "%s", line);
	report_temp_format(line, sizeof(line), &t);
	shell_print(sh, "%s", line);

	w = (struct show_walk){sh, &sum, m.pool_m, 0, m.dropped};
	for (int i = 0; i < 2; i++) {
		(void)swim_report_stream_line(&sum, i, NULL, m.pool_m, 0, m.dropped, line,
					      sizeof(line));
		shell_print(sh, "%s", line);
	}
	if (swim_report_sum_count(&sum) > 3) {
		err = report_store_lengths(rs, number, &pos, show_one, &w);
		if (err != sum.n) {
			return reply_store_error(sh, err < 0 ? err : -EIO, number);
		}
	}
	(void)swim_report_stream_line(&sum, swim_report_sum_count(&sum) - 1, NULL, m.pool_m,
				      w.metres, m.dropped, line, sizeof(line));
	shell_print(sh, "%s", line);
	return 0;
}

static int cmd_show(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	uint32_t number;
	int err;

	ARG_UNUSED(argc);

	if (!parse_number(argv[1], &number)) {
		return reply_error(sh, "report number expected");
	}
	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	(void)report_store_lock(K_FOREVER);
	err = show_locked(sh, rs, number);
	report_store_unlock();
	return err;
}

/* ---- delete ---- */

/* The oldest report not being recorded. */
static int first_done(const struct report_meta *m, void *ctx)
{
	if (m->status == REPORT_IN_PROGRESS) {
		return 0;
	}
	*(uint32_t *)ctx = m->number;
	return 1;
}

/* One report at a time, so the swim analysis is never kept from its report for long. */
static int delete_all(struct report_store *rs)
{
	for (;;) {
		uint32_t number = 0;
		int err;

		(void)report_store_lock(K_FOREVER);
		(void)report_store_list(rs, first_done, &number);
		if (number == 0) {
			(void)report_store_delete_all(rs); /* any report whose header is unreadable */
			report_store_unlock();
			return 0;
		}
		err = report_store_delete(rs, number);
		report_store_unlock();
		if (err != 0) {
			return err;
		}
	}
}

static int cmd_delete(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	char line[64];
	uint32_t number = 0;
	int err;

	ARG_UNUSED(argc);

	if (strcmp(argv[1], "all") != 0 && !parse_number(argv[1], &number)) {
		return reply_error(sh, "report number or all expected");
	}
	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	if (number == 0) {
		err = delete_all(rs);
		if (err != 0) {
			return reply_store_error(sh, err, 0);
		}
		shell_print(sh, "report deleted all");
		return 0;
	}
	(void)report_store_lock(K_FOREVER);
	err = report_store_delete(rs, number);
	report_store_unlock();
	if (err != 0) {
		return reply_store_error(sh, err, number);
	}
	report_deleted_format(line, sizeof(line), number);
	shell_print(sh, "%s", line);
	return 0;
}

/* ---- pool ---- */

static int cmd_pool(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	char line[64];
	uint32_t number;
	float m = 0.0f;
	int err;

	ARG_UNUSED(argc);

	if (!parse_number(argv[1], &number)) {
		return reply_error(sh, "report number expected");
	}
	if (strcmp(argv[2], "off") != 0 && !swim_pool_parse(argv[2], &m)) {
		return reply_error(sh, "pool must be 5 to 100 m, or off");
	}
	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	(void)report_store_lock(K_FOREVER);
	err = report_store_set_pool(rs, number, m);
	report_store_unlock();
	if (err != 0) {
		return reply_store_error(sh, err, number);
	}
	report_pool_format(line, sizeof(line), number, m);
	shell_print(sh, "%s", line);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(report_cmds,
	SHELL_CMD_ARG(list, NULL, "Saved swim reports", cmd_list, 1, 0),
	SHELL_CMD_ARG(show, NULL, "A saved report: show <n>", cmd_show, 2, 0),
	SHELL_CMD_ARG(delete, NULL, "Delete a saved report: delete <n>|all", cmd_delete, 2, 0),
	SHELL_CMD_ARG(pool, NULL, "Correct a saved report's pool: pool <n> <5-100 m>|off",
		      cmd_pool, 3, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(report, &report_cmds, "Saved swim reports: report [list|show|delete|pool]",
		   NULL);
