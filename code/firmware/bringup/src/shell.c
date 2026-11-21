/* Shell command:  test            list the checks
 *                 test all        run every check, including the active ones, with summary
 *                 test <name>     run one check
 */
#include <errno.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include "checks.h"

static void print_names(const struct shell *sh)
{
	shell_fprintf(sh, SHELL_NORMAL, "checks:");
	for (size_t i = 0; i < checks_count; i++) {
		shell_fprintf(sh, SHELL_NORMAL, " %s", checks[i].name);
	}
	shell_fprintf(sh, SHELL_NORMAL, "\nand: test all\n");
}

/* report_out_t that writes to the shell that ran the command (UART or BLE). */
static void out_shell(void *ctx, const char *line)
{
	shell_print((const struct shell *)ctx, "%s", line);
}

static int cmd_test(const struct shell *sh, size_t argc, char **argv)
{
	const struct check_def *c;

	if (argc < 2) {
		print_names(sh);
		return 0;
	}
	if (strcmp(argv[1], "all") == 0) {
		checks_run_all(false, out_shell, (void *)sh);
		return 0;
	}
	c = checks_find(argv[1]);
	if (c == NULL) {
		shell_error(sh, "unknown check '%s'", argv[1]);
		print_names(sh);
		return -EINVAL;
	}
	checks_run_one(c, false, NULL, out_shell, (void *)sh);
	return 0;
}

SHELL_CMD_ARG_REGISTER(test, NULL, "Run bring-up checks: test [all|<name>]", cmd_test, 1, 1);
