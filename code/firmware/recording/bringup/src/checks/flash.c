/* Flash check: the external SPI NOR flash answers with a known JEDEC ID, and the size its
 * SFDP table reports (read by the driver at boot) matches that part. Read-only.
 *
 * `flash rw` goes further: it takes an erased 4 KB sector, writes a pattern, reads it back
 * and erases it again, leaving it as it was. The sector comes from the recording partition
 * (the flash's last MB holds saved swim reports), so no stored data is touched.
 */
#include <stdio.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#include "checks.h"
#include "rec.h"

#define FLASH_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(jedec_spi_nor)

bool check_flash_present(void)
{
	return DT_NODE_EXISTS(FLASH_NODE);
}

#if DT_NODE_EXISTS(FLASH_NODE)

#define SECTOR 4096u
#define RW_LEN 256u

struct part {
	uint8_t id[3];
	const char *name;
	uint32_t mbytes;
};

/* SWIM's fitted part, the alternative its design allows, and the XIAO test chips: the
 * W25Q128JV ordered, and the XTX XT25F128B that arrived marked as one.
 */
static const struct part parts[] = {
	{{0xC8, 0x40, 0x18}, "GD25Q128E", 16},
	{{0xC2, 0x28, 0x17}, "MX25R6435F", 8},
	{{0xEF, 0x40, 0x18}, "W25Q128JV", 16},
	{{0x0B, 0x40, 0x18}, "XT25F128B", 16},
};

static const struct device *const dev = DEVICE_DT_GET(FLASH_NODE);

enum check_result check_flash_run(char *detail, size_t len)
{
	uint8_t id[3];
	uint64_t size = 0;
	int err;

	if (!device_is_ready(dev)) {
		snprintf(detail, len, "no answer at boot (wiring, /CS, 3V3?)");
		return CHECK_FAIL;
	}
	err = flash_read_jedec_id(dev, id);
	if (err != 0) {
		snprintf(detail, len, "ID read error %d", err);
		return CHECK_FAIL;
	}
	err = flash_get_size(dev, &size);
	if (err != 0) {
		snprintf(detail, len, "ID %02x %02x %02x, size error %d", id[0], id[1], id[2], err);
		return CHECK_FAIL;
	}
	for (size_t i = 0; i < ARRAY_SIZE(parts); i++) {
		const struct part *p = &parts[i];

		if (memcmp(id, p->id, sizeof(id)) != 0) {
			continue;
		}
		if (size != (uint64_t)p->mbytes << 20) {
			snprintf(detail, len, "%s, but SFDP says %u KB, expected %u MB", p->name,
				 (unsigned int)(size >> 10), (unsigned int)p->mbytes);
			return CHECK_FAIL;
		}
		snprintf(detail, len, "%s, ID %02x %02x %02x, %u MB", p->name, id[0], id[1], id[2],
			 (unsigned int)p->mbytes);
		return CHECK_PASS;
	}
	snprintf(detail, len, "unknown part, ID %02x %02x %02x, %u KB", id[0], id[1], id[2],
		 (unsigned int)(size >> 10));
	return CHECK_FAIL;
}

/* Erase, write, read back and erase the sector at `at`. 0, or a negative error with *what set. */
static int scratch_rw(off_t at, const char **what)
{
	static uint8_t wr[RW_LEN], rd[RW_LEN];
	uint32_t seed = k_cycle_get_32();
	int err;

	for (size_t i = 0; i < RW_LEN; i++) {
		seed = seed * 1664525u + 1013904223u;
		wr[i] = (uint8_t)(seed >> 24);
	}
	*what = "erase";
	err = flash_erase(dev, at, SECTOR);
	if (err != 0) {
		return err;
	}
	*what = "read after erase";
	err = flash_read(dev, at, rd, RW_LEN);
	if (err != 0) {
		return err;
	}
	for (size_t i = 0; i < RW_LEN; i++) {
		if (rd[i] != 0xFF) {
			*what = "erase left data (/WP low?)";
			return -EIO;
		}
	}
	*what = "write";
	err = flash_write(dev, at, wr, RW_LEN);
	if (err != 0) {
		return err;
	}
	*what = "read back";
	err = flash_read(dev, at, rd, RW_LEN);
	if (err != 0) {
		return err;
	}
	if (memcmp(wr, rd, RW_LEN) != 0) {
		*what = "read back differs (MOSI/MISO, /WP?)";
		return -EIO;
	}
	*what = "final erase";
	return flash_erase(dev, at, SECTOR);
}

/* Raw SPI, around the driver (which gives up for good when the chip does not answer at
 * boot): reset, release from deep power-down, then the JEDEC ID and status register 1.
 */
static const struct spi_dt_spec bus = SPI_DT_SPEC_GET(FLASH_NODE, SPI_WORD_SET(8));

static int raw(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_len)
{
	uint8_t rbuf[8] = {0};
	const struct spi_buf t = {.buf = (void *)tx, .len = tx_len};
	const struct spi_buf r = {.buf = rbuf, .len = tx_len + rx_len};
	const struct spi_buf_set ts = {.buffers = &t, .count = 1};
	const struct spi_buf_set rs = {.buffers = &r, .count = 1};
	int err = spi_transceive_dt(&bus, &ts, &rs);

	if (err == 0 && rx_len > 0) {
		memcpy(rx, rbuf + tx_len, rx_len);
	}
	return err;
}

static int cmd_flash_probe(const struct shell *sh, size_t argc, char **argv)
{
	static const uint8_t reset_en = 0x66, reset = 0x99, wake = 0xAB, rdid = 0x9F, rdsr = 0x05;
	uint8_t id[3] = {0}, sr = 0;
	int err;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!spi_is_ready_dt(&bus)) {
		shell_print(sh, "flash: error, SPI bus not ready");
		return -ENODEV;
	}
	err = raw(&reset_en, 1, NULL, 0);
	err = err ?: raw(&reset, 1, NULL, 0);
	k_busy_wait(100); /* tRST: 30 us, more if it was erasing */
	err = err ?: raw(&wake, 1, NULL, 0);
	k_busy_wait(50); /* tRES1: 3 us */
	err = err ?: raw(&rdid, 1, id, sizeof id);
	err = err ?: raw(&rdsr, 1, &sr, 1);
	if (err != 0) {
		shell_print(sh, "flash: error, SPI %d", err);
		return err;
	}
	shell_print(sh, "flash: probe ID %02x %02x %02x, status %02x, driver %s", id[0], id[1], id[2],
		    sr, device_is_ready(dev) ? "ready" : "not ready (reset to retry)");
	return 0;
}

/* The highest sector the test may use: erased, and not one the reports own. A recording leaves
 * one erased past its data, and unused blocks are erased. -ENOSPC when there is none, -EBUSY
 * while a recording may write any time.
 */
static int scratch_sector(off_t *at)
{
#if DT_HAS_CHOSEN(zephyr_rec_partition)
	off_t end = DT_REG_ADDR(DT_CHOSEN(zephyr_rec_partition)) +
		    DT_REG_SIZE(DT_CHOSEN(zephyr_rec_partition));
	off_t start = DT_REG_ADDR(DT_CHOSEN(zephyr_rec_partition));
	uint8_t buf[64];

	if (rec_is_recording()) {
		return -EBUSY;
	}
	for (off_t s = end - SECTOR; s >= start; s -= SECTOR) {
		size_t done = 0;

		for (; done < SECTOR; done += sizeof(buf)) {
			size_t i = 0;

			if (flash_read(dev, s + done, buf, sizeof(buf)) != 0) {
				return -EIO;
			}
			while (i < sizeof(buf) && buf[i] == 0xFF) {
				i++;
			}
			if (i < sizeof(buf)) {
				break;
			}
		}
		if (done == SECTOR) {
			*at = s;
			return 0;
		}
	}
	return -ENOSPC;
#else
	uint64_t size = 0;

	if (flash_get_size(dev, &size) != 0 || size < SECTOR) {
		return -EIO;
	}
	*at = (off_t)(size - SECTOR);
	return 0;
#endif
}

static int cmd_flash_rw(const struct shell *sh, size_t argc, char **argv)
{
	const char *what = "";
	int64_t t0;
	off_t at;
	int err;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!device_is_ready(dev)) {
		shell_print(sh, "flash: error, not ready");
		return -ENODEV;
	}
	err = scratch_sector(&at);
	if (err != 0) {
		shell_print(sh, "flash: error, %s",
			    err == -EBUSY    ? "recording"
			    : err == -ENOSPC ? "no erased sector"
					     : "read failed");
		return err;
	}
	t0 = k_uptime_get();
	err = scratch_rw(at, &what);
	if (err != 0) {
		shell_print(sh, "flash: error, %s (%d) at 0x%06lx", what, err, (unsigned long)at);
		return err;
	}
	shell_print(sh, "flash: rw ok, %u bytes at 0x%06lx, %u ms", RW_LEN, (unsigned long)at,
		    (unsigned int)(k_uptime_get() - t0));
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(flash_cmds,
	SHELL_CMD_ARG(rw, NULL, "Erase, write, read back and erase an unused 4 KB sector",
		      cmd_flash_rw, 1, 0),
	SHELL_CMD_ARG(probe, NULL, "Reset and wake the chip, read its ID and status, raw SPI",
		      cmd_flash_probe, 1, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(flash, &flash_cmds, "External flash: flash [rw|probe]", NULL);

#else

enum check_result check_flash_run(char *detail, size_t len)
{
	snprintf(detail, len, "not on this board");
	return CHECK_SKIP;
}

#endif
