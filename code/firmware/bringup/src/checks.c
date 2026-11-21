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

const struct check_def *checks_find(const char *name)
{
	for (size_t i = 0; i < checks_count; i++) {
		if (strcmp(checks[i].name, name) == 0) {
			return &checks[i];
		}
	}
	return NULL;
}

enum check_result checks_run_one(const struct check_def *c, bool at_boot, struct report_tally *t)
{
	char detail[96];
	char line[128];
	enum check_result r;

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
	printk("%s\n", line);
	if (t != NULL) {
		report_tally_add(t, r);
	}
	return r;
}

void checks_run_all(bool at_boot)
{
	struct report_tally t = {0};
	char summary[80];

	printk("=== lapbuddy bring-up 0.1  %s ===\n", CONFIG_BOARD_TARGET);
	for (size_t i = 0; i < checks_count; i++) {
		checks_run_one(&checks[i], at_boot, &t);
	}
	report_format_summary(summary, sizeof(summary), &t);
	printk("%s\n", summary);
}
