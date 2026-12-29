/* Shell command:  clock           "clock <UTC Unix seconds>" or "clock unset"
 *                 clock set <s>   set it, the same reply
 * Errors are one line, "clock: error, <reason>", the same over serial and BLE.
 */
#include "clock.h"

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#include "clock_temp_fmt.h"

static struct k_spinlock lock;
static int64_t boot_ms; /* the Unix time in ms at uptime 0; 0: not set. Under lock. */

int64_t clock_now(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	int64_t at = boot_ms;

	k_spin_unlock(&lock, key);
	return at == 0 ? -1 : (at + k_uptime_get()) / 1000;
}

int clock_set(int64_t s)
{
	k_spinlock_key_t key;
	int64_t at;

	if (s < CLOCK_MIN_UNIX) {
		return -EINVAL;
	}
	at = s * 1000 - k_uptime_get();
	key = k_spin_lock(&lock);
	boot_ms = at;
	k_spin_unlock(&lock, key);
	return 0;
}

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "clock: error, %s", reason);
	return -EINVAL;
}

static int reply_clock(const struct shell *sh)
{
	char line[32];

	clock_format(line, sizeof(line), clock_now());
	shell_print(sh, "%s", line);
	return 0;
}

static int cmd_clock(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argv);

	if (argc > 1) {
		return reply_error(sh, "use clock or clock set <s>");
	}
	return reply_clock(sh);
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	int64_t s;

	if (argc != 2 || !clock_parse(argv[1], &s) || clock_set(s) != 0) {
		return reply_error(sh, "time must be UTC Unix seconds, 1700000000 or later");
	}
	return reply_clock(sh);
}

SHELL_STATIC_SUBCMD_SET_CREATE(clock_cmds,
	SHELL_CMD_ARG(set, NULL, "Set the time: set <UTC Unix seconds>", cmd_set, 1,
		      SHELL_OPT_ARG_CHECK_SKIP),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_ARG_REGISTER(clock, &clock_cmds, "Time of day: clock [set <s>]", cmd_clock, 1,
		       SHELL_OPT_ARG_CHECK_SKIP);
