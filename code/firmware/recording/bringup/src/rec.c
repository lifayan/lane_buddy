/* Motion recorder. imu0's data-ready interrupt wakes a sampling thread, which reads accel and
 * gyro and appends a 12-byte sample to a RAM ring of two 4 KB halves; a writer thread copies
 * each full half to the recording partition, so I2C reads never wait on a flash write. The
 * sampling thread also offers each sample to the swim analysis (swim_run.c), which never waits,
 * and feeds the still detector, which stops a recording left lying still.
 *
 * Partition layout (logic/rec_blocks.h): 60 blocks of 256 KB, each a 64-byte format-2 header
 * and 21,840 samples. A recording takes as many blocks as it needs, anywhere, as parts 0, 1, ...
 * A block whose header is not valid format-2 start bytes is free: erased, deleted (magic
 * zeroed), or left by older firmware.
 *
 * Start chooses a block (rec_blocks_choose), erases its first two 4 KB sectors and writes the
 * start bytes: magic, version, rate, number, part 0. The writer turns the recording's data
 * offset into a place in the current block, and erases as it goes, one whole sector ahead of
 * the data: erasing 256 KB at once would take seconds. Near a block's end it looks ahead
 * (rec_blocks_ahead): with 3 to 4 halves left (about 10 s at 104 Hz) it chooses the next block,
 * deleting a downloaded recording if it must (any older one, oldest downloaded first, when the
 * recording was started with force), from the block table in RAM; on the last pass
 * before the edge, which erases nothing in the current block, it erases the next block's first
 * sector. The pass that crosses the edge splits its write: the old block's tail, then the new
 * block's second sector is erased, then the old part's header is finished (21,840 samples,
 * CRC), then the new block's start bytes (part + 1) are written, then the rest of the half goes
 * in the new block (erasing its third sector first when the old block had under 64 bytes
 * left). So a part's start bytes are only ever written over two erased sectors. Nothing waits
 * on a header scan at the edge, and the ring's other half (3.3 s at 104 Hz) covers the flash
 * time. When no block is free or reusable, the sampler's limit is set to the current block's
 * end: the recording stops there and is saved, as when the flash was full before.
 *
 * Stop finishes the current part's header (count, start and stop uptimes, CRC). A part cut off
 * by a reset has start bytes only: its samples are found by looking for the first erased sample
 * in its block (rec_blocks_count_written), kept to whole ring halves of the recording's data.
 *
 * Delete zeroes each block's header magic, last part first, so a power cut midway leaves a
 * shorter recording that is still listed and readable. Blocks are erased when next used.
 *
 * Locks: rec_lock serialises the API calls (two shells may call them). blk_lock guards the
 * block table and the scratch summary below, and the header writes and erases that change them;
 * the writer takes it (never rec_lock: rec_stop waits for the writer holding rec_lock), and the
 * API takes it inside rec_lock, never while printing or waiting for the writer, so the writer
 * waits at most for one call's flash work. imu_dev_lock() guards the sensor, the "accepting"
 * flag and the sampler's limit, so a sample is never appended after the writer has taken the
 * final count; it is never taken holding blk_lock. st_lock guards the cached status, which is
 * updated under blk_lock. rec_start and rec_erase call into swim_run holding rec_lock (not
 * blk_lock), so swim_run never takes rec_lock while holding its own lock.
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

#define RING_HALF REC_RING_HALF
#define RING_SIZE (2 * RING_HALF)
/* Bytes of the recording's data in one block. */
#define PART_BYTES REC_BLOCK_DATA_BYTES

BUILD_ASSERT(DT_REG_SIZE(REC_NODE) == REC_BLOCKS * REC_BLOCK_SIZE,
	     "rec partition is not 60 blocks");

static const struct flash_area *const fa = PARTITION_BY_NODE(REC_NODE);

static K_MUTEX_DEFINE(rec_lock);
static K_MUTEX_DEFINE(blk_lock);
static struct k_spinlock st_lock;

/* Under st_lock: the newest recording when not recording, the free and reusable blocks, and
 * while recording where it would stop if nothing changes.
 */
static struct rec_status st;
static uint32_t st_free;
static uint32_t st_max;

/* Under blk_lock: what the 60 headers say (valid after a load, kept up to date by every change
 * since), and one summary for the call at hand.
 */
static struct rec_block_info blk[REC_BLOCKS];
static bool blk_valid;
static struct rec_summary scratch;

static K_SEM_DEFINE(drdy, 0, 1);
static K_SEM_DEFINE(wake_writer, 0, 1);
static K_SEM_DEFINE(finished, 0, 1);

static uint8_t ring[RING_SIZE];
static atomic_t head;	    /* bytes appended (sampling thread) */
static atomic_t tail;	    /* bytes written to flash (writer thread) */
static atomic_t recording;  /* from start until the header is written */
static atomic_t finish_req; /* stop asked for: rec_stop, full storage, still, a failed write */
static atomic_t still_stop; /* the still detector stopped it */
static bool accepting;	    /* under imu_dev_lock() */
static uint32_t limit;	    /* under imu_dev_lock(): the sampler stops at this many samples */
static atomic_t dropped;
static bool write_failed;   /* writer thread only, until finish */
static uint32_t start_ms;
static uint16_t rate_hz;
static const struct device *imu;
static struct rec_still still; /* sampling thread */

/* The running recording's chain. Set by start before recording; then the writer's, changed
 * under blk_lock (which readers of cur_block and cur_part hold).
 */
static uint32_t number;	      /* the running (or last) recording's number */
static uint8_t cur_block;     /* the block being written */
static uint8_t cur_part;      /* its part */
static bool chain_live;	      /* cur_block is a running part */
static bool part_done;	      /* cur_block's header is finished (a join that failed after it) */
static uint32_t part_start_ms; /* the current part's start */
static uint32_t erased_to;     /* writer: offset in cur_block erased up to */
static int next_block;	       /* writer: the block chosen for the next part, or -1 */
static bool next_erased;       /* writer: its first sector is erased */
static bool no_next;	       /* writer: none was free: stop at this block's end */
static bool finishing;	       /* writer: in finish(), which chooses no block ahead */
static bool forced; /* the running recording was started with force: its joins choose with force */
static uint32_t last_dropped;  /* the last finished recording's dropped samples */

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

static off_t block_addr(uint32_t i)
{
	return (off_t)i * REC_BLOCK_SIZE;
}

/* ---- sampling thread ---- */

static bool read_sample(uint8_t out[REC_SAMPLE_SIZE], float af[3], float gf[3])
{
	struct sensor_value a[3], g[3];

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

/* Asks the writer to stop the recording. Called with imu_dev_lock() held. */
static void stop_accepting(void)
{
	accepting = false;
	atomic_set(&finish_req, 1);
	k_sem_give(&wake_writer);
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

	if ((h + REC_SAMPLE_SIZE) / REC_SAMPLE_SIZE >= limit) {
		stop_accepting(); /* full: stop by itself */
	} else if ((h + REC_SAMPLE_SIZE) / RING_HALF != h / RING_HALF) {
		k_sem_give(&wake_writer);
	}
}

static void sampler(void *p1, void *p2, void *p3)
{
	uint8_t s[REC_SAMPLE_SIZE];
	float a[3], g[3];

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	for (;;) {
		k_sem_take(&drdy, K_FOREVER);
		imu_dev_lock();
		if (accepting) {
			if (read_sample(s, a, g)) {
				swim_run_offer(s); /* never waits: a full queue counts a drop */
				append(s);
				if (accepting && rec_still_feed(&still, a, g, rate_hz,
								CONFIG_BRINGUP_REC_STILL_STOP_MIN)) {
					atomic_set(&still_stop, 1);
					stop_accepting();
				}
			} else {
				atomic_inc(&dropped);
			}
		}
		imu_dev_unlock();
	}
}

/* ---- the block table (blk_lock held) ---- */

static bool sample_erased(void *ctx, uint32_t i)
{
	uint8_t s[REC_SAMPLE_SIZE];
	off_t at = block_addr((uint32_t)(uintptr_t)ctx) + REC_HEADER_SIZE + i * REC_SAMPLE_SIZE;

	return flash_area_read(fa, at, s, sizeof s) != 0 || rec_sample_is_erased(s);
}

/* Reads the 60 headers, counting the samples of parts cut off by a reset. */
static int load_table(void)
{
	uint8_t hdr[REC_HEADER_SIZE];

	blk_valid = false;
	if (!flash_area_device_is_ready(fa)) {
		return -EIO;
	}
	for (uint32_t i = 0; i < REC_BLOCKS; i++) {
		if (flash_area_read(fa, block_addr(i), hdr, sizeof hdr) != 0) {
			return -EIO;
		}
		if (rec_block_decode(hdr, &blk[i]) && !(chain_live && i == cur_block)) {
			blk[i].samples = rec_blocks_cut_samples(
				blk[i].part,
				rec_blocks_count_written(sample_erased, (void *)(uintptr_t)i));
		}
	}
	blk_valid = true;
	return 0;
}

/* The running part as the writer has it: flash alone cannot tell it from a cut-off one. */
static void apply_running(void)
{
	uint32_t base = (uint32_t)cur_part * PART_BYTES, t = (uint32_t)atomic_get(&tail);

	if (!chain_live) {
		return;
	}
	blk[cur_block].recording = true;
	blk[cur_block].samples = t > base ? MIN((t - base) / REC_SAMPLE_SIZE, REC_BLOCK_SAMPLES) : 0;
}

static int table(void)
{
	int err = blk_valid ? 0 : load_table();

	if (err == 0) {
		apply_running();
	}
	return err;
}

/* The cached status, from the table (loaded if need be). */
static void refresh(void)
{
	struct rec_status s = {.state = REC_IDLE};
	uint32_t free_blocks = 0, max = 0;
	k_spinlock_key_t key;
	int count;

	if (table() == 0) {
		count = rec_blocks_recordings(blk, NULL, 0);
		free_blocks = rec_blocks_free(blk);
		if (count > 0 && rec_blocks_nth(blk, count - 1, &scratch)) {
			s = (struct rec_status){.state = scratch.state,
						.samples = scratch.samples,
						.rate_hz = scratch.rate_hz,
						.duration_ms = scratch.duration_ms,
						.downloaded = scratch.downloaded,
						.dropped = scratch.number == number ? last_dropped : 0};
		}
		if (chain_live) {
			max = MIN(((uint32_t)cur_part + 1 + free_blocks) * REC_BLOCK_SAMPLES, limit);
		}
	}
	key = k_spin_lock(&st_lock);
	st = s;
	st_free = free_blocks;
	st_max = max;
	k_spin_unlock(&st_lock, key);
}

/* Programs n bytes of p over a header (only clearing bits), rounded up to the write block with
 * the erased value.
 */
static int write_header_bytes(uint32_t block, uint32_t at, const uint8_t *p, size_t n)
{
	uint8_t buf[REC_HEADER_SIZE];
	size_t len = ROUND_UP(n, flash_area_align(fa));

	if (at + len > sizeof buf) {
		return -EINVAL;
	}
	memset(buf, 0xFF, sizeof buf);
	memcpy(buf, p, n);
	return flash_area_write(fa, block_addr(block) + at, buf, len);
}

/* Deletes a recording: zeroes the magic of its blocks, last part first. */
static int delete_recording(uint32_t n)
{
	static const uint8_t zero[4];
	int err = table();

	if (err != 0) {
		return err;
	}
	if (!rec_blocks_find(blk, n, &scratch)) {
		return -ENOENT;
	}
	for (int k = scratch.blocks - 1; k >= 0; k--) {
		uint8_t i = scratch.block[k];

		if (write_header_bytes(i, 0, zero, sizeof zero) != 0) {
			blk_valid = false; /* read it again: some may be deleted */
			return -EIO;
		}
		blk[i] = (struct rec_block_info){.kind = RB_FREE, .number = n};
	}
	return 0;
}

/* The block for a new part, deleting a recording first if it must. */
static int choose_block(bool force)
{
	uint32_t del;
	int i, err = table();

	if (err != 0) {
		return err;
	}
	i = rec_blocks_choose(blk, force, &del);
	if (i >= 0 && del != REC_NO_DELETE) {
		err = delete_recording(del);
		if (err != 0) {
			return err;
		}
		printk("rec: reusing recording %u's blocks\n", (unsigned int)del);
	}
	return i;
}

/* Erases [0, end) of a block, which then reads free. */
static int erase_block_start(uint32_t i, uint32_t end)
{
	int err = flash_area_flatten(fa, block_addr(i), end);

	blk[i] = (struct rec_block_info){.kind = RB_FREE};
	if (err != 0) {
		blk_valid = false;
	}
	return err;
}

/* Writes a part's start bytes, and enters it in the table as the running part. */
static int start_part(uint32_t i, uint8_t part)
{
	uint8_t hdr[REC_HEADER_SIZE];

	rec_header_start_encode_v2(hdr, rate_hz, number, part);
	if (write_header_bytes(i, 0, hdr, REC_HEADER_START_BYTES_V2) != 0) {
		blk_valid = false;
		return -EIO;
	}
	blk[i] = (struct rec_block_info){
		.kind = RB_PART, .number = number, .part = part, .rate_hz = rate_hz};
	cur_block = (uint8_t)i;
	cur_part = part;
	chain_live = true;
	part_done = false;
	return 0;
}

/* Finishes the current part's header with its samples. */
static int finish_part(uint32_t samples, uint32_t stop_ms)
{
	uint8_t hdr[REC_HEADER_SIZE];
	const struct rec_header_v2 h = {.rate_hz = rate_hz,
					.samples = samples,
					.start_ms = part_start_ms,
					.stop_ms = stop_ms,
					.number = number,
					.part = cur_part};

	if (part_done) {
		return 0; /* programming it again would spoil its CRC */
	}
	rec_header_encode_v2(hdr, &h);
	if (flash_area_write(fa, block_addr(cur_block), hdr, sizeof hdr) != 0) {
		blk_valid = false;
		return -EIO;
	}
	part_done = true;
	blk[cur_block] = (struct rec_block_info){.kind = RB_PART,
						 .number = number,
						 .part = cur_part,
						 .complete = true,
						 .samples = samples,
						 .rate_hz = rate_hz,
						 .start_ms = part_start_ms,
						 .stop_ms = stop_ms};
	return 0;
}

static int rec_init(void)
{
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	if (load_table() != 0) {
		printk("rec: cannot read the recording headers\n");
	}
	refresh();
	(void)k_mutex_unlock(&blk_lock);
	return 0;
}

SYS_INIT(rec_init, APPLICATION, 90);

/* ---- writer thread ---- */

static int finish_err; /* result of the last finish(), for rec_stop */

/* No block for the next part: the sampler stops at this block's end. */
static void stop_at_block_end(const char *why)
{
	no_next = true;
	imu_dev_lock();
	limit = MIN(limit, ((uint32_t)cur_part + 1) * REC_BLOCK_SAMPLES);
	imu_dev_unlock();
	printk("rec: %s, stopping at %u samples\n", why, (unsigned int)limit);
}

/* After a pass leaving `left` bytes in the block: choose the next block, or erase its first
 * sector, ahead of the join. A failed erase is tried again at the join.
 */
static void look_ahead(uint32_t left)
{
	int64_t t0 = k_uptime_get();
	enum rec_ahead what = no_next || finishing
				      ? RA_NONE
				      : rec_blocks_ahead(left, next_block >= 0, next_erased);
	int i, err;

	if (what == RA_NONE) {
		return;
	}
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	if (what == RA_CHOOSE) {
		i = cur_part >= REC_BLOCKS - 1 ? -ENOSPC : choose_block(forced);
		if (i >= 0) {
			next_block = i;
		}
		err = i < 0 ? i : 0;
	} else {
		err = erase_block_start((uint32_t)next_block, REC_SECTOR);
		next_erased = err == 0;
	}
	refresh();
	(void)k_mutex_unlock(&blk_lock);
	if (IS_ENABLED(CONFIG_BRINGUP_REC_TIMING)) {
		printk("rec: %s block %d, %u ms\n", what == RA_CHOOSE ? "chose" : "erased",
		       next_block, (unsigned int)(k_uptime_get() - t0));
	}
	if (what == RA_CHOOSE && err != 0) {
		stop_at_block_end(err == -ENOSPC ? "storage full" : "flash error choosing a block");
	} else if (err != 0) {
		printk("rec: erasing block %d failed, trying again at its start\n", next_block);
	}
}

/* At the block's end: finish the old part (full), then start the next one. */
static int join(void)
{
	int64_t t0 = k_uptime_get();
	uint32_t now = k_uptime_get_32();
	int err = 0;

	if (no_next) {
		return -ENOSPC;
	}
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	if (next_block < 0) { /* not chosen ahead (should not happen) */
		next_block = choose_block(forced);
		err = next_block < 0 ? next_block : 0;
	}
	if (err == 0 && !next_erased) {
		err = erase_block_start((uint32_t)next_block, REC_SECTOR);
	}
	/* The new part's second sector too, before its start bytes: a cut after them must find
	 * erased samples past sector 0, not an older recording's data (which the count would
	 * take as this part's). The one erase this pass would do anyway, done first.
	 */
	if (err == 0 && flash_area_flatten(fa, block_addr((uint32_t)next_block) + REC_SECTOR,
					   REC_SECTOR) != 0) {
		err = -EIO;
	}
	/* This order: a cut between the two leaves the old part complete and readable. */
	err = err ?: finish_part(REC_BLOCK_SAMPLES, now);
	err = err ?: start_part((uint32_t)next_block, cur_part + 1);
	if (err == 0) {
		part_start_ms = now;
		erased_to = 2 * REC_SECTOR;
	}
	next_block = -1;
	next_erased = false;
	refresh();
	(void)k_mutex_unlock(&blk_lock);
	if (IS_ENABLED(CONFIG_BRINGUP_REC_TIMING)) {
		printk("rec: part %u in block %u, join %u ms\n", (unsigned int)cur_part,
		       (unsigned int)cur_block, (unsigned int)(k_uptime_get() - t0));
	}
	return err;
}

/* Writes n bytes of sample data at the recording's data offset off, across a block's end if
 * need be, first erasing one whole sector past them. A failure ends the recording: the writer
 * stops it, keeping the samples written before it.
 */
static void write_data(uint32_t off, const uint8_t *p, size_t n)
{
	while (n > 0 && !write_failed) {
		uint32_t in = off - (uint32_t)cur_part * PART_BYTES;
		uint32_t chunk, to;
		int64_t t0 = k_uptime_get(), t1;
		int err = 0;

		if (in >= PART_BYTES) {
			if (join() != 0) {
				printk("rec: no next block at %u\n", (unsigned int)off);
				write_failed = true;
				break;
			}
			continue;
		}
		chunk = MIN((uint32_t)n, PART_BYTES - in);
		to = rec_blocks_erase_to(in + chunk);
		if (to > erased_to) {
			err = flash_area_flatten(fa, block_addr(cur_block) + erased_to,
						 to - erased_to);
			if (err == 0) {
				erased_to = to;
			}
		}
		t1 = k_uptime_get();
		if (err == 0) {
			err = flash_area_write(fa, block_addr(cur_block) + REC_HEADER_SIZE + in, p,
					       chunk);
		}
		if (IS_ENABLED(CONFIG_BRINGUP_REC_TIMING)) {
			printk("rec: %u bytes at %u, erase %u ms, write %u ms, dropped %u\n",
			       (unsigned int)chunk, (unsigned int)off, (unsigned int)(t1 - t0),
			       (unsigned int)(k_uptime_get() - t1),
			       (unsigned int)atomic_get(&dropped));
		}
		if (err != 0) {
			printk("rec: flash write failed at %u\n", (unsigned int)off);
			write_failed = true;
			break;
		}
		off += chunk;
		p += chunk;
		n -= chunk;
	}
	if (write_failed) {
		atomic_set(&finish_req, 1);
		return;
	}
	if (off <= ((uint32_t)cur_part + 1) * PART_BYTES) {
		look_ahead(((uint32_t)cur_part + 1) * PART_BYTES - off);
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
	uint32_t stop_ms, t, n, base, samples;
	size_t padded;
	int err;

	imu_dev_lock();
	accepting = false;
	(void)sensor_trigger_set(imu, &trig, NULL);
	imu_dev_unlock();
	stop_ms = k_uptime_get_32();
	finishing = true; /* a join from here on chooses its block then */
	/* Every way a recording ends comes here (rec_stop from a shell or power-off, full
	 * storage, the still detector, a failed flash write): the swim analysis settles the
	 * samples it has.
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
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	base = (uint32_t)cur_part * PART_BYTES;
	t = (uint32_t)atomic_get(&tail);
	samples = t > base ? MIN((t - base) / REC_SAMPLE_SIZE, REC_BLOCK_SAMPLES) : 0;
	err = finish_part(samples, stop_ms);
	if (err != 0) {
		printk("rec: header write failed\n");
	}
	chain_live = false;
	last_dropped = (uint32_t)atomic_get(&dropped);
	if (write_failed || err != 0) {
		blk_valid = false; /* report what is really there */
		finish_err = -EIO;
	} else {
		finish_err = 0;
	}
	refresh();
	(void)k_mutex_unlock(&blk_lock);
	if (atomic_get(&still_stop)) {
		printk("rec: stopped, still for %d min\n", CONFIG_BRINGUP_REC_STILL_STOP_MIN);
	}

	finishing = false;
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
 * the writer may wait behind it and behind the shells. The writer's stack holds the block
 * choice (a rec_summary) and the flash driver's calls.
 */
K_THREAD_DEFINE(rec_sampler, 1024, sampler, NULL, NULL, NULL, K_PRIO_PREEMPT(2), 0, 0);
K_THREAD_DEFINE(rec_writer, 1536, writer, NULL, NULL, NULL, K_PRIO_PREEMPT(12), 0, 0);

/* ---- API ---- */

bool rec_present(void)
{
	return true;
}

bool rec_is_recording(void)
{
	return atomic_get(&recording) != 0;
}

/* Called with rec_lock held. */
static int start_locked(uint16_t hz, bool force)
{
	char why[48];
	int i, err;

	if (rec_is_recording()) {
		return -EBUSY;
	}
	imu = imu_dev_get(why, sizeof why);
	if (imu == NULL) {
		return -ENODEV;
	}

	/* Choose a block, erase its header and first samples' sectors (the writer erases the
	 * rest as it goes), then write the start bytes, so a recording cut off by a reset still
	 * knows its number, part and rate.
	 */
	atomic_set(&head, 0);
	atomic_set(&tail, 0);
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	blk_valid = false; /* read the headers afresh */
	i = choose_block(force);
	if (i < 0) {
		refresh();
		(void)k_mutex_unlock(&blk_lock);
		return i == -ENOSPC ? -ENOSPC : -EIO;
	}
	rate_hz = hz;
	number = rec_blocks_next_number(blk);
	err = erase_block_start((uint32_t)i, rec_blocks_erase_to(0));
	err = err ?: start_part((uint32_t)i, 0);
	if (err != 0) {
		chain_live = false;
		refresh(); /* report what is really there */
		(void)k_mutex_unlock(&blk_lock);
		return -EIO;
	}
	erased_to = rec_blocks_erase_to(0);
	next_block = -1;
	next_erased = false;
	no_next = false;
	forced = force;
	atomic_set(&dropped, 0);
	atomic_set(&finish_req, 0);
	atomic_set(&still_stop, 0);
	rec_still_reset(&still);
	write_failed = false;
	limit = CONFIG_BRINGUP_REC_LIMIT_SAMPLES > 0 ? CONFIG_BRINGUP_REC_LIMIT_SAMPLES
						     : UINT32_MAX;
	refresh();
	(void)k_mutex_unlock(&blk_lock);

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
		part_start_ms = start_ms;
		err = sensor_trigger_set(imu, &trig, on_drdy);
		if (err != 0) {
			accepting = false;
			atomic_set(&recording, 0);
		}
	}
	imu_dev_unlock();
	if (err != 0) {
		/* Leave no empty recording behind. */
		(void)k_mutex_lock(&blk_lock, K_FOREVER);
		chain_live = false;
		blk_valid = false;
		(void)delete_recording(number);
		refresh();
		(void)k_mutex_unlock(&blk_lock);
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

/* The newest recording's number, blk_lock held. */
static int newest_locked(uint32_t *n)
{
	int count, err = table();

	if (err != 0) {
		return err;
	}
	count = rec_blocks_recordings(blk, NULL, 0);
	if (count == 0 || !rec_blocks_nth(blk, count - 1, &scratch)) {
		return -ENOENT;
	}
	*n = scratch.number;
	return 0;
}

int rec_newest(uint32_t *n)
{
	int err;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	err = newest_locked(n);
	(void)k_mutex_unlock(&blk_lock);
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

/* Called with rec_lock held. */
static int erase_locked(uint32_t n)
{
	uint32_t newest = 0;
	bool was_newest;
	int err;

	if (rec_is_recording() && n == number) {
		return -EBUSY;
	}
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	was_newest = newest_locked(&newest) == 0 && newest == n;
	err = delete_recording(n);
	refresh();
	(void)k_mutex_unlock(&blk_lock);
	/* The analysis in RAM is the newest recording's (while recording, the running one's). */
	if (err != -ENOENT && was_newest && !rec_is_recording()) {
		swim_run_reset();
	}
	return err;
}

int rec_erase_n(uint32_t n)
{
	int err;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	err = erase_locked(n);
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

int rec_erase(void)
{
	uint32_t n;
	int err;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	if (rec_is_recording()) {
		err = -EBUSY;
	} else {
		(void)k_mutex_lock(&blk_lock, K_FOREVER);
		err = newest_locked(&n);
		(void)k_mutex_unlock(&blk_lock);
		if (err == -ENOENT) {
			swim_run_reset(); /* nothing stored: as before, the analysis goes too */
			err = 0;
		} else if (err == 0) {
			err = erase_locked(n); /* resets the analysis */
		}
	}
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

int rec_erase_all(void)
{
	int err = 0;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	if (rec_is_recording()) {
		err = -EBUSY;
	} else {
		(void)k_mutex_lock(&blk_lock, K_FOREVER);
		err = table();
		while (err == 0 && rec_blocks_nth(blk, 0, &scratch)) {
			err = delete_recording(scratch.number);
		}
		refresh();
		(void)k_mutex_unlock(&blk_lock);
		swim_run_reset();
	}
	(void)k_mutex_unlock(&rec_lock);
	return err;
}

/* Keeps "downloaded" across power-off: programs the mark byte in each block's header padding
 * (one write block of 0xFF around it, which leaves the other bytes as they are). Best effort:
 * a block that fails keeps the recording undownloaded, so it is not reused.
 */
static void mark_downloaded(const struct rec_summary *r)
{
	uint8_t blkbuf[16];
	size_t align = flash_area_align(fa);

	if (align > sizeof blkbuf || REC_DOWNLOADED_OFFSET % align != 0) {
		return;
	}
	memset(blkbuf, 0xFF, sizeof blkbuf);
	blkbuf[0] = REC_DOWNLOADED_MARK;
	for (uint32_t k = 0; k < r->blocks; k++) {
		uint8_t i = r->block[k];

		if (flash_area_write(fa, block_addr(i) + REC_DOWNLOADED_OFFSET, blkbuf, align) !=
		    0) {
			printk("rec: saving the downloaded mark failed\n");
			blk_valid = false;
			return;
		}
		blk[i].downloaded = true;
	}
}

/* n: the recording, or UINT32_MAX for the newest. */
static int read_data(uint32_t n, uint32_t offset, uint8_t *buf, size_t len, bool mark)
{
	uint32_t total, addr, contiguous;
	int ret;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	if (rec_is_recording()) {
		(void)k_mutex_unlock(&rec_lock);
		return -EBUSY;
	}
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	ret = n == UINT32_MAX ? newest_locked(&n) : table();
	if (ret != 0) {
		/* No recording at all reads as an empty one, as before. */
		ret = n == UINT32_MAX && ret == -ENOENT ? -EINVAL : ret;
		goto out;
	}
	if (!rec_blocks_find(blk, n, &scratch)) {
		ret = -ENOENT;
		goto out;
	}
	total = scratch.samples * REC_SAMPLE_SIZE;
	if (!rec_blocks_addr(&scratch, offset, &addr, &contiguous)) {
		ret = -EINVAL;
		goto out;
	}
	len = MIN(len, contiguous);
	if (flash_area_read(fa, addr, buf, len) != 0) {
		ret = -EIO;
		goto out;
	}
	if (mark && offset + len == total && !scratch.downloaded) {
		mark_downloaded(&scratch);
		refresh();
	}
	ret = (int)len;
out:
	(void)k_mutex_unlock(&blk_lock);
	(void)k_mutex_unlock(&rec_lock);
	return ret;
}

int rec_read_n(uint32_t n, uint32_t offset, uint8_t *buf, size_t len)
{
	return n == UINT32_MAX ? -ENOENT : read_data(n, offset, buf, len, true);
}

int rec_read(uint32_t offset, uint8_t *buf, size_t len)
{
	return read_data(UINT32_MAX, offset, buf, len, true);
}

int rec_scan(uint32_t offset, uint8_t *buf, size_t len)
{
	return read_data(UINT32_MAX, offset, buf, len, false);
}

int rec_list(int index, struct rec_summary *out, uint32_t *free_blocks)
{
	int count;

	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	(void)k_mutex_lock(&blk_lock, K_FOREVER);
	count = table();
	if (count == 0) {
		count = rec_blocks_recordings(blk, NULL, 0);
		*free_blocks = rec_blocks_free(blk);
		if (index < count && rec_blocks_nth(blk, index, out) &&
		    out->state == REC_RECORDING) {
			/* So far, as rec info has it (the ring included). */
			out->samples = (uint32_t)atomic_get(&head) / REC_SAMPLE_SIZE;
			out->duration_ms = k_uptime_get_32() - start_ms;
		}
	}
	(void)k_mutex_unlock(&blk_lock);
	(void)k_mutex_unlock(&rec_lock);
	return count;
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
		key = k_spin_lock(&st_lock);
		*s = (struct rec_status){.state = REC_RECORDING,
					 .samples = (uint32_t)atomic_get(&head) / REC_SAMPLE_SIZE,
					 .rate_hz = rate_hz,
					 .duration_ms = k_uptime_get_32() - start_ms,
					 .dropped = (uint32_t)atomic_get(&dropped),
					 .max_samples = st_max};
		k_spin_unlock(&st_lock, key);
		return;
	}
	key = k_spin_lock(&st_lock);
	*s = st;
	k_spin_unlock(&st_lock, key);
}

uint32_t rec_free_blocks(void)
{
	k_spinlock_key_t key = k_spin_lock(&st_lock);
	uint32_t n = st_free;

	k_spin_unlock(&st_lock, key);
	return n;
}

int rec_autostart(uint16_t hz)
{
	int err;

	if (hz != 104 && hz != 52) {
		return -EINVAL;
	}
	(void)k_mutex_lock(&rec_lock, K_FOREVER);
	err = start_locked(hz, false);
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

int rec_erase_n(uint32_t number)
{
	ARG_UNUSED(number);
	return -ENODEV;
}

int rec_erase_all(void)
{
	return -ENODEV;
}

int rec_newest(uint32_t *number)
{
	ARG_UNUSED(number);
	return -ENODEV;
}

int rec_read_n(uint32_t number, uint32_t offset, uint8_t *buf, size_t len)
{
	ARG_UNUSED(number);
	ARG_UNUSED(offset);
	ARG_UNUSED(buf);
	ARG_UNUSED(len);
	return -ENODEV;
}

int rec_list(int index, struct rec_summary *out, uint32_t *free_blocks)
{
	ARG_UNUSED(index);
	ARG_UNUSED(out);
	ARG_UNUSED(free_blocks);
	return -ENODEV;
}

uint32_t rec_free_blocks(void)
{
	return 0;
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
