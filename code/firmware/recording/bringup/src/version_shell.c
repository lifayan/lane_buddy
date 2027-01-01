/* Shell command:  version   "version <major>.<minor>.<patch>", from the VERSION file, which
 * also versions the signed MCUboot image. Firmware before 0.0.1 answers
 * "version: command not found".
 */
#include <zephyr/shell/shell.h>

#include <app_version.h>

#include "version_fmt.h"

static int cmd_version(const struct shell *sh, size_t argc, char **argv)
{
	char line[32];
	int len;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	len = version_line(line, sizeof(line), APP_VERSION_MAJOR, APP_VERSION_MINOR,
			   APP_PATCHLEVEL);
	if (len < 0) {
		return len;
	}
	shell_print(sh, "%s", line);
	return 0;
}

SHELL_CMD_REGISTER(version, NULL, "Firmware version", cmd_version);
