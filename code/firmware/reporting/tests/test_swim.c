/* Host unit tests for the swim analysis library. Run with tests/run.sh.
 * Reference numbers are from scipy.signal. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "swim.h"
#include "swim_dsp.h"
#include "swim_events.h"
#include "swim_lengths.h"
#include "swim_orient.h"
#include "swim_stream.h"

static int failures;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                     \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

#define NEAR(got, want, tol) CHECK(fabsf((float)(got) - (float)(want)) <= (tol))

#define PI 3.14159265358979f
#define FS ((float)SWIM_RATE_HZ)
#define N10 (10 * SWIM_RATE_HZ)

/* scipy.signal.butter(2, fc / 52) */
static void butter_low_matches_scipy(void)
{
	struct swim_biquad f;

	swim_butter_low(&f, 1.0f, FS);
	NEAR(f.b[0], 8.7487e-4f, 1e-7f);
	NEAR(f.b[1], 1.74974e-3f, 2e-7f);
	NEAR(f.b[2], 8.7487e-4f, 1e-7f);
	NEAR(f.a[0], 1.0f, 0.0f);
	NEAR(f.a[1], -1.914609f, 1e-5f);
	NEAR(f.a[2], 0.918108f, 1e-5f);
}

static void butter_band_is_low_then_high(void)
{
	struct swim_biquad f[2];

	swim_butter_band(f, 0.25f, 1.0f, FS);
	NEAR(f[0].b[0], 8.7487e-4f, 1e-7f);
	NEAR(f[0].a[2], 0.918108f, 1e-5f);
	NEAR(f[1].b[0], 0.989377f, 1e-5f);
	NEAR(f[1].b[1], -1.978754f, 1e-5f);
	NEAR(f[1].b[2], 0.989377f, 1e-5f);
	NEAR(f[1].a[1], -1.978641f, 1e-5f);
	NEAR(f[1].a[2], 0.978867f, 1e-5f);
}

/* 2 s of gravity, a 0.5 Hz swing and 5 Hz noise */
static void fill_mixed(float *x, int n)
{
	for (int i = 0; i < n; i++) {
		float t = (float)i / FS;

		x[i] = 9.8f + sinf(2 * PI * 0.5f * t) + 0.3f * sinf(2 * PI * 5 * t + 1);
	}
}

static const int ref_at[8] = {0, 1, 9, 50, 104, 198, 206, 207};

static void filtfilt_matches_scipy_to_the_edges(void)
{
	static const float low[8] = {10.18613f, 10.19226f, 10.25918f, 10.70013f,
				     9.80062f,  9.28736f,  9.33705f,  9.34078f};
	static const float band[8] = {0.01971f, 0.02738f,  0.1083f,   0.67575f,
				      0.07321f, -0.09092f, -0.04459f, -0.0417f};
	float x[208], tmp[208 + 2 * SWIM_FILT_PAD];
	struct swim_biquad f[2];

	fill_mixed(x, 208);
	swim_butter_low(f, 1.0f, FS);
	swim_filtfilt(f, 1, x, 208, tmp);
	for (int i = 0; i < 8; i++)
		NEAR(x[ref_at[i]], low[i], 5e-3f);

	fill_mixed(x, 208);
	swim_butter_band(f, 0.25f, 1.0f, FS);
	swim_filtfilt(f, 2, x, 208, tmp);
	for (int i = 0; i < 8; i++)
		NEAR(x[ref_at[i]], band[i], 5e-3f);
}

static void filtfilt_passes_dc_and_has_no_lag(void)
{
	float x[N10], tmp[N10 + 2 * SWIM_FILT_PAD];
	struct swim_biquad f;

	swim_butter_low(&f, 1.0f, FS);
	for (int i = 0; i < N10; i++)
		x[i] = 9.8f;
	swim_filtfilt(&f, 1, x, N10, tmp);
	for (int i = 0; i < N10; i++)
		NEAR(x[i], 9.8f, 1e-2f);

	/* 0.5 Hz at 104 Hz: tops at samples 52 + 208 k */
	for (int i = 0; i < N10; i++)
		x[i] = sinf(2 * PI * 0.5f * (float)i / FS);
	swim_filtfilt(&f, 1, x, N10, tmp);
	int pk[16];
	int n = swim_find_peaks(x, N10, -INFINITY, 0.5f, 1, 0, pk, 16);

	CHECK(n == 5);
	for (int k = 0; k < n && k < 5; k++)
		CHECK(pk[k] >= 52 + 208 * k - 1 && pk[k] <= 52 + 208 * k + 1);
}

static void filtfilt_takes_short_input(void)
{
	struct swim_biquad f;
	float x[3] = {2.0f, 2.0f, 2.0f}, tmp[3 + 2 * SWIM_FILT_PAD];

	swim_butter_low(&f, 1.0f, FS);
	swim_filtfilt(&f, 1, x, 0, tmp);
	swim_filtfilt(&f, 1, x, 1, tmp);
	NEAR(x[0], 2.0f, 1e-3f);
	swim_filtfilt(&f, 1, x, 3, tmp);
	for (int i = 0; i < 3; i++)
		NEAR(x[i], 2.0f, 1e-3f);
}

static void peaks_respect_height_prominence_distance(void)
{
	float x[N10];
	int pk[32];

	for (int i = 0; i < N10; i++)
		x[i] = 1 + 5 * sinf(2 * PI * 0.7f * (float)i / FS);
	CHECK(swim_find_peaks(x, N10, 2.0f, 0.8f, 1, 0, pk, 32) == 7);
	CHECK(swim_find_peaks(x, N10, 7.0f, 0.8f, 1, 0, pk, 32) == 0);

	/* a big peak at 2 with a bump of prominence 0.5 at 4 on its way down */
	const float bump[] = {0, 2, 5, 3, 3.5f, 2, 0};

	CHECK(swim_find_peaks(bump, 7, 0.0f, 0.4f, 1, 0, pk, 32) == 2);
	CHECK(pk[0] == 2 && pk[1] == 4);
	CHECK(swim_find_peaks(bump, 7, 0.0f, 0.8f, 1, 0, pk, 32) == 1);
	CHECK(pk[0] == 2);

	/* two peaks 0.5 s apart, the later one higher */
	for (int i = 0; i < N10; i++)
		x[i] = 0;
	x[200] = 3;
	x[252] = 4;
	CHECK(swim_find_peaks(x, N10, 2.0f, 0.8f, (int)(0.4f * FS), 0, pk, 32) == 2);
	CHECK(swim_find_peaks(x, N10, 2.0f, 0.8f, (int)(0.9f * FS), 0, pk, 32) == 1);
	CHECK(pk[0] == 252);
}

/* scipy's corner cases, each checked against find_peaks */
static void peaks_follow_scipy_details(void)
{
	int pk[8];

	/* a flat top counts once, at its middle; a plateau running off the end is no peak */
	const float flat[] = {0, 3, 3, 3, 3, 0, 2, 2};

	CHECK(swim_find_peaks(flat, 8, -INFINITY, 0.0f, 1, 0, pk, 8) == 1);
	CHECK(pk[0] == 2);

	/* a peak exactly distance away stays */
	const float two[] = {0, 3, 0, 0, 4, 0};

	CHECK(swim_find_peaks(two, 6, -INFINITY, 0.0f, 3, 0, pk, 8) == 2);
	CHECK(swim_find_peaks(two, 6, -INFINITY, 0.0f, 4, 0, pk, 8) == 1);
	CHECK(pk[0] == 4);

	/* a peak removed by distance removes nothing itself: 5 beats 4, so 3 stays */
	const float chain[] = {0, 3, 0, 4, 0, 5, 0};

	CHECK(swim_find_peaks(chain, 7, -INFINITY, 0.0f, 3, 0, pk, 8) == 2);
	CHECK(pk[0] == 1 && pk[1] == 5);

	/* distance comes before prominence: the bump of prominence 0.1 at 5 removes the higher
	 * prominence peak at 7, then fails on prominence itself */
	const float order[] = {0, 9, 8, 7, 6.9f, 7, 1, 6, 0};

	CHECK(swim_find_peaks(order, 9, -INFINITY, 1.0f, 2, 0, pk, 8) == 2);
	CHECK(pk[0] == 1 && pk[1] == 7);
	CHECK(swim_find_peaks(order, 9, -INFINITY, 1.0f, 3, 0, pk, 8) == 1);
	CHECK(pk[0] == 1);

	/* wlen limits how far the bases are searched */
	const float wide[] = {0, 4, 5, 6, 5, 4, 0};

	CHECK(swim_find_peaks(wide, 7, -INFINITY, 3.0f, 1, 0, pk, 8) == 1);
	CHECK(swim_find_peaks(wide, 7, -INFINITY, 3.0f, 1, 2, pk, 8) == 0);
	CHECK(swim_find_peaks(wide, 7, -INFINITY, 2.0f, 1, 2, pk, 8) == 1);

	/* never writes past max */
	CHECK(swim_find_peaks(chain, 7, -INFINITY, 0.0f, 1, 0, pk, 2) == 2);
	CHECK(pk[0] == 1 && pk[1] == 3);
}

static const float identity[4] = {1, 0, 0, 0};

/* gravity on z, 0.5 rad/s about z for 2 s: 1 rad of twist */
static void madgwick_tracks_a_known_yaw(void)
{
	float q[4] = {1, 0, 0, 0};
	const float acc[3] = {0, 0, 9.8f}, gyr[3] = {0, 0, 0.5f};

	for (int i = 0; i < 2 * SWIM_RATE_HZ; i++)
		swim_madgwick(q, acc, gyr, 0.03f, 1 / FS);
	NEAR(swim_twist_deg(identity, q), 57.3f, 2.0f);
}

static void twist_ignores_tilt(void)
{
	const float q[4] = {cosf(PI / 4), sinf(PI / 4), 0, 0};

	NEAR(swim_twist_deg(identity, q), 0.0f, 1.0f);
}

/* deterministic N(0, 1) by Box-Muller on a small LCG */
static unsigned rng = 12345;
static float gauss(void)
{
	rng = rng * 1103515245u + 12345u;
	float u1 = ((rng >> 8) + 1.0f) / 16777217.0f;
	rng = rng * 1103515245u + 12345u;
	float u2 = (rng >> 8) / 16777216.0f;

	return sqrtf(-2 * logf(u1)) * cosf(2 * PI * u2);
}

static void bias_finds_the_still_window(void)
{
	struct swim_bias b;
	const float start[3] = {1, 1, 1}, still[3] = {0.01f, -0.02f, 0.03f};
	float out[3];

	swim_bias_init(&b, start);
	swim_bias_get(&b, out);
	CHECK(out[0] == 1 && out[1] == 1 && out[2] == 1);
	for (int i = 0; i < 30 * SWIM_RATE_HZ; i++) {
		float g[3] = {0.5f * gauss(), 0.5f * gauss(), 0.5f * gauss()};

		swim_bias_add(&b, g, FS);
	}
	for (int i = 0; i < 15 * SWIM_RATE_HZ; i++)
		swim_bias_add(&b, still, FS);
	swim_bias_get(&b, out);
	for (int k = 0; k < 3; k++)
		NEAR(out[k], still[k], 1e-3f);
}

/* The seed stays until a window is truly still (|gyro| std below SWIM_BIAS_STILL_STD); only a
 * stiller window replaces that one. */
static void bias_keeps_the_seed_until_truly_still(void)
{
	struct swim_bias b;
	const float seed[3] = {0.04f, -0.07f, 0.005f};
	float out[3];

	swim_bias_init(&b, seed);
	for (int i = 0; i < 60 * SWIM_RATE_HZ; i++) { /* quiet but not still: std 0.02 */
		float g[3] = {0.3f + 0.02f * gauss(), 0.02f * gauss(), 0.02f * gauss()};

		swim_bias_add(&b, g, FS);
	}
	swim_bias_get(&b, out);
	for (int k = 0; k < 3; k++)
		CHECK(out[k] == seed[k]);
	for (int i = 0; i < 15 * SWIM_RATE_HZ; i++) { /* still: std 0.005 */
		float g[3] = {0.036f + 0.005f * gauss(), -0.066f, 0.004f};

		swim_bias_add(&b, g, FS);
	}
	swim_bias_get(&b, out);
	NEAR(out[0], 0.036f, 2e-3f);
	NEAR(out[1], -0.066f, 1e-4f);
	for (int i = 0; i < 15 * SWIM_RATE_HZ; i++) { /* still but less so: std 0.008 */
		float g[3] = {0.5f + 0.008f * gauss(), 0, 0};

		swim_bias_add(&b, g, FS);
	}
	swim_bias_get(&b, out);
	NEAR(out[1], -0.066f, 1e-4f);
}

static const float zero3[3] = {0, 0, 0};

/* a wrist: gravity on z, |gyro| a 0.7 Hz raised cosine from 0 to 8 rad/s about x */
static void push_wrist(float rate, int n)
{
	for (int i = 0; i < n; i++) {
		float t = (float)i / rate;
		const float acc[3] = {0, 0, 9.8f};
		const float gyr[3] = {4 - 4 * cosf(2 * PI * 0.7f * t), 0, 0};

		swim_stream_push(acc, gyr);
	}
}

/* firm peaks one period apart (to a sample), none past the settle line, each with a unit q */
static void check_firm(float rate, int want_n)
{
	const struct swim_peaks *p = swim_wrist_firm();
	const float (*fq)[4] = swim_wrist_firm_q();

	CHECK(p->n == want_n);
	for (int j = 0; j < p->n; j++) {
		int i = (p->first + j) % SWIM_MAX_PEAKS;
		const float *q = fq[i];

		CHECK(p->t[i] <= swim_stream_settled_s());
		NEAR(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3], 1.0f, 1e-3f);
		if (j == 0) {
			NEAR(p->t[i], 0.5f / 0.7f, 1.0f / rate);
		} else {
			int h = (p->first + j - 1) % SWIM_MAX_PEAKS;

			NEAR(p->t[i] - p->t[h], 1 / 0.7f, 1.0f / rate + 1e-4f);
		}
	}
}

static void stream_settles_peaks_at(float rate)
{
	swim_stream_reset(rate, zero3);
	push_wrist(rate, (int)(60 * rate));
	NEAR(swim_stream_settled_s(), 54.0f, 1e-4f);
	check_firm(rate, 38); /* peaks at (k + 0.5) / 0.7 s up to 54 s */
	CHECK(swim_wrist_loose()->n == 38);
	swim_stream_finish();
	NEAR(swim_stream_settled_s(), 60.0f, 1e-4f);
	check_firm(rate, 42);
}

static void stream_settles_peaks_with_fixed_delay(void)
{
	stream_settles_peaks_at(FS);
	stream_settles_peaks_at(52.0f);
}

static void short_recording_finishes_safely(void)
{
	const float acc[3] = {0, 0, 9.8f};

	swim_stream_reset(FS, zero3);
	for (int i = 0; i < 5 * SWIM_RATE_HZ; i++)
		swim_stream_push(acc, zero3);
	swim_stream_finish();
	NEAR(swim_stream_settled_s(), 5.0f, 1e-4f);
	CHECK(swim_wrist_loose()->n == 0);
	CHECK(swim_wrist_firm()->n == 0);
	CHECK(swim_head_roll()->n == 0);
	CHECK(swim_head_breaths()->n == 0);

	swim_stream_reset(FS, zero3); /* nothing pushed at all */
	swim_stream_finish();
	NEAR(swim_stream_settled_s(), 0.0f, 0.0f);
	CHECK(isnan(swim_head_yaw_median(0, 10)));
}

/* gravity on x (board on the back of the head), 180 degrees about x between 20 s and 23 s */
static void head_yaw_turns_180(void)
{
	const float acc[3] = {9.8f, 0, 0};
	int total;

	swim_stream_reset(FS, zero3);
	for (int i = 0; i < 40 * SWIM_RATE_HZ; i++) {
		float t = (float)i / FS;
		const float gyr[3] = {t >= 20 && t < 23 ? PI / 3 : 0, 0, 0};

		swim_stream_push(acc, gyr);
	}
	float d = swim_head_yaw_median(25, 30) - swim_head_yaw_median(10, 15);

	NEAR(fabsf(d), 180.0f, 10.0f);
	CHECK(isnan(swim_head_yaw_median(100, 110)));
	CHECK(swim_spike_count(0, 34, &total) == 0);
	CHECK(total == 34 * SWIM_RATE_HZ);
}

static void spikes_are_counted_per_second(void)
{
	const float acc[3] = {0, 0, 9.8f};
	int total;

	swim_stream_reset(FS, zero3);
	for (int i = 0; i < 20 * SWIM_RATE_HZ; i++) {
		float t = (float)i / FS;
		const float gyr[3] = {0, t >= 3 && t < 5 ? 3.0f : 0, 0};

		swim_stream_push(acc, gyr);
	}
	CHECK(swim_spike_count(0, 14, &total) == 2 * SWIM_RATE_HZ);
	CHECK(total == 14 * SWIM_RATE_HZ);
	CHECK(swim_spike_count(4, 10, &total) == SWIM_RATE_HZ);
	CHECK(total == 6 * SWIM_RATE_HZ);
}

/* A swimmer simulated through the stream: the true orientation q (sensor to world) turns by a
 * body rate (the stroke) plus a world rate (turning about the vertical); acc is gravity in the
 * sensor frame, gyr the total body rate. */
/* WEAK: strokes scaled by .turn; HUMP: a slow turn about the vertical, a raised cosine over the
 * segment peaking at .turn rad/s; GENTLE: the head's slow roll whatever the board (a wrist board
 * fidgeting before the swim); BREATHE: the head's roll plus a breath every cycle, a full 5 rad/s
 * sine about y over 0.5 s (no net turn) */
/* FLIP (no duration): turns the board over from here on, as flip_board does (a stroke change
 * between freestyle and backstroke) */
enum seg_kind { SEG_STILL, SEG_SWIM, SEG_TURN, SEG_WEAK, SEG_HUMP, SEG_GENTLE, SEG_BREATHE, SEG_FLIP };
struct seg {
	enum seg_kind kind;
	float dur;  /* s; swim segments of whole 0.7 Hz cycles (30 s = 21 cycles) */
	float turn; /* degrees about the vertical, spread over a SEG_TURN */
};

static void qmul(const float a[4], const float b[4], float out[4])
{
	out[0] = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3];
	out[1] = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
	out[2] = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1];
	out[3] = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
}

/* the world vector v in the sensor frame: q* v q */
static void to_sensor(const float q[4], const float v[3], float out[3])
{
	const float qc[4] = {q[0], -q[1], -q[2], -q[3]}, vq[4] = {0, v[0], v[1], v[2]};
	float t[4], r[4];

	qmul(qc, vq, t);
	qmul(t, q, r);
	out[0] = r[1];
	out[1] = r[2];
	out[2] = r[3];
}

/* wrist: a fast 12 rad/s half-sine about x for 25% of the cycle, a slow one back for the rest
 * (no net rotation per cycle); head: 0.6 rad/s sine about x */
static float stroke_rate(int head, float tau)
{
	const float p = 1 / 0.7f, f = 0.25f, w = 12.0f;

	if (head) {
		return 0.6f * sinf(2 * PI * 0.7f * tau);
	}
	if (tau < f * p) {
		return w * sinf(PI * tau / (f * p));
	}
	return -w * f / (1 - f) * sinf(PI * (tau - f * p) / ((1 - f) * p));
}

/* Every wrist firm and head roll peak as it settles, while run_model feeds swim_feed. */
static float seen_cyc[2][4096];
static int n_seen[2];

static void track_ring(int k, const struct swim_peaks *p)
{
	for (int j = 0; j < p->n; j++) {
		float t = p->t[(p->first + j) % SWIM_MAX_PEAKS];

		if ((n_seen[k] == 0 || t > seen_cyc[k][n_seen[k] - 1]) && n_seen[k] < 4096)
			seen_cyc[k][n_seen[k]++] = t;
	}
}

/* Feed run_model's samples through swim_reset/feed/finish instead of the stream and events
 * calls; flip turns the board over (180 degrees about x: accel and gyro y, z negated). */
static int via_swim, flip_board, n_on_length[3];
static float model_turn_rest_s; /* swim_cfg.turn_rest_s with via_swim */

static void count_length(int method, const struct swim_length *l)
{
	(void)l;
	if (method >= 0 && method < 3)
		n_on_length[method]++;
}

/* Resets, feeds the segments (mirror: accel x, gyro y and z negated), steps the events after
 * every settle step, then finishes. */
static void run_model(float rate, int head, int mirror, const struct seg *segs, int nseg)
{
	float q[4] = {1, 0, 0, 0};
	const float up[3] = {0, 0, 9.8f};
	const float dt = 1 / rate;
	const int flip0 = flip_board;

	if (via_swim) {
		const struct swim_cfg cfg = {rate, {0, 0, 0}, count_length, model_turn_rest_s};

		n_on_length[0] = n_on_length[1] = n_on_length[2] = 0;
		n_seen[0] = n_seen[1] = 0;
		swim_reset(&cfg);
	} else {
		swim_stream_reset(rate, zero3);
		swim_events_reset();
	}
	for (int k = 0; k < nseg; k++) {
		int n = (int)lrintf(segs[k].dur * rate);

		if (segs[k].kind == SEG_FLIP)
			flip_board = !flip_board;

		for (int i = 0; i < n; i++) {
			float tau = fmodf((float)i / rate, 1 / 0.7f);
			float body[3] = {0, 0, 0}, world[3] = {0, 0, 0}, wb[3], acc[3], gyr[3];

			if (segs[k].kind == SEG_SWIM) {
				body[0] = stroke_rate(head, tau);
			} else if (segs[k].kind == SEG_WEAK) {
				body[0] = segs[k].turn * stroke_rate(head, tau);
			} else if (segs[k].kind == SEG_TURN) {
				world[2] = segs[k].turn * (PI / 180) / segs[k].dur;
			} else if (segs[k].kind == SEG_GENTLE) {
				body[0] = stroke_rate(1, tau);
			} else if (segs[k].kind == SEG_BREATHE) {
				body[0] = stroke_rate(1, tau);
				body[1] = tau < 0.5f ? 5.0f * sinf(2 * PI * tau / 0.5f) : 0.0f;
			} else if (segs[k].kind == SEG_HUMP) {
				world[2] = segs[k].turn * 0.5f * (1 - cosf(2 * PI * (float)i / (float)n));
			}
			to_sensor(q, world, wb);
			for (int j = 0; j < 3; j++)
				gyr[j] = body[j] + wb[j];
			to_sensor(q, up, acc);
			if (mirror) {
				acc[0] = -acc[0];
				gyr[1] = -gyr[1];
				gyr[2] = -gyr[2];
			}
			if (flip_board) {
				acc[1] = -acc[1];
				acc[2] = -acc[2];
				gyr[1] = -gyr[1];
				gyr[2] = -gyr[2];
			}
			if (via_swim) {
				swim_feed(acc, gyr);
				track_ring(0, swim_wrist_firm());
				track_ring(1, swim_head_roll());
			}
			else if (swim_stream_push(acc, gyr))
				swim_events_step();

			float a = sqrtf(gyr[0] * gyr[0] + gyr[1] * gyr[1] + gyr[2] * gyr[2]);
			const float g[3] = {body[0] + wb[0], body[1] + wb[1], body[2] + wb[2]};

			if (a > 0) {
				float h = a * dt / 2, sn = sinf(h) / a;
				const float d[4] = {cosf(h), g[0] * sn, g[1] * sn, g[2] * sn};
				float r[4];

				qmul(q, d, r);
				for (int j = 0; j < 4; j++)
					q[j] = r[j];
			}
		}
	}
	if (via_swim) {
		swim_finish();
		track_ring(0, swim_wrist_firm());
		track_ring(1, swim_head_roll());
	} else {
		swim_stream_finish();
		swim_events_finish();
	}
	flip_board = flip0;
}

/* still, swim, turn over 4 s, swim, stand 7 s, swim, rest 70 s, swim, still. The turn is 175
 * degrees, not 180, so that the mirror's sign flip shows. */
static const struct seg wrist_swim[] = {
	{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175},  {SEG_SWIM, 30, 0},
	{SEG_TURN, 7, 0},   {SEG_SWIM, 30, 0}, {SEG_TURN, 70, 0},   {SEG_SWIM, 30, 0},
	{SEG_STILL, 25, 0},
};
#define NSEG(a) ((int)(sizeof(a) / sizeof((a)[0])))

static struct swim_event ev_plain[SWIM_MAX_EVENTS];
static int n_plain;

static void wrist_turn_stop_rest_at(float rate)
{
	int n;

	run_model(rate, 0, 0, wrist_swim, NSEG(wrist_swim));
	const struct swim_event *ev = swim_final_events(SWIM_POS_WRIST, &n);

	CHECK(n == 3);
	if (n == 3) {
		CHECK(ev[0].kind == SWIM_TURN && abs(ev[0].yaw) > 170);
		CHECK(ev[1].kind == SWIM_STOP && abs(ev[1].yaw) < 10);
		CHECK(ev[2].kind == SWIM_REST);
		/* the pauses start at 45, 79 and 116 s; the last cycle peaks 1.25 s before */
		NEAR(ev[0].end, 43.75f, 0.1f);
		NEAR(ev[1].end, 77.75f, 0.1f);
		NEAR(ev[2].end, 114.75f, 0.1f);
		for (int i = 0; i < 3; i++)
			CHECK(ev[i].final_at - ev[i].next >= 10 && ev[i].final_at - ev[i].next <= 18);
		NEAR(ev[2].next - ev[2].end, 70 + 1 / 0.7f, 0.2f);
	}
	for (int i = 0; i < n; i++)
		ev_plain[i] = ev[i];
	n_plain = n;
	CHECK(swim_final_events(SWIM_POS_UNKNOWN, &n) == NULL && n == 0);
}

static void wrist_turn_stop_rest(void)
{
	wrist_turn_stop_rest_at(52.0f);
	wrist_turn_stop_rest_at(FS); /* last: the tests below compare with it */
}

static void wrist_turn_is_final_about_16_s_after_push(void)
{
	CHECK(n_plain >= 1);
	for (int i = 0; i < n_plain; i++) {
		float lag = ev_plain[i].final_at - ev_plain[i].next;

		CHECK(lag >= 10 && lag <= 18);
	}
}

static void mirror_gives_same_events(void)
{
	int n;

	run_model(FS, 0, 1, wrist_swim, NSEG(wrist_swim));
	const struct swim_event *ev = swim_final_events(SWIM_POS_WRIST, &n);

	CHECK(n == n_plain);
	for (int i = 0; i < n && i < n_plain; i++) {
		CHECK(ev[i].kind == ev_plain[i].kind);
		NEAR(ev[i].end, ev_plain[i].end, 1e-3f);
		NEAR(ev[i].next, ev_plain[i].next, 1e-3f);
		CHECK(abs(ev[i].yaw + ev_plain[i].yaw) <= 2);
	}
}

/* A wall turn of 15 s or more is a rest (a new set); so is a pause without a turn whose firm
 * cycles are 25 s or more apart; a 4 s turn stays a turn. */
static void wrist_long_pauses_are_rests_at(float rate)
{
	static const struct seg swim[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 20, 175}, {SEG_SWIM, 30, 0},
		{SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0}, {SEG_TURN, 27, 0},   {SEG_SWIM, 30, 0},
		{SEG_TURN, 12, 175}, {SEG_SWIM, 30, 0}, {SEG_STILL, 25, 0},
	};
	int n;

	run_model(rate, 0, 0, swim, NSEG(swim));
	const struct swim_event *ev = swim_final_events(SWIM_POS_WRIST, &n);

	CHECK(n == 4);
	if (n == 4) {
		CHECK(ev[0].kind == SWIM_REST && abs(ev[0].yaw) > 170);
		NEAR(ev[0].next - ev[0].end, 20 + 1 / 0.7f, 0.2f);
		CHECK(ev[1].kind == SWIM_TURN && abs(ev[1].yaw) > 170);
		CHECK(ev[2].kind == SWIM_REST && abs(ev[2].yaw) < 10);
		CHECK(ev[3].kind == SWIM_TURN && abs(ev[3].yaw) > 170); /* 13.4 s: under 15 s */
	}
}

static void wrist_long_pauses_are_rests(void)
{
	wrist_long_pauses_are_rests_at(52.0f);
	wrist_long_pauses_are_rests_at(FS);
}

/* A wall turn (175 degrees, then standing for stand_s; about stand_s + 5 s between cycles) under
 * each threshold given to swim_reset: the kind the wrist method gives it. */
static int standing_turn_kind(float stand_s, float turn_rest_s)
{
	const struct seg segs[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175}, {SEG_TURN, stand_s, 0},
		{SEG_SWIM, 30, 0},  {SEG_STILL, 25, 0},
	};
	int n;

	via_swim = 1;
	model_turn_rest_s = turn_rest_s;
	run_model(FS, 0, 0, segs, NSEG(segs));
	model_turn_rest_s = 0;
	via_swim = 0;
	const struct swim_event *ev = swim_final_events(SWIM_POS_WRIST, &n);

	CHECK(n == 1);
	return n == 1 ? ev[0].kind : 0;
}

static int turn_of_20_s_kind(float turn_rest_s)
{
	return standing_turn_kind(16, turn_rest_s);
}

static void turn_rest_threshold_is_configurable(void)
{
	CHECK(turn_of_20_s_kind(15) == SWIM_REST);
	CHECK(turn_of_20_s_kind(30) == SWIM_TURN);
	/* unset or not a number: the default, 15 s */
	CHECK(turn_of_20_s_kind(0) == SWIM_REST);
	CHECK(turn_of_20_s_kind(-30) == SWIM_REST);
	CHECK(turn_of_20_s_kind(NAN) == SWIM_REST);
	CHECK(turn_of_20_s_kind(INFINITY) == SWIM_REST);
	/* Clamped to 10 .. 25. The upper bound cannot be seen from outside: a pause with firm cycles
	 * 25 s or more apart is a rest at any threshold (FIRM_REST_S), which is why 25 s is the
	 * most: here a pause of about 30 s. */
	CHECK(standing_turn_kind(25, SWIM_TURN_REST_MAX_S) == SWIM_REST);
	CHECK(turn_of_20_s_kind(1) == SWIM_REST);
	CHECK(turn_of_20_s_kind(1000) == SWIM_TURN);
	/* 1 s is 10 s: the ordinary wall turn (about 5 s) stays a turn */
	int n;

	via_swim = 1;
	model_turn_rest_s = 1;
	run_model(FS, 0, 0, wrist_swim, NSEG(wrist_swim));
	model_turn_rest_s = 0;
	via_swim = 0;
	const struct swim_event *ev = swim_final_events(SWIM_POS_WRIST, &n);

	CHECK(n == 3 && ev[0].kind == SWIM_TURN);
}

static void head_turn_from_heading(void)
{
	static const struct seg head_swim[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 180},
		{SEG_SWIM, 30, 0},  {SEG_STILL, 25, 0},
	};
	int n;

	run_model(FS, 1, 0, head_swim, NSEG(head_swim));
	const struct swim_event *ev = swim_final_events(SWIM_POS_HEAD, &n);

	CHECK(n == 1);
	if (n == 1) {
		CHECK(ev[0].kind == SWIM_TURN && abs(ev[0].yaw) > 150);
		CHECK(ev[0].end < 47 && ev[0].next > 47);
	}
}

/* gz / |g| of the 0.3 Hz low-passed accel at every firm peak (swim.py's wrist_stroke_feature) */
static void wrist_feature_at_firm_peaks(void)
{
	for (int variant = 0; variant < 3; variant++) {
		swim_stream_reset(FS, zero3);
		for (int i = 0; i < 20 * SWIM_RATE_HZ; i++) {
			float t = (float)i / FS, st = 3 + 3 * cosf(2 * PI * t / 1.5f);
			float acc[3] = {0.3f * sinf(t), 0.2f * cosf(t), 0.8f};
			float gyr[3] = {st, 0.5f * st, 0.2f * st};

			if (variant == 1) { /* the other arm */
				acc[0] = -acc[0];
				gyr[1] = -gyr[1];
				gyr[2] = -gyr[2];
			} else if (variant == 2) { /* face down */
				acc[2] = -acc[2];
			}
			swim_stream_push(acc, gyr);
		}
		swim_stream_finish();
		const struct swim_peaks *p = swim_wrist_firm();
		const float *z = swim_wrist_firm_z();

		CHECK(p->n >= 10);
		for (int j = 0; j < p->n; j++) {
			float v = z[(p->first + j) % SWIM_MAX_PEAKS];

			if (variant < 2)
				CHECK(v > 0.8f && v <= 1.0f);
			else
				CHECK(v < -0.8f && v >= -1.0f);
		}
	}
}

/* code/scripts/swim/test_swim.py's strokes(): every 1.4 s to 300 s, gaps at 100-104 and 150-190 */
static int ref_firm(float *f)
{
	int n = 0;

	for (int k = 0; k * 1.4f < 300; k++) {
		float t = k * 1.4f;

		if ((t < 100 || t > 104) && (t < 150 || t > 190))
			f[n++] = t;
	}
	return n;
}

static void lengths_match_python_reference(void)
{
	float firm[256];
	int nf = ref_firm(firm);
	struct swim_length L[8];
	bool tr = true;

	/* test_partial_lengths_sets_and_stops, against build_lengths' output */
	const struct swim_event ev[2] = {{99.9f, 104.1f, SWIM_TURN, 175, 0},
					 {120.0f, 126.0f, SWIM_STOP, 2, 0}};
	int n = swim_build_lengths(ev, 2, firm, nf, L, 8, &tr);

	CHECK(n == 3 && !tr);
	if (n == 3) {
		static const float start[3] = {0.0f, 104.1f, 190.4f}, end[3] = {99.9f, 149.8f, 299.6f};
		static const int set[3] = {1, 1, 2}, stops[3] = {0, 1, 0}, cyc[3] = {72, 33, 79};

		for (int i = 0; i < 3; i++) {
			CHECK(!L[i].full);
			CHECK(L[i].set == set[i]);
			CHECK(L[i].stops == stops[i]);
			CHECK(L[i].cycles == cyc[i]);
			NEAR(L[i].start, start[i], 0.01f);
			NEAR(L[i].end, end[i], 0.01f);
			CHECK(L[i].stroke == SWIM_STROKE_UNKNOWN && L[i].breaths == -1);
		}
	}

	/* test_full_lengths_and_metres */
	const struct swim_event ev3[2] = {{50.0f, 53.0f, SWIM_TURN, 170, 0},
					  {99.9f, 104.1f, SWIM_TURN, -170, 0}};

	const struct swim_event ev3r[2] = {ev3[1], ev3[0]}; /* the order of events doesn't matter */

	CHECK(swim_build_lengths(ev3r, 2, firm, nf, L, 8, &tr) == 4 && L[1].full && L[1].start == 53.0f);
	n = swim_build_lengths(ev3, 2, firm, nf, L, 8, &tr);
	CHECK(n == 4 && !tr);
	if (n == 4) {
		static const float start[4] = {0.0f, 53.0f, 104.1f, 190.4f};
		static const int set[4] = {1, 1, 1, 2}, cyc[4] = {36, 34, 33, 79};

		for (int i = 0; i < 4; i++) {
			CHECK(L[i].full == (i == 1));
			CHECK(L[i].set == set[i]);
			CHECK(L[i].stops == 0);
			CHECK(L[i].cycles == cyc[i]);
			NEAR(L[i].start, start[i], 0.01f);
		}
	}

	/* test_turn_inside_a_rest_is_part_of_the_rest and test_overlapping_rests: one rest */
	const struct swim_event ev4[2] = {{120.0f, 200.0f, SWIM_REST, 0, 0},
					  {130.0f, 133.0f, SWIM_TURN, 180, 0}};

	n = swim_build_lengths(ev4, 2, firm, nf, L, 8, &tr);
	CHECK(n == 2);
	if (n == 2) {
		CHECK(L[0].set == 1 && L[1].set == 2);
		CHECK(L[0].end <= 120.01f && L[1].start == 200.0f);
	}

	/* test_close_turns_are_one_turn: 6 s apart, strokes between */
	const struct swim_event ev5[2] = {{99.9f, 101.0f, SWIM_TURN, 170, 0},
					  {107.0f, 110.0f, SWIM_TURN, 10, 0}};

	n = swim_build_lengths(ev5, 2, firm, nf, L, 8, &tr);
	CHECK(n == 3);
	if (n == 3)
		CHECK(L[1].start == 110.0f);

	CHECK(swim_build_lengths(ev, 2, firm, 0, L, 8, &tr) == 0); /* test_no_strokes */
}

/* Cycles every 1.4 s to 300 s with pauses at 50-53, 100-130 and 180-183 s; events: a turn at
 * the first pause, one of kind/yaw at the second, a turn at the third (end and next the cycles
 * either side). */
static int wall_rest_case(float *cyc, struct swim_event *ev, uint8_t kind, int16_t yaw)
{
	static const float lo[3] = {50, 100, 180}, hi[3] = {53, 130, 183};
	static const uint8_t kinds[3] = {SWIM_TURN, 0, SWIM_TURN};
	int n = 0;

	for (int k = 0; k * 1.4f < 300; k++) {
		float t = k * 1.4f;

		if ((t < lo[0] || t > hi[0]) && (t < lo[1] || t > hi[1]) && (t < lo[2] || t > hi[2]))
			cyc[n++] = t;
	}
	for (int p = 0; p < 3; p++) {
		int i = 0;

		while (cyc[i] < lo[p])
			i++;
		ev[p] = (struct swim_event){cyc[i - 1], cyc[i], p == 1 ? kind : kinds[p],
					    p == 1 ? yaw : 175, 0};
	}
	return n;
}

/* turn, length, a rest where the swimmer turned around (yaw 175), length, turn: both lengths
 * between them are full */
static void test_length_full_after_wall_rest(void)
{
	float cyc[256];
	struct swim_event ev[3];
	struct swim_length L[8];
	bool tr;
	int nc = wall_rest_case(cyc, ev, SWIM_REST, 175);
	int n = swim_build_lengths(ev, 3, cyc, nc, L, 8, &tr);

	CHECK(n == 4 && !tr);
	if (n == 4) {
		CHECK(!L[0].full && L[1].full && L[2].full && !L[3].full);
		CHECK(L[1].set == 1 && L[2].set == 2); /* a rest is still a new set */
	}
	ev[1].yaw = -175;
	CHECK(swim_build_lengths(ev, 3, cyc, nc, L, 8, &tr) == 4 && L[1].full && L[2].full);
}

/* the same with a mid-pool rest (yaw -6, as Ryan's at the side wall on 1 Jan) or a stop: the
 * lengths either side of it are partial */
static void test_length_partial_next_to_midpool_rest(void)
{
	float cyc[256];
	struct swim_event ev[3];
	struct swim_length L[8];
	bool tr;
	int nc = wall_rest_case(cyc, ev, SWIM_REST, -6);
	int n = swim_build_lengths(ev, 3, cyc, nc, L, 8, &tr);

	CHECK(n == 4 && !tr);
	if (n == 4)
		CHECK(!L[0].full && !L[1].full && !L[2].full && !L[3].full);
	ev[1].yaw = 100; /* not over 100 */
	CHECK(swim_build_lengths(ev, 3, cyc, nc, L, 8, &tr) == 4 && !L[1].full && !L[2].full);
	/* a long gap between cycles with no event carries no heading: mid-pool */
	n = swim_build_lengths(ev, 0, cyc, nc, L, 8, &tr);
	CHECK(n == 2 && !L[0].full && !L[1].full);
	/* a stop is no turn-around, even with a heading change; inside the long gap it becomes
	 * part of that rest, which stays mid-pool */
	ev[1].kind = SWIM_STOP;
	ev[1].yaw = 175;
	n = swim_build_lengths(ev, 3, cyc, nc, L, 8, &tr);
	CHECK(n == 4 && !L[1].full && !L[2].full);
}

/* 28 Dec 2026: a stop a few strokes after a wall turn, turning back (a rest of yaw 175). The
 * short length to that rest is partial: it holds less than half the cycles of the newest full
 * length. The length after the rest, to the next turn, is long enough to be full. */
static void test_short_length_to_turned_rest_is_partial(void)
{
	static const float lo[4] = {50, 100, 110, 180}, hi[4] = {53, 103, 140, 183};
	static const uint8_t kind[4] = {SWIM_TURN, SWIM_TURN, SWIM_REST, SWIM_TURN};
	float cyc[256];
	struct swim_event ev[4];
	struct swim_length L[8];
	bool tr;
	int nc = 0;

	for (int k = 0; k * 1.4f < 300; k++) {
		float t = k * 1.4f;
		bool in = false;

		for (int p = 0; p < 4; p++)
			in |= t >= lo[p] && t <= hi[p];
		if (!in)
			cyc[nc++] = t;
	}
	for (int p = 0; p < 4; p++) {
		int i = 0;

		while (cyc[i] < lo[p])
			i++;
		ev[p] = (struct swim_event){cyc[i - 1], cyc[i], kind[p], 175, 0};
	}
	int n = swim_build_lengths(ev, 4, cyc, nc, L, 8, &tr);

	CHECK(n == 5 && !tr);
	if (n == 5) {
		CHECK(L[1].full && L[1].cycles >= 30);
		CHECK(!L[2].full && L[2].cycles <= 6);
		CHECK(L[3].full && !L[4].full);
	}
}

/* A rest-bounded length with enough cycles but more than twice the reference full length's
 * time is no length (28 Dec 2026 small pool: 7 cycles over 52 s after 12 s lengths). Cycles
 * every 1.4 s, turns at 50 and 100 s (a 47 s full length), then after a turn at 150 s cycles
 * every 4.5 s to a turned-around rest at 260-290 s, then a normal length to a turn at 340 s. */
static void test_slow_length_to_turned_rest_is_partial(void)
{
	float cyc[256];
	struct swim_event ev[5];
	struct swim_length L[8];
	bool tr;
	int nc = 0, ne = 0;

	for (float t = 0; t < 50; t += 1.4f)
		cyc[nc++] = t;
	for (float t = 53; t < 100; t += 1.4f)
		cyc[nc++] = t;
	for (float t = 103; t < 150; t += 1.4f)
		cyc[nc++] = t;
	for (float t = 153; t < 260; t += 4.5f) /* 24 cycles in 107 s */
		cyc[nc++] = t;
	for (float t = 290; t < 340; t += 1.4f)
		cyc[nc++] = t;
	for (float t = 343; t < 380; t += 1.4f)
		cyc[nc++] = t;
	static const float lo[5] = {50, 100, 150, 260, 340};
	for (int p = 0; p < 5; p++) {
		int i = 0;

		while (cyc[i] < lo[p])
			i++;
		ev[ne++] = (struct swim_event){cyc[i - 1], cyc[i], p == 3 ? SWIM_REST : SWIM_TURN,
					       175, 0};
	}
	int n = swim_build_lengths(ev, ne, cyc, nc, L, 8, &tr);

	CHECK(n == 6 && !tr);
	if (n == 6) {
		CHECK(L[1].full && L[2].full);
		CHECK(L[3].cycles >= 20 && L[3].end - L[3].start > 100 && !L[3].full);
		CHECK(L[4].full && !L[5].full);
	}
}

/* The reference is the median of the last 3 full lengths: one odd short full length (two
 * turns 10 cycles apart) does not make a short length next to a rest count. */
static void test_reference_is_median_of_three(void)
{
	static const float lo[6] = {50, 100, 150, 168, 183, 230};
	static const uint8_t kind[6] = {SWIM_TURN, SWIM_TURN, SWIM_TURN, SWIM_TURN, SWIM_REST,
					SWIM_TURN};
	float cyc[256];
	struct swim_event ev[6];
	struct swim_length L[10];
	bool tr;
	int nc = 0;

	for (int k = 0; k * 1.4f < 300; k++) {
		float t = k * 1.4f;
		bool in = false;

		for (int p = 0; p < 6; p++)
			in |= t >= lo[p] && t <= lo[p] + (kind[p] == SWIM_REST ? 20 : 3);
		if (!in)
			cyc[nc++] = t;
	}
	for (int p = 0; p < 6; p++) {
		int i = 0;

		while (cyc[i] < lo[p])
			i++;
		ev[p] = (struct swim_event){cyc[i - 1], cyc[i], kind[p], 175, 0};
	}
	/* lengths: start, 53-100 full, 103-150 full, 154-168 full (10 cycles, turn to turn), 171-183
	 * (8 cycles) to the rest, 203-230 to a turn, the end */
	int n = swim_build_lengths(ev, 6, cyc, nc, L, 10, &tr);

	CHECK(n == 7 && !tr);
	if (n == 7) {
		CHECK(L[1].full && L[2].full && L[3].full && L[3].cycles <= 10);
		CHECK(L[4].cycles >= 5 && 2 * L[4].cycles >= L[3].cycles);
		CHECK(!L[4].full); /* the newest full alone would pass it; the median (34) does not */
		CHECK(L[5].full);  /* 19 cycles, 27 s */
	}
}

/* More boundary items than one build takes (62 of 48): 15 swims of 60 s, each with turns (no strokes) at 20-24 s and 40-44 s, a stop 3 s after the second turn,
 * 30 s of rest between them; two stops early on put the build's 49th item on a stop that is
 * less than 10 s after a turn, which must hold that turn back until the next build. */
static void lengths_past_the_build_limits(void)
{
	static float cyc[2000];
	static struct swim_event ev[64];
	static struct swim_length L[80];
	int nc = 0, ne = 0;
	bool tr = true;

	for (int k = 0; k < 15; k++) {
		float t0 = 90.0f * (float)k;

		for (float x = 0; x <= 60.0f; x += 1.4f) {
			if ((x < 20 || x > 24) && (x < 40 || x > 44))
				cyc[nc++] = t0 + x;
		}
	}
	ev[ne++] = (struct swim_event){5, 7, SWIM_STOP, 0, 0};
	ev[ne++] = (struct swim_event){10, 12, SWIM_STOP, 0, 0};
	for (int k = 0; k < 15; k++) {
		for (int j = 0; j < 2; j++) {
			float a = 90.0f * (float)k + 20 * (j + 1);
			int i = 0;

			while (cyc[i] < a)
				i++;
			ev[ne++] = (struct swim_event){cyc[i - 1], cyc[i], SWIM_TURN, 180, 0};
		}
		float x = ev[ne - 1].next + 3;

		ev[ne++] = (struct swim_event){x, x + 2, SWIM_STOP, 0, 0};
	}
	int n = swim_build_lengths(ev, ne, cyc, nc, L, 80, &tr);

	CHECK(n == 45 && !tr);
	for (int i = 0; i < n; i++) {
		CHECK(L[i].set == i / 3 + 1);
		CHECK(L[i].full == (i % 3 == 1));
		CHECK(L[i].cycles == (i % 3 == 0 ? 15 : 11));
		CHECK(L[i].stops == (i == 0 ? 2 : i % 3 == 2));
	}
	CHECK(swim_build_lengths(ev, ne, cyc, nc, L, 40, &tr) == 40 && tr);
}

static char lines[SWIM_MAX_LENGTHS + 8][160];
static int n_lines;

static void collect(const char *line, void *ctx)
{
	(void)ctx;
	if (n_lines < (int)(sizeof(lines) / sizeof(lines[0]))) {
		strncpy(lines[n_lines], line, sizeof(lines[0]) - 1);
		lines[n_lines][sizeof(lines[0]) - 1] = 0;
	}
	n_lines++;
}

#define LINE(i, s) CHECK(n_lines > (i) && strcmp(lines[i], s) == 0)

/* swim_report_begin / swim_report_line give swim_report's lines, one at a time. */
static void line_by_line_equals_report(float pool_m, uint32_t dropped)
{
	struct swim_report_view v;
	char buf[160];
	int count;

	n_lines = 0;
	CHECK(swim_report(collect, NULL, pool_m, dropped) == n_lines);
	count = swim_report_begin(&v);
	CHECK(count == n_lines);
	for (int i = 0; i < count && i < n_lines; i++) {
		int len = swim_report_line(&v, i, buf, (int)sizeof(buf), pool_m, dropped);

		CHECK(len == (int)strlen(buf) && strcmp(buf, lines[i]) == 0);
	}
	CHECK(swim_report_line(&v, -1, buf, (int)sizeof(buf), pool_m, dropped) < 0);
	CHECK(swim_report_line(&v, count, buf, (int)sizeof(buf), pool_m, dropped) < 0);
}

static void report_lines_exact(void)
{
	const struct swim_length L[2] = {
		{1, 180.7f, 246.4f, 37, true, 0, SWIM_STROKE_FREE, -1, 250},
		{1, 255.6f, 342.5f, 40, true, 1, SWIM_STROKE_FREE, 21, 350},
	};

	n_lines = 0;
	CHECK(swim_report_lines(SWIM_POS_WRIST, L, 2, false, 50, 0, collect, NULL) == 5);
	CHECK(n_lines == 5);
	LINE(0, "swim position wrist");
	LINE(1, "swim pool 50 m");
	LINE(2, "swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle, "
		"50 m");
	LINE(3, "swim len 2: set 1, 255.6 s, 86.9 s, 80 strokes, full, stops 1, stroke freestyle, "
		"breaths 21, 50 m");
	LINE(4, "swim end 2 lengths, 2 full, 100 m, dropped 0");

	n_lines = 0;
	swim_report_lines(SWIM_POS_HEAD, L, 2, true, 0, 3, collect, NULL);
	LINE(0, "swim position head");
	LINE(1, "swim pool unset");
	LINE(2, "swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle");
	LINE(4, "swim end 2 lengths, 2 full, dropped 3, truncated");

	/* partial metres from the full lengths' cycles, Python's round (halves to even) */
	float firm[256];
	int nf = ref_firm(firm);
	struct swim_length M[8];
	bool tr;
	const struct swim_event ev3[2] = {{50.0f, 53.0f, SWIM_TURN, 170, 0},
					  {99.9f, 104.1f, SWIM_TURN, -170, 0}};
	int n = swim_build_lengths(ev3, 2, firm, nf, M, 8, &tr);

	n_lines = 0;
	swim_report_lines(SWIM_POS_WRIST, M, n, tr, 50, 0, collect, NULL);
	LINE(2, "swim len 1: set 1, 0.0 s, 50.0 s, 72 strokes, part, stops 0, stroke ?, 53 m");
	LINE(3, "swim len 2: set 1, 53.0 s, 46.9 s, 68 strokes, full, stops 0, stroke ?, 50 m");
	LINE(6, "swim end 4 lengths, 1 full, 268 m, dropped 0");

	n_lines = 0;
	swim_report_lines(SWIM_POS_WRIST, M, n, tr, 33.3f, 0, collect, NULL);
	LINE(1, "swim pool 33.3 m");
	LINE(3, "swim len 2: set 1, 53.0 s, 46.9 s, 68 strokes, full, stops 0, stroke ?, 33.3 m");

	n_lines = 0; /* no full length: no distance per length, 0 m in all */
	swim_report_lines(SWIM_POS_WRIST, M + 2, 2, false, 50, 0, collect, NULL);
	LINE(2, "swim len 1: set 1, 104.1 s, 45.7 s, 66 strokes, part, stops 0, stroke ?");
	LINE(4, "swim end 2 lengths, 0 full, 0 m, dropped 0");

	n_lines = 0; /* position ?: no length lines */
	CHECK(swim_report_lines(SWIM_POS_UNKNOWN, M, n, false, 50, 0, collect, NULL) == 3);
	LINE(0, "swim position ?");
	LINE(2, "swim end 0 lengths, 0 full, 0 m, dropped 0");
}

/* The streamed report (a saved report read from flash a length at a time: totals first, then
 * each line) gives swim_report_format's lines exactly. */
static void streamed_lines_match(enum swim_pos pos, const struct swim_length *l, int n, bool tr,
				 float pool_m, uint32_t dropped)
{
	struct swim_report_sum sum;
	char want[SWIM_REPORT_LINE_MAX], got[SWIM_REPORT_LINE_MAX];
	float metres = 0;
	int count = swim_report_count(pos, n);

	swim_report_sum_init(&sum, pos, tr);
	for (int k = 0; k < n; k++) {
		swim_report_sum_add(&sum, &l[k]);
	}
	CHECK(swim_report_sum_count(&sum) == count);
	for (int i = 0; i < count; i++) {
		const struct swim_length *x = i >= 2 && i < count - 1 ? &l[i - 2] : NULL;
		int wl = swim_report_format(pos, l, n, tr, pool_m, dropped, i, want, (int)sizeof(want));
		int gl = swim_report_stream_line(&sum, i, x, pool_m, metres, dropped, got,
						 (int)sizeof(got));

		CHECK(wl == gl && strcmp(want, got) == 0);
		if (wl != gl || strcmp(want, got) != 0) {
			printf("  want '%s'\n  got  '%s'\n", want, got);
		}
		if (x) {
			metres += swim_report_metres(&sum, x, pool_m);
		}
	}
	CHECK(swim_report_stream_line(&sum, -1, NULL, pool_m, metres, dropped, got,
				      (int)sizeof(got)) < 0);
	CHECK(swim_report_stream_line(&sum, count, NULL, pool_m, metres, dropped, got,
				      (int)sizeof(got)) < 0);
}

static void streamed_format_equals_report_format(void)
{
	const struct swim_length L[2] = {
		{1, 180.7f, 246.4f, 37, true, 0, SWIM_STROKE_FREE, -1, 250},
		{1, 255.6f, 342.5f, 40, true, 1, SWIM_STROKE_FREE, 21, 350},
	};
	const struct swim_event ev3[2] = {{50.0f, 53.0f, SWIM_TURN, 170, 0},
					  {99.9f, 104.1f, SWIM_TURN, -170, 0}};
	const float pools[] = {50, 33.3f, 25, 0};
	const enum swim_pos poss[] = {SWIM_POS_WRIST, SWIM_POS_HEAD, SWIM_POS_UNKNOWN};
	static struct swim_length big[SWIM_MAX_LENGTHS];
	float firm[256];
	struct swim_length M[8];
	bool tr;
	int nf = ref_firm(firm);
	int n = swim_build_lengths(ev3, 2, firm, nf, M, 8, &tr);

	for (int k = 0; k < SWIM_MAX_LENGTHS; k++) { /* odd cycles, a part every 7th, sets */
		big[k] = (struct swim_length){(uint16_t)(1 + k / 40), 10.0f * k + 0.37f,
					      10.0f * k + 8.11f, (uint16_t)(17 + k % 13),
					      k % 7 != 3, (uint8_t)(k % 3), (uint8_t)(k % 3),
					      (int16_t)(k % 5 - 1), 0};
	}
	for (unsigned p = 0; p < sizeof(pools) / sizeof(pools[0]); p++) {
		for (unsigned q = 0; q < sizeof(poss) / sizeof(poss[0]); q++) {
			for (int t = 0; t < 2; t++) {
				streamed_lines_match(poss[q], L, 2, t, pools[p], 7);
				streamed_lines_match(poss[q], M, n, t, pools[p], 0);
				streamed_lines_match(poss[q], M + 2, 2, t, pools[p], 0);
				streamed_lines_match(poss[q], big, SWIM_MAX_LENGTHS, t, pools[p],
						     123456);
				streamed_lines_match(poss[q], big, 0, t, pools[p], 0);
			}
		}
	}
}

/* Fails if swim_time_s is not the samples fed over the analysis's own rate (the lengths' time
 * base), or does not start again at 0 on a reset. */
static void time_is_samples_over_rate(void)
{
	const struct swim_cfg cfg = {100.5f, {0, 0, 0}, NULL, 0};
	const float acc[3] = {0, 0, 9.8f}, gyr[3] = {0, 0, 0};

	swim_reset(&cfg);
	NEAR(swim_time_s(), 0.0f, 1e-6f);
	for (int i = 0; i < 201; i++) {
		swim_feed(acc, gyr);
	}
	NEAR(swim_time_s(), 2.0f, 1e-5f);
	swim_reset(&cfg);
	NEAR(swim_time_s(), 0.0f, 1e-6f);
}

static void no_swimming_reports_nothing(void)
{
	const struct swim_cfg cfg = {FS, {0, 0, 0}, count_length, 0};
	int n;
	const struct swim_length *l;

	n_on_length[0] = n_on_length[1] = n_on_length[2] = 0;
	swim_reset(&cfg);
	for (int i = 0; i < 120 * SWIM_RATE_HZ; i++) {
		const float acc[3] = {0.05f * gauss(), 0.05f * gauss(), 9.8f + 0.05f * gauss()};
		const float gyr[3] = {0.02f * gauss(), 0.02f * gauss(), 0.02f * gauss()};

		swim_feed(acc, gyr);
	}
	swim_finish();
	CHECK(swim_samples() == 120 * SWIM_RATE_HZ);
	CHECK(swim_position() == SWIM_POS_UNKNOWN);
	CHECK(swim_lengths(SWIM_POS_WRIST, &l) == 0);
	CHECK(swim_lengths(SWIM_POS_HEAD, &l) == 0);
	CHECK(swim_lengths(SWIM_POS_UNKNOWN, &l) == 0);
	swim_final_events(SWIM_POS_WRIST, &n);
	CHECK(n == 0);
	swim_final_events(SWIM_POS_HEAD, &n);
	CHECK(n == 0);
	CHECK(n_on_length[1] == 0 && n_on_length[2] == 0);
	n_lines = 0;
	CHECK(swim_report(collect, NULL, 0, 0) == 3);
	CHECK(n_lines == 3);
	LINE(0, "swim position ?");
	LINE(1, "swim pool unset");
	LINE(2, "swim end 0 lengths, 0 full, dropped 0");
	line_by_line_equals_report(0, 0);
	line_by_line_equals_report(50, 7);
}

static void position_wrist_and_head(void)
{
	static const struct seg head_long[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 90, 0}, {SEG_TURN, 4, 180},
		{SEG_SWIM, 90, 0},  {SEG_STILL, 25, 0},
	};
	const struct swim_length *l;
	int n;

	via_swim = 1;
	run_model(FS, 0, 0, wrist_swim, NSEG(wrist_swim));
	CHECK(swim_position() == SWIM_POS_WRIST);
	/* start -> turn, turn -> rest (holding the stop), rest -> end */
	n = swim_lengths(SWIM_POS_WRIST, &l);
	CHECK(n == 3 && n_on_length[SWIM_POS_WRIST] == 3 && !swim_truncated(SWIM_POS_WRIST));
	if (n == 3) {
		CHECK(l[0].set == 1 && l[1].set == 1 && l[2].set == 2);
		CHECK(l[0].stops == 0 && l[1].stops == 1 && l[2].stops == 0);
		CHECK(!l[0].full && !l[1].full && !l[2].full);
		NEAR(l[0].end, 43.75f, 0.1f);
		CHECK(l[0].cycles >= 20 && l[0].cycles <= 22);
		/* final while recording, a while after the boundary; the last one at the end */
		CHECK(l[0].final_at > 60 && l[0].final_at < 90);
		CHECK(l[1].final_at > 190 && l[1].final_at < 235);
		NEAR(l[2].final_at, 241.0f, 0.1f);
		for (int i = 0; i < 3; i++)
			CHECK(l[i].stroke == SWIM_STROKE_FREE && l[i].breaths == -1);
	}

	flip_board = 1; /* face down: backstroke */
	run_model(FS, 0, 0, wrist_swim, NSEG(wrist_swim));
	flip_board = 0;
	CHECK(swim_position() == SWIM_POS_WRIST);
	n = swim_lengths(SWIM_POS_WRIST, &l);
	CHECK(n == 3);
	for (int i = 0; i < n; i++)
		CHECK(l[i].stroke == SWIM_STROKE_BACK);

	run_model(FS, 0, 1, wrist_swim, NSEG(wrist_swim)); /* the other arm */
	CHECK(swim_position() == SWIM_POS_WRIST);

	run_model(52.0f, 0, 0, wrist_swim, NSEG(wrist_swim));
	CHECK(swim_position() == SWIM_POS_WRIST);
	CHECK(swim_lengths(SWIM_POS_WRIST, &l) == 3);

	/* a flat head (no breathing): both methods still build lengths, but the position needs
	 * the |gyro| peaks of swimming and stays unknown */
	run_model(FS, 1, 0, head_long, NSEG(head_long));
	CHECK(swim_position() == SWIM_POS_UNKNOWN);
	n = swim_lengths(SWIM_POS_HEAD, &l);
	CHECK(n == 2 && n_on_length[SWIM_POS_HEAD] == 2);
	if (n == 2) {
		CHECK(!l[0].full && !l[1].full && l[0].set == 1 && l[1].set == 1);
		for (int i = 0; i < 2; i++)
			CHECK(l[i].stroke == SWIM_STROKE_BACK && l[i].breaths == 0);
	}

	/* freestyle on the head: a breath every cycle */
	static const struct seg head_free[] = {
		{SEG_STILL, 15, 0}, {SEG_BREATHE, 90, 0}, {SEG_TURN, 4, 180},
		{SEG_BREATHE, 90, 0}, {SEG_STILL, 25, 0},
	};
	for (int r = 0; r < 2; r++) {
		run_model(r ? 52.0f : FS, 1, 0, head_free, NSEG(head_free));
		CHECK(swim_position() == SWIM_POS_HEAD);
		n = swim_lengths(SWIM_POS_HEAD, &l);
		CHECK(n == 2);
		for (int i = 0; i < n; i++) {
			CHECK(l[i].stroke == SWIM_STROKE_FREE && l[i].breaths > l[i].cycles / 3);
		}
	}
	n_lines = 0;
	swim_report(collect, NULL, 25, 0);
	LINE(0, "swim position head");
	CHECK(n_lines == 5 && strstr(lines[2], ", breaths ") != NULL);
	line_by_line_equals_report(25, 0);
	line_by_line_equals_report(0, 12);

	/* a wrist board moved gently for two minutes before the swim (roll-like cycles, weak
	 * |gyro|) is never taken for the head */
	static const struct seg wrist_late[] = {
		{SEG_STILL, 10, 0}, {SEG_GENTLE, 120, 0}, {SEG_SWIM, 60, 0}, {SEG_STILL, 25, 0},
	};
	run_model(FS, 0, 0, wrist_late, NSEG(wrist_late));
	CHECK(swim_position() == SWIM_POS_WRIST);

	/* a slow head turn before the swim is a breath peak (|gyro| 3.5 rad/s) but too slow for a
	 * roll cycle: the first length counts breaths from its first cycle on */
	static const struct seg head_hump[] = {
		{SEG_STILL, 5, 0}, {SEG_HUMP, 30, 3.5f}, {SEG_STILL, 10, 0},
		{SEG_SWIM, 90, 0}, {SEG_STILL, 25, 0},
	};
	run_model(FS, 1, 0, head_hump, NSEG(head_hump));
	const struct swim_peaks *br = swim_head_breaths();

	CHECK(br->n == 1 && br->t[br->first] < 40);
	n = swim_lengths(SWIM_POS_HEAD, &l);
	CHECK(n == 1 && l[0].start > 44 && l[0].breaths == 0);
	via_swim = 0;
}

/* Short lengths: 26 s of strokes and a 4 s wall pause, so every third 10 s block holds the
 * pause's gap between peaks and is not swimming, and no three swimming blocks are in a row.
 * Those blocks never count, for or against: the swimming blocks between them still settle the
 * wrist (the 28 Dec small pool cut from 1665 s stayed `?`). */
static void position_wrist_in_a_short_pool(void)
{
	struct seg short_pool[2 + 2 * 10];
	int k = 0;

	short_pool[k++] = (struct seg){SEG_STILL, 6, 0};
	for (int i = 0; i < 10; i++) {
		short_pool[k++] = (struct seg){SEG_SWIM, 26, 0};
		short_pool[k++] = (struct seg){SEG_TURN, 4, 180};
	}
	short_pool[k++] = (struct seg){SEG_STILL, 25, 0};
	via_swim = 1;
	for (int r = 0; r < 2; r++) {
		run_model(r ? 52.0f : FS, 0, 0, short_pool, k);
		CHECK(swim_position() == SWIM_POS_WRIST);
	}
	via_swim = 0;
}

/* SWIM_MAX_LENGTHS + 5 turns, 11 strokes apart */
static void truncates_at_max_lengths(void)
{
	enum { NT = SWIM_MAX_LENGTHS + 5 };
	static struct seg segs[2 * NT + 3];
	int k = 0;
	const struct swim_length *l;

	segs[k++] = (struct seg){SEG_STILL, 15, 0};
	for (int i = 0; i < NT; i++) {
		segs[k++] = (struct seg){SEG_SWIM, 11 / 0.7f, 0};
		segs[k++] = (struct seg){SEG_TURN, 4, i % 2 ? -175.0f : 175.0f};
	}
	segs[k++] = (struct seg){SEG_SWIM, 11 / 0.7f, 0};
	segs[k++] = (struct seg){SEG_STILL, 25, 0};
	via_swim = 1;
	run_model(52.0f, 0, 0, segs, k);
	via_swim = 0;
	CHECK(swim_position() == SWIM_POS_WRIST);
	CHECK(swim_lengths(SWIM_POS_WRIST, &l) == SWIM_MAX_LENGTHS);
	CHECK(swim_truncated(SWIM_POS_WRIST));
	CHECK(n_on_length[SWIM_POS_WRIST] == SWIM_MAX_LENGTHS);
	n_lines = 0;
	CHECK(swim_report(collect, NULL, 50, 0) == SWIM_MAX_LENGTHS + 3);
	if (n_lines == SWIM_MAX_LENGTHS + 3) {
		const char *end = lines[n_lines - 1], *tail = ", truncated";

		CHECK(strncmp(end, "swim end 200 lengths, ", 22) == 0);
		CHECK(strlen(end) > strlen(tail) &&
		      strcmp(end + strlen(end) - strlen(tail), tail) == 0);
	}
	line_by_line_equals_report(50, 0);
	line_by_line_equals_report(33.3f, 4);
}

/* A stop that is one firm gap right before a gap of 25 s or more: build_lengths absorbs the stop
 * into that rest, which then reaches back within 10 s of the rest before and merges with it. The
 * first rest must wait (the reviewer's case, through the 16-gap batches). */
static void rest_absorbing_a_stop_reaches_back(void)
{
	static float cyc[512];
	static struct swim_length L[64];
	int nc = 0;
	double t = 0;
	bool tr;

	for (int k = 0; k < 16; k++) {
		while (t < 60.0 * k + 20) {
			cyc[nc++] = (float)t;
			t += 1.4;
		}
		t = 60.0 * k + 50;
	}
	while (t < 956) {
		cyc[nc++] = (float)t;
		t += 1.4;
	}
	float x1 = cyc[nc - 1], a = (float)((double)x1 + 6);

	cyc[nc++] = a;
	for (t = (double)a + 28; t < 1100; t += 1.4)
		cyc[nc++] = (float)t;
	const struct swim_event ev[1] = {{x1, a, SWIM_STOP, 0, 0}};
	int n = swim_build_lengths(ev, 1, cyc, nc, L, 64, &tr);

	CHECK(n == 17 && !tr); /* build_lengths: 17, the last (17, 989.6, 1098.8, 79 cycles) */
	if (n == 17) {
		CHECK(L[15].set == 16);
		NEAR(L[15].end, 919.4f, 0.01f);
		CHECK(L[16].set == 17 && L[16].cycles == 79);
		NEAR(L[16].start, 989.6f, 0.01f);
		NEAR(L[16].end, 1098.8f, 0.01f);
	}
}

/* Her case on 1 Jan: freestyle, a wall rest, then backstroke. The wrist orientation at the firm
 * cycles either side of the rest is no heading across the stroke change (the board is turned
 * over; here it reads no turn), so the stroke change marks the wall: the lengths either side of
 * the rest are full. Without the change (freestyle on) the same rest is mid-pool. */
static void test_rest_wall_across_stroke_change_at(float rate)
{
	const struct seg segs[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0},
		{SEG_STILL, 40, 0}, {SEG_FLIP, 0, 0},  {SEG_SWIM, 30, 0},  {SEG_TURN, 4, 175},
		{SEG_SWIM, 30, 0},  {SEG_STILL, 25, 0},
	};
	const struct seg same[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0},
		{SEG_STILL, 40, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0},
		{SEG_STILL, 25, 0},
	};
	const struct swim_length *l;
	const struct swim_event *ev;
	int n, ne;

	via_swim = 1;
	run_model(rate, 0, 0, segs, NSEG(segs));
	ev = swim_final_events(SWIM_POS_WRIST, &ne);
	CHECK(ne == 3);
	if (ne == 3) /* the rest reads as no turn */
		CHECK(ev[1].kind == SWIM_REST && abs(ev[1].yaw) <= 100);
	n = swim_lengths(SWIM_POS_WRIST, &l);
	CHECK(n == 4);
	if (n == 4) {
		CHECK(l[1].stroke == SWIM_STROKE_FREE && l[2].stroke == SWIM_STROKE_BACK);
		CHECK(!l[0].full && l[1].full && l[2].full && !l[3].full);
	}
	run_model(rate, 0, 0, same, NSEG(same));
	via_swim = 0;
	n = swim_lengths(SWIM_POS_WRIST, &l);
	CHECK(n == 4);
	if (n == 4)
		CHECK(!l[0].full && !l[1].full && !l[2].full && !l[3].full);
}

/* A mid-pool stop a few strokes after a wall, then a rest, then backstroke: the stroke change
 * makes the rest a wall sign, but a rest-bounded length is full only if it looks like a length.
 * The 7 cycles to the rest (a third of the 21-cycle lengths) stay partial. The backstroke
 * length after the rest, to the next turn, comes out full: not the intent, an accepted cost
 * (the rest looks like a wall, and the board cannot tell how far along the pool it was). */
static void test_midpool_stop_then_stroke_change_at(float rate)
{
	const struct seg segs[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0},
		{SEG_TURN, 4, 175}, {SEG_SWIM, 10, 0}, {SEG_STILL, 40, 0}, {SEG_FLIP, 0, 0},
		{SEG_SWIM, 30, 0},  {SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0}, {SEG_STILL, 25, 0},
	};
	const struct swim_length *l;
	int n;

	via_swim = 1;
	run_model(rate, 0, 0, segs, NSEG(segs));
	via_swim = 0;
	n = swim_lengths(SWIM_POS_WRIST, &l);
	CHECK(n == 5);
	if (n == 5) {
		CHECK(!l[0].full && l[1].full);
		CHECK(l[2].cycles <= 8 && !l[2].full);
		CHECK(l[3].stroke == SWIM_STROKE_BACK && l[3].full && !l[4].full);
	}
}

/* Her rest at the wall on 1 Jan (wrist 2036-2092): one arm movement alone in the middle of a
 * rest, 20 s after the last stroke and 15 s before the next. A lone movement, with no other arm
 * cycle within 4 s either side, is no stroke: it is not a firm cycle, so the rest is one pause
 * (a rest event from the last stroke to the first), and the swims either side are two lengths.
 * Counted as a stroke, it hid the rest: no 10 s of swimming follows it, and it split the firm
 * gap into two gaps of under 25 s. */
static void test_lone_arm_movement_in_rest_at(float rate)
{
	const struct seg segs[] = {
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0},	{SEG_STILL, 20, 0}, {SEG_SWIM, 1 / 0.7f, 0},
		{SEG_STILL, 15, 0}, {SEG_SWIM, 30, 0},	{SEG_TURN, 4, 175}, {SEG_SWIM, 30, 0},
		{SEG_STILL, 25, 0},
	};
	const float lone = 15 + 30 + 20 + 0.2f; /* its peak */
	const struct swim_length *l;
	const struct swim_event *ev;
	int n, ne, inside = 0, loose_near = 0;

	via_swim = 1;
	run_model(rate, 0, 0, segs, NSEG(segs));
	via_swim = 0;
	/* the movement is a loose peak (an arm cycle), but no firm one */
	const struct swim_peaks *lp = swim_wrist_loose();

	for (int j = 0; j < lp->n; j++)
		loose_near += fabsf(lp->t[(lp->first + j) % SWIM_MAX_PEAKS] - lone) < 0.5f;
	CHECK(loose_near == 1);
	for (int j = 0; j < n_seen[0]; j++)
		inside += seen_cyc[0][j] > 46 && seen_cyc[0][j] < 80;
	CHECK(inside == 0);
	ev = swim_final_events(SWIM_POS_WRIST, &ne);
	CHECK(ne == 2);
	if (ne == 2) {
		CHECK(ev[0].kind == SWIM_REST && ev[0].end < 45 && ev[0].next > 80);
		CHECK(ev[1].kind == SWIM_TURN);
	}
	n = swim_lengths(SWIM_POS_WRIST, &l);
	CHECK(n == 3);
	if (n == 3)
		CHECK(l[0].end < 45 && l[1].start > 80 && l[1].cycles == 21 && l[2].cycles == 21);
}

static void test_lone_arm_movement_in_rest(void)
{
	test_lone_arm_movement_in_rest_at(FS);
	test_lone_arm_movement_in_rest_at(52.0f);
}

static void test_rest_wall_across_stroke_change(void)
{
	test_rest_wall_across_stroke_change_at(FS);
	test_rest_wall_across_stroke_change_at(52.0f);
	test_midpool_stop_then_stroke_change_at(FS);
	test_midpool_stop_then_stroke_change_at(52.0f);
}

/* The lengths streamed through swim_feed equal swim_build_lengths on the same final events and
 * cycles, both methods. The swim holds turns, a stand (stop), a turn 10 s before a rest, and
 * after the rest a stop that is one firm gap (weak strokes, loose peaks only) followed by weak
 * strokes for weak_cycles (21: a 30 s gap rest; 60: a rest event), which absorbs the stop and
 * merges with the rest before. */
static void streaming_equals_one_shot_at(float rate, float weak_cycles)
{
	const struct seg segs[] = {
		{SEG_STILL, 15, 0},
		{SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175},   {SEG_SWIM, 30, 0}, {SEG_TURN, 7, 0},
		{SEG_SWIM, 30, 0}, {SEG_TURN, 4, -175},  {SEG_SWIM, 10, 0}, {SEG_TURN, 70, 0},
		{SEG_SWIM, 5 / 0.7f, 0}, {SEG_WEAK, 4 / 0.7f, 0.5f}, {SEG_SWIM, 1 / 0.7f, 0},
		{SEG_WEAK, weak_cycles / 0.7f, 0.5f},
		{SEG_SWIM, 30, 0}, {SEG_TURN, 4, 175},   {SEG_SWIM, 30, 0}, {SEG_STILL, 25, 0},
	};
	static struct swim_length ref[64];

	via_swim = 1;
	run_model(rate, 0, 0, segs, NSEG(segs));
	via_swim = 0;
	CHECK(swim_position() == SWIM_POS_WRIST);
	for (int k = 0; k < 2; k++) {
		enum swim_pos m = k ? SWIM_POS_HEAD : SWIM_POS_WRIST;
		const struct swim_length *l;
		int ne, n = swim_lengths(m, &l);
		const struct swim_event *ev = swim_final_events(m, &ne);
		bool tr;
		int nr = swim_build_lengths(ev, ne, seen_cyc[k], n_seen[k], ref, 64, &tr);

		CHECK(n == nr);
		if (k == 0)
			CHECK(n >= 5);
		for (int i = 0; i < n && i < nr; i++) {
			CHECK(l[i].set == ref[i].set && l[i].full == ref[i].full);
			CHECK(l[i].start == ref[i].start && l[i].end == ref[i].end);
			CHECK(l[i].cycles == ref[i].cycles && l[i].stops == ref[i].stops);
		}
	}
}

static void streaming_equals_one_shot(void)
{
	streaming_equals_one_shot_at(FS, 21);
	streaming_equals_one_shot_at(52.0f, 21);
	streaming_equals_one_shot_at(FS, 60);
	streaming_equals_one_shot_at(52.0f, 60);
}

/* Review fuzz cases (gen3.py seed 2, cases 389 and 1487): more items than one build takes, with
 * rests absorbing turns and stops in long chains. 389: a rest that absorbs a turn starts 10.09 s
 * after the first rest's end, so the first rest must not wait for it. */
static const float c389_cyc[139] = {
	2.46905231f, 3.51933146f, 4.67091703f, 5.77785826f, 68.5370178f, 69.7347412f, 71.1243286f, 72.5392532f,
	73.6777649f, 100.375702f, 101.865074f, 102.868279f, 104.6605f, 106.364296f, 108.10733f, 170.947617f,
	172.652618f, 174.442551f, 175.77507f, 177.042938f, 178.40126f, 179.948212f, 181.491699f, 183.278412f,
	184.497803f, 213.281357f, 214.282852f, 215.678177f, 216.721222f, 218.100037f, 219.565552f, 221.138641f,
	222.194626f, 223.581879f, 225.369476f, 226.477692f, 228.045258f, 229.378433f, 230.632614f, 263.754333f,
	265.121216f, 266.142548f, 267.56366f, 269.275604f, 271.009399f, 300.484741f, 301.990784f, 303.324615f,
	305.027222f, 306.574554f, 307.996094f, 309.724213f, 376.082031f, 377.243286f, 378.675568f, 380.348694f,
	381.418304f, 382.661865f, 383.90683f, 385.171234f, 386.717316f, 419.925385f, 421.673401f, 422.797272f,
	424.516998f, 426.294159f, 427.711395f, 429.491302f, 431.24469f, 432.704224f, 433.816833f, 465.693298f,
	466.910095f, 495.780762f, 497.464111f, 498.603302f, 499.65976f, 501.19162f, 502.23526f, 503.904144f,
	505.655518f, 506.664062f, 536.154236f, 537.809998f, 539.577698f, 541.190613f, 542.740173f, 544.411072f,
	545.726624f, 547.035889f, 587.65448f, 589.299011f, 590.36377f, 592.104492f, 593.209839f, 594.849365f,
	595.918579f, 597.255737f, 598.358337f, 599.600586f, 600.92627f, 602.659363f, 603.755981f, 636.778259f,
	638.357971f, 640.028748f, 641.791565f, 674.064026f, 675.131775f, 676.715942f, 678.011841f, 679.130798f,
	680.169434f, 681.213257f, 682.64624f, 684.317017f, 685.677795f, 686.818481f, 744.619751f, 745.702637f,
	746.956482f, 747.962158f, 749.567017f, 750.61145f, 751.634766f, 752.642578f, 754.333008f, 755.408936f,
	757.208191f, 758.975586f, 760.588745f, 762.116028f, 791.994873f, 793.71759f, 794.848694f, 832.138733f,
	833.637085f, 834.771545f, 835.985535f,
};
static const struct swim_event c389_ev[40] = {
	{2.41573501f, 24.4374771f, 3, 0, 0},
	{53.555336f, 64.3550873f, 2, 0, 0},
	{54.8497314f, 61.0814934f, 2, 0, 0},
	{80.4561539f, 102.462372f, 3, 0, 0},
	{107.6903f, 164.238678f, 3, 0, 0},
	{117.3936f, 123.314194f, 1, 0, 0},
	{181.034836f, 188.026154f, 1, 0, 0},
	{182.048264f, 188.026154f, 2, 0, 0},
	{183.269333f, 188.026154f, 2, 0, 0},
	{209.704575f, 238.934296f, 3, 0, 0},
	{220.775406f, 231.659348f, 2, 0, 0},
	{223.194321f, 232.228348f, 2, 0, 0},
	{256.723969f, 346.457825f, 3, 0, 0},
	{262.902954f, 293.602783f, 3, 0, 0},
	{263.974457f, 272.871735f, 2, 0, 0},
	{306.434113f, 334.467377f, 3, 0, 0},
	{379.530029f, 389.754883f, 2, 0, 0},
	{424.912933f, 438.861908f, 1, 0, 0},
	{439.450562f, 533.057373f, 3, 0, 0},
	{461.599213f, 468.38446f, 2, 0, 0},
	{474.290771f, 485.199341f, 1, 0, 0},
	{478.427399f, 567.24762f, 3, 0, 0},
	{487.136169f, 498.138367f, 2, 0, 0},
	{499.870239f, 563.775452f, 3, 0, 0},
	{501.328003f, 507.728882f, 1, 0, 0},
	{501.741364f, 564.693115f, 3, 0, 0},
	{503.346191f, 510.237793f, 2, 0, 0},
	{510.724182f, 524.146606f, 1, 0, 0},
	{527.682495f, 536.578003f, 2, 0, 0},
	{534.438171f, 547.936829f, 2, 0, 0},
	{539.912781f, 549.738831f, 1, 0, 0},
	{545.498352f, 556.945374f, 2, 0, 0},
	{593.470764f, 676.398193f, 3, 0, 0},
	{597.668579f, 605.017578f, 1, 0, 0},
	{669.605469f, 684.053589f, 2, 0, 0},
	{676.128174f, 723.557983f, 3, 0, 0},
	{678.626709f, 687.836914f, 2, 0, 0},
	{741.391785f, 754.299194f, 1, 0, 0},
	{774.267944f, 798.213318f, 3, 0, 0},
	{793.471741f, 796.558044f, 1, 0, 0},
};
static const float c1487_cyc[118] = {
	0.383322686f, 2.01584029f, 3.57456255f, 35.2855453f, 36.3915024f, 37.8875351f, 39.4835777f, 41.0944176f,
	93.8482971f, 95.0461731f, 96.4796295f, 97.5982132f, 98.7345657f, 129.548325f, 131.227676f, 132.333374f,
	133.334839f, 134.976166f, 136.438843f, 138.113022f, 139.732025f, 141.09288f, 142.578705f, 144.051086f,
	200.417969f, 201.977737f, 291.162048f, 292.548004f, 293.77478f, 295.206635f, 296.763763f, 298.02887f,
	299.030792f, 300.112396f, 301.391449f, 302.846008f, 335.966431f, 337.586151f, 339.295929f, 340.669922f,
	341.866821f, 343.387451f, 345.095795f, 346.408447f, 347.78891f, 374.200684f, 375.689331f, 376.991791f,
	378.522797f, 380.29425f, 382.042389f, 383.836212f, 385.631958f, 466.741821f, 468.4216f, 469.853485f,
	471.059753f, 472.724335f, 474.196686f, 475.99057f, 477.398926f, 478.622131f, 480.045044f, 481.48703f,
	482.687347f, 483.855072f, 485.147491f, 568.097229f, 569.727966f, 571.441833f, 572.764465f, 574.101746f,
	575.881165f, 577.601135f, 578.928284f, 638.533386f, 640.242615f, 641.732666f, 642.763184f, 644.325562f,
	645.360107f, 647.031372f, 648.362732f, 726.651062f, 727.748291f, 729.442993f, 731.04187f, 763.590759f,
	764.946655f, 765.952881f, 767.310303f, 768.79126f, 770.100525f, 771.718872f, 772.957031f, 773.976685f,
	775.235107f, 776.717102f, 778.408325f, 779.701355f, 781.341553f, 808.497803f, 809.68158f, 811.390503f,
	813.070129f, 814.075439f, 815.786133f, 816.907959f, 818.357666f, 819.66449f, 821.291138f, 822.804871f,
	824.352112f, 889.27417f, 890.736023f, 892.18634f, 893.892029f, 895.19989f,
};
static const struct swim_event c1487_ev[40] = {
	{-19.2566071f, -5.90704536f, 1, 0, 0},
	{-16.96945f, -9.29985809f, 1, 0, 0},
	{-13.0542974f, 76.951622f, 3, 0, 0},
	{-3.68613482f, 4.69859314f, 2, 0, 0},
	{33.7657814f, 42.4165573f, 2, 0, 0},
	{94.4196243f, 102.720177f, 2, 0, 0},
	{97.590477f, 100.85099f, 2, 0, 0},
	{98.9605637f, 102.720177f, 2, 0, 0},
	{136.700516f, 150.156448f, 2, 0, 0},
	{139.212387f, 178.668579f, 3, 0, 0},
	{141.014984f, 145.662689f, 1, 0, 0},
	{142.703476f, 237.102829f, 3, 0, 0},
	{207.031601f, 298.689636f, 3, 0, 0},
	{299.797638f, 379.659363f, 3, 0, 0},
	{305.527374f, 319.774231f, 1, 0, 0},
	{342.267517f, 351.244232f, 2, 0, 0},
	{344.541748f, 382.327667f, 3, 0, 0},
	{358.444092f, 440.379456f, 3, 0, 0},
	{384.830017f, 396.020081f, 2, 0, 0},
	{394.435028f, 402.809296f, 1, 0, 0},
	{466.967804f, 560.017883f, 3, 0, 0},
	{475.091583f, 481.617981f, 2, 0, 0},
	{476.191742f, 486.671967f, 2, 0, 0},
	{543.671448f, 558.312439f, 2, 0, 0},
	{547.258301f, 550.476807f, 2, 0, 0},
	{574.884766f, 580.077759f, 2, 0, 0},
	{575.580566f, 578.928833f, 2, 0, 0},
	{579.390198f, 585.988281f, 1, 0, 0},
	{622.59967f, 629.728638f, 2, 0, 0},
	{637.793457f, 734.470886f, 3, 0, 0},
	{721.767212f, 755.352051f, 3, 0, 0},
	{733.164368f, 768.571594f, 3, 0, 0},
	{775.082092f, 782.746399f, 1, 0, 0},
	{776.827393f, 782.746399f, 2, 0, 0},
	{777.440125f, 871.878723f, 3, 0, 0},
	{812.472046f, 825.865784f, 1, 0, 0},
	{819.5224f, 827.621521f, 2, 0, 0},
	{866.428528f, 873.449829f, 2, 0, 0},
	{891.501953f, 893.705933f, 1, 0, 0},
	{894.377197f, 904.571472f, 2, 0, 0},
};

static void long_chains_past_the_item_cap(void)
{
	struct swim_length L[16];
	bool tr;
	int n = swim_build_lengths(c389_ev, (int)(sizeof(c389_ev) / sizeof(c389_ev[0])), c389_cyc,
				   (int)(sizeof(c389_cyc) / sizeof(c389_cyc[0])), L, 16, &tr);

	CHECK(n == 2 && !tr); /* build_lengths: (1, 170.948, 181.035, 7), (2, 832.139, 835.986, 4) */
	if (n == 2) {
		CHECK(L[0].set == 1 && L[0].cycles == 7 && L[1].set == 2 && L[1].cycles == 4);
		NEAR(L[0].start, 170.948f, 0.01f);
		NEAR(L[0].end, 181.035f, 0.01f);
		NEAR(L[1].start, 832.139f, 0.01f);
		NEAR(L[1].end, 835.986f, 0.01f);
	}
	/* a chain of merges over more than ITEM_MAX items: decided by force, and flagged */
	n = swim_build_lengths(c1487_ev, (int)(sizeof(c1487_ev) / sizeof(c1487_ev[0])), c1487_cyc,
			       (int)(sizeof(c1487_cyc) / sizeof(c1487_cyc[0])), L, 16, &tr);
	CHECK(n == 2 && tr); /* build_lengths: (1, 889.274, 891.502, 2), (1, 893.706, 895.2, 2) */
	if (n == 2) {
		CHECK(L[0].set == 1 && L[1].set == 1 && L[0].cycles == 2 && L[1].cycles == 2);
		NEAR(L[0].start, 889.274f, 0.01f);
		NEAR(L[1].end, 895.2f, 0.01f);
	}
}

int main(void)
{
	butter_low_matches_scipy();
	butter_band_is_low_then_high();
	filtfilt_matches_scipy_to_the_edges();
	filtfilt_passes_dc_and_has_no_lag();
	filtfilt_takes_short_input();
	peaks_respect_height_prominence_distance();
	peaks_follow_scipy_details();
	madgwick_tracks_a_known_yaw();
	twist_ignores_tilt();
	bias_finds_the_still_window();
	bias_keeps_the_seed_until_truly_still();
	stream_settles_peaks_with_fixed_delay();
	short_recording_finishes_safely();
	head_yaw_turns_180();
	spikes_are_counted_per_second();
	wrist_turn_stop_rest();
	wrist_turn_is_final_about_16_s_after_push();
	mirror_gives_same_events();
	wrist_long_pauses_are_rests();
	head_turn_from_heading();
	turn_rest_threshold_is_configurable();
	wrist_feature_at_firm_peaks();
	lengths_match_python_reference();
	test_length_full_after_wall_rest();
	test_length_partial_next_to_midpool_rest();
	test_short_length_to_turned_rest_is_partial();
	test_slow_length_to_turned_rest_is_partial();
	test_reference_is_median_of_three();
	lengths_past_the_build_limits();
	rest_absorbing_a_stop_reaches_back();
	long_chains_past_the_item_cap();
	report_lines_exact();
	streamed_format_equals_report_format();
	no_swimming_reports_nothing();
	time_is_samples_over_rate();
	position_wrist_and_head();
	position_wrist_in_a_short_pool();
	truncates_at_max_lengths();
	streaming_equals_one_shot();
	test_rest_wall_across_stroke_change();
	test_lone_arm_movement_in_rest();
	if (failures) {
		printf("%d swim test failures\n", failures);
		return 1;
	}
	puts("all swim tests passed");
	return 0;
}
