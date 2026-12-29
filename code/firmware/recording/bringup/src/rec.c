/* Motion recorder. imu0's data-ready interrupt wakes a sampling thread, which reads accel and
 * gyro and appends a 12-byte sample to a RAM ring of two 4 KB halves; a writer thread copies
 * each full half to the recording partition, so I2C reads never wait on a flash write. The
 * sampling thread also offers each sample to the swim analysis (swim_run.c), which never waits.
 *
 * Partition layout: a 64-byte header, then the samples. Start erases the first blocks and
 * writes the header's magic, version and rate; stop writes the rest of it (count, start and
 * stop uptimes, CRC). The writer erases as it goes, one whole erase block ahead of the data:
 * erasing a 16 MB external flash at start would take about a minute. A recording cut off by a
 * reset has no valid header: it is found as "incomplete" by looking for the first erased
 * sample, before the older data that may lie beyond the erased block. A recording that runs
 * past the partition's end (made before the partition shrank) is reported damaged: it is not
 * read and needs an erase.
 *
 * Locks: rec_lock serialises the API calls (two shells may call them); imu_dev_lock() guards
 * the sensor and the "accepting" flag, so a sample is never appended after the writer has
 * taken the final count; st_lock guards the stored status, which the writer updates when a
 * recording stops by itself. rec_start and rec_erase call into swim_run holding rec_lock, so
 * swim_run never takes rec_lock while holding its own lock.
 */
#include "rec.h"

#include <errno.h>
#include <string.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "imu_dev.h"
#include "swim_run.h"

#define REC_NODE DT_CHOSEN(zephyr_rec_partition)

#if DT_HAS_CHOSEN(zephyr_rec_partition) && DT_NODE_EXISTS(DT_ALIAS(imu0))

#define RING_HALF   4096
#define RING_SIZE   (2 * RING_HALF)
/* Erase granularity: a NOR flash sector, and a multiple of the RRAM write block. */
#define ERASE_BLOCK 4096
/* Bytes of the start header written at start: magic, version, rate. */
#define HEADER_START_BYTES 8

static const struct flash_area *const fa = PARTITION_BY_NODE(REC_NODE);

static K_MUTEX_DEFINE(rec_lock);
static struct k_spinlock st_lock;
static struct rec_status st; /* the stored recording, when not recording */

static K_SEM_DEFINE(drdy, 0, 1);
static K_SEM_DEFINE(wake_writer, 0, 1);
static K_SEM_DEFINE(finished, 0, 1);

static uint8_t ring[RING_SIZE];
static atomic_t head;	    /* bytes appended (sampling thread) */
static atomic_t tail;	    /* bytes written to flash (writer thread) */
static atomic_t recording;  /* from start until the header is written */
static atomic_t finish_req; /* stop asked for, by rec_stop or by a full partition */
static bool accepting;	    /* under imu_dev_lock() */
static atomic_t dropped;
static bool write_failed;   /* writer thread only, until finish */
static uint32_t max_samples, start_ms;
static uint32_t erased_to; /* writer: partition offset up to which it has erased */
static uint16_t rate_hz;
static const struct device *imu;

static const struct sensor_trigger trig = {
	.type = SENSOR_TRIG_DATA_READY,
	.chan = SENSOR_CHAN_ACCEL_XYZ,
};

static void on_drdy(const struct device *dev, const struct sensor_trigger *t)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(t);
	k_sem_give(&drdy);
}

/* ---- sampling thread ---- */

static bool read_sample(uint8_t out[REC_SAMPLE_SIZE])
{
	struct sensor_value a[3], g[3];
	float af[3], gf[3];

	/* Accel and gyro by name: a plain sensor_sample_fetch would read the temperature too. */
	if (sensor_sample_fetch_chan(imu, SENSOR_CHAN_ACCEL_XYZ) != 0 ||
	    sensor_sample_fetch_chan(imu, SENSOR_CHAN_GYRO_XYZ) != 0 ||
	    sensor_channel_get(imu, SENSOR_CHAN_ACCEL_XYZ, a) != 0 ||
	    sensor_channel_get(imu, SENSOR_CHAN_GYRO_XYZ, g) != 0) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		af[i] = (float)sensor_value_to_double(&a[i]);
		gf[i] = (float)sensor_value_to_double(&g[i]);
	}
	rec_encode_sample(out, af, gf);
	return true;
}

/* Called with imu_dev_lock() held and accepting set. */
static void append(const uint8_t s[REC_SAMPLE_SIZE])
{
	uint32_t h = (uint32_t)atomic_get(&head);

	if (h + REC_SAMPLE_SIZE - (uint32_t)atomic_get(&tail) > RING_SIZE) {
		atomic_inc(&dropped); /* the writer is behind: both halves still full */
		return;
	}
	for (int i = 0; i < REC_SAMPLE_SIZE; i++) {
		ring[(h + i) % RING_SIZE] = s[i];
	}
	atomic_set(&head, (atomic_val_t)(h + REC_SAMPLE_SIZE));

	if ((h + REC_SAMPLE_SIZE) / REC_SAMPLE_SIZE >= max_samples) {
		accepting = false; /* full: stop by itself */
		atomic_set(&finish_req, 1);
		k_sem_give(&wake_writer);
	} else if ((h + REC_SAMPLE_SIZE) / RING_HALF != h / RING_HALF) {
		k_sem_give(&wake_writer);
	}
}

static void sampler(void *p1, void *p2, void *p3)
{
	uint8_t s[REC_SAMPLE_SIZE];

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	for (;;) {
		k_sem_take(&drdy, K_FOREVER);
		imu_dev_lock();
		if (accepting) {
			if (read_sample(s)) {
				swim_run_offer(s); /* never waits: a full queue counts a drop */
				append(s);
			} else {
				atomic_inc(&dropped);
			}
		}
		imu_dev_unlock();
	}
}

/* ---- what the partition holds ---- */

static uint32_t capacity(void)
{
	uint32_t n = (fa->fa_size - REC_HEADER_SIZE) / REC_SAMPLE_SIZE;

	if (CONFIG_BRINGUP_REC_LIMIT_SAMPLES > 0 && CONFIG_BRINGUP_REC_LIMIT_SAMPLES < n) {
		n = CONFIG_BRINGUP_REC_LIMIT_SAMPLES;
	}
	return n;
}

static bool sample_erased(uint32_t i)
{
	uint8_t s[REC_SAMPLE_SIZE];

	return flash_area_read(fa, REC_HEADER_SIZE + i * REC_SAMPLE_SIZE, s, sizeof s) != 0 ||
	       rec_sample_is_erased(s);
}

/* Samples are written in order, and at least one whole erase block after the last one is
 * erased, so the first block whose first whole sample is erased bounds the count. Data from an
 * older recording may follow further on, so a plain binary search over the partition would
 * not do.
 */
static uint32_t count_written(uint32_t n)
{
	uint32_t lo = 0, hi = n; /* the first erased sample is in [lo, hi] */

	for (uint32_t blk = ERASE_BLOCK; blk < fa->fa_size; blk += ERASE_BLOCK) {
		uint32_t i = DIV_ROUND_UP(blk - REC_HEADER_SIZE, REC_SAMPLE_SIZE);

		if (i >= n) {
			break;
		}
		if (sample_erased(i)) {
			hi = i;
			break;
		}
		lo = i + 1;
	}
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;

		if (sample_erased(mid)) {
			hi = mid;
		} else {
			lo = mid + 1;
		}
	}
	return lo;
}

/* The recording as the flash has it: at boot, and after a failed flash write. */
static struct rec_status flash_status(void)
{
	uint8_t hdr[REC_HEADER_SIZE];
	struct rec_header h;

	if (!flash_area_device_is_ready(fa) || flash_area_read(fa, 0, hdr, sizeof hdr) != 0) {
		return (struct rec_status){.state = REC_IDLE};
	}
	if (rec_header_decode(hdr, &h)) {
		if (!rec_fits(h.samples, fa->fa_size)) {
			return (struct rec_status){.state = REC_DAMAGED, .rate_hz = h.rate_hz};
		}
		return (struct rec_status){.state = REC_STORED,
					   .samples = h.samples,
					   .rate_hz = h.rate_hz,
					   .duration_ms = h.stop_ms - h.start_ms,
					   .downloaded = rec_header_downloaded(hdr)};
	}
	if (!sample_erased(0)) {
		/* Cut off by a reset: only whole ring halves reached the flash, and the last one
		 * usually ends partway through a sample, which counts as written. Keep the whole
		 * samples of the whole halves.
		 */
		uint32_t all = (fa->fa_size - REC_HEADER_SIZE) / REC_SAMPLE_SIZE;
		uint32_t n = count_written(all);
		uint32_t bytes = n * REC_SAMPLE_SIZE;

		/* Written right to the end: it ran on past it (a full recording gets its
		 * header at once), so do not pass it off as a shorter one.
		 */
		if (n == all) {
			return (struct rec_status){.state = REC_DAMAGED,
						   .rate_hz = rec_header_rate(hdr)};
		}

		return (struct rec_status){
			.state = REC_INCOMPLETE,
			.samples = bytes / RING_HALF * RING_HALF / REC_SAMPLE_SIZE,
			.rate_hz = rec_header_rate(hdr),
			.downloaded = rec_header_downloaded(hdr)};
	}
	return (struct rec_status){.state = REC_IDLE};
}

static void set_status(const struct rec_status *s)
{
	k_spinlock_key_t key = k_spin_lock(&st_lock);

	st = *s;
	k_spin_unlock(&st_lock, key);
}

static int rec_init(void)
{
	struct rec_status s = flash_status();

	set_status(&s);
	return 0;
}

SYS_INIT(rec_init, APPLICATION, 90);

/* ---- writer thread ---- */

static int finish_err; /* result of the last finish(), for rec_stop */

/* Erases from erased_to up to end rounded up to a whole block (at most the partition). */
static int erase_through(uint32_t end)
{
	int err;

	end = MIN(ROUND_UP(end, ERASE_BLOCK), (uint32_t)fa->fa_size);
	if (end <= erased_to) {
		return 0;
	}
	err = flash_area_flatten(fa, erased_to, end - erased_to);
	if (err == 0) {
		erased_to = end;
	}
	return err;
}

/* Writes n bytes of sample data at off, first erasing through one whole block past them. A
 * failure ends the recording: the writer stops it, keeping the samples written before it.
 */
static void write_data(uint32_t off, const uint8_t *p, size_t n)
{
	uint32_t end = REC_HEADER_SIZE + off + (uint32_t)n;

	if (write_failed) {
		return;
	}
	int64_t t0 = k_uptime_get();
	int64_t t1 = t0;
	int err = erase_through(end + ERASE_BLOCK);

	if (err == 0) {
		t1 = k_uptime_get();
		err = flash_area_write(fa, REC_HEADER_SIZE + off, p, n);
	}
	if (IS_ENABLED(CONFIG_BRINGUP_REC_TIMING)) {
		printk("rec: %u bytes at %u, erase %u ms, write %u ms, dropped %u\n",
		       (unsigned int)n, (unsigned int)off, (unsigned int)(t1 - t0),
		       (unsigned int)(k_uptime_get() - t1), (unsigned int)atomic_get(&dropped));
	}
	if (err != 0) {
		printk("rec: flash write failed at %u\n", (unsigned int)off);
		write_failed = true;
		atomic_set(&finish_req, 1);
	}
}

static void drain(void)
{
	uint32_t t;

	while (!write_failed &&
	       (uint32_t)atomic_get(&head) - (t = (uint32_t)atomic_get(&tail)) >= RING_HALF) {
		write_data(t, &ring[t % RING_SIZE], RING_HALF);
		if (!write_failed) {
			atomic_set(&tail, (atomic_val_t)(t + RING_HALF));
		}
	}
}

static void finish(void)
{
	uint8_t hdr[REC_HEADER_SIZE];
	struct rec_header h;
	struct rec_status s;
	uint32_t stop_ms, t, n;
	size_t padded;

	imu_dev_lock();
	accepting = false;
	(void)sensor_trigger_set(imu, &trig, NULL);
	imu_dev_unlock();
	stop_ms = k_uptime_get_32();
	/* Every way a recording ends comes here (rec_stop from a shell or power-off, a full
	 * partition, a failed flash write): the swim analysis settles the samples it has.
	 */
	swim_run_stop();

	drain();
	/* The last part-filled half, padded to the write block with the erased value. tail
	 * moves to the end of the samples, never past head onto the padding.
	 */
	t = (uint32_t)atomic_get(&tail);
	n = (uint32_t)atomic_get(&head) - t;
	if (n > 0 && !write_failed) {
		padded = ROUND_UP(n, flash_area_align(fa));
		memset(&ring[t % RING_SIZE + n], 0xFF, padded - n);
		write_data(t, &ring[t % RING_SIZE], padded);
		if (!write_failed) {
			atomic_set(&tail, (atomic_val_t)(t + n));
		}
	}

	/* tail = the samples on flash (all of them, unless a write failed). */
	h = (struct rec_header){.rate_hz = rate_hz,
				.samples = (uint32_t)atomic_get(&tail) / REC_SAMPLE_SIZE,
				.start_ms = start_ms,
				.stop_ms = stop_ms};
	rec_header_encode(hdr, &h);
	if (flash_area_write(fa, 0, hdr, sizeof hdr) != 0) {
		printk("rec: header write failed\n");
		write_failed = true;
	}

	if (write_failed) {
		s = flash_status(); /* report what is really there */
		finish_err = -EIO;
	} else {
		s = (struct rec_status){.state = REC_STORED,
					.samples = h.samples,
					.rate_hz = rate_hz,
					.duration_ms = stop_ms - start_ms};
		finish_err = 0;
	}
	s.dropped = (uint32_t)atomic_get(&dropped);
	set_status(&s);

	/* Wake-ups given while stopping are for this recording; the next one starts clean. */
	k_sem_reset(&wake_writer);
	atomic_set(&finish_req, 0);
	atomic_set(&recording, 0);
	k_sem_give(&finished);
}

static void writer(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	for (;;) {
		k_sem_take(&wake_writer, K_FOREVER);
		/* head and tail belong to rec_start while not recording. */
		if (!atomic_get(&recording)) {
			continue;
		}
		drain();
		if (atomic_get(&finish_req)) {
			finish();
		}
	}
}

/* The sampling thread must answer data-ready within one sample period (9.6 ms at 104 Hz);
 * the writer may wait behind it and behind the shells.
 */
K_THREAD_DEFINE(rec_sampler, 1024, sampler, NULL, NULL, NULL, K_PRIO_PREEMPT(2), 0, 0);
K_THREAD_DEFINE(rec_writer, 1024, writer, NULL, NULL, NULL, K_PRIO_PREEMPT(12), 0, 0);

/* ---- API ---- */

bool rec_present(void)
{
	return true;
}

bool rec_is_recording(void)
{
	return atomic_get(&recording) != 0;
}

static bool have_unread(void)
{
	k_spinlock_key_t key = k_spin_lock(&st_lock);
	bool r = st.state != REC_IDLE && !st.downloaded;

	k_spin_unlock(&st_lock, key);
	return r;
}

/* Called with rec_lock held, not recording. */
static int start_locked(uint16_t hz, bool force)
{
	uint8_t hdr[REC_HEADER_SIZE];
	const struct rec_status idle = {.state = REC_IDLE};
	struct rec_status now;
	char why[48];
	int err;

	if (rec_is_recording()) {
		return -EBUSY;
	}
	if (have_unread() && !force) {
		return -EEXIST;
	}
	imu = imu_dev_get(why, sizeof why);
	if (imu == NULL) {
		return -ENODEV;
	}

	set_status(&idle);

	/* Erase the header and the first samples' blocks (the writer erases the rest as it
	 * goes), then write the header's magic, version and rate (the rest stays erased until
	 * stop), so a recording cut off by a reset still knows its rate.
	 */
	rec_header_encode(hdr, &(struct rec_header){.rate_hz = hz});
	memset(hdr + HEADER_START_BYTES, 0xFF, sizeof hdr - HEADER_START_BYTES);
	erased_to = 0;
	if (erase_through(REC_HEADER_SIZE + ERASE_BLOCK) != 0 ||
	    flash_area_write(fa, 0, hdr, ROUND_UP(HEADER_START_BYTES, flash_area_align(fa))) != 0) {
		now = flash_status(); /* report what is really there */
		set_status(&now);
		return -EIO;
	}

	atomic_set(&head, 0);
	atomic_set(&tail, 0);
	atomic_set(&dropped, 0);
	atomic_set(&finish_req, 0);
	write_failed = false;
	max_samples = capacity();
	rate_hz = hz;
	/* Before the first sample can arrive; it may wait for the last recording's analysis. */
	swim_run_start(hz);

	imu_dev_lock();
	err = imu_dev_set_rate(imu, hz);
	if (err == 0) {
		k_sem_reset(&drdy);
		k_sem_reset(&finished);
		accepting = true;
		atomic_set(&recording, 1);
		start_ms = k_uptime_get_32();
		err = sensor_trigger_set(imu, &trig, on_drdy);
		if (err != 0) {
			accepting = false;
			atomic_set(&recording, 0);
		}
	}
	imu_dev_unlock();
	if (err != 0) {
		swim_run_reset();
		return -EIO;
	}
	return 0;
}

int rec_start(uint16_t hz, bool force)
{
	int err;

	if (hz != 104 && hz != 52) {
		return -EINVAL;
	}
	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	err = start_locked(hz, force);
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

int rec_stop(void)
{
	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	if (!rec_is_recording()) {
		(void)k_mutex_unlock(&rec_lock);
		return -EALREADY;
	}
	atomic_set(&finish_req, 1);
	k_sem_give(&wake_writer);
	/* It may already be stopping by itself; either way the writer clears "recording". */
	while (rec_is_recording()) {
		(void)k_sem_take(&finished, K_MSEC(100));
	}
	(void)k_mutex_unlock(&rec_lock);
	return finish_err;
}

int rec_erase(void)
{
	struct rec_status now = {.state = REC_IDLE};
	int err = 0;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	if (rec_is_recording()) {
		err = -EBUSY;
	} else {
		/* Header and first samples only: enough for the boot check to find "idle". The
		 * rest is erased by the next start.
		 */
		if (flash_area_flatten(fa, 0, ERASE_BLOCK) != 0) {
			err = -EIO;
			now = flash_status(); /* report what is really there */
		}
		set_status(&now);
		swim_run_reset();
	}
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

/* Keeps "downloaded" across power-off: programs the mark byte in the header's erased padding
 * (one write block of 0xFF around it, which leaves the other bytes as they are). Best effort:
 * if it fails, only an auto-start after the next wake is lost.
 */
static void mark_downloaded(void)
{
	uint8_t blk[16];
	size_t align = flash_area_align(fa);

	if (align > sizeof blk || REC_DOWNLOADED_OFFSET % align != 0) {
		return;
	}
	memset(blk, 0xFF, sizeof blk);
	blk[0] = REC_DOWNLOADED_MARK;
	if (flash_area_write(fa, REC_DOWNLOADED_OFFSET, blk, align) != 0) {
		printk("rec: saving the downloaded mark failed\n");
	}
}

static int read_data(uint32_t offset, uint8_t *buf, size_t len, bool mark)
{
	k_spinlock_key_t key;
	uint32_t total;
	int ret;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	if (rec_is_recording()) {
		ret = -EBUSY;
		goto out;
	}
	key = k_spin_lock(&st_lock);
	total = st.state == REC_IDLE ? 0 : st.samples * REC_SAMPLE_SIZE;
	k_spin_unlock(&st_lock, key);
	if (offset >= total) {
		ret = -EINVAL;
		goto out;
	}
	len = MIN(len, total - offset);
	if (flash_area_read(fa, REC_HEADER_SIZE + offset, buf, len) != 0) {
		ret = -EIO;
		goto out;
	}
	if (mark && offset + len == total) {
		mark_downloaded();
		key = k_spin_lock(&st_lock);
		st.downloaded = true;
		k_spin_unlock(&st_lock, key);
	}
	ret = (int)len;
out:
	(void)k_mutex_unlock(&rec_lock);
	return ret;
}

int rec_read(uint32_t offset, uint8_t *buf, size_t len)
{
	return read_data(offset, buf, len, true);
}

int rec_scan(uint32_t offset, uint8_t *buf, size_t len)
{
	return read_data(offset, buf, len, false);
}

int rec_live(uint32_t from, uint8_t *buf, size_t max_n, uint32_t *first)
{
	uint32_t newest, start, n;

	BUILD_ASSERT(256 * REC_SAMPLE_SIZE <= RING_SIZE, "ring keeps fewer than 256 samples");
	if (max_n > 256) {
		return -EINVAL;
	}
	if (!rec_is_recording()) {
		return -EALREADY;
	}
	/* The sampler appends under this lock, and append only ever writes at head, so the last
	 * RING_SIZE bytes before head are the newest samples, whatever the writer has flushed.
	 */
	imu_dev_lock();
	newest = (uint32_t)atomic_get(&head) / REC_SAMPLE_SIZE;
	start = MIN(from, newest);
	if (newest - start > max_n) {
		start = newest - (uint32_t)max_n;
	}
	n = newest - start;
	for (uint32_t i = 0; i < n * REC_SAMPLE_SIZE; i++) {
		buf[i] = ring[(start * REC_SAMPLE_SIZE + i) % RING_SIZE];
	}
	imu_dev_unlock();
	*first = start;
	return (int)n;
}

void rec_get_status(struct rec_status *s)
{
	k_spinlock_key_t key;

	if (rec_is_recording()) {
		*s = (struct rec_status){.state = REC_RECORDING,
					 .samples = (uint32_t)atomic_get(&head) / REC_SAMPLE_SIZE,
					 .rate_hz = rate_hz,
					 .duration_ms = k_uptime_get_32() - start_ms,
					 .dropped = (uint32_t)atomic_get(&dropped),
					 .max_samples = max_samples};
		return;
	}
	key = k_spin_lock(&st_lock);
	*s = st;
	k_spin_unlock(&st_lock, key);
}

int rec_autostart(uint16_t hz)
{
	struct rec_status s;
	int err;

	if (hz != 104 && hz != 52) {
		return -EINVAL;
	}
	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	rec_get_status(&s);
	err = rec_autostart_ok(&s) ? start_locked(hz, false) : (rec_is_recording() ? -EBUSY : -EEXIST);
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

#else /* no recording partition or no imu0 */

bool rec_present(void)
{
	return false;
}

bool rec_is_recording(void)
{
	return false;
}

int rec_start(uint16_t rate_hz, bool force)
{
	ARG_UNUSED(rate_hz);
	ARG_UNUSED(force);
	return -ENODEV;
}

int rec_autostart(uint16_t rate_hz)
{
	ARG_UNUSED(rate_hz);
	return -ENODEV;
}

int rec_stop(void)
{
	return -ENODEV;
}

int rec_erase(void)
{
	return -ENODEV;
}

int rec_read(uint32_t offset, uint8_t *buf, size_t len)
{
	ARG_UNUSED(offset);
	ARG_UNUSED(buf);
	ARG_UNUSED(len);
	return -ENODEV;
}

int rec_scan(uint32_t offset, uint8_t *buf, size_t len)
{
	ARG_UNUSED(offset);
	ARG_UNUSED(buf);
	ARG_UNUSED(len);
	return -ENODEV;
}

int rec_live(uint32_t from, uint8_t *buf, size_t max_n, uint32_t *first)
{
	ARG_UNUSED(from);
	ARG_UNUSED(buf);
	ARG_UNUSED(max_n);
	ARG_UNUSED(first);
	return -ENODEV;
}

void rec_get_status(struct rec_status *s)
{
	*s = (struct rec_status){.state = REC_IDLE};
}

#endif
