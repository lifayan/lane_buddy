#include "swim_dsp.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#define PI_F 3.14159265358979f
#define SQRT2_F 1.41421356237310f

/* The bilinear transform of the analog Butterworth prototype, pre-warped at fc. Both responses
 * share the denominator; the caller fills in the numerator from the returned gain. */
static void butter_poles(struct swim_biquad *f, float k, float *norm)
{
	*norm = 1 + SQRT2_F * k + k * k;
	f->a[0] = 1;
	f->a[1] = 2 * (k * k - 1) / *norm;
	f->a[2] = (1 - SQRT2_F * k + k * k) / *norm;
}

void swim_butter_low(struct swim_biquad *f, float fc_hz, float fs_hz)
{
	float k = tanf(PI_F * fc_hz / fs_hz);
	float norm;

	butter_poles(f, k, &norm);
	f->b[0] = k * k / norm;
	f->b[1] = 2 * f->b[0];
	f->b[2] = f->b[0];
}

static void butter_high(struct swim_biquad *f, float fc_hz, float fs_hz)
{
	float norm;

	butter_poles(f, tanf(PI_F * fc_hz / fs_hz), &norm);
	f->b[0] = 1 / norm;
	f->b[1] = -2 * f->b[0];
	f->b[2] = f->b[0];
}

void swim_butter_band(struct swim_biquad f[2], float lo_hz, float hi_hz, float fs_hz)
{
	swim_butter_low(&f[0], hi_hz, fs_hz);
	butter_high(&f[1], lo_hz, fs_hz);
}

/* One pass over x (direct form II transposed), starting at x[0]'s end in the state a constant
 * x[0] would have left (scipy's lfilter_zi). step is 1 forward, -1 backward. */
static void run(const struct swim_biquad *f, float *x, int n, int step)
{
	float *p = step > 0 ? x : x + n - 1;
	float gain = (f->b[0] + f->b[1] + f->b[2]) / (f->a[0] + f->a[1] + f->a[2]);
	float z1 = (gain - f->b[0]) * *p;
	float z2 = (f->b[2] - f->a[2] * gain) * *p;

	for (int i = 0; i < n; i++, p += step) {
		float in = *p;
		float out = f->b[0] * in + z1;

		z1 = f->b[1] * in - f->a[1] * out + z2;
		z2 = f->b[2] * in - f->a[2] * out;
		*p = out;
	}
}

void swim_filtfilt(const struct swim_biquad *f, int nsec, float *x, int n, float *tmp)
{
	if (n <= 0) {
		return;
	}

	int pad = n > SWIM_FILT_PAD ? SWIM_FILT_PAD : n - 1;
	int len = n + 2 * pad;

	for (int s = 0; s < nsec; s++) {
		/* odd extension: each end mirrored through its end sample */
		for (int i = 0; i < pad; i++) {
			tmp[i] = 2 * x[0] - x[pad - i];
			tmp[pad + n + i] = 2 * x[n - 1] - x[n - 2 - i];
		}
		memcpy(tmp + pad, x, (size_t)n * sizeof *x);
		run(&f[s], tmp, len, 1);
		run(&f[s], tmp, len, -1);
		memcpy(x, tmp + pad, (size_t)n * sizeof *x);
	}
}

/* Local maxima >= height, a flat top once at its middle. Returns how many went into out. */
static int local_maxima(const float *x, int n, float height, int *out, int max)
{
	int count = 0;

	for (int i = 1; i < n - 1 && count < max; i++) {
		if (!(x[i - 1] < x[i])) {
			continue;
		}
		int ahead = i + 1;

		while (ahead < n - 1 && x[ahead] == x[i]) {
			ahead++;
		}
		if (x[ahead] < x[i]) {
			if (x[i] >= height) {
				out[count++] = (i + ahead - 1) / 2;
			}
			i = ahead;
		}
	}
	return count;
}

/* Highest first (of equals, the later one), each kept peak removes those closer than distance.
 * out entries are sample indices; a negative one (~index) is already decided as kept, so that no
 * second array is needed. Returns the new count. */
static int by_distance(const float *x, int *out, int count, int distance)
{
	for (;;) {
		int best = -1;

		for (int i = 0; i < count; i++) {
			if (out[i] >= 0 && (best < 0 || x[out[i]] >= x[out[best]])) {
				best = i;
			}
		}
		if (best < 0) {
			break;
		}

		int at = out[best];
		int kept = 0;

		out[best] = ~at;
		for (int i = 0; i < count; i++) {
			int j = out[i] < 0 ? ~out[i] : out[i];
			int gap = j > at ? j - at : at - j;
			bool removed = out[i] >= 0 && gap < distance;

			if (!removed) {
				out[kept++] = out[i];
			}
		}
		count = kept;
	}
	for (int i = 0; i < count; i++) {
		out[i] = ~out[i];
	}
	return count;
}

/* Height of x[p] above the higher of the lowest points on each side, searched until a sample
 * above x[p], the end of x or wlen samples. */
static float prominence_of(const float *x, int n, int p, int wlen)
{
	int lo = wlen > 0 && p > wlen ? p - wlen : 0;
	int hi = wlen > 0 && n - 1 - p > wlen ? p + wlen : n - 1;
	float left = x[p], right = x[p];

	for (int i = p; i >= lo && x[i] <= x[p]; i--) {
		if (x[i] < left) {
			left = x[i];
		}
	}
	for (int i = p; i <= hi && x[i] <= x[p]; i++) {
		if (x[i] < right) {
			right = x[i];
		}
	}
	return x[p] - (left > right ? left : right);
}

int swim_find_peaks(const float *x, int n, float height, float prominence, int distance, int wlen,
		    int *out, int max)
{
	int count = local_maxima(x, n, height, out, max);
	int kept = 0;

	count = by_distance(x, out, count, distance);
	for (int i = 0; i < count; i++) {
		if (prominence_of(x, n, out[i], wlen) >= prominence) {
			out[kept++] = out[i];
		}
	}
	return kept;
}
