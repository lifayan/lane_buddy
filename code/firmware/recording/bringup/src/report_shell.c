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
 *                 report temps <n>      every temperature reading of that report, oldest first:
 *                                       "report temp 1: 30.5 s, imu 25.0 C, chip 34.2 C" (time
 *                                       from the recording's start, "?" for a failed sensor),
 *                                       then "report temps end 66"
 *                 report delete <n>     "report 7 deleted"
 *                 report delete all     "report deleted all" (not one being recorded)
 *                 report pool <n> <m>   correct a saved report's pool (5 to 100 m, one decimal):
 *                 report pool <n> off   "report 7 pool 50 m" / "report 7 pool unset"
 * Errors are one line, "report: error, <reason>", the same over serial and BLE.
 *
 * Every store call holds report_store_lock (report_flash.h) for that call alone, and nothing is
 * printed while it is held: a slow link never keeps the swim analysis from saving (it waits
 * for the lock only when a recording ends). A report is read from the flash a few lengths at a
 * time: nothing but the totals and one batch is kept in RAM. A report being recorded may grow
 * meanwhile: `report show` covers the lengths its totals counted, `report temps` the readings
 * there are when it reaches the end.
 */
#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#include "report_flash.h"
#include "report_lines.h"
#include "swim.h"
#include "swim_cfg.h"

#define SHOW_LINE_MAX SWIM_REPORT_LINE_MAX
/* Lengths read per lock hold by `report show`. */
#define BATCH 8
/* Readings read per lock hold by `report temps` (12 bytes each on the shell's stack). */
#define TEMP_BATCH 32
/* A walk callback's "enough": above any length count. */
#define WALK_STOP 0x7fff0000

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "report: error, %s", reason);
	return -EINVAL;
}

/* number 0: an error about no one report. */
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

/* ---- store calls, each under the lock ---- */

static int meta_locked(struct report_store *rs, uint32_t number, struct report_meta *m)
{
	int err;

	(void)report_store_lock(K_FOREVER);
	err = report_store_meta(rs, number, m);
	report_store_unlock();
	return err;
}

/* Lengths from .. to - 1 of the report's settled position, each to fn. */
struct range_walk {
	int from, to;
	int (*fn)(int i, const struct swim_length *l, void *ctx);
	void *ctx;
};

static int range_one(int i, const struct swim_length *l, void *ctx)
{
	struct range_walk *w = ctx;

	if (i >= w->to) {
		return WALK_STOP;
	}
	return i >= w->from ? w->fn(i, l, w->ctx) : 0;
}

/* One lock hold: 0 or a store error; *pos is the report's settled position. */
static int lengths_locked(struct report_store *rs, uint32_t number, int from, int to,
			  enum swim_pos *pos, int (*fn)(int, const struct swim_length *, void *),
			  void *ctx)
{
	struct range_walk w = {from, to, fn, ctx};
	int n;

	*pos = SWIM_POS_UNKNOWN;
	(void)report_store_lock(K_FOREVER);
	n = report_store_lengths(rs, number, pos, range_one, &w);
	report_store_unlock();
	return n < 0 ? n : 0;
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

/* The report's totals (the settled position's lengths, as many as there are now) and its
 * distance by the swim report's own rule with its own pool (0 when unset): the end line's
 * metres. 0 or a store error.
 */
static int report_totals(struct report_store *rs, const struct report_meta *m,
			 struct swim_report_sum *sum, float *metres)
{
	struct metres_walk w = {sum, m->pool_m, 0};
	enum swim_pos pos, again;
	int err;

	swim_report_sum_init(sum, (enum swim_pos)m->pos, m->truncated);
	err = lengths_locked(rs, m->number, 0, WALK_STOP, &pos, sum_one, sum);
	sum->pos = pos;
	if (err == 0 && m->pool_m > 0 && sum->n > 0) {
		err = lengths_locked(rs, m->number, 0, sum->n, &again, metres_one, &w);
		if (err == 0 && again != pos) {
			err = -EAGAIN; /* the position settled meanwhile */
		}
	}
	*metres = w.metres;
	return err;
}

/* ---- list ---- */

/* The report numbers, oldest first: one store call reading only the sector headers, then each
 * report on its own (one whose summary cannot be read is left out, as report_store_list does).
 */
static K_MUTEX_DEFINE(list_lock);
static uint32_t numbers[REPORT_MAX_SECTORS]; /* under list_lock */

struct collect {
	int n;
};

static int collect_one(uint32_t number, bool in_progress, void *ctx)
{
	struct collect *c = ctx;

	ARG_UNUSED(in_progress);
	if (c->n < (int)ARRAY_SIZE(numbers)) {
		numbers[c->n++] = number;
	}
	return 0;
}

static int cmd_list(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	struct collect c = {0};
	char line[SHOW_LINE_MAX];
	int err, shown = 0, free;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	(void)k_mutex_lock(&list_lock, K_FOREVER);
	(void)report_store_lock(K_FOREVER);
	err = report_store_numbers(rs, collect_one, &c); /* headers only */
	report_store_unlock();
	for (int i = 0; err >= 0 && i < c.n; i++) {
		struct report_meta m;
		struct swim_report_sum sum;
		float metres = 0;

		if (meta_locked(rs, numbers[i], &m) != 0) {
			continue; /* deleted meanwhile */
		}
		if (m.pool_m > 0 && report_totals(rs, &m, &sum, &metres) != 0) {
			metres = 0;
		}
		report_list_format(line, sizeof(line), &m, metres);
		shell_print(sh, "%s", line);
		shown++;
	}
	(void)k_mutex_unlock(&list_lock);
	if (err < 0) {
		return reply_store_error(sh, err, 0);
	}
	(void)report_store_lock(K_FOREVER);
	free = report_store_free(rs);
	report_store_unlock();
	report_end_format(line, sizeof(line), shown, free);
	shell_print(sh, "%s", line);
	return 0;
}

/* ---- show ---- */

struct batch {
	int n;
	struct swim_length l[BATCH];
};

static int batch_one(int i, const struct swim_length *l, void *ctx)
{
	struct batch *b = ctx;

	ARG_UNUSED(i);
	b->l[b->n++] = *l;
	return 0;
}

static int cmd_show(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	struct report_meta m;
	struct report_temps t;
	struct swim_report_sum sum;
	char line[SHOW_LINE_MAX];
	uint32_t number;
	float metres = 0, done = 0;
	int err;

	ARG_UNUSED(argc);

	if (!parse_number(argv[1], &number)) {
		return reply_error(sh, "report number expected");
	}
	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	err = meta_locked(rs, number, &m);
	if (err == 0) {
		err = report_totals(rs, &m, &sum, &metres);
	}
	if (err == 0) {
		(void)report_store_lock(K_FOREVER);
		err = report_store_temps(rs, number, &t);
		report_store_unlock();
	}
	if (err != 0) {
		/* -EAGAIN (the position settled while the totals were read): "report changed" */
		return reply_store_error(sh, err, number);
	}
	report_list_format(line, sizeof(line), &m, metres);
	shell_print(sh, "%s", line);
	report_temp_format(line, sizeof(line), &t);
	shell_print(sh, "%s", line);
	for (int i = 0; i < 2; i++) {
		(void)swim_report_stream_line(&sum, i, NULL, m.pool_m, 0, m.dropped, line,
					      sizeof(line));
		shell_print(sh, "%s", line);
	}
	for (int k = 0; k + 3 < swim_report_sum_count(&sum); k += BATCH) {
		struct batch b = {0};
		int to = MIN(k + BATCH, sum.n);
		enum swim_pos pos;

		err = lengths_locked(rs, number, k, to, &pos, batch_one, &b);
		if (err == 0 && (pos != sum.pos || b.n != to - k)) {
			err = -EAGAIN; /* the position settled meanwhile, or the report went */
		}
		if (err != 0) {
			return reply_store_error(sh, err, number); /* -EAGAIN: "report changed" */
		}
		for (int j = 0; j < b.n; j++) {
			(void)swim_report_stream_line(&sum, k + j + 2, &b.l[j], m.pool_m, 0,
						      m.dropped, line, sizeof(line));
			shell_print(sh, "%s", line);
			done += swim_report_metres(&sum, &b.l[j], m.pool_m);
		}
	}
	(void)swim_report_stream_line(&sum, swim_report_sum_count(&sum) - 1, NULL, m.pool_m, done,
				      m.dropped, line, sizeof(line));
	shell_print(sh, "%s", line);
	return 0;
}

/* ---- temps ---- */

struct reading {
	uint32_t t_ds;
	float imu, chip;
};

/* Readings from .. from + TEMP_BATCH - 1, copied out. */
struct reading_batch {
	int from, n;
	struct reading r[TEMP_BATCH];
};

static int reading_one(int i, uint32_t t_ds, float imu, float chip, void *ctx)
{
	struct reading_batch *b = ctx;

	if (i >= b->from + TEMP_BATCH) {
		return WALK_STOP;
	}
	if (i >= b->from) {
		b->r[b->n++] = (struct reading){t_ds, imu, chip};
	}
	return 0;
}

/* A batch at a time, each under the lock and printed after it: a report being recorded lists
 * the readings it has when the walk reaches them.
 */
static int cmd_temps(const struct shell *sh, size_t argc, char **argv)
{
	struct report_store *rs = report_store_get();
	struct reading_batch b;
	char line[SHOW_LINE_MAX];
	uint32_t number;
	int err;

	ARG_UNUSED(argc);

	if (!parse_number(argv[1], &number)) {
		return reply_error(sh, "report number expected");
	}
	if (rs == NULL) {
		return reply_error(sh, "no report storage");
	}
	b.from = 0;
	do {
		b.n = 0;
		(void)report_store_lock(K_FOREVER);
		err = report_store_readings(rs, number, reading_one, &b);
		report_store_unlock();
		if (err < 0) {
			return reply_store_error(sh, err, number);
		}
		for (int j = 0; j < b.n; j++) {
			report_reading_format(line, sizeof(line), b.from + j + 1, b.r[j].t_ds,
					      b.r[j].imu, b.r[j].chip);
			shell_print(sh, "%s", line);
		}
		b.from += b.n;
	} while (b.n == TEMP_BATCH);
	report_temps_end_format(line, sizeof(line), b.from);
	shell_print(sh, "%s", line);
	return 0;
}

/* ---- delete ---- */

/* The oldest report not being recorded. */
static int first_done(uint32_t number, bool in_progress, void *ctx)
{
	if (in_progress) {
		return 0;
	}
	*(uint32_t *)ctx = number;
	return 1;
}

/* One report at a time, so the swim analysis is never kept from its report for long. Each
 * check for the report being recorded and its delete are one lock hold: a swim that finishes
 * meanwhile is never taken for a finished report to delete.
 */
static int delete_all(struct report_store *rs)
{
	for (;;) {
		uint32_t number = 0;
		int err;

		(void)report_store_lock(K_FOREVER);
		(void)report_store_numbers(rs, first_done, &number); /* headers only */
		if (number == 0) {
			(void)report_store_delete_all(rs); /* any report whose header is unreadable */
			report_store_unlock();
			return 0;
		}
		err = report_store_delete(rs, number); /* a finished report stays finished */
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
	SHELL_CMD_ARG(temps, NULL, "A saved report's temperature readings: temps <n>",
		      cmd_temps, 2, 0),
	SHELL_CMD_ARG(delete, NULL, "Delete a saved report: delete <n>|all", cmd_delete, 2, 0),
	SHELL_CMD_ARG(pool, NULL, "Correct a saved report's pool: pool <n> <5-100 m>|off",
		      cmd_pool, 3, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(report, &report_cmds, "Saved swim reports: report [list|show|temps|delete|pool]",
		   NULL);
