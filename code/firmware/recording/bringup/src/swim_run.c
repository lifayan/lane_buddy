/* The swim analysis while recording. The sampling thread offers each sample to a queue without
 * waiting (a full queue counts a drop); the swim_an thread, below the flash writer, feeds the
 * library from it. When a recording ends, swim_an settles the rest, then stores the gyro bias
 * and the IMU's clock factor (its real rate over the nominal one, from the samples and the
 * crystal-based uptime of a recording of 60 s or more).
 *
 * `swim report` with no analysis in RAM (after a reset or power-off) and a recording on flash
 * recomputes it: the shell thread reads the flash in chunks and feeds every sample, at the
 * recording's own rate (its samples over its duration, else the stored factor).
 *
 * Each recording is also saved as a report on the board (report_store, report_flash.h), by
 * swim_an alone: it begins the report for the analysis swim_run_start set up, appends each final
 * length of both methods and each change of position, reads the temperatures at the start and
 * every 30 s (each with its time on the lengths' base: the samples fed over the analysis's
 * rate), and finishes the report when it settles the analysis (every way a recording ends
 * comes through swim_run_stop, and power-off waits for the settle). A full report area, a
 * missing store or a write error only means the swim is not saved.
 *
 * Locks: swim_lock covers every library call and the state below it; report_lock serialises
 * reports (and the recompute buffer); nothing is printed while swim_lock is held. The order is
 * rec's rec_lock, then swim_lock (rec_start and rec_erase call in holding rec_lock), and
 * report_lock, then rec_lock or swim_lock: the recompute reads the flash without swim_lock
 * held, and gives up when a start or reset has moved the epoch on meanwhile. The store's lock
 * (report_store_lock) comes first of all: swim_an takes swim_lock (to copy a final length) and
 * imu_dev_lock (temp_read) inside it, and never waits for it while feeding: a shell holding it
 * (for one store call at a time, never while printing) only defers the saving, as final lengths
 * stay in the library; the settle waits for it. It is never taken while holding swim_lock or
 * rec_lock, so a sector erase never holds up the sampler or a start. `swim report` takes it
 * (holding report_lock only, which no holder of the store's lock waits for) to check that the
 * report it says the swim is saved as has not been deleted.
 */
#include "swim_run.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "clock.h"
#include "rec.h"
#include "report_flash.h"
#include "report_lines.h"
#include "swim.h"
#include "swim_cfg.h"
#include "temp.h"

/* How long a start, reset, report or power-off waits for a stopped recording to settle. */
#define SETTLE_WAIT_MS 5000
/* Recompute reads: whole samples, just under 4 KB. */
#define CHUNK_BYTES (4096 / REC_SAMPLE_SIZE * REC_SAMPLE_SIZE)
/* A stored gyro bias larger than this (rad/s, about 57 dps) is not a bias. */
#define BIAS_MAX 1.0f
/* A temperature reading for the saved report this often while recording. */
#define TEMP_EVERY_MS 30000
/* How long the settle waits for the store's lock to finish the report (a shell may hold it). */
#define FINISH_WAIT_MS 2500

K_MSGQ_DEFINE(swim_q, REC_SAMPLE_SIZE, 512, 4);
static K_MUTEX_DEFINE(swim_lock);
static K_MUTEX_DEFINE(report_lock);
static K_SEM_DEFINE(wake, 0, 1);

static atomic_t live;	  /* the library holds the recording's analysis: from start to settled */
static atomic_t stop_req; /* the recording has ended, swim_an has not settled it yet */
static atomic_t stop_epoch; /* the epoch of the analysis that stop_req is for */
/* Goes up on every start and reset (written under swim_lock): a recompute in progress gives up,
 * and swim_an never settles or feeds a newer analysis with what it took for an older one.
 */
static atomic_t epoch;
static atomic_t drops;	  /* samples the queue had no room for */
/* Sampling thread only, from start until stop: samples offered, uptime of the first and last. */
static uint32_t offered, t_first, t_last;

/* Under swim_lock. */
static uint16_t nominal_hz;
static bool recomputed;	       /* the analysis is a recompute of the flash */
static uint32_t flash_dropped; /* the recomputed recording's own dropped count */
static uint32_t lengths_seen[3]; /* per method (enum swim_pos), for the length log */
/* Settings, as loaded or last stored. */
static float pool_m;	      /* 0: unset */
static float rest_s = SWIM_REST_DEFAULT_S;
static float clock_f = 1.0f;  /* real rate / nominal */
static float bias[3];	      /* rad/s */

static uint8_t chunk[CHUNK_BYTES]; /* under report_lock */

/* The saved report. begin_req is the epoch of the analysis swim_run_start set up (its report
 * is begun by swim_an); begin_meta, under swim_lock, the time and settings at that start.
 */
static atomic_t begin_req;
static struct report_meta begin_meta;
/* swim_an only. */
static atomic_val_t rep_ep;	   /* the epoch whose report was begun (or found no room) */
static bool rep_open;		   /* that report is being written */
static int rep_err;		   /* its first failed write, 0: none */
static uint16_t rep_saved[2];	   /* lengths handed to the store per method (wrist, head) */
static uint16_t rep_kept;	   /* of which the store took */
static uint8_t rep_pos;		   /* the position last handed to the store */
static int64_t next_temp;	   /* uptime (ms) of the next temperature reading */
static uint16_t rep_temps;	   /* readings the store took (none read past REPORT_MAX_TEMPS) */
static uint16_t lib_n[2];	   /* the library's length counts after the last feed */
static uint8_t lib_pos;		   /* and its position */
static atomic_val_t fin_ep;	   /* the epoch settled and not yet finished in the store */
static uint8_t fin_pos;		   /* what the settle found for it */
static uint32_t fin_dropped;
static bool fin_trunc;
/* Under swim_lock: what `swim report` says of the analysis of epoch save_ep. */
static atomic_val_t save_ep;
static int save_number; /* > 0: saved as that report; -ENOSPC: not saved, full; 0: nothing */

BUILD_ASSERT((int)SWIM_REST_DEFAULT_S == (int)SWIM_TURN_REST_DEFAULT_S &&
	     (int)SWIM_REST_MIN_S == (int)SWIM_TURN_REST_MIN_S &&
	     (int)SWIM_REST_MAX_S == (int)SWIM_TURN_REST_MAX_S);

/* ---- settings ---- */

static bool bias_ok(const float b[3])
{
	for (int k = 0; k < 3; k++) {
		if (!(fabsf(b[k]) < BIAS_MAX)) { /* also false for NaN */
			return false;
		}
	}
	return true;
}

static int swim_settings_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;
	float v[3];

	if (settings_name_steq(name, "pool", &next) && next == NULL) {
		if (len == sizeof(float) && read_cb(cb_arg, v, sizeof(float)) == sizeof(float) &&
		    v[0] >= SWIM_POOL_MIN_M && v[0] <= SWIM_POOL_MAX_M) {
			pool_m = v[0];
		}
		return 0;
	}
	if (settings_name_steq(name, "rest", &next) && next == NULL) {
		if (len == sizeof(float) && read_cb(cb_arg, v, sizeof(float)) == sizeof(float) &&
		    v[0] >= SWIM_REST_MIN_S && v[0] <= SWIM_REST_MAX_S) { /* false for NaN */
			rest_s = v[0];
		}
		return 0;
	}
	if (settings_name_steq(name, "clock", &next) && next == NULL) {
		if (len == sizeof(float) && read_cb(cb_arg, v, sizeof(float)) == sizeof(float) &&
		    swim_clock_valid(v[0])) {
			clock_f = v[0];
		}
		return 0;
	}
	if (settings_name_steq(name, "bias", &next) && next == NULL) {
		if (len == sizeof(v) && read_cb(cb_arg, v, sizeof(v)) == sizeof(v) && bias_ok(v)) {
			memcpy(bias, v, sizeof(bias));
		}
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(swim, "swim", NULL, swim_settings_set, NULL, NULL);

static void save(const char *key, const void *v, size_t n)
{
	int err = settings_save_one(key, v, n);

	if (err != 0) {
		printk("swim: saving %s failed (%d)\n", key, err);
	}
}

/* ---- the analysis ---- */

static void on_length(int method, const struct swim_length *l)
{
	enum swim_pos pos = swim_position();
	uint32_t n;

	ARG_UNUSED(l);
	if (method != SWIM_POS_WRIST && method != SWIM_POS_HEAD) {
		return;
	}
	n = ++lengths_seen[method];
	/* The settled position's lengths; the wrist's until it settles. */
	if (method == pos || (pos == SWIM_POS_UNKNOWN && method == SWIM_POS_WRIST)) {
		printk("swim: length %u done\n", (unsigned int)n);
	}
}

/* Under swim_lock: a new analysis at rate_hz, seeded with the stored bias. */
static void reset_locked(float rate_hz, void (*cb)(int, const struct swim_length *))
{
	struct swim_cfg c = {.rate_hz = rate_hz, .on_length = cb, .turn_rest_s = rest_s};

	memcpy(c.bias, bias, sizeof(c.bias));
	swim_reset(&c);
	atomic_inc(&epoch);
	recomputed = false;
	flash_dropped = 0;
	memset(lengths_seen, 0, sizeof(lengths_seen));
}

/* ---- the saved report (swim_an only) ---- */

/* Whether a temperature reading is due for the open report: none past the readings kept. */
static bool temp_due(void)
{
	return rep_temps < REPORT_MAX_TEMPS && atomic_get(&live) && k_uptime_get() >= next_temp;
}

/* Whether report_work has something to write. */
static bool report_pending(void)
{
	atomic_val_t ep = atomic_get(&epoch);

	if (report_store_get() == NULL) {
		return false;
	}
	if (atomic_get(&begin_req) == ep && rep_ep != ep) {
		return true;
	}
	if (!rep_open) {
		return false;
	}
	return rep_ep != ep || fin_ep == rep_ep || lib_n[0] != rep_saved[0] ||
	       lib_n[1] != rep_saved[1] || lib_pos != rep_pos || temp_due();
}

/* Length i of a method of analysis ep, copied out under swim_lock; false when there is none
 * (yet), or the analysis was replaced.
 */
static bool copy_length(atomic_val_t ep, enum swim_pos method, int i, struct swim_length *out)
{
	const struct swim_length *l;
	bool ok;

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	ok = atomic_get(&epoch) == ep && swim_lengths(method, &l) > i;
	if (ok) {
		*out = l[i];
	}
	(void)k_mutex_unlock(&swim_lock);
	return ok;
}

/* A write failed: the store takes nothing more for this report, so `swim report` stops saying
 * it is being saved ("not saved, report storage full" or "... error"), unless the store ran out
 * of space with lengths kept: that part stays as the report (incomplete), still "saving report
 * N".
 */
static void report_failed(int err)
{
	if (err == 0 || rep_err != 0) {
		return;
	}
	rep_err = err;
	printk("swim: saving report %d failed (%d), the rest is not saved\n", (int)save_number,
	       err);
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	if (save_ep == rep_ep && save_number > 0) {
		save_number = report_saving_failed(save_number, err, rep_kept);
	}
	(void)k_mutex_unlock(&swim_lock);
}

/* Everything the saved report is behind on, holding the store's lock if it gets it within
 * wait: closes a report whose analysis was given up, begins the one swim_run_start asked for,
 * appends the final lengths and the position, a temperature when due, and the end once the
 * analysis has settled.
 */
static void report_work(k_timeout_t wait)
{
	struct report_store *rs = report_store_get();
	struct report_meta m;
	struct swim_length l;
	atomic_val_t ep;
	bool begin = false;
	uint8_t p;
	int n;

	if (!report_pending() || report_store_lock(wait) != 0) {
		return;
	}
	ep = atomic_get(&epoch);
	if (rep_open && rep_ep != ep) {
		/* A start or reset replaced its analysis. Settled (the lock was busy past the
		 * settle's wait): ended as the settle found it. Never settled (the start's settle
		 * wait gave up on it): closed as incomplete, as it is. Lengths not yet handed over
		 * went with the analysis.
		 */
		if (fin_ep == rep_ep) {
			(void)report_store_finish(rs, (enum swim_pos)fin_pos, fin_dropped, fin_trunc);
			fin_ep = 0;
		} else {
			(void)report_store_close_incomplete(rs, rep_pos);
		}
		rep_open = false;
	}
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	if (atomic_get(&begin_req) == ep && rep_ep != ep) {
		m = begin_meta;
		begin = true;
	}
	(void)k_mutex_unlock(&swim_lock);
	if (begin) {
		n = report_store_begin(rs, &m);
		rep_ep = ep;
		rep_open = n > 0;
		rep_err = 0;
		rep_saved[0] = rep_saved[1] = 0;
		rep_kept = 0;
		rep_pos = SWIM_POS_UNKNOWN;
		rep_temps = 0;
		next_temp = k_uptime_get();
		(void)k_mutex_lock(&swim_lock, K_FOREVER);
		if (atomic_get(&epoch) == ep) {
			save_ep = ep;
			save_number = n > 0 ? n : n == -ENOSPC ? -ENOSPC : -EIO;
		}
		(void)k_mutex_unlock(&swim_lock);
		if (n < 0) {
			printk("swim: report not saved (%s)\n",
			       n == -ENOSPC ? "report storage full" : "flash error");
		}
	}
	if (rep_open) {
		for (int k = 0; k < 2; k++) {
			enum swim_pos method = k == 0 ? SWIM_POS_WRIST : SWIM_POS_HEAD;

			while (copy_length(rep_ep, method, rep_saved[k], &l)) {
				n = report_store_add_length(rs, method, &l);
				rep_kept += n == 0;
				report_failed(n);
				rep_saved[k]++;
			}
		}
		(void)k_mutex_lock(&swim_lock, K_FOREVER);
		p = atomic_get(&epoch) == rep_ep ? (uint8_t)swim_position() : rep_pos;
		(void)k_mutex_unlock(&swim_lock);
		if (p != rep_pos) {
			report_failed(report_store_set_position(rs, (enum swim_pos)p));
			rep_pos = p;
		}
		if (fin_ep != rep_ep && temp_due()) {
			uint32_t t_ds;
			bool same;
			float imu, chip;

			/* Its time as the lengths have theirs: samples fed / the analysis's rate. */
			(void)k_mutex_lock(&swim_lock, K_FOREVER);
			same = atomic_get(&epoch) == rep_ep;
			t_ds = same ? (uint32_t)lrintf(swim_time_s() * 10.0f) : 0;
			(void)k_mutex_unlock(&swim_lock);
			if (same) {
				(void)temp_read(&imu, &chip); /* NAN for a sensor that failed */
				n = report_store_add_temp(rs, t_ds, imu, chip);
				if (n == 0) {
					rep_temps++;
				} else if (n == -ENOSPC) { /* past the readings kept, or out of room */
					rep_temps = REPORT_MAX_TEMPS; /* no more readings */
				} else {
					report_failed(n);
				}
			}
			next_temp = k_uptime_get() + TEMP_EVERY_MS;
		}
		if (fin_ep == rep_ep) {
			n = report_store_finish(rs, (enum swim_pos)fin_pos, fin_dropped, fin_trunc);
			rep_open = false;
			fin_ep = 0;
			report_failed(n); /* the END not written: it reads incomplete */
			if (rep_kept == 0 && rep_err == 0) { /* no length: the store erased it */
				(void)k_mutex_lock(&swim_lock, K_FOREVER);
				if (save_ep == rep_ep) {
					save_number = 0;
				}
				(void)k_mutex_unlock(&swim_lock);
			}
		}
	}
	report_store_unlock();
}

/* The recording of analysis ep has ended and swim_an has fed every sample of it. Nothing to do
 * when a start or reset has replaced that analysis (after a settle wait timed out).
 */
static void settle(atomic_val_t ep)
{
	float b[3], f = 0.0f;
	bool done = false, good_bias = false;

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	if (atomic_get(&live) && atomic_get(&epoch) == ep) {
		swim_finish();
		swim_get_bias(b);
		good_bias = bias_ok(b);
		if (good_bias) {
			memcpy(bias, b, sizeof(bias));
		}
		if (offered > 1) {
			f = swim_clock_factor(offered - 1, t_last - t_first, nominal_hz);
		}
		if (f > 0.0f) {
			clock_f = f;
		}
		fin_pos = (uint8_t)swim_position();
		fin_trunc = swim_truncated(swim_position());
		fin_dropped = (uint32_t)atomic_get(&drops);
		fin_ep = ep;
		atomic_set(&live, 0);
		done = true;
	}
	(void)k_mutex_unlock(&swim_lock);
	if (done) {
		/* The last lengths and the end of the saved report, before power-off may cut it. */
		report_work(K_MSEC(FINISH_WAIT_MS));
		/* The library's bias equals the seed when no still window qualified. */
		if (good_bias) {
			save("swim/bias", b, sizeof(b));
		}
		if (f > 0.0f) {
			save("swim/clock", &f, sizeof(f));
		}
	}
	if (atomic_get(&stop_epoch) == ep) {
		atomic_set(&stop_req, 0);
	}
}

static void analysis(void *p1, void *p2, void *p3)
{
	uint8_t s[REC_SAMPLE_SIZE];
	float a[3], g[3];

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	for (;;) {
		/* Read before the queue: once stop_req is seen, every sample is already queued. A
		 * start or reset purges the queue before it moves the epoch on, so a sample taken
		 * from the queue after ep was read belongs to analysis ep or to a newer one; only
		 * the first is fed (a newer one's is lost, only after a settle wait timed out).
		 */
		bool stop = atomic_get(&stop_req) != 0;
		atomic_val_t sep = atomic_get(&stop_epoch);
		atomic_val_t ep = atomic_get(&epoch);

		if (k_msgq_get(&swim_q, s, K_NO_WAIT) == 0) {
			rec_decode_sample(s, a, g);
			(void)k_mutex_lock(&swim_lock, K_FOREVER);
			if (atomic_get(&live) && atomic_get(&epoch) == ep) {
				swim_feed(a, g);
				if (rep_open && rep_ep == ep) {
					const struct swim_length *l;

					lib_n[0] = (uint16_t)swim_lengths(SWIM_POS_WRIST, &l);
					lib_n[1] = (uint16_t)swim_lengths(SWIM_POS_HEAD, &l);
					lib_pos = (uint8_t)swim_position();
				}
			}
			(void)k_mutex_unlock(&swim_lock);
			report_work(K_NO_WAIT);
			continue;
		}
		if (stop) {
			settle(sep);
			continue;
		}
		report_work(K_NO_WAIT);
		if (report_pending()) {
			(void)k_sem_take(&wake, K_MSEC(50)); /* the store was busy: try again */
		} else if (rep_open && atomic_get(&live) && rep_temps < REPORT_MAX_TEMPS) {
			int64_t ms = next_temp - k_uptime_get();

			(void)k_sem_take(&wake, K_MSEC(ms > 1 ? ms : 1));
		} else {
			(void)k_sem_take(&wake, K_FOREVER);
		}
	}
}

/* Below the flash writer (12): the queue holds about 5 s at 104 Hz while it catches up. The
 * stack covers the library's deepest step, a settings write, and a report store call down to
 * the flash driver or a temperature read.
 */
K_THREAD_DEFINE(swim_an, 2560, analysis, NULL, NULL, NULL, K_PRIO_PREEMPT(14), 0, 0);

bool swim_run_wait(void)
{
	for (int i = 0; i < SETTLE_WAIT_MS / 10 && atomic_get(&stop_req); i++) {
		k_msleep(10);
	}
	return !atomic_get(&stop_req);
}

/* Waits for a stopped recording to settle; past the wait, its analysis is given up. */
static void settle_first(void)
{
	if (!swim_run_wait()) {
		printk("swim: the last analysis did not settle, dropping it\n");
	}
	k_msgq_purge(&swim_q);
	atomic_set(&stop_req, 0);
}

void swim_run_start(uint16_t rate_hz)
{
	settle_first();
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	nominal_hz = rate_hz;
	reset_locked((float)rate_hz * clock_f, on_length);
	/* The report swim_an begins: the time and the settings this analysis runs with. */
	begin_meta = (struct report_meta){
		.start_unix = clock_now(),
		.pool_m = pool_m,
		.rest_s = rest_s,
		.rate_hz = (float)rate_hz,
		.clock_f = clock_f,
	};
	atomic_set(&begin_req, atomic_get(&epoch));
	atomic_set(&drops, 0);
	offered = 0;
	atomic_set(&live, 1);
	(void)k_mutex_unlock(&swim_lock);
}

void swim_run_offer(const uint8_t s[REC_SAMPLE_SIZE])
{
	uint32_t now = k_uptime_get_32();

	if (!atomic_get(&live)) {
		return;
	}
	if (offered++ == 0) {
		t_first = now;
	}
	t_last = now;
	if (k_msgq_put(&swim_q, s, K_NO_WAIT) != 0) {
		atomic_inc(&drops);
		return;
	}
	k_sem_give(&wake);
}

void swim_run_stop(void)
{
	atomic_set(&stop_epoch, atomic_get(&epoch));
	atomic_set(&stop_req, 1);
	k_sem_give(&wake);
}

void swim_run_reset(void)
{
	settle_first();
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	atomic_set(&live, 0);
	reset_locked((float)SWIM_RATE_HZ, NULL);
	atomic_set(&drops, 0);
	(void)k_mutex_unlock(&swim_lock);
}

/* ---- report ---- */

static int reply_error(const struct shell *sh, const char *reason)
{
	shell_print(sh, "swim: error, %s", reason);
	return -EINVAL;
}

/* Under report_lock, when the caller found no analysis in RAM and no recording running: the
 * stored recording st through the library. On failure the analysis is left empty. A start or
 * reset meanwhile owns the library from then on: the recompute gives up without touching it.
 */
static int recompute(const struct shell *sh, const struct rec_status *st)
{
	const uint32_t total = st->samples * REC_SAMPLE_SIZE;
	float f = swim_clock_factor(st->samples + st->dropped, st->duration_ms, st->rate_hz);
	float a[3], g[3];
	atomic_val_t mine;
	uint32_t off = 0, ms;
	int64_t t0;
	int n = 0;

	if (st->rate_hz == 0) {
		return reply_error(sh, "recording has no rate");
	}
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	if (atomic_get(&live) || swim_samples() != 0) {
		/* A recording started since the caller looked: report that one instead. */
		(void)k_mutex_unlock(&swim_lock);
		return 0;
	}
	reset_locked((float)st->rate_hz * (f > 0.0f ? f : clock_f), NULL);
	recomputed = true;
	flash_dropped = st->dropped;
	mine = atomic_get(&epoch);
	(void)k_mutex_unlock(&swim_lock);

	shell_print(sh, "swim: recomputing %u samples", (unsigned int)st->samples);
	t0 = k_uptime_get();
	while (off < total) {
		n = rec_scan(off, chunk, MIN(sizeof(chunk), total - off));
		if (n <= 0) {
			break;
		}
		(void)k_mutex_lock(&swim_lock, K_FOREVER);
		if (atomic_get(&epoch) != mine) {
			(void)k_mutex_unlock(&swim_lock);
			return reply_error(sh, "busy: recording");
		}
		for (int i = 0; i + REC_SAMPLE_SIZE <= n; i += REC_SAMPLE_SIZE) {
			rec_decode_sample(&chunk[i], a, g);
			swim_feed(a, g);
		}
		(void)k_mutex_unlock(&swim_lock);
		off += (uint32_t)n;
	}

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	if (atomic_get(&epoch) != mine) {
		(void)k_mutex_unlock(&swim_lock);
		return reply_error(sh, "busy: recording");
	}
	if (off < total) {
		reset_locked((float)SWIM_RATE_HZ, NULL);
		(void)k_mutex_unlock(&swim_lock);
		return reply_error(sh, n == -EBUSY ? "busy: recording" : "flash read error");
	}
	swim_finish();
	(void)k_mutex_unlock(&swim_lock);
	ms = (uint32_t)(k_uptime_get() - t0);
	shell_print(sh, "swim: recomputed in %u.%u s", (unsigned int)(ms / 1000),
		    (unsigned int)(ms % 1000 / 100));
	return 0;
}

/* The report one line at a time: each line is formatted under swim_lock and printed without
 * it, so a slow link never holds up swim_an (or a start, erase or pool change). The view, pool
 * and dropped count are taken once at the start, so the lines are those swim_report would give
 * at that moment; a start or reset midway ends the report with an error line instead.
 */
static int print_report(const struct shell *sh)
{
	struct swim_report_view v;
	char line[SWIM_REPORT_LINE_MAX];
	atomic_val_t mine;
	uint32_t dropped;
	float pool;
	int count, saving;

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	count = swim_report_begin(&v);
	pool = pool_m;
	dropped = recomputed ? flash_dropped : (uint32_t)atomic_get(&drops);
	mine = atomic_get(&epoch);
	saving = save_ep == mine ? save_number : 0;
	(void)k_mutex_unlock(&swim_lock);
	if (saving > 0) {
		/* Saved, then deleted (`report delete`): nothing to say, as for no report. */
		struct report_store *rs = report_store_get();

		if (rs == NULL) {
			saving = 0;
		} else {
			(void)report_store_lock(K_FOREVER);
			if (!report_store_has(rs, (uint32_t)saving)) {
				saving = 0;
			}
			report_store_unlock();
		}
	}

	for (int i = 0; i < count; i++) {
		(void)k_mutex_lock(&swim_lock, K_FOREVER);
		if (atomic_get(&epoch) != mine) {
			(void)k_mutex_unlock(&swim_lock);
			return reply_error(sh, "analysis restarted, run swim report again");
		}
		(void)swim_report_line(&v, i, line, sizeof(line), pool, dropped);
		(void)k_mutex_unlock(&swim_lock);
		shell_print(sh, "%s", line);
		if (i == 1 && saving != 0) {
			/* After `swim pool`: whether this swim is saved as a report on the board. */
			report_saving_format(line, sizeof(line), saving);
			shell_print(sh, "%s", line);
		}
	}
	return 0;
}

int swim_run_report(const struct shell *sh)
{
	struct rec_status st;
	bool empty;
	int err = 0;

	(void)k_mutex_lock(&report_lock, K_FOREVER);
	(void)swim_run_wait();
	rec_get_status(&st);
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	empty = !atomic_get(&live) && swim_samples() == 0;
	(void)k_mutex_unlock(&swim_lock);
	if (empty && !rec_is_recording() &&
	    (st.state == REC_STORED || st.state == REC_INCOMPLETE) && st.samples > 0) {
		err = recompute(sh, &st);
	}
	if (err == 0) {
		err = print_report(sh);
	}
	(void)k_mutex_unlock(&report_lock);
	return err;
}

/* ---- pool ---- */

int swim_run_set_pool(float m)
{
	int err = m > 0.0f ? settings_save_one("swim/pool", &m, sizeof(m))
			   : settings_delete("swim/pool");

	if (err != 0) {
		return -EIO;
	}
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	pool_m = m > 0.0f ? m : 0.0f;
	(void)k_mutex_unlock(&swim_lock);
	return 0;
}

float swim_run_pool(void)
{
	float m;

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	m = pool_m;
	(void)k_mutex_unlock(&swim_lock);
	return m;
}

/* ---- rest ---- */

int swim_run_set_rest(float s)
{
	int err = s > 0.0f ? settings_save_one("swim/rest", &s, sizeof(s))
			   : settings_delete("swim/rest");

	if (err != 0) {
		return -EIO;
	}
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	rest_s = s > 0.0f ? s : SWIM_REST_DEFAULT_S;
	(void)k_mutex_unlock(&swim_lock);
	return 0;
}

float swim_run_rest(void)
{
	float s;

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	s = rest_s;
	(void)k_mutex_unlock(&swim_lock);
	return s;
}

/* ---- boot ---- */

/* Before the static threads start (power.c may start a recording on wake): the stored values
 * are in place for the first swim_run_start.
 */
static int swim_run_init(void)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("swim");
	}
	if (err != 0) {
		printk("swim: settings unavailable (%d), using defaults\n", err);
	}
	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	reset_locked((float)SWIM_RATE_HZ, NULL);
	(void)k_mutex_unlock(&swim_lock);
	return 0;
}

SYS_INIT(swim_run_init, APPLICATION, 91);
