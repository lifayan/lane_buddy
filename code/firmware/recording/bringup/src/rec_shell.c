/* Shell command:  rec | rec info          status line of the running or newest recording,
 *                                          with ", free <n> of 60 blocks"
 *                 rec list                 "rec item <number>: ..." per recording, oldest
 *                                          first, then "rec list end <count>, free <n> of 60
 *                                          blocks"
 *                 rec start [104|52] [force]
 *                 rec stop
 *                 rec read [<number>] <offset> <len>
 *                                          "rec data <offset> <base64> <crc32>" lines, then
 *                                          "rec end <offset> <len>" (no number: the newest)
 *                 rec erase [<number>|all] (no number: the newest)
 *                 rec live <from>          "rec live <first> <base64> <crc32>": the newest
 *                                          samples from index <from>, at most 32, while
 *                                          recording, for a live chart
 * Every reply is one line (the data lines aside), the same over serial and BLE. From the BLE
 * shell, `rec info` adds the link and `rec read` sends its lines straight to NUS, sized to the
 * connection's MTU.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/shell/shell_uart.h>

#include <bluetooth/services/nus.h>

#include "ble_link.h"
#include "rec.h"

/* Data bytes per line, base64 and CRC fit easily. */
#define LINE_MAX 320
/* A notification that finds no free buffer is retried every 1 ms, for up to this long. */
#define NUS_RETRY_MS 2000

/* True when the command came from the BLE (NUS) shell rather than the serial one. */
static bool from_ble(const struct shell *sh)
{
	return sh != shell_backend_uart_get_ptr();
}

static void print_status(const struct shell *sh, bool with_link)
{
	struct rec_status s;
	char line[160];
	char link[40];
	bool has_link = with_link && from_ble(sh) && ble_link_describe(link, sizeof link) > 0;

	rec_get_status(&s);
	rec_format_status_free(line, sizeof line, &s, rec_free_blocks(), REC_BLOCKS,
			       has_link ? link : NULL);
	shell_print(sh, "%s", line);
}

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "rec: error, %s", reason);
	return -EINVAL;
}

static int no_recording(const struct shell *sh, uint32_t number)
{
	shell_print(sh, "rec: error, no recording %u", (unsigned int)number);
	return -EINVAL;
}

static bool parse_u32(const char *s, uint32_t *v)
{
	char *end;
	unsigned long n;

	if (*s < '0' || *s > '9') {
		return false;
	}
	n = strtoul(s, &end, 10);
	if (*end != '\0' || n > UINT32_MAX) {
		return false;
	}
	*v = (uint32_t)n;
	return true;
}

static int cmd_info(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	print_status(sh, true);
	return 0;
}

static int cmd_start(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t rate = 104;
	bool force = false;
	int err;

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	for (size_t i = 1; i < argc; i++) {
		if (strcmp(argv[i], "force") == 0) {
			force = true;
		} else if (!parse_u32(argv[i], &rate) || (rate != 104 && rate != 52)) {
			return reply_error(sh, "rate must be 104 or 52");
		}
	}
	err = rec_start((uint16_t)rate, force);
	switch (err) {
	case 0:
		shell_print(sh, "rec: recording, %u Hz", (unsigned int)rate);
		return 0;
	case -EINVAL:
		return reply_error(sh, "rate must be 104 or 52");
	case -EBUSY:
		return reply_error(sh, "already recording");
	case -ENOSPC:
		return reply_error(sh, "storage full (rec start force)");
	case -ENODEV:
		return reply_error(sh, "imu not ready");
	default:
		return reply_error(sh, "flash or sensor error");
	}
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	int err;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	err = rec_stop();
	if (err == -EALREADY) {
		return reply_error(sh, "not recording");
	}
	if (err != 0) {
		return reply_error(sh, "flash error");
	}
	print_status(sh, false);
	return 0;
}

/* One notification, retried while the stack has no free buffer. 0 or a negative error
 * (-ENOTCONN and the like at once when the link is gone).
 */
static int nus_send_piece(struct bt_conn *conn, const char *p, uint16_t n)
{
	int err;

	for (int tries = 0; tries < NUS_RETRY_MS; tries++) {
		err = bt_nus_send(conn, (const uint8_t *)p, n);
		if (err != -ENOMEM) {
			return err;
		}
		k_msleep(1);
	}
	return -ENOMEM;
}

/* Where rec read's lines go: through the shell (conn NULL), or the line plus "\n" straight to
 * NUS on conn, in pieces of MTU - 3 when it is longer than one notification. 0 or a negative
 * error.
 */
static int read_out(const struct shell *sh, struct bt_conn *conn, char *line, size_t cap)
{
	uint16_t mtu;
	size_t len, piece;
	int err;

	if (conn == NULL) {
		shell_print(sh, "%s", line);
		return 0;
	}
	len = strlen(line);
	if (len + 1 >= cap) {
		return -ENOMEM;
	}
	line[len++] = '\n';
	mtu = bt_gatt_get_mtu(conn);
	piece = (mtu > 23 ? mtu : 23) - 3; /* 23: the smallest ATT MTU */
	for (size_t at = 0; at < len; at += piece) {
		err = nus_send_piece(conn, line + at, (uint16_t)MIN(piece, len - at));
		if (err != 0) {
			return err;
		}
	}
	return 0;
}

/* rec read's lines of a recording to conn (NULL: through the shell), each line sized to fit
 * the link.
 */
static int read_lines(const struct shell *sh, struct bt_conn *conn, uint32_t number,
		      uint32_t offset, uint32_t len)
{
	const size_t per_line = rec_line_data_bytes(conn != NULL ? bt_gatt_get_mtu(conn) : 0);
	uint8_t data[192];
	char line[LINE_MAX];
	uint32_t done = 0;
	int n;

	BUILD_ASSERT(sizeof(line) > 30 + 4 * sizeof(data) / 3, "line buffer too small");

	while (done < len) {
		n = rec_read_n(number, offset + done, data,
			       MIN(MIN(per_line, sizeof data), len - done));
		if (n == -EINVAL && done > 0) {
			break; /* reached the end of the recording */
		}
		if (n == -EBUSY) {
			return reply_error(sh, "busy: recording");
		}
		if (n == -EINVAL) {
			return reply_error(sh, "offset past end");
		}
		if (n == -ENOENT) {
			return no_recording(sh, number);
		}
		if (n <= 0) {
			return reply_error(sh, "flash read error");
		}
		rec_format_data_line(line, sizeof line, offset + done, data, (size_t)n);
		if (read_out(sh, conn, line, sizeof line) != 0) {
			return reply_error(sh, "BLE send failed");
		}
		done += (uint32_t)n;
	}
	snprintf(line, sizeof line, "rec end %u %u", (unsigned int)offset, (unsigned int)done);
	if (read_out(sh, conn, line, sizeof line) != 0) {
		return reply_error(sh, "BLE send failed");
	}
	return 0;
}

static int cmd_read(const struct shell *sh, size_t argc, char **argv)
{
	struct bt_conn *conn;
	uint32_t number, offset, len;
	int err;

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	if ((argc == 4 && !parse_u32(argv[1], &number)) ||
	    !parse_u32(argv[argc - 2], &offset) || !parse_u32(argv[argc - 1], &len)) {
		return reply_error(sh, "usage: rec read [<number>] <offset> <len>");
	}
	if (argc == 3) {
		/* The newest, the same one for every line of this read. */
		err = rec_newest(&number);
		if (err == -ENOENT) {
			return reply_error(sh, "offset past end"); /* nothing stored: as before */
		}
		if (err != 0) {
			return reply_error(sh, "flash read error");
		}
	}
	/* Held for the whole read, so a disconnect midway only makes the sends fail. */
	conn = from_ble(sh) ? ble_link_conn() : NULL;
	err = read_lines(sh, conn, number, offset, len);
	if (conn != NULL) {
		bt_conn_unref(conn);
	}
	return err;
}

/* At most this many samples per `rec live` reply: about 0.3 s at 104 Hz, one 600-byte line. */
#define LIVE_MAX 32

static int cmd_live(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t data[LIVE_MAX * REC_SAMPLE_SIZE];
	char line[40 + 4 * sizeof(data) / 3];
	uint32_t from, first;
	int n;

	ARG_UNUSED(argc);

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	if (!parse_u32(argv[1], &from)) {
		return reply_error(sh, "usage: rec live <from>");
	}
	n = rec_live(from, data, LIVE_MAX, &first);
	if (n == -EALREADY) {
		return reply_error(sh, "not recording");
	}
	if (n < 0) {
		return reply_error(sh, "live error");
	}
	rec_format_live_line(line, sizeof line, first, data, (size_t)n * REC_SAMPLE_SIZE);
	shell_print(sh, "%s", line);
	return 0;
}

static int cmd_erase(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t number = 0;
	int err;

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	if (argc == 1) {
		err = rec_erase();
	} else if (strcmp(argv[1], "all") == 0) {
		err = rec_erase_all();
	} else if (parse_u32(argv[1], &number)) {
		err = rec_erase_n(number);
	} else {
		return reply_error(sh, "usage: rec erase [<number>|all]");
	}
	if (err == -ENOENT) {
		return no_recording(sh, number);
	}
	if (err == -EBUSY) {
		return reply_error(sh, "busy: recording");
	}
	if (err != 0) {
		return reply_error(sh, "flash error");
	}
	print_status(sh, false);
	return 0;
}

static int cmd_list(const struct shell *sh, size_t argc, char **argv)
{
	struct rec_summary r;
	char line[128];
	uint32_t free_blocks = 0;
	int count = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!rec_present()) {
		return reply_error(sh, "not on this board");
	}
	/* One recording per call, printed with no lock held. Recordings started or deleted
	 * meanwhile can shift the list by one; the end line has the count at its end.
	 */
	for (int i = 0;; i++) {
		count = rec_list(i, &r, &free_blocks);
		if (count < 0) {
			return reply_error(sh, "flash read error");
		}
		if (i >= count) {
			break;
		}
		rec_format_item(line, sizeof line, &r);
		shell_print(sh, "%s", line);
	}
	rec_format_list_end(line, sizeof line, (uint32_t)count, free_blocks);
	shell_print(sh, "%s", line);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(rec_cmds,
	SHELL_CMD_ARG(info, NULL, "Recording status", cmd_info, 1, 0),
	SHELL_CMD_ARG(start, NULL, "Start recording: start [104|52] [force]", cmd_start, 1, 2),
	SHELL_CMD_ARG(stop, NULL, "Stop recording", cmd_stop, 1, 0),
	SHELL_CMD_ARG(list, NULL, "List the recordings", cmd_list, 1, 0),
	SHELL_CMD_ARG(read, NULL, "Read sample data: read [<number>] <offset> <len>", cmd_read, 3,
		      1),
	SHELL_CMD_ARG(erase, NULL, "Delete a recording: erase [<number>|all]", cmd_erase, 1, 1),
	SHELL_CMD_ARG(live, NULL, "Newest samples while recording: live <from>", cmd_live, 2, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_ARG_REGISTER(rec, &rec_cmds, "Motion recorder: rec [info|list|start|stop|read|erase|live]",
		       cmd_info, 1, 0);
