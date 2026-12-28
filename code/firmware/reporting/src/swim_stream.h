/* The streaming front end: raw samples in, settled peaks, head yaw and spike counts out.
 *
 * Samples go into a SWIM_BUF_S ring. Every SWIM_STEP_S of samples a settle step filters the
 * ring's window two-way and settles everything older than SWIM_SETTLE_S: results before the
 * settle line no longer change. Times are seconds since the first sample.
 *
 * One stream at a time (static state, no locking). rate_hz is 1 .. SWIM_MAX_RATE_HZ (buffers
 * are sized for SWIM_MAX_RATE_HZ; a rate outside that is clamped into it). */
#ifndef SWIM_STREAM_H
#define SWIM_STREAM_H

#include <stdbool.h>

#include "swim.h"

/* A ring of settled peak times, oldest at t[first], n of them: entry j is
 * t[(first + j) % SWIM_MAX_PEAKS]. */
struct swim_peaks {
	float t[SWIM_MAX_PEAKS];
	int n;
	int first;
};

/* Starts a new stream; bias (rad/s) is used until the first 10 s gyro window completes. */
void swim_stream_reset(float rate_hz, const float bias[3]);

/* Appends one sample: acc in m/s^2, gyr in rad/s, stored as int16 at acc x 100, gyr x 1000
 * (saturating). Returns true when a settle step ran during this call (every SWIM_STEP_S of
 * samples, also while nothing has settled yet in the first SWIM_SETTLE_S). */
bool swim_stream_push(const float acc[3], const float gyr[3]);

/* Settles everything up to the last sample. Push no more samples after it. */
void swim_stream_finish(void);

/* The settle line: samples before it are settled. */
float swim_stream_settled_s(void);

/* |gyro| low-passed at 1 Hz: height 2, prominence 0.8, 0.9 s apart. */
const struct swim_peaks *swim_wrist_loose(void);
/* The same signal: height 4, prominence 2, 0.9 s apart. */
const struct swim_peaks *swim_wrist_firm(void);
/* The Madgwick orientation (w, x, y, z) at each wrist firm peak, index-aligned with
 * swim_wrist_firm()'s ring: q[i] belongs to t[i]. Only the firm list has quaternions. */
const float (*swim_wrist_firm_q(void))[4];
/* At each wrist firm peak, index-aligned the same way: z / |g| of the accel low-passed at
 * 0.3 Hz two-way (swim.py's wrist_stroke_feature before the median); NAN if |g| is 0. */
const float *swim_wrist_firm_z(void);
/* The gyro axis with the most 0.25 to 1 Hz energy over the last 60 s settled, band-passed:
 * prominence 0.15, 0.9 s apart. */
const struct swim_peaks *swim_head_roll(void);
/* |gyro| low-passed at 3 Hz: height 3, 1.5 s apart. */
const struct swim_peaks *swim_head_breaths(void);

/* Median head yaw (degrees, about the filtered gravity, bias removed, integrated from the
 * start) over the 10 Hz history (kept 120 s) at times in [a, b); NAN when none. Not to be called
 * from inside push or finish (it borrows the filter scratch). */
float swim_head_yaw_median(float a, float b);

/* Settled samples with raw |gyro| > 2.5 rad/s in the seconds (kept 600) whose start lies in
 * [a, b); *total (if not NULL) gets the number of settled samples in those seconds. */
int swim_spike_count(float a, float b, int *total);

/* Levels of the 1 Hz low-passed |gyro| (the wrist peaks' signal) for the position test. */
#define SWIM_LP_HI_RAD_S 3.0f
#define SWIM_LP_LO_RAD_S 2.0f

/* Settled samples in the seconds (kept 64) whose start lies in [a, b): *total of them, *hi above
 * SWIM_LP_HI_RAD_S and *lo above SWIM_LP_LO_RAD_S in the low-passed |gyro|. */
void swim_gyro_lp_counts(float a, float b, int *hi, int *lo, int *total);

/* The gyro bias in use (rad/s). */
void swim_stream_bias(float out[3]);
/* The rate the stream runs at (rate_hz after clamping). */
float swim_stream_rate(void);

#endif
