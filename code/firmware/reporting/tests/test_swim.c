/* Host unit tests for the swim analysis library. Run with tests/run.sh.
 * Reference numbers are from scipy.signal. */
#include <math.h>
#include <stdio.h>

#include "swim.h"
#include "swim_dsp.h"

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

int main(void)
{
	butter_low_matches_scipy();
	butter_band_is_low_then_high();
	filtfilt_matches_scipy_to_the_edges();
	filtfilt_passes_dc_and_has_no_lag();
	filtfilt_takes_short_input();
	peaks_respect_height_prominence_distance();
	peaks_follow_scipy_details();
	if (failures) {
		printf("%d swim test failures\n", failures);
		return 1;
	}
	puts("all swim tests passed");
	return 0;
}
