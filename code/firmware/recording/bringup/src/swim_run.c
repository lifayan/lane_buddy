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
 * Locks: swim_lock covers every library call and the state below it; report_lock serialises
 * reports (and the recompute buffer); nothing is printed while swim_lock is held. The order is
 * rec's rec_lock, then swim_lock (rec_start and rec_erase call in holding rec_lock), and
 * report_lock, then rec_lock or swim_lock: the recompute reads the flash without swim_lock
 * held, and gives up when a start or reset has moved the epoch on meanwhile.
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

#include "rec.h"
#include "swim.h"
#include "swim_cfg.h"

/* How long a start, reset, report or power-off waits for a stopped recording to settle. */
#define SETTLE_WAIT_MS 5000
/* Recompute reads: whole samples, just under 4 KB. */
#define CHUNK_BYTES (4096 / REC_SAMPLE_SIZE * REC_SAMPLE_SIZE)
/* A stored gyro bias larger than this (rad/s, about 57 dps) is not a bias. */
#define BIAS_MAX 1.0f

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
		atomic_set(&live, 0);
		done = true;
	}
	(void)k_mutex_unlock(&swim_lock);
	if (done) {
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
			}
			(void)k_mutex_unlock(&swim_lock);
			continue;
		}
		if (stop) {
			settle(sep);
			continue;
		}
		(void)k_sem_take(&wake, K_FOREVER);
	}
}

/* Below the flash writer (12): the queue holds about 5 s at 104 Hz while it catches up. The
 * stack covers the library's deepest step and a settings write.
 */
K_THREAD_DEFINE(swim_an, 2048, analysis, NULL, NULL, NULL, K_PRIO_PREEMPT(14), 0, 0);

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
	int count;

	(void)k_mutex_lock(&swim_lock, K_FOREVER);
	count = swim_report_begin(&v);
	pool = pool_m;
	dropped = recomputed ? flash_dropped : (uint32_t)atomic_get(&drops);
	mine = atomic_get(&epoch);
	(void)k_mutex_unlock(&swim_lock);

	for (int i = 0; i < count; i++) {
		(void)k_mutex_lock(&swim_lock, K_FOREVER);
		if (atomic_get(&epoch) != mine) {
			(void)k_mutex_unlock(&swim_lock);
			return reply_error(sh, "analysis restarted, run swim report again");
		}
		(void)swim_report_line(&v, i, line, sizeof(line), pool, dropped);
		(void)k_mutex_unlock(&swim_lock);
		shell_print(sh, "%s", line);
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
