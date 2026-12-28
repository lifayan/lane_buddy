/* Shell command:  label                  "label: <text>" or "label: none"
 *                 label set <text...>    store it (up to 40 bytes, UTF-8), the same reply
 *                 label clear            forget it, "label: none"
 * Errors are one line, "label: error, <reason>", the same over serial and BLE. The label is a
 * person's name for the board (a body position, a swimmer), kept in settings as board/label;
 * the Bluetooth name does not change.
 *
 * The Zephyr shell drops input bytes >= 0x80, so UTF-8 is sent with the shell's own escapes
 * inside quotes: label set "\xe5\xb7\xa6". The page and the app do that (labelCommand).
 */
#include <errno.h>
#include <string.h>

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/printk.h>

#include "label_text.h"

#define KEY "board/label"

static K_MUTEX_DEFINE(label_lock);
static char label[LABEL_MAX + 1]; /* under label_lock; "" is no label */

/* Text that would read back as another reply ("label: none", "label: error, ..."). */
static bool reserved(const char *s)
{
	return strcmp(s, "none") == 0 || strncmp(s, "error, ", 7) == 0 ||
	       strcmp(s, "command not found") == 0;
}

static int label_settings_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;
	char v[LABEL_MAX + 1];

	if (settings_name_steq(name, "label", &next) && next == NULL) {
		if (len > 0 && len <= LABEL_MAX && read_cb(cb_arg, v, len) == (ssize_t)len) {
			v[len] = '\0';
			if (strlen(v) == len) {
				(void)label_text_clean(label, sizeof(label), v);
			}
		}
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(board, "board", NULL, label_settings_set, NULL, NULL);

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "label: error, %s", reason);
	return -EINVAL;
}

static int reply_label(const struct shell *sh)
{
	char v[LABEL_MAX + 1];

	(void)k_mutex_lock(&label_lock, K_FOREVER);
	strcpy(v, label);
	(void)k_mutex_unlock(&label_lock);
	shell_print(sh, "label: %s", v[0] != '\0' ? v : "none");
	return 0;
}

/* Stores v ("" forgets it); the label in RAM changes only once that has worked. */
static int store(const char *v)
{
	int err;

	(void)k_mutex_lock(&label_lock, K_FOREVER);
	err = v[0] != '\0' ? settings_save_one(KEY, v, strlen(v)) : settings_delete(KEY);
	if (err == 0) {
		strcpy(label, v);
	}
	(void)k_mutex_unlock(&label_lock);
	return err;
}

static int cmd_label(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argv);

	if (argc > 1) {
		return reply_error(sh, "use label, label set <text> or label clear");
	}
	return reply_label(sh);
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	char in[CONFIG_SHELL_CMD_BUFF_SIZE];
	char v[LABEL_MAX + 1];
	size_t n = 0;
	int len;

	/* The words joined by single spaces; together they are shorter than the command line. */
	in[0] = '\0';
	for (size_t i = 1; i < argc; i++) {
		size_t w = strlen(argv[i]);

		if (n + w + 2 > sizeof(in)) {
			return reply_error(sh, "too long");
		}
		if (i > 1) {
			in[n++] = ' ';
		}
		memcpy(&in[n], argv[i], w + 1);
		n += w;
	}
	len = label_text_clean(v, sizeof(v), in);
	if (len < 0) {
		for (const char *p = in; *p != '\0'; p++) {
			if ((unsigned char)*p < 0x20 || *p == 0x7F) {
				return reply_error(sh, "control character");
			}
		}
		return reply_error(sh, "too long");
	}
	if (len == 0) {
		return reply_error(sh, "empty, use label clear");
	}
	if (reserved(v)) {
		return reply_error(sh, "reserved word");
	}
	if (store(v) != 0) {
		return reply_error(sh, "settings write failed");
	}
	return reply_label(sh);
}

static int cmd_clear(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (store("") != 0) {
		return reply_error(sh, "settings write failed");
	}
	return reply_label(sh);
}

SHELL_STATIC_SUBCMD_SET_CREATE(label_cmds,
	SHELL_CMD_ARG(set, NULL, "Store a label: set <text>", cmd_set, 1, SHELL_OPT_ARG_CHECK_SKIP),
	SHELL_CMD_ARG(clear, NULL, "Forget the label", cmd_clear, 1, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_ARG_REGISTER(label, &label_cmds, "This board's label: label [set <text>|clear]",
		       cmd_label, 1, SHELL_OPT_ARG_CHECK_SKIP);

/* After swim_run_init (91), which brings the settings up first; init again is harmless. */
static int label_init(void)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("board");
	}
	if (err != 0) {
		printk("label: settings unavailable (%d)\n", err);
	}
	return 0;
}

SYS_INIT(label_init, APPLICATION, 92);
