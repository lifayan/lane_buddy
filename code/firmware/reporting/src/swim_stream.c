#include "swim_stream.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "swim_dsp.h"
#include "swim_orient.h"

#define RING_MAX (SWIM_BUF_S * SWIM_MAX_RATE_HZ)  /* samples in the raw ring */
#define CHUNK_MAX (SWIM_STEP_S * SWIM_MAX_RATE_HZ) /* most samples settled by one chunk */
#define YAW_HZ 10
#define YAW_SLOTS (120 * YAW_HZ)
#define SPIKE_SECS 600
#define SPIKE_RAD_S 2.5f
#define LP_SECS 64 /* seconds of low-passed |gyro| level counts */
#define ENERGY_SLOTS (60 / SWIM_STEP_S)
#define CAND_MAX 8 /* peaks one chunk can settle per list: CHUNK_MAX / distance is at most 2 */
#define WLEN_S 8.0f
#define BETA 0.03f
#define ACC_SCALE 100.0f
#define GYR_SCALE 1000.0f
#define PI_F 3.14159265358979f
#define NONE (-0x40000000) /* a sample index far before any */
/* A firm peak with no other loose peak less than LONE_S away (swim.py's swimming(): cycles this far
 * apart are no swimming) on either side is one arm movement, at the wall or in a rest, not a
 * stroke: it never enters the firm list. A loose peak less than TWIN_S from it is its own. */
#define LONE_S 4.0f
#define TWIN_S 0.5f
#define HELD_MAX 8 /* firm peaks waiting for that: peaks are 0.9 s apart, held up to LONE_S + 1 s */

/* the window's channels, filtered one at a time into win */
enum chan { CH_ACC_X, CH_ACC_Y, CH_ACC_Z, CH_GYR_X, CH_GYR_Y, CH_GYR_Z, CH_GYR_MAG };

struct list {
	struct swim_peaks p;
	int32_t last; /* sample index of the newest settled peak */
};

/* A firm peak settled but not yet in the list: it is lone until a loose neighbour shows. */
struct held {
	int32_t i;
	float q[4], z;
};

static struct {
	float rate;
	int cap;      /* ring samples: SWIM_BUF_S of them */
	int step_n;   /* samples between settle steps */
	int settle_n; /* samples kept unsettled */
	int dist09, dist15, wlen;
	int lone_n; /* LONE_S in samples */
	struct swim_biquad lp1, lp3, lp03, band[2];

	int16_t ring[RING_MAX][6]; /* acc x 100, gyr x 1000, at sample index % cap */
	int32_t total;             /* samples pushed */
	int32_t settled;           /* samples settled: the settle line in samples */
	int since_step;

	struct swim_bias bias;
	float q[4];
	float yaw; /* degrees */
	int32_t yaw_k; /* newest 10 Hz slot written, -1 none */
	float yaw_hist[YAW_SLOTS];

	int32_t spike_s; /* newest second counted, -1 none */
	uint8_t spikes[SPIKE_SECS], samples[SPIKE_SECS];

	int32_t lp_s; /* newest second of low-passed |gyro| counted, -1 none */
	uint8_t lp_above[LP_SECS], lp_n[LP_SECS];

	float energy[ENERGY_SLOTS][3]; /* band-pass energy settled per chunk, per gyro axis */
	int energy_i;

	struct list loose, firm, roll, breaths;
	float firm_q[SWIM_MAX_PEAKS][4]; /* aligned with firm.p's ring */
	float firm_z[SWIM_MAX_PEAKS];    /* likewise: gz / |g| of the 0.3 Hz low-passed accel */
	struct held held[HELD_MAX]; /* oldest first; q and z filled as walk passes them */
	int held_n;
} s;

/* Filter scratch: the window, the filtfilt work area, and (sharing it, used only after the
 * filtering) find_peaks' indices. A window of n samples has at most n / 2 + 1 local maxima, all
 * of which fit, so swim_find_peaks never drops one. */
static float win[RING_MAX];
static union {
	float f[RING_MAX + 2 * SWIM_FILT_PAD];
	int i[RING_MAX + 2 * SWIM_FILT_PAD];
} work;
static float grav[3][CHUNK_MAX];

static int16_t to_i16(float v)
{
	if (!(v == v)) {
		return 0;
	}
	if (v > 32767.0f) {
		return 32767;
	}
	if (v < -32767.0f) {
		return -32767;
	}
	return (int16_t)lrintf(v);
}

static int round_n(float sec)
{
	return (int)(sec * s.rate + 0.5f);
}

static void list_reset(struct list *l)
{
	memset(&l->p, 0, sizeof(l->p));
	l->last = NONE;
}

void swim_stream_reset(float rate_hz, const float bias[3])
{
	memset(&s, 0, sizeof(s));
	if (!(rate_hz >= 1.0f)) {
		rate_hz = 1.0f;
	}
	if (rate_hz > (float)SWIM_MAX_RATE_HZ) {
		rate_hz = (float)SWIM_MAX_RATE_HZ;
	}
	s.rate = rate_hz;
	s.cap = round_n(SWIM_BUF_S);
	if (s.cap > RING_MAX) {
		s.cap = RING_MAX;
	}
	s.step_n = round_n(SWIM_STEP_S);
	if (s.step_n > CHUNK_MAX) {
		s.step_n = CHUNK_MAX;
	}
	if (s.step_n < 1) {
		s.step_n = 1;
	}
	s.settle_n = round_n(SWIM_SETTLE_S);
	s.dist09 = (int)(0.9f * s.rate); /* swim.py: int(0.9 * FS) */
	s.dist15 = (int)(1.5f * s.rate);
	s.wlen = (int)(WLEN_S * s.rate);
	s.lone_n = round_n(LONE_S);
	swim_butter_low(&s.lp1, 1.0f, s.rate);
	swim_butter_low(&s.lp3, 3.0f, s.rate);
	swim_butter_low(&s.lp03, 0.3f, s.rate);
	swim_butter_band(s.band, 0.25f, 1.0f, s.rate);

	swim_bias_init(&s.bias, bias);
	s.q[0] = 1;
	s.yaw_k = -1;
	s.spike_s = -1;
	s.lp_s = -1;
	list_reset(&s.loose);
	list_reset(&s.firm);
	list_reset(&s.roll);
	list_reset(&s.breaths);
}

static void raw_at(int32_t i, float acc[3], float gyr[3])
{
	const int16_t *r = s.ring[i % s.cap];

	for (int k = 0; k < 3; k++) {
		acc[k] = (float)r[k] / ACC_SCALE;
		gyr[k] = (float)r[3 + k] / GYR_SCALE;
	}
}

/* Copies channel c of samples [w0, w0 + n) into win. */
static void load(enum chan c, int32_t w0, int n)
{
	for (int j = 0; j < n; j++) {
		const int16_t *r = s.ring[(w0 + j) % s.cap];

		if (c == CH_GYR_MAG) {
			float x = r[3] / GYR_SCALE, y = r[4] / GYR_SCALE, z = r[5] / GYR_SCALE;

			win[j] = sqrtf(x * x + y * y + z * z);
		} else if (c >= CH_GYR_X) {
			win[j] = r[c] / GYR_SCALE;
		} else {
			win[j] = r[c] / ACC_SCALE;
		}
	}
}

/* Peaks of win[0..n) that fall in [lo, hi), as window indices into cand; returns their count. */
static int span_peaks(int n, float height, float prominence, int distance, int lo, int hi,
		      int cand[CAND_MAX])
{
	int count = swim_find_peaks(win, n, height, prominence, distance, s.wlen, work.i,
				    n / 2 + 1);
	int m = 0;

	for (int j = 0; j < count && m < CAND_MAX; j++) {
		if (work.i[j] >= lo && work.i[j] < hi) {
			cand[m++] = work.i[j];
		}
	}
	return m;
}

/* Appends the peak at sample index i unless it is within distance of the list's newest; returns
 * its ring slot or -1. */
static int commit(struct list *l, int32_t i, int distance)
{
	struct swim_peaks *p = &l->p;
	int slot;

	if (i - l->last < distance) {
		return -1;
	}
	if (p->n < SWIM_MAX_PEAKS) {
		slot = (p->first + p->n) % SWIM_MAX_PEAKS;
		p->n++;
	} else {
		slot = p->first;
		p->first = (p->first + 1) % SWIM_MAX_PEAKS;
	}
	p->t[slot] = (float)i / s.rate;
	l->last = i;
	return slot;
}

static void commit_all(struct list *l, const int *cand, int m, int32_t w0, int distance)
{
	for (int j = 0; j < m; j++) {
		commit(l, w0 + cand[j], distance);
	}
}

/* Counts the settled sample i of the 1 Hz low-passed |gyro| v into its second. */
static void count_lp(int32_t i, float v)
{
	int32_t sec = (int32_t)floorf((float)i / s.rate);

	while (s.lp_s < sec) {
		s.lp_s++;
		s.lp_above[s.lp_s % LP_SECS] = 0;
		s.lp_n[s.lp_s % LP_SECS] = 0;
	}
	if (sec < 0 || sec <= s.lp_s - LP_SECS) {
		return;
	}
	s.lp_n[sec % LP_SECS]++;
	s.lp_above[sec % LP_SECS] += v > SWIM_LP_RAD_S;
}

/* Whether a loose peak lies between TWIN_S and LONE_S from sample index i. */
static bool has_neighbour(int32_t i)
{
	const struct swim_peaks *p = &s.loose.p;
	float t = (float)i / s.rate;

	for (int j = p->n - 1; j >= 0; j--) {
		float d = fabsf(p->t[(p->first + j) % SWIM_MAX_PEAKS] - t);

		if (d >= TWIN_S && d < LONE_S) {
			return true;
		}
		if (p->t[(p->first + j) % SWIM_MAX_PEAKS] <= t - LONE_S) {
			break;
		}
	}
	return false;
}

/* Takes the oldest held firm peak off the queue, into the firm list when keep. */
static void release(bool keep)
{
	if (keep) {
		struct swim_peaks *p = &s.firm.p;
		int slot;

		if (p->n < SWIM_MAX_PEAKS) {
			slot = (p->first + p->n) % SWIM_MAX_PEAKS;
			p->n++;
		} else {
			slot = p->first;
			p->first = (p->first + 1) % SWIM_MAX_PEAKS;
		}
		p->t[slot] = (float)s.held[0].i / s.rate;
		memcpy(s.firm_q[slot], s.held[0].q, sizeof(s.held[0].q));
		s.firm_z[slot] = s.held[0].z;
	}
	s.held_n--;
	memmove(&s.held[0], &s.held[1], (size_t)s.held_n * sizeof(s.held[0]));
}

/* Moves the held firm peaks that are decided, oldest first, the loose peaks being settled up to
 * sample index end (every one when all): kept with a neighbour, dropped once LONE_S after one has
 * settled without (or at the end). */
static void decide_held(int32_t end, bool all)
{
	while (s.held_n > 0) {
		if (has_neighbour(s.held[0].i)) {
			release(true);
		} else if (all || end - s.held[0].i >= s.lone_n) {
			release(false);
		} else {
			break;
		}
	}
}

/* The peaks settled in window indices [lo, hi) of the n-sample window at w0. */
static void chunk_peaks(int32_t w0, int n, int lo, int hi)
{
	int cand[CAND_MAX], m;

	load(CH_GYR_MAG, w0, n);
	swim_filtfilt(&s.lp1, 1, win, n, work.f);
	for (int j = lo; j < hi; j++) {
		count_lp(w0 + j, win[j]);
	}
	m = span_peaks(n, 2.0f, 0.8f, s.dist09, lo, hi, cand);
	commit_all(&s.loose, cand, m, w0, s.dist09);
	m = span_peaks(n, 4.0f, 2.0f, s.dist09, lo, hi, cand);
	for (int j = 0; j < m; j++) {
		int32_t i = w0 + cand[j];

		if (i - s.firm.last < s.dist09) {
			continue;
		}
		if (s.held_n == HELD_MAX) { /* cannot happen: peaks are 0.9 s apart */
			release(true);
		}
		s.held[s.held_n++] = (struct held){i, {0, 0, 0, 0}, NAN};
		s.firm.last = i;
	}

	load(CH_GYR_MAG, w0, n);
	swim_filtfilt(&s.lp3, 1, win, n, work.f);
	m = span_peaks(n, 3.0f, 0.0f, s.dist15, lo, hi, cand);
	commit_all(&s.breaths, cand, m, w0, s.dist15);

	/* roll: band-pass each axis, add this chunk's energy, keep the axis with the most */
	int roll_cand[3][CAND_MAX], roll_m[3];
	float *e = s.energy[s.energy_i];

	for (int k = 0; k < 3; k++) {
		load((enum chan)(CH_GYR_X + k), w0, n);
		swim_filtfilt(s.band, 2, win, n, work.f);
		e[k] = 0;
		for (int j = lo; j < hi; j++) {
			e[k] += win[j] * win[j];
		}
		roll_m[k] = span_peaks(n, -INFINITY, 0.15f, s.dist09, lo, hi, roll_cand[k]);
	}
	s.energy_i = (s.energy_i + 1) % ENERGY_SLOTS;
	float sum[3] = {0, 0, 0};
	int best = 0;

	for (int i = 0; i < ENERGY_SLOTS; i++) {
		for (int k = 0; k < 3; k++) {
			sum[k] += s.energy[i][k];
		}
	}
	for (int k = 1; k < 3; k++) {
		if (sum[k] > sum[best]) {
			best = k;
		}
	}
	commit_all(&s.roll, roll_cand[best], roll_m[best], w0, s.dist09);
}

static void count_spike(int32_t i, float mag)
{
	int32_t sec = (int32_t)floorf((float)i / s.rate);

	while (s.spike_s < sec) {
		s.spike_s++;
		s.spikes[s.spike_s % SPIKE_SECS] = 0;
		s.samples[s.spike_s % SPIKE_SECS] = 0;
	}
	if (sec < 0 || sec <= s.spike_s - SPIKE_SECS) {
		return;
	}
	s.samples[sec % SPIKE_SECS]++;
	if (mag > SPIKE_RAD_S) {
		s.spikes[sec % SPIKE_SECS]++;
	}
}

/* Bias, orientation, yaw and spike counters through samples [i0, i0 + len). gravity holds the
 * 0.3 Hz low-passed accel of those samples. */
static void walk(int32_t i0, int len)
{
	for (int j = 0; j < len; j++) {
		int32_t i = i0 + j;
		float acc[3], gyr[3], b[3], g[3];

		raw_at(i, acc, gyr);
		swim_bias_add(&s.bias, gyr, s.rate);
		swim_bias_get(&s.bias, b);
		for (int k = 0; k < 3; k++) {
			g[k] = gyr[k] - b[k];
		}
		swim_madgwick(s.q, acc, g, BETA, 1.0f / s.rate);

		float gx = grav[0][j], gy = grav[1][j], gz = grav[2][j];
		float n = sqrtf(gx * gx + gy * gy + gz * gz);

		for (int p = 0; p < s.held_n; p++) {
			if (s.held[p].i == i) {
				memcpy(s.held[p].q, s.q, sizeof(s.q));
				s.held[p].z = n > 0 ? gz / n : NAN;
			}
		}

		if (n > 0) {
			s.yaw += (g[0] * gx + g[1] * gy + g[2] * gz) / n / s.rate * (180.0f / PI_F);
		}
		int32_t k = (int32_t)floorf((float)i * YAW_HZ / s.rate);

		while (s.yaw_k < k) { /* the yaw at the first sample of each slot */
			s.yaw_k++;
			s.yaw_hist[s.yaw_k % YAW_SLOTS] = s.yaw;
		}
		count_spike(i, sqrtf(gyr[0] * gyr[0] + gyr[1] * gyr[1] + gyr[2] * gyr[2]));
	}
}

/* Settles samples [s.settled, end), end - s.settled <= CHUNK_MAX, from the window ending at the
 * newest sample. */
static void settle_chunk(int32_t end)
{
	int n = s.total < s.cap ? (int)s.total : s.cap;
	int32_t w0 = s.total - n;

	if (s.settled < w0) { /* cannot happen while steps run every SWIM_STEP_S */
		s.settled = w0;
	}
	if (end <= s.settled) {
		return;
	}
	int lo = (int)(s.settled - w0), hi = (int)(end - w0);

	chunk_peaks(w0, n, lo, hi);
	for (int k = 0; k < 3; k++) {
		load((enum chan)(CH_ACC_X + k), w0, n);
		swim_filtfilt(&s.lp03, 1, win, n, work.f);
		memcpy(grav[k], &win[lo], (size_t)(hi - lo) * sizeof(float));
	}
	walk(s.settled, hi - lo);
	s.settled = end;
	decide_held(end, false);
}

static void settle_to(int32_t end)
{
	while (s.settled < end) {
		int32_t to = end - s.settled > s.step_n ? s.settled + s.step_n : end;

		settle_chunk(to);
	}
}

bool swim_stream_push(const float acc[3], const float gyr[3])
{
	int16_t *r = s.ring[s.total % s.cap];

	for (int k = 0; k < 3; k++) {
		r[k] = to_i16(acc[k] * ACC_SCALE);
		r[3 + k] = to_i16(gyr[k] * GYR_SCALE);
	}
	s.total++;
	if (++s.since_step < s.step_n) {
		return false;
	}
	s.since_step = 0;
	settle_to(s.total - s.settle_n);
	return true;
}

void swim_stream_finish(void)
{
	settle_to(s.total);
	decide_held(s.total, true);
}

float swim_stream_settled_s(void)
{
	return (float)s.settled / s.rate;
}

float swim_wrist_firm_settled_s(void)
{
	return s.held_n > 0 ? (float)s.held[0].i / s.rate : swim_stream_settled_s();
}

const struct swim_peaks *swim_wrist_loose(void)
{
	return &s.loose.p;
}

const struct swim_peaks *swim_wrist_firm(void)
{
	return &s.firm.p;
}

const float (*swim_wrist_firm_q(void))[4]
{
	return (const float(*)[4])s.firm_q;
}

const float *swim_wrist_firm_z(void)
{
	return s.firm_z;
}

const struct swim_peaks *swim_head_roll(void)
{
	return &s.roll.p;
}

const struct swim_peaks *swim_head_breaths(void)
{
	return &s.breaths.p;
}

/* The k-th smallest of x[0..n), moving x's elements; afterwards x[0..k) <= x[k]. */
static float select_kth(float *x, int n, int k)
{
	int lo = 0, hi = n - 1;

	while (lo < hi) {
		float pivot = x[(lo + hi) / 2];
		int i = lo, j = hi;

		while (i <= j) {
			while (x[i] < pivot) {
				i++;
			}
			while (x[j] > pivot) {
				j--;
			}
			if (i <= j) {
				float t = x[i];

				x[i++] = x[j];
				x[j--] = t;
			}
		}
		if (k <= j) {
			hi = j;
		} else if (k >= i) {
			lo = i;
		} else {
			break;
		}
	}
	return x[k];
}

float swim_head_yaw_median(float a, float b)
{
	int n = 0;

	for (int32_t k = s.yaw_k - YAW_SLOTS + 1; k <= s.yaw_k; k++) {
		float t = (float)k / YAW_HZ;

		if (k >= 0 && t >= a && t < b) {
			win[n++] = s.yaw_hist[k % YAW_SLOTS];
		}
	}
	if (n == 0) {
		return NAN;
	}
	float hi = select_kth(win, n, n / 2);

	if (n % 2) {
		return hi;
	}
	float lo = win[0]; /* the largest below the middle */

	for (int j = 1; j < n / 2; j++) {
		if (win[j] > lo) {
			lo = win[j];
		}
	}
	return (lo + hi) / 2;
}

int swim_spike_count(float a, float b, int *total)
{
	int n = 0, tot = 0;

	for (int32_t sec = s.spike_s - SPIKE_SECS + 1; sec <= s.spike_s; sec++) {
		if (sec >= 0 && (float)sec >= a && (float)sec < b) {
			n += s.spikes[sec % SPIKE_SECS];
			tot += s.samples[sec % SPIKE_SECS];
		}
	}
	if (total) {
		*total = tot;
	}
	return n;
}

void swim_gyro_lp_counts(float a, float b, int *above, int *total)
{
	int n = 0, t = 0;

	for (int32_t sec = s.lp_s - LP_SECS + 1; sec <= s.lp_s; sec++) {
		if (sec >= 0 && (float)sec >= a && (float)sec < b) {
			n += s.lp_above[sec % LP_SECS];
			t += s.lp_n[sec % LP_SECS];
		}
	}
	*above = n;
	*total = t;
}

void swim_stream_bias(float out[3])
{
	swim_bias_get(&s.bias, out);
}

float swim_stream_rate(void)
{
	return s.rate;
}
