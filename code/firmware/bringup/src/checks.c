#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "checks.h"

#define CHECK(n, is_active)                                                                        \
	{.name = #n, .active = is_active, .present = check_##n##_present, .run = check_##n##_run}

/* Order matters: VIO is raised before the flash and display are touched (design doc). */
const struct check_def checks[] = {
	CHECK(pmic, false),    CHECK(vio, false),   CHECK(lfxo, false),  CHECK(battery, false),
	CHECK(imu, false),     CHECK(flash, false), CHECK(ble, false),   CHECK(display, true),
	CHECK(motor, true),    CHECK(button, true),
};
const size_t checks_count = ARRAY_SIZE(checks);

/* k_mutex is recursive for its owner, so checks_run_all can call checks_run_one under it. */
static K_MUTEX_DEFINE(run_lock);

void report_out_printk(void *ctx, const char *line)
{
	ARG_UNUSED(ctx);
	printk("%s\n", line);
}

const struct check_def *checks_find(const char *name)
{
	for (size_t i = 0; i < checks_count; i++) {
		if (strcmp(checks[i].name, name) == 0) {
			return &checks[i];
		}
	}
	return NULL;
}

enum check_result checks_run_one(const struct check_def *c, bool at_boot, struct report_tally *t,
				 report_out_t out, void *ctx)
{
	char detail[96];
	char line[128];
	enum check_result r;

	k_mutex_lock(&run_lock, K_FOREVER);
	if (!c->present()) {
		r = CHECK_SKIP;
		snprintf(detail, sizeof(detail), "not on this board");
	} else if (c->active && at_boot) {
		r = CHECK_WAIT;
		snprintf(detail, sizeof(detail), "type: test %s", c->name);
	} else {
		detail[0] = '\0';
		r = c->run(detail, sizeof(detail));
	}

	report_format_line(line, sizeof(line), r, c->name, detail);
	out(ctx, line);
	if (t != NULL) {
		report_tally_add(t, r);
	}
	k_mutex_unlock(&run_lock);
	return r;
}

void checks_run_all(bool at_boot, report_out_t out, void *ctx)
{
	struct report_tally t = {0};
	char line[96];

	k_mutex_lock(&run_lock, K_FOREVER);
	snprintf(line, sizeof(line), "=== lapbuddy bring-up 0.1  %s ===", CONFIG_BOARD_TARGET);
	out(ctx, line);
	for (size_t i = 0; i < checks_count; i++) {
		checks_run_one(&checks[i], at_boot, &t, out, ctx);
	}
	report_format_summary(line, sizeof(line), &t);
	out(ctx, line);
	k_mutex_unlock(&run_lock);
}
