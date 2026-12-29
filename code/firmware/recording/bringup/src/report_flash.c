/* struct report_flash over the `report` partition, and the mount at boot. */
#include "report_flash.h"

#include <errno.h>

#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

static K_MUTEX_DEFINE(store_lock);

int report_store_lock(k_timeout_t wait)
{
	return k_mutex_lock(&store_lock, wait);
}

void report_store_unlock(void)
{
	(void)k_mutex_unlock(&store_lock);
}

#if DT_NODE_EXISTS(DT_NODELABEL(report_partition))

static const struct flash_area *fa;
static struct report_flash flash;
static struct report_store store;
static bool mounted;

static int rf_read(void *ctx, uint32_t off, void *buf, size_t len)
{
	ARG_UNUSED(ctx);
	return flash_area_read(fa, off, buf, len);
}

static int rf_write(void *ctx, uint32_t off, const void *buf, size_t len)
{
	ARG_UNUSED(ctx);
	return flash_area_write(fa, off, buf, len);
}

static int rf_erase(void *ctx, uint32_t sector)
{
	ARG_UNUSED(ctx);
	return flash_area_flatten(fa, sector * REPORT_SECTOR_SIZE, REPORT_SECTOR_SIZE);
}

/* After the settings are loaded (swim_run_init 91, label_init 92), and before the static
 * threads start, so a recording started on wake finds the store ready.
 */
static int report_flash_init(void)
{
	int err = flash_area_open(PARTITION_ID(report_partition), &fa);

	if (err == 0 && !flash_area_device_is_ready(fa)) {
		err = -ENODEV;
	}
	if (err == 0) {
		flash = (struct report_flash){
			.read = rf_read,
			.write = rf_write,
			.erase = rf_erase,
			.sectors = MIN(fa->fa_size / REPORT_SECTOR_SIZE, REPORT_MAX_SECTORS),
		};
		err = report_store_mount(&store, &flash);
	}
	mounted = err == 0;
	if (err != 0) {
		printk("report: saved reports unavailable (%d)\n", err);
	}
	return 0;
}

SYS_INIT(report_flash_init, APPLICATION, 93);

struct report_store *report_store_get(void)
{
	return mounted ? &store : NULL;
}

#else /* no report partition */

struct report_store *report_store_get(void)
{
	return NULL;
}

#endif
