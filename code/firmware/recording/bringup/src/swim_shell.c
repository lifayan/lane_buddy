/* Shell command:  swim report          the swim report lines (see swim.h in reporting/):
 *                                      "swim position ...", "swim pool ...", then "swim saving
 *                                      report 7" (also for a part kept when the storage ran
 *                                      out; nothing once report 7 is deleted) or "swim not
 *                                      saved, report storage full" (or "... error") when the
 *                                      swim is (or could not be) saved as a report on the
 *                                      board (see report_shell.c), one "swim len ..." per
 *                                      length, "swim end ..."; first "swim: recomputing
 *                                      <n> samples" and "swim: recomputed in <s> s" when the
 *                                      analysis is rebuilt from the flash
 *                 swim pool            "swim pool 50 m" or "swim pool unset"
 *                 swim pool <m>        set and store the pool length (5 to 100 m, one decimal)
 *                 swim pool off        forget it
 *                 swim rest            "swim rest 15 s": a wall turn this long is a rest
 *                 swim rest <s>        set and store it (10 to 25 s, one decimal)
 *                 swim rest default    forget it (15 s)
 *                                      A change applies to the next recording or recompute.
 * Errors are one line, "swim: error, <reason>", the same over serial and BLE.
 */
#include <errno.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include "rec.h"
#include "swim_cfg.h"
#include "swim_run.h"

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "swim: error, %s", reason);
	return -EINVAL;
}

static int cmd_report(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	return swim_run_report(sh);
}

static int cmd_pool(const struct shell *sh, size_t argc, char **argv)
{
	char line[32];
	float m = 0.0f;

	if (argc == 2) {
		if (strcmp(argv[1], "off") != 0 && !swim_pool_parse(argv[1], &m)) {
			return reply_error(sh, "pool must be 5 to 100 m, or off");
		}
		if (swim_run_set_pool(m) != 0) {
			return reply_error(sh, "settings write failed");
		}
	}
	swim_pool_format(line, sizeof(line), swim_run_pool());
	shell_print(sh, "%s", line);
	return 0;
}

static int cmd_rest(const struct shell *sh, size_t argc, char **argv)
{
	char line[32];
	float s = 0.0f;

	if (argc == 2) {
		if (strcmp(argv[1], "default") != 0 && !swim_rest_parse(argv[1], &s)) {
			return reply_error(sh, "rest must be 10 to 25 s, or default");
		}
		if (swim_run_set_rest(s) != 0) {
			return reply_error(sh, "settings write failed");
		}
	}
	swim_rest_format(line, sizeof(line), swim_run_rest());
	shell_print(sh, "%s", line);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(swim_cmds,
	SHELL_CMD_ARG(report, NULL, "Swim report: lengths, strokes, turns", cmd_report, 1, 0),
	SHELL_CMD_ARG(pool, NULL, "Pool length: pool [<5-100 m>|off]", cmd_pool, 1, 1),
	SHELL_CMD_ARG(rest, NULL,
		      "Rest after a wall turn: rest [<10-25 s>|default], "
		      "for the next recording or recompute",
		      cmd_rest, 1, 1),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(swim, &swim_cmds, "Swim analysis: swim [report|pool|rest]", NULL);
