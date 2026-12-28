/* Filters and peak finding, following the scipy.signal calls in code/scripts/swim/swim.py.
 * Single precision, no malloc. */
#ifndef SWIM_DSP_H
#define SWIM_DSP_H

/* Samples of odd extension at each end of swim_filtfilt: 3 * 3, scipy's default for one biquad. */
#define SWIM_FILT_PAD 9

/* One second-order section, a[0] = 1. */
struct swim_biquad {
	float b[3], a[3];
};

/* scipy.signal.butter(2, fc_hz / (fs_hz / 2)). */
void swim_butter_low(struct swim_biquad *f, float fc_hz, float fs_hz);

/* Band-pass as a low-pass at hi_hz (f[0]) then a high-pass at lo_hz (f[1]), each 2nd-order
 * Butterworth. This is not scipy's butter(2, [lo, hi], "band"). */
void swim_butter_band(struct swim_biquad f[2], float lo_hz, float hi_hz, float fs_hz);

/* Zero-phase filtering of x[0..n-1] in place. Each section in turn runs forward and backward
 * with its own odd extension and steady-state start, so the result is that of calling
 * scipy.signal.filtfilt once per section. tmp holds n + 2 * SWIM_FILT_PAD floats. An x shorter
 * than SWIM_FILT_PAD + 1 (which scipy rejects) is extended by n - 1 samples. */
void swim_filtfilt(const struct swim_biquad *f, int nsec, float *x, int n, float *tmp);

/* scipy.signal.find_peaks(x, height=, distance=, prominence=), applied in scipy's order:
 *   1. local maxima (a flat top counts once, at its middle) with x >= height;
 *   2. highest first, each removes the lower peaks closer than distance samples (of exactly
 *      equal heights the later one wins; numpy's choice between them is not defined);
 *   3. those with prominence >= prominence stay.
 * The prominence bases are searched at most wlen samples each side (scipy's wlen = 2 * wlen + 1);
 * wlen <= 0 means no limit. height = -INFINITY means no height condition.
 * out holds max indices, ascending on return; returns their count. max also bounds the maxima
 * that pass step 1: later ones are ignored, so size out for those, not for the result. */
int swim_find_peaks(const float *x, int n, float height, float prominence, int distance, int wlen,
		    int *out, int max);

#endif
