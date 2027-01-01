/* Host unit tests for the plain-C logic in src/logic/. Run with tests/host/run.sh. */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "report_fmt.h"
#include "imu_math.h"
#include "ble_name.h"
#include "rec_format.h"
#include "rec_blocks.h"
#include "swim_cfg.h"
#include "label_text.h"
#include "report_store.h"
#include "clock_temp_fmt.h"
#include "report_lines.h"
#include "shake_check.h"
#include "wake_fmt.h"
#include "version_fmt.h"

static int failures;

#define EXPECT_STR(got, want)                                                                      \
	do {                                                                                       \
		if (strcmp((got), (want)) != 0) {                                                  \
			printf("FAIL %s:%d\n  got:  \"%s\"\n  want: \"%s\"\n", __FILE__, __LINE__, \
			       (got), (want));                                                     \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

#define EXPECT_TRUE(cond)                                                                          \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                     \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static void line_pads_name_to_8(void)
{
	char b[96];

	report_format_line(b, sizeof b, CHECK_PASS, "pmic", "nPM1300 at 0x6B");
	EXPECT_STR(b, "[PASS] pmic     nPM1300 at 0x6B");
	report_format_line(b, sizeof b, CHECK_WAIT, "display", "type: test display");
	EXPECT_STR(b, "[WAIT] display  type: test display");
	report_format_line(b, sizeof b, CHECK_SKIP, "battery", "not on this board");
	EXPECT_STR(b, "[SKIP] battery  not on this board");
	report_format_line(b, sizeof b, CHECK_FAIL, "imu", "read error -5");
	EXPECT_STR(b, "[FAIL] imu      read error -5");
}

static void line_truncates_safely(void)
{
	char b[10];

	EXPECT_TRUE(report_format_line(b, sizeof b, CHECK_FAIL, "imu", "long detail") >= 10);
	EXPECT_TRUE(strlen(b) == 9);
}

static void tags(void)
{
	EXPECT_STR(report_tag(CHECK_PASS), "PASS");
	EXPECT_STR(report_tag(CHECK_FAIL), "FAIL");
	EXPECT_STR(report_tag(CHECK_SKIP), "SKIP");
	EXPECT_STR(report_tag(CHECK_WAIT), "WAIT");
}

static void tally_counts_each_result(void)
{
	struct report_tally t = {0};

	report_tally_add(&t, CHECK_PASS);
	report_tally_add(&t, CHECK_PASS);
	report_tally_add(&t, CHECK_FAIL);
	report_tally_add(&t, CHECK_SKIP);
	report_tally_add(&t, CHECK_WAIT);
	EXPECT_TRUE(t.pass == 2 && t.fail == 1 && t.skip == 1 && t.wait == 1);
}

static void summary_omits_zero_skip_and_wait(void)
{
	char b[96];
	struct report_tally t;

	t = (struct report_tally){7, 0, 0, 3};
	report_format_summary(b, sizeof b, &t);
	EXPECT_STR(b, "7 passed, 0 failed, 3 waiting");
	t = (struct report_tally){2, 0, 8, 0};
	report_format_summary(b, sizeof b, &t);
	EXPECT_STR(b, "2 passed, 0 failed, 8 skipped");
	t = (struct report_tally){1, 2, 3, 4};
	report_format_summary(b, sizeof b, &t);
	EXPECT_STR(b, "1 passed, 2 failed, 3 skipped, 4 waiting");
	t = (struct report_tally){0, 0, 0, 0};
	report_format_summary(b, sizeof b, &t);
	EXPECT_STR(b, "0 passed, 0 failed");
}

static void imu_bounds(void)
{
	float m;

	EXPECT_TRUE(imu_at_rest(0, 0, 9.81f, &m));
	EXPECT_TRUE(m > 9.80f && m < 9.82f);
	EXPECT_TRUE(imu_at_rest(0, 8.34f, 0, &m));
	EXPECT_TRUE(imu_at_rest(-6.0f, 6.0f, 5.0f, &m)); /* |a| 9.85, tilted */
	EXPECT_TRUE(!imu_at_rest(0, 0, 8.33f, &m));
	EXPECT_TRUE(!imu_at_rest(0, 0, 11.29f, &m));
	EXPECT_TRUE(!imu_at_rest(0, 0, 0, &m)); /* sensor returning zeros */
}

static void imu_out_of_range_message(void)
{
	char b[128];

	imu_format_fail(b, sizeof b, 14.2f);
	EXPECT_STR(b, "|a| 14.20 m/s2 outside 8.34-11.28, keep board still and run: test imu");
}

static void ble_name_uses_last_two_bytes(void)
{
	char b[32];
	uint8_t a[6] = {0x2A, 0x3F, 0x11, 0x22, 0x33, 0xC4};
	uint8_t z[6] = {0x0B, 0x00, 0, 0, 0, 0};

	ble_name_format(b, sizeof b, "XIAO", a);
	EXPECT_STR(b, "XIAO-3F2A");
	ble_name_format(b, sizeof b, "SWIM", z);
	EXPECT_STR(b, "SWIM-000B");
}

static void crc32_check_value(void)
{
	EXPECT_TRUE(rec_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
}

static void sample_encodes_units_and_clamps(void)
{
	const float a[3] = {9.81f, -0.004f, 400.0f}, g[3] = {1.5708f, -40.0f, 0.0f};
	uint8_t s[12];

	rec_encode_sample(s, a, g);
	EXPECT_TRUE(s[0] == 0xD5 && s[1] == 0x03);   /* 981 */
	EXPECT_TRUE(s[2] == 0x00 && s[3] == 0x00);   /* -0.4 rounds to 0 */
	EXPECT_TRUE(s[4] == 0xFF && s[5] == 0x7F);   /* clamp 32767 */
	EXPECT_TRUE(s[6] == 0x23 && s[7] == 0x06);   /* 1571 */
	EXPECT_TRUE(s[8] == 0x00 && s[9] == 0x80);   /* clamp -32768 */
	EXPECT_TRUE(!rec_sample_is_erased(s));
	memset(s, 0xFF, sizeof s);
	EXPECT_TRUE(rec_sample_is_erased(s));
}

static void sample_nan_encodes_zero(void)
{
	const float a[3] = {NAN, 1.0f, -NAN}, g[3] = {0.0f, NAN, 2.0f};
	uint8_t s[12];

	rec_encode_sample(s, a, g);
	EXPECT_TRUE(s[0] == 0 && s[1] == 0);       /* NaN -> 0 */
	EXPECT_TRUE(s[2] == 100 && s[3] == 0);     /* neighbours unaffected */
	EXPECT_TRUE(s[4] == 0 && s[5] == 0);
	EXPECT_TRUE(s[8] == 0 && s[9] == 0);
	EXPECT_TRUE(s[10] == 0xD0 && s[11] == 0x07); /* 2000 */
}

static void sample_decode_inverts_encode(void)
{
	const float a[3] = {9.81f, -0.5f, 0.0f}, g[3] = {1.234f, -2.0f, 0.001f};
	float a2[3], g2[3];
	uint8_t s[12];

	rec_encode_sample(s, a, g);
	rec_decode_sample(s, a2, g2);
	for (int i = 0; i < 3; i++) {
		EXPECT_TRUE(fabsf(a2[i] - a[i]) < 0.005f);
		EXPECT_TRUE(fabsf(g2[i] - g[i]) < 0.0005f);
	}
	s[0] = 0x00, s[1] = 0x80; /* -32768: the sign comes back */
	rec_decode_sample(s, a2, g2);
	EXPECT_TRUE(fabsf(a2[0] + 327.68f) < 0.005f);
}

static void line_bytes_follow_mtu(void)
{
	EXPECT_TRUE(rec_line_data_bytes(0) == 192);
	EXPECT_TRUE(rec_line_data_bytes(247) == 162);
	EXPECT_TRUE(rec_line_data_bytes(185) == 114);
	EXPECT_TRUE(rec_line_data_bytes(23) == 48);
}

static void data_line_format(void)
{
	char b[64];

	rec_format_data_line(b, sizeof b, 4096, (const uint8_t *)"abc", 3);
	EXPECT_STR(b, "rec data 4096 YWJj 352441c2");
	rec_format_data_line(b, sizeof b, 0, (const uint8_t *)"ab", 2);
	EXPECT_STR(b, "rec data 0 YWI= 9e83486d");
	rec_format_live_line(b, sizeof b, 1234, (const uint8_t *)"abc", 3);
	EXPECT_STR(b, "rec live 1234 YWJj 352441c2");
}

static void status_lines(void)
{
	char b[128];
	struct rec_status s = {.state = REC_IDLE};

	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: idle, 0 samples");
	s = (struct rec_status){.state = REC_RECORDING, .samples = 1234, .duration_ms = 11870};
	rec_format_status(b, sizeof b, &s, "2M, MTU 247, 15 ms");
	EXPECT_STR(b, "rec: recording, 1234 samples, 11.9 s, link 2M, MTU 247, 15 ms");
	s.max_samples = 1392634;
	s.dropped = 2;
	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: recording, 1234 samples, 11.9 s, max 1392634 samples, dropped 2");
	s = (struct rec_status){.state = REC_STORED, .samples = 8632, .rate_hz = 104, .duration_ms = 83000};
	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored, 8632 samples, 104 Hz, 83.0 s, downloaded no");
	s = (struct rec_status){.state = REC_INCOMPLETE, .samples = 812, .rate_hz = 104};
	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored (incomplete), 812 samples, 104 Hz");
}

static void status_shows_dropped(void)
{
	char b[128];
	const struct rec_status s = {.state = REC_STORED, .samples = 100, .rate_hz = 52,
				     .duration_ms = 1900, .dropped = 3, .downloaded = true};

	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored, 100 samples, 52 Hz, 1.9 s, downloaded yes, dropped 3");
}

static void clock_lines(void)
{
	char b[48];

	clock_format(b, sizeof b, 1767000000);
	EXPECT_STR(b, "clock 1767000000");
	clock_format(b, sizeof b, -1);
	EXPECT_STR(b, "clock unset");
}

static void clock_parses_unix_seconds(void)
{
	int64_t s = -5;

	EXPECT_TRUE(clock_parse("1767000000", &s) && s == 1767000000);
	EXPECT_TRUE(clock_parse("1700000000", &s) && s == 1700000000);
	EXPECT_TRUE(clock_parse("4102444800", &s) && s == 4102444800LL); /* past 32 bits */
	s = -5;
	EXPECT_TRUE(!clock_parse("12", &s));
	EXPECT_TRUE(!clock_parse("1699999999", &s));
	EXPECT_TRUE(!clock_parse("", &s));
	EXPECT_TRUE(!clock_parse("-1767000000", &s));
	EXPECT_TRUE(!clock_parse("1767000000.5", &s));
	EXPECT_TRUE(!clock_parse("1767000000x", &s));
	EXPECT_TRUE(!clock_parse("99999999999999999999", &s));
	EXPECT_TRUE(s == -5);
}

static void temp_lines(void)
{
	char b[64];

	temp_format(b, sizeof b, 24.1f, 25.0f);
	EXPECT_STR(b, "temp imu 24.1 C, chip 25.0 C");
	temp_format(b, sizeof b, NAN, 25.0f);
	EXPECT_STR(b, "temp imu ? C, chip 25.0 C");
	temp_format(b, sizeof b, 24.1f, NAN);
	EXPECT_STR(b, "temp imu 24.1 C, chip ? C");
	temp_format(b, sizeof b, -0.04f, -0.06f);
	EXPECT_STR(b, "temp imu 0.0 C, chip -0.1 C");
	temp_format(b, sizeof b, -12.34f, 9.96f);
	EXPECT_STR(b, "temp imu -12.3 C, chip 10.0 C");
}

static void damaged_status_line(void)
{
	char b[128];
	const struct rec_status s = {.state = REC_DAMAGED, .rate_hz = 104};

	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored (incomplete), 0 samples, 104 Hz, damaged, erase needed");
}

static void pool_parses_5_to_100_one_decimal(void)
{
	float m = -1;

	EXPECT_TRUE(swim_pool_parse("50", &m) && m == 50.0f);
	EXPECT_TRUE(swim_pool_parse("25.0", &m) && m == 25.0f);
	EXPECT_TRUE(swim_pool_parse("33.3", &m) && fabsf(m - 33.3f) < 1e-4f);
	EXPECT_TRUE(swim_pool_parse("5", &m) && m == 5.0f);
	EXPECT_TRUE(swim_pool_parse("100", &m) && m == 100.0f);
	m = -1;
	EXPECT_TRUE(!swim_pool_parse("4.9", &m));
	EXPECT_TRUE(!swim_pool_parse("100.1", &m));
	EXPECT_TRUE(!swim_pool_parse("33.33", &m));
	EXPECT_TRUE(!swim_pool_parse("25.", &m));
	EXPECT_TRUE(!swim_pool_parse(".5", &m));
	EXPECT_TRUE(!swim_pool_parse("-25", &m));
	EXPECT_TRUE(!swim_pool_parse("25m", &m));
	EXPECT_TRUE(!swim_pool_parse("", &m));
	EXPECT_TRUE(!swim_pool_parse("0050000000000000000025", &m));
	EXPECT_TRUE(m == -1); /* untouched on failure */
}

static void pool_line_matches_the_report(void)
{
	char b[40];

	swim_pool_format(b, sizeof b, 50.0f);
	EXPECT_STR(b, "swim pool 50 m");
	swim_pool_format(b, sizeof b, 33.3f);
	EXPECT_STR(b, "swim pool 33.3 m");
	swim_pool_format(b, sizeof b, 0.0f);
	EXPECT_STR(b, "swim pool unset");
}

static void rest_parses_10_to_25_one_decimal(void)
{
	float s = -1;

	EXPECT_TRUE(swim_rest_parse("15", &s) && s == 15.0f);
	EXPECT_TRUE(swim_rest_parse("20.5", &s) && s == 20.5f);
	EXPECT_TRUE(swim_rest_parse("10", &s) && s == 10.0f);
	EXPECT_TRUE(swim_rest_parse("25.0", &s) && s == 25.0f);
	s = -1;
	EXPECT_TRUE(!swim_rest_parse("9.9", &s));
	EXPECT_TRUE(!swim_rest_parse("25.1", &s));
	EXPECT_TRUE(!swim_rest_parse("60", &s));
	EXPECT_TRUE(!swim_rest_parse("15.55", &s));
	EXPECT_TRUE(!swim_rest_parse("15.", &s));
	EXPECT_TRUE(!swim_rest_parse("-15", &s));
	EXPECT_TRUE(!swim_rest_parse("15s", &s));
	EXPECT_TRUE(!swim_rest_parse("default", &s));
	EXPECT_TRUE(!swim_rest_parse("", &s));
	EXPECT_TRUE(s == -1); /* untouched on failure */
}

static void rest_line(void)
{
	char b[40];

	swim_rest_format(b, sizeof b, SWIM_REST_DEFAULT_S);
	EXPECT_STR(b, "swim rest 15 s");
	swim_rest_format(b, sizeof b, 20.5f);
	EXPECT_STR(b, "swim rest 20.5 s");
}

static void clock_factor_from_a_long_recording_only(void)
{
	/* 7D74: 106.33 Hz real at 104 nominal over 10 min */
	float f = swim_clock_factor(63798, 600000, 104);

	EXPECT_TRUE(fabsf(f - 1.0224f) < 0.0005f);
	EXPECT_TRUE(swim_clock_factor(6240, 59999, 104) == 0.0f);  /* under 60 s */
	EXPECT_TRUE(swim_clock_factor(3120, 60000, 52) == 1.0f);
	EXPECT_TRUE(swim_clock_factor(5000, 60000, 104) == 0.0f);  /* 0.80: implausible */
	EXPECT_TRUE(swim_clock_factor(7000, 60000, 104) == 0.0f);  /* 1.12 */
	EXPECT_TRUE(swim_clock_factor(6240, 60000, 0) == 0.0f);
	EXPECT_TRUE(swim_clock_valid(1.0f) && swim_clock_valid(0.9f) && swim_clock_valid(1.1f));
	EXPECT_TRUE(!swim_clock_valid(0.0f) && !swim_clock_valid(1.2f) && !swim_clock_valid(NAN));
}

static void label_is_trimmed_and_kept_byte_for_byte(void)
{
	char b[LABEL_MAX + 1];

	EXPECT_TRUE(label_text_clean(b, sizeof b, "  left wrist  ") == 10);
	EXPECT_STR(b, "left wrist");
	EXPECT_TRUE(label_text_clean(b, sizeof b, "左手腕") == 9);
	EXPECT_STR(b, "左手腕");
	EXPECT_TRUE(label_text_clean(b, sizeof b, "   ") == 0);
	EXPECT_STR(b, "");
}

static void label_takes_40_bytes_and_no_control_characters(void)
{
	char b[LABEL_MAX + 1] = "kept";
	char in[64];

	memset(in, 'a', 41);
	in[41] = '\0';
	EXPECT_TRUE(label_text_clean(b, sizeof b, in) == -1);
	EXPECT_TRUE(label_text_clean(b, sizeof b, "a\tb") == -1);
	EXPECT_TRUE(label_text_clean(b, sizeof b, "\ta") == -1);
	EXPECT_TRUE(label_text_clean(b, sizeof b, "a\x7f") == -1);
	EXPECT_TRUE(label_text_clean(b, 4, "abcd") == -1); /* no room for the NUL */
	EXPECT_STR(b, "kept");
	in[40] = '\0';
	EXPECT_TRUE(label_text_clean(b, sizeof b, in) == 40);
	EXPECT_STR(b, in);
}

/* ---- report store, over a RAM flash: 0xFF erased, writes clear bits only, and a power cut
 * after a set number of units (one per byte written, two per erase; a cut erase leaves half
 * the sector erased). */

static uint8_t ff_mem[REPORT_MAX_SECTORS * REPORT_SECTOR_SIZE];
static long ff_budget = -1; /* units left before the cut; -1: no cut */
static long ff_used;	    /* units used since ff_reset */
static bool ff_stuck;	    /* writes report success but change nothing */
static int ff_write_err;    /* every write fails with this, changing nothing */
static bool ff_fail_zero;   /* writes of all-zero bytes fail, changing nothing */
static int ff_erase_err;    /* every erase fails with this, changing nothing */
static long ff_read_bytes;  /* bytes read, counted from where a test zeroes it */

static int ff_read(void *ctx, uint32_t off, void *buf, size_t len)
{
	(void)ctx;
	if (off + len > sizeof ff_mem) {
		return -EINVAL;
	}
	memcpy(buf, ff_mem + off, len);
	ff_read_bytes += (long)len;
	return 0;
}

static int ff_write(void *ctx, uint32_t off, const void *buf, size_t len)
{
	const uint8_t *b = buf;

	(void)ctx;
	if (off + len > sizeof ff_mem) {
		return -EINVAL;
	}
	if (ff_stuck) {
		return 0;
	}
	if (ff_write_err) {
		return ff_write_err;
	}
	if (ff_fail_zero) {
		size_t z = 0;

		while (z < len && b[z] == 0) {
			z++;
		}
		if (z == len) {
			return -EIO;
		}
	}
	for (size_t i = 0; i < len; i++) {
		if (ff_budget == 0) {
			return -EIO;
		}
		ff_mem[off + i] &= b[i];
		ff_used++;
		if (ff_budget > 0) {
			ff_budget--;
		}
	}
	return 0;
}

static int ff_erase(void *ctx, uint32_t sector)
{
	uint8_t *p = ff_mem + (size_t)sector * REPORT_SECTOR_SIZE;

	(void)ctx;
	if (ff_erase_err) {
		return ff_erase_err;
	}
	if (ff_budget == 0) {
		return -EIO;
	}
	if (ff_budget == 1) {
		memset(p + REPORT_SECTOR_SIZE / 2, 0xFF, REPORT_SECTOR_SIZE / 2);
		ff_budget = 0;
		ff_used++;
		return -EIO;
	}
	memset(p, 0xFF, REPORT_SECTOR_SIZE);
	ff_used += 2;
	if (ff_budget > 0) {
		ff_budget -= 2;
	}
	return 0;
}

static struct report_flash ff = {ff_read, ff_write, ff_erase, NULL, REPORT_MAX_SECTORS};
static struct report_store rs;

static void ff_reset(uint16_t sectors)
{
	memset(ff_mem, 0xFF, sizeof ff_mem);
	ff.sectors = sectors;
	ff_budget = -1;
	ff_used = 0;
	ff_stuck = ff_fail_zero = false;
	ff_write_err = ff_erase_err = 0;
}

/* Power back on: no cut, mount again. */
static int ff_remount(void)
{
	ff_budget = -1;
	return report_store_mount(&rs, &ff);
}

static struct swim_length mk_len(int i)
{
	struct swim_length l = {0};

	l.set = (uint16_t)(1 + i / 10);
	l.start = 10.0f * i + 0.25f;
	l.end = 10.0f * i + 8.5f;
	l.cycles = (uint16_t)(20 + i);
	l.full = i % 3 != 0;
	l.stops = (uint8_t)(i % 2);
	l.stroke = SWIM_STROKE_FREE;
	l.breaths = (int16_t)(i % 5 - 1);
	l.final_at = l.end + 20.0f;
	return l;
}

static bool len_eq(const struct swim_length *a, const struct swim_length *b)
{
	return a->set == b->set && a->start == b->start && a->end == b->end &&
	       a->cycles == b->cycles && a->full == b->full && a->stops == b->stops &&
	       a->stroke == b->stroke && a->breaths == b->breaths && a->final_at == b->final_at;
}

static int begin50(void)
{
	struct report_meta m = {0};

	m.start_unix = 1767000000;
	m.pool_m = 50.0f;
	m.rest_s = 15.0f;
	m.rate_hz = 104.5f;
	m.clock_f = 1.0048f;
	return report_store_begin(&rs, &m);
}

/* Lengths collected by report_store_lengths. */
static struct swim_length got[600];
static int got_n;
static bool got_in_order;

static int collect(int i, const struct swim_length *l, void *ctx)
{
	(void)ctx;
	if (i != got_n) {
		got_in_order = false;
	}
	if (got_n < (int)(sizeof got / sizeof got[0])) {
		got[got_n++] = *l;
	}
	return 0;
}

static int read_lengths(uint32_t number, enum swim_pos *pos)
{
	got_n = 0;
	got_in_order = true;
	return report_store_lengths(&rs, number, pos, collect, NULL);
}

static int list_n;
static struct report_meta list_last;

static int count_list(const struct report_meta *m, void *ctx)
{
	(void)ctx;
	list_n++;
	list_last = *m;
	return 0;
}

static int list_count(void)
{
	list_n = 0;
	EXPECT_TRUE(report_store_list(&rs, count_list, NULL) == list_n);
	return list_n;
}

/* A finished report with n wrist lengths (one sector for n up to 125). */
static int quick_report(int n)
{
	int num = begin50();

	for (int i = 0; i < n; i++) {
		report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	}
	report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
	return num;
}

/* Fails if the store kept fewer, reordered or changed lengths, mixed the methods, lost the
 * header fields, or summarised temperatures wrongly. */
static void report_round_trip(void)
{
	struct report_meta m;
	struct report_temps t;
	enum swim_pos pos;

	ff_reset(REPORT_MAX_SECTORS);
	EXPECT_TRUE(report_store_mount(&rs, &ff) == 0);
	EXPECT_TRUE(begin50() == 1);
	for (int i = 0; i < 3; i++) {
		struct swim_length l = mk_len(i);

		EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &l) == 0);
	}
	EXPECT_TRUE(report_store_add_temp(&rs, 0, 20.0f, 25.0f) == 0);
	EXPECT_TRUE(report_store_add_temp(&rs, 0, 21.0f, NAN) == 0);
	EXPECT_TRUE(report_store_add_temp(&rs, 0, 22.0f, 26.0f) == 0);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 7, false) == 0);

	for (int pass = 0; pass < 2; pass++) { /* before and after a reboot */
		EXPECT_TRUE(list_count() == 1);
		m = list_last;
		EXPECT_TRUE(m.number == 1 && m.start_unix == 1767000000);
		EXPECT_TRUE(m.pool_m == 50.0f && m.rest_s == 15.0f && m.rate_hz == 104.5f &&
			    m.clock_f == 1.0048f);
		EXPECT_TRUE(m.status == REPORT_COMPLETE && m.pos == SWIM_POS_WRIST);
		EXPECT_TRUE(m.lengths == 3 && m.full == 2); /* 3 x 50 m = 150 m */
		EXPECT_TRUE(m.dropped == 7 && !m.truncated);
		EXPECT_TRUE(read_lengths(1, &pos) == 3 && pos == SWIM_POS_WRIST && got_in_order);
		for (int i = 0; i < 3; i++) {
			struct swim_length l = mk_len(i);

			EXPECT_TRUE(len_eq(&got[i], &l));
		}
		EXPECT_TRUE(report_store_temps(&rs, 1, &t) == 0);
		EXPECT_TRUE(t.imu.start == 20.0f && t.imu.end == 22.0f && t.imu.count == 3);
		EXPECT_TRUE(fabsf(t.imu.median - 21.0f) < 1e-4f);
		EXPECT_TRUE(t.chip.start == 25.0f && t.chip.end == 26.0f && t.chip.count == 2);
		EXPECT_TRUE(fabsf(t.chip.median - 25.5f) < 1e-4f);
		EXPECT_TRUE(ff_remount() == 0);
	}
	EXPECT_TRUE(report_store_temps(&rs, 2, &t) == -ENOENT);
	EXPECT_TRUE(report_store_meta(&rs, 2, &m) == -ENOENT);
}

/* Fails if report_store_lengths returns the other method's lengths, or both. */
static void report_both_methods_until_settled(void)
{
	enum swim_pos pos;
	struct report_meta m;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	for (int i = 0; i < 3; i++) {
		struct swim_length w = mk_len(i), h = mk_len(100 + i);

		EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &w) == 0);
		EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_HEAD, &h) == 0);
	}
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){0}) == 0);
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_UNKNOWN, &(struct swim_length){0}) ==
		    -EINVAL);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_HEAD, 0, true) == 0);
	EXPECT_TRUE(read_lengths(1, &pos) == 3 && pos == SWIM_POS_HEAD);
	for (int i = 0; i < 3; i++) {
		struct swim_length h = mk_len(100 + i);

		EXPECT_TRUE(len_eq(&got[i], &h));
	}
	EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
	EXPECT_TRUE(m.lengths == 3 && m.pos == SWIM_POS_HEAD && m.truncated);
}

/* Fails if a report finished with the position unknown is erased, or yields lengths. */
static void report_unknown_position_kept(void)
{
	enum swim_pos pos = SWIM_POS_WRIST;
	struct report_meta m;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	report_store_add_length(&rs, SWIM_POS_HEAD, &(struct swim_length){.set = 1});
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_UNKNOWN, 0, false) == 0);
	EXPECT_TRUE(list_count() == 1);
	EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
	EXPECT_TRUE(m.status == REPORT_COMPLETE && m.pos == SWIM_POS_UNKNOWN && m.lengths == 0);
	EXPECT_TRUE(read_lengths(1, &pos) == 0 && pos == SWIM_POS_UNKNOWN);
}

/* Fails if a half-written length is read back, hides the ones before it, or the report is
 * not marked incomplete after the power loss. */
static void report_power_cut_append(void)
{
	for (long cut = 0; cut < 32; cut++) {
		enum swim_pos pos;

		ff_reset(REPORT_MAX_SECTORS);
		report_store_mount(&rs, &ff);
		begin50();
		report_store_set_position(&rs, SWIM_POS_WRIST);
		for (int i = 0; i < 2; i++) {
			struct swim_length l = mk_len(i);

			report_store_add_length(&rs, SWIM_POS_WRIST, &l);
		}
		ff_budget = cut;
		struct swim_length l3 = mk_len(2);

		report_store_add_length(&rs, SWIM_POS_WRIST, &l3);
		EXPECT_TRUE(ff_remount() == 0);
		EXPECT_TRUE(list_count() == 1);
		EXPECT_TRUE(list_last.status == REPORT_INCOMPLETE && list_last.lengths == 2);
		EXPECT_TRUE(read_lengths(1, &pos) == 2 && pos == SWIM_POS_WRIST);
		struct swim_length l1 = mk_len(1);

		EXPECT_TRUE(len_eq(&got[1], &l1));
	}
}

/* Fails if a cut pool correction can leave a value that is neither the old nor the new one,
 * or if a torn record blocks the next correction. */
static void report_power_cut_pool(void)
{
	for (long cut = 0; cut <= 40; cut++) {
		struct report_meta m;

		ff_reset(REPORT_MAX_SECTORS);
		report_store_mount(&rs, &ff);
		quick_report(2);
		ff_budget = cut;
		report_store_set_pool(&rs, 1, 25.0f);
		EXPECT_TRUE(ff_remount() == 0);
		EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
		EXPECT_TRUE(m.pool_m == 50.0f || m.pool_m == 25.0f);
		if (cut >= 32) {
			EXPECT_TRUE(m.pool_m == 25.0f);
		}
		EXPECT_TRUE(report_store_set_pool(&rs, 1, 0.0f) == 0);
		EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0 && m.pool_m == 0.0f);
		EXPECT_TRUE(m.status == REPORT_COMPLETE && m.lengths == 2);
	}
	EXPECT_TRUE(report_store_set_pool(&rs, 9, 25.0f) == -ENOENT);
	EXPECT_TRUE(report_store_set_pool(&rs, 1, -1.0f) == -EINVAL);
}

/* Fails if a cut delete can leave part of a report (a two-sector one here), touch another
 * report, or let the deleted number be handed out again. */
static void report_power_cut_delete(void)
{
	bool seen_kept = false, seen_gone = false;

	for (long cut = 0; cut <= 120; cut++) {
		enum swim_pos pos;
		struct report_meta m;
		int r;

		ff_reset(REPORT_MAX_SECTORS);
		report_store_mount(&rs, &ff);
		quick_report(1);
		begin50();
		for (int i = 0; i < 200; i++) {
			struct swim_length l = mk_len(i);

			report_store_add_length(&rs, SWIM_POS_WRIST, &l);
		}
		report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
		ff_budget = cut;
		report_store_delete(&rs, 2);
		EXPECT_TRUE(ff_remount() == 0);
		r = report_store_meta(&rs, 2, &m);
		if (r == 0) {
			seen_kept = true;
			EXPECT_TRUE(m.status == REPORT_COMPLETE && m.lengths == 200);
			EXPECT_TRUE(read_lengths(2, &pos) == 200);
			struct swim_length l = mk_len(199);

			EXPECT_TRUE(len_eq(&got[199], &l));
			EXPECT_TRUE(report_store_free(&rs) == REPORT_MAX_SECTORS - 4);
		} else {
			seen_gone = true;
			EXPECT_TRUE(r == -ENOENT);
			EXPECT_TRUE(report_store_free(&rs) == REPORT_MAX_SECTORS - 2);
		}
		EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0 && m.lengths == 1);
		EXPECT_TRUE(begin50() == 3);
	}
	EXPECT_TRUE(seen_kept && seen_gone);
}

/* Fails if a report with no length is kept, its sectors are not freed, or an unfinished one
 * with no length survives a reboot. */
static void report_zero_lengths_erased(void)
{
	int free0;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	free0 = report_store_free(&rs);
	EXPECT_TRUE(free0 == REPORT_MAX_SECTORS - 1); /* one sector keeps the number floor */
	begin50();
	report_store_add_temp(&rs, 0, 20.0f, 21.0f);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 0, false) == 0);
	EXPECT_TRUE(list_count() == 0 && report_store_free(&rs) == free0);
	EXPECT_TRUE(ff_remount() == 0 && list_count() == 0);
	begin50(); /* the power goes before the first length */
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(list_count() == 0 && report_store_free(&rs) == free0);
}

/* Fails if a full area overwrites or drops a report, or begin does not refuse. */
static void report_full_keeps_all(void)
{
	int n = 0;
	enum swim_pos pos;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	while (n < REPORT_MAX_SECTORS && quick_report(1) > 0) {
		n++;
	}
	EXPECT_TRUE(n == REPORT_MAX_SECTORS - 1);
	EXPECT_TRUE(report_store_free(&rs) == 0);
	EXPECT_TRUE(begin50() == -ENOSPC);
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){0}) ==
		    -EINVAL);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(list_count() == n && list_last.number == (uint32_t)n);
	EXPECT_TRUE(read_lengths(1, &pos) == 1 && read_lengths((uint32_t)n, &pos) == 1);
	/* Deleting the newest in a full area still keeps its number used. */
	EXPECT_TRUE(report_store_delete(&rs, (uint32_t)n) == 0);
	EXPECT_TRUE(begin50() == n + 1);
}

/* Fails if a report cannot continue into further sectors, reads them out of order, or a report
 * that runs out of space is lost or left without its position. */
static void report_long_swim_spans_sectors(void)
{
	enum swim_pos pos;
	struct report_meta m;
	struct report_temps t;
	int k = -1, num;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	for (int i = 0; i < 450; i++) {
		struct swim_length l = mk_len(i);

		EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &l) == 0);
		if (i % 15 == 0 && i < 900) {
			report_store_add_temp(&rs, 0, 20.0f + i / 100.0f, 30.0f);
			report_store_add_temp(&rs, 0, 20.0f + i / 100.0f, 30.0f);
		}
	}
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 0, false) == 0);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(read_lengths(1, &pos) == 450 && got_in_order);
	for (int i = 0; i < 450; i++) {
		struct swim_length l = mk_len(i);

		if (!len_eq(&got[i], &l)) {
			printf("FAIL length %d differs\n", i);
			failures++;
			break;
		}
	}
	EXPECT_TRUE(report_store_temps(&rs, 1, &t) == 0 && t.imu.count == 60);
	EXPECT_TRUE(t.imu.start == 20.0f && t.imu.end == 20.0f + 435 / 100.0f);
	EXPECT_TRUE(report_store_free(&rs) == REPORT_MAX_SECTORS - 1 - 5);

	/* Only one sector left: the report closes as incomplete when it fills. */
	while (report_store_free(&rs) > 1) {
		quick_report(1);
	}
	num = begin50();
	for (int i = 0; i < 200; i++) {
		struct swim_length l = mk_len(i);
		int r = report_store_add_length(&rs, SWIM_POS_WRIST, &l);

		if (r != 0) {
			EXPECT_TRUE(r == -ENOSPC);
			if (k < 0) {
				k = i;
			}
		}
	}
	EXPECT_TRUE(k == 125); /* 127 record slots, one kept for the end */
	EXPECT_TRUE(report_store_add_temp(&rs, 0, 20.0f, 20.0f) == -ENOSPC);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 3, false) == -ENOSPC);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(report_store_meta(&rs, (uint32_t)num, &m) == 0);
	EXPECT_TRUE(m.status == REPORT_INCOMPLETE && m.pos == SWIM_POS_WRIST && m.lengths == 125);
	EXPECT_TRUE(m.dropped == 3);
	EXPECT_TRUE(read_lengths((uint32_t)num, &pos) == 125);
}

/* Readings collected by report_store_readings. */
static struct {
	int i;
	uint32_t t_ds;
	float imu, chip;
} rd[600];
static int rd_n;
static bool rd_in_order;
static int rd_stop_at = -1; /* return 99 at this index; -1: never */

static int collect_reading(int i, uint32_t t_ds, float imu, float chip, void *ctx)
{
	(void)ctx;
	if (i != rd_n) {
		rd_in_order = false;
	}
	if (i == rd_stop_at) {
		return 99;
	}
	if (rd_n < (int)(sizeof rd / sizeof rd[0])) {
		rd[rd_n].i = i;
		rd[rd_n].t_ds = t_ds;
		rd[rd_n].imu = imu;
		rd[rd_n].chip = chip;
		rd_n++;
	}
	return 0;
}

static int read_readings(uint32_t number)
{
	rd_n = 0;
	rd_in_order = true;
	return report_store_readings(&rs, number, collect_reading, NULL);
}

/* Fails if a reading's time or a failed sensor's NAN is lost, the readings come out of order,
 * a stop from the callback is not returned, or the summary no longer reads timed records. */
static void report_timed_temps_round_trip(void)
{
	struct report_temps t;
	struct swim_length l = mk_len(0);

	ff_reset(REPORT_MAX_SECTORS);
	EXPECT_TRUE(report_store_mount(&rs, &ff) == 0);
	EXPECT_TRUE(begin50() == 1);
	EXPECT_TRUE(report_store_add_temp(&rs, 0, 25.0f, 34.2f) == 0);
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &l) == 0);
	EXPECT_TRUE(report_store_add_temp(&rs, 301, NAN, 34.0f) == 0);
	EXPECT_TRUE(report_store_add_temp(&rs, 39007, 21.5f, NAN) == 0);
	for (int pass = 0; pass < 3; pass++) { /* in progress, finished, after a reboot */
		EXPECT_TRUE(read_readings(1) == 3 && rd_n == 3 && rd_in_order);
		EXPECT_TRUE(rd[0].t_ds == 0 && rd[0].imu == 25.0f && rd[0].chip == 34.2f);
		EXPECT_TRUE(rd[1].t_ds == 301 && isnan(rd[1].imu) && rd[1].chip == 34.0f);
		EXPECT_TRUE(rd[2].t_ds == 39007 && rd[2].imu == 21.5f && isnan(rd[2].chip));
		EXPECT_TRUE(report_store_temps(&rs, 1, &t) == 0);
		EXPECT_TRUE(t.imu.count == 2 && t.imu.start == 25.0f && t.imu.end == 21.5f);
		EXPECT_TRUE(t.chip.count == 2 && t.chip.start == 34.2f && t.chip.end == 34.0f);
		if (pass == 0) {
			EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 0, false) == 0);
		} else if (pass == 1) {
			EXPECT_TRUE(ff_remount() == 0);
		}
	}
	rd_stop_at = 1;
	EXPECT_TRUE(read_readings(1) == 99 && rd_n == 1);
	rd_stop_at = -1;
	EXPECT_TRUE(read_readings(2) == -ENOENT);
}

/* Rewrites every temperature record on the flash as the firmware before timed readings wrote
 * it: type, IMU and chip floats, the rest erased, then the CRC. */
static int make_temps_untimed(void)
{
	int n = 0;

	for (size_t off = 0; off < sizeof ff_mem; off += 32) {
		uint8_t *r = ff_mem + off;
		uint32_t crc = (uint32_t)r[28] | (uint32_t)r[29] << 8 | (uint32_t)r[30] << 16 |
			       (uint32_t)r[31] << 24;

		if (r[0] != 0x04 || crc != rec_crc32(r, 28)) {
			continue;
		}
		memset(r + 9, 0xFF, 28 - 9);
		crc = rec_crc32(r, 28);
		for (int k = 0; k < 4; k++) {
			r[28 + k] = (uint8_t)(crc >> (8 * k));
		}
		n++;
	}
	return n;
}

/* Fails if a report saved before readings had a time does not read as one a minute, from 0. */
static void report_old_temps_read_at_60s(void)
{
	struct report_temps t;
	struct swim_length l = mk_len(0);

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	report_store_add_temp(&rs, 5, 25.0f, 30.0f);
	report_store_add_length(&rs, SWIM_POS_WRIST, &l);
	report_store_add_temp(&rs, 305, NAN, 29.0f);
	report_store_add_temp(&rs, 605, 22.0f, 28.0f);
	report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
	EXPECT_TRUE(make_temps_untimed() == 3);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(read_readings(1) == 3 && rd_in_order);
	EXPECT_TRUE(rd[0].t_ds == 0 && rd[1].t_ds == 600 && rd[2].t_ds == 1200);
	EXPECT_TRUE(rd[0].imu == 25.0f && isnan(rd[1].imu) && rd[2].imu == 22.0f);
	EXPECT_TRUE(rd[0].chip == 30.0f && rd[1].chip == 29.0f && rd[2].chip == 28.0f);
	EXPECT_TRUE(report_store_temps(&rs, 1, &t) == 0);
	EXPECT_TRUE(t.imu.count == 2 && t.imu.start == 25.0f && t.imu.end == 22.0f);
	EXPECT_TRUE(t.chip.count == 3 && fabsf(t.chip.median - 29.0f) < 1e-4f);
}

/* Fails if a reading past REPORT_MAX_TEMPS is kept or closes the report, or the summary and the
 * readings miss any of the 512. */
static void report_temps_stop_at_512(void)
{
	struct report_meta m;
	struct report_temps t;
	struct swim_length l0 = mk_len(0), l1 = mk_len(1);

	EXPECT_TRUE(REPORT_MAX_TEMPS == 512);
	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &l0) == 0);
	for (int i = 0; i < 512; i++) {
		if (report_store_add_temp(&rs, (uint32_t)i * 300, 20.0f + (i % 10) / 10.0f,
					  30.0f) != 0) {
			printf("FAIL reading %d refused\n", i);
			failures++;
			break;
		}
	}
	EXPECT_TRUE(report_store_add_temp(&rs, 512 * 300, 20.0f, 30.0f) == -ENOSPC);
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &l1) == 0);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 0, false) == 0);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
	EXPECT_TRUE(m.status == REPORT_COMPLETE && m.lengths == 2);
	EXPECT_TRUE(read_readings(1) == 512 && rd_in_order);
	EXPECT_TRUE(rd[511].t_ds == 511 * 300 && rd[511].imu == 20.0f + 1 / 10.0f);
	EXPECT_TRUE(report_store_temps(&rs, 1, &t) == 0 && t.imu.count == 512);
	EXPECT_TRUE(fabsf(t.imu.median - 20.4f) < 1e-4f && t.chip.count == 512);
}

/* Fails if a number is handed out twice: after deleting the newest, after delete all and a
 * reboot, or after a report with no length was erased. */
static void report_numbers_never_reused(void)
{
	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	EXPECT_TRUE(quick_report(1) == 1 && quick_report(1) == 2 && quick_report(1) == 3);
	EXPECT_TRUE(report_store_delete(&rs, 3) == 0);
	EXPECT_TRUE(report_store_delete(&rs, 3) == -ENOENT);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(quick_report(1) == 4);
	EXPECT_TRUE(report_store_delete_all(&rs) == 3);
	EXPECT_TRUE(list_count() == 0 && report_store_free(&rs) == REPORT_MAX_SECTORS - 1);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(quick_report(0) == 5); /* no length: erased */
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(begin50() == 6);
	/* More floor records than one sector holds. */
	for (int i = 0; i < 300; i++) {
		report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
		begin50();
	}
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(begin50() == 307);
}

/* Fails if report_store_numbers does not give every report's number, oldest first, with the one
 * being written marked, in the order report_store_list gives them, or if it reads more than the
 * sector headers (one 32-byte slot per report). */
static uint32_t num_seen[16];
static bool num_busy[16];
static int num_n;

static int collect_number(uint32_t number, bool in_progress, void *ctx)
{
	(void)ctx;
	if (num_n < 16) {
		num_seen[num_n] = number;
		num_busy[num_n] = in_progress;
	}
	num_n++;
	return 0;
}

static int stop_at_second(uint32_t number, bool in_progress, void *ctx)
{
	(void)in_progress;
	*(uint32_t *)ctx = number;
	return ++num_n == 2 ? 7 : 0;
}

static uint32_t list_seen[16];
static int list_seen_n;

static int collect_list(const struct report_meta *m, void *ctx)
{
	(void)ctx;
	if (list_seen_n < 16) {
		list_seen[list_seen_n] = m->number;
	}
	list_seen_n++;
	return 0;
}

static void report_numbers_in_age_order(void)
{
	uint32_t last = 0;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	quick_report(130); /* 1: two sectors */
	quick_report(3);   /* 2 */
	quick_report(2);   /* 3 */
	report_store_delete(&rs, 2);
	quick_report(1); /* 4 */
	begin50();	 /* 5, in progress */
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});

	num_n = 0;
	ff_read_bytes = 0;
	EXPECT_TRUE(report_store_numbers(&rs, collect_number, NULL) == 4);
	EXPECT_TRUE(ff_read_bytes <= 4 * 32);
	EXPECT_TRUE(num_n == 4 && num_seen[0] == 1 && num_seen[1] == 3 && num_seen[2] == 4 &&
		    num_seen[3] == 5);
	EXPECT_TRUE(!num_busy[0] && !num_busy[1] && !num_busy[2] && num_busy[3]);

	list_seen_n = 0;
	EXPECT_TRUE(report_store_list(&rs, collect_list, NULL) == num_n);
	for (int i = 0; i < num_n && i < list_seen_n; i++) {
		EXPECT_TRUE(list_seen[i] == num_seen[i]);
	}

	num_n = 0; /* a non-zero return stops and is returned */
	EXPECT_TRUE(report_store_numbers(&rs, stop_at_second, &last) == 7 && last == 3);

	report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
	num_n = 0;
	EXPECT_TRUE(report_store_numbers(&rs, collect_number, NULL) == 4 && !num_busy[3]);
	EXPECT_TRUE(ff_remount() == 0);
	num_n = 0;
	EXPECT_TRUE(report_store_numbers(&rs, collect_number, NULL) == 4 && num_seen[0] == 1 &&
		    num_seen[3] == 5);
	report_store_delete_all(&rs);
	num_n = 0;
	EXPECT_TRUE(report_store_numbers(&rs, collect_number, NULL) == 0 && num_n == 0);
}

/* Fails if the report being written can be deleted, corrected, or a second one begun. */
/* Fails if a `delete all` deletes a report at or above the mark it took when it began (a swim
 * that was being written, or begun and finished, while it erased the others), deletes the one
 * being written, or leaves an older finished one. */
static void report_delete_all_keeps_reports_after_its_mark(void)
{
	uint32_t mark;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	quick_report(1); /* 1 */
	quick_report(1); /* 2 */
	EXPECT_TRUE(begin50() == 3); /* being written when delete all begins */
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	mark = report_store_mark(&rs);
	EXPECT_TRUE(mark == 3);
	EXPECT_TRUE(report_store_delete_oldest_below(&rs, mark) == 1);
	report_store_finish(&rs, SWIM_POS_WRIST, 0, false); /* 3 finishes meanwhile */
	EXPECT_TRUE(report_store_delete_oldest_below(&rs, mark) == 2);
	EXPECT_TRUE(report_store_delete_oldest_below(&rs, mark) == 0);
	EXPECT_TRUE(report_store_delete_all_below(&rs, mark) == 0);
	EXPECT_TRUE(list_count() == 1 && list_last.number == 3);

	/* Nothing being written: the mark is the next number; a swim begun and finished
	 * meanwhile is kept, and the one being written is never deleted. */
	mark = report_store_mark(&rs);
	EXPECT_TRUE(mark == 4);
	EXPECT_TRUE(quick_report(1) == 4);
	EXPECT_TRUE(begin50() == 5);
	EXPECT_TRUE(report_store_delete_oldest_below(&rs, mark) == 3);
	EXPECT_TRUE(report_store_delete_oldest_below(&rs, mark) == 0);
	EXPECT_TRUE(report_store_delete_all_below(&rs, 6) == 1); /* 4, not 5 */
	EXPECT_TRUE(list_count() == 1 && list_last.status == REPORT_IN_PROGRESS);
}

static void report_delete_in_progress_refused(void)
{
	int num;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	quick_report(1);
	num = begin50();
	EXPECT_TRUE(report_store_delete(&rs, (uint32_t)num) == -EBUSY);
	EXPECT_TRUE(report_store_set_pool(&rs, (uint32_t)num, 25.0f) == -EBUSY);
	EXPECT_TRUE(begin50() == -EBUSY);
	EXPECT_TRUE(report_store_delete_all(&rs) == 1);
	EXPECT_TRUE(list_count() == 1 && list_last.status == REPORT_IN_PROGRESS);
}

/* Fails if a write the flash did not keep is taken as done: the report must stop taking
 * records (no gap) and read as incomplete. */
static void report_write_not_kept_is_an_error(void)
{
	struct report_meta m;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	ff_stuck = true;
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){0}) == -EIO);
	ff_stuck = false;
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){0}) ==
		    -ENOSPC);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 0, false) == -EIO);
	EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
	EXPECT_TRUE(m.status == REPORT_INCOMPLETE && m.lengths == 1);
}

/* Fails if a report whose analysis never settled (given up after the settle wait) reads as
 * complete, loses its position or lengths, or is kept with no length. */
static void report_unsettled_closed_incomplete(void)
{
	struct report_meta m;
	enum swim_pos pos;
	int free0;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	free0 = report_store_free(&rs);
	EXPECT_TRUE(begin50() == 1);
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	EXPECT_TRUE(report_store_set_position(&rs, SWIM_POS_WRIST) == 0);
	EXPECT_TRUE(report_store_close_incomplete(&rs, SWIM_POS_WRIST) == 0);
	for (int pass = 0; pass < 2; pass++) { /* before and after a reboot */
		EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
		EXPECT_TRUE(m.status == REPORT_INCOMPLETE && m.pos == SWIM_POS_WRIST &&
			    m.lengths == 2);
		EXPECT_TRUE(read_lengths(1, &pos) == 2 && pos == SWIM_POS_WRIST);
		EXPECT_TRUE(ff_remount() == 0);
	}
	EXPECT_TRUE(begin50() == 2); /* closed: a new report can begin */
	EXPECT_TRUE(report_store_close_incomplete(&rs, SWIM_POS_UNKNOWN) == 0); /* no length */
	EXPECT_TRUE(report_store_meta(&rs, 2, &m) == -ENOENT);
	EXPECT_TRUE(report_store_free(&rs) == free0 - 1);
	EXPECT_TRUE(report_store_close_incomplete(&rs, SWIM_POS_WRIST) == -EINVAL);
}

/* Fails if report_store_has misses a report being written or finished, or still finds one
 * deleted or erased for having no length. */
static void report_has_follows_deletes(void)
{
	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	EXPECT_TRUE(!report_store_has(&rs, 1));
	EXPECT_TRUE(begin50() == 1);
	EXPECT_TRUE(report_store_has(&rs, 1));
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
	EXPECT_TRUE(report_store_has(&rs, 1) && !report_store_has(&rs, 2));
	EXPECT_TRUE(ff_remount() == 0 && report_store_has(&rs, 1));
	EXPECT_TRUE(report_store_delete(&rs, 1) == 0);
	EXPECT_TRUE(!report_store_has(&rs, 1));
	EXPECT_TRUE(begin50() == 2);
	report_store_finish(&rs, SWIM_POS_WRIST, 0, false); /* no length: erased */
	EXPECT_TRUE(!report_store_has(&rs, 2));
	EXPECT_TRUE(!report_store_has(&rs, 0));
}

/* Fails if a report cut by a power loss takes any position but the last one the live analysis
 * settled on (here head, with more wrist lengths), shows lengths before any position was set,
 * or a repeated position is written again. */
static void report_power_cut_keeps_live_position(void)
{
	enum swim_pos pos;
	struct report_meta m;
	long used;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	EXPECT_TRUE(report_store_set_position(&rs, SWIM_POS_HEAD) == 0);
	used = ff_used;
	EXPECT_TRUE(report_store_set_position(&rs, SWIM_POS_HEAD) == 0 && ff_used == used);
	for (int i = 0; i < 3; i++) {
		struct swim_length l = mk_len(i);

		report_store_add_length(&rs, SWIM_POS_WRIST, &l);
	}
	struct swim_length h = mk_len(50);

	report_store_add_length(&rs, SWIM_POS_HEAD, &h);
	EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0 && m.pos == SWIM_POS_HEAD);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
	EXPECT_TRUE(m.status == REPORT_INCOMPLETE && m.pos == SWIM_POS_HEAD && m.lengths == 1);
	EXPECT_TRUE(read_lengths(1, &pos) == 1 && pos == SWIM_POS_HEAD && len_eq(&got[0], &h));
	EXPECT_TRUE(report_store_set_position(&rs, SWIM_POS_WRIST) == -EINVAL); /* none active */

	begin50(); /* report 2: lengths but no position yet */
	report_store_add_length(&rs, SWIM_POS_WRIST, &h);
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(report_store_meta(&rs, 2, &m) == 0);
	EXPECT_TRUE(m.status == REPORT_INCOMPLETE && m.pos == SWIM_POS_UNKNOWN && m.lengths == 0);
	EXPECT_TRUE(read_lengths(2, &pos) == 0 && pos == SWIM_POS_UNKNOWN);
}

/* Fails if a delete whose header-clearing write failed goes on to erase the report. */
static void report_delete_stops_when_clearing_fails(void)
{
	enum swim_pos pos;

	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	quick_report(1);
	quick_report(1); /* so deleting 1 needs no floor record */
	ff_fail_zero = true;
	EXPECT_TRUE(report_store_delete(&rs, 1) == -EIO);
	ff_fail_zero = false;
	EXPECT_TRUE(list_count() == 2 && read_lengths(1, &pos) == 1);
	EXPECT_TRUE(ff_remount() == 0 && list_count() == 2 && read_lengths(1, &pos) == 1);
}

/* Fails if mount reports an error because erasing a newest report with no length failed. */
static void report_mount_ignores_discard_erase_error(void)
{
	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	ff_erase_err = -EIO;
	EXPECT_TRUE(ff_remount() == 0);
	EXPECT_TRUE(list_count() == 0);
	ff_erase_err = 0;
	EXPECT_TRUE(begin50() == 2);
}

/* Fails if the error that closed a report is cut short before finish returns it. */
static void report_finish_returns_the_whole_error(void)
{
	ff_reset(REPORT_MAX_SECTORS);
	report_store_mount(&rs, &ff);
	begin50();
	report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){.set = 1});
	ff_write_err = -300;
	EXPECT_TRUE(report_store_add_length(&rs, SWIM_POS_WRIST, &(struct swim_length){0}) == -300);
	EXPECT_TRUE(report_store_finish(&rs, SWIM_POS_WRIST, 0, false) == -300);
}

/* A whole swim cut at every unit, on a small area: after the reboot there is never more than
 * the one report, its lengths are a prefix of what was written, it reads complete only when
 * every length is there, and no sector is lost. Fails if any write step (begin, append,
 * continuation, temperature, finish, pool) can leave anything else. */
static void report_power_cut_anywhere(void)
{
	const int n = 300;
	long total = 0;

	for (long cut = -1;; cut++) {
		enum swim_pos pos;
		struct report_meta m;

		ff_reset(8);
		report_store_mount(&rs, &ff);
		ff_used = 0;
		ff_budget = cut;
		begin50();
		for (int i = 0; i < n; i++) {
			struct swim_length l = mk_len(i);

			report_store_add_length(&rs, i % 2 ? SWIM_POS_HEAD : SWIM_POS_WRIST, &l);
			if (i == 0) {
				report_store_set_position(&rs, SWIM_POS_WRIST);
			}
			if (i % 20 == 0) {
				report_store_add_temp(&rs, 0, 20.0f, 21.0f);
			}
		}
		report_store_finish(&rs, SWIM_POS_WRIST, 0, false);
		report_store_set_pool(&rs, 1, 25.0f);
		if (cut < 0) {
			total = ff_used;
			continue;
		}
		if (cut > total) {
			break;
		}
		EXPECT_TRUE(ff_remount() == 0);
		int count = list_count();

		EXPECT_TRUE(count <= 1);
		if (count == 1) {
			int k;

			EXPECT_TRUE(report_store_meta(&rs, 1, &m) == 0);
			k = read_lengths(1, &pos);
			/* Cut before the position record: ? and no lengths, like the live report. */
			EXPECT_TRUE(pos == SWIM_POS_WRIST ? k >= 1 : pos == SWIM_POS_UNKNOWN && k == 0);
			for (int i = 0; i < k; i++) {
				struct swim_length l = mk_len(2 * i);

				if (!len_eq(&got[i], &l)) {
					printf("FAIL cut %ld: length %d differs\n", cut, i);
					failures++;
					break;
				}
			}
			EXPECT_TRUE(m.status != REPORT_COMPLETE || k == n / 2);
			EXPECT_TRUE(m.pool_m == 50.0f || m.pool_m == 25.0f);
		}
		EXPECT_TRUE(report_store_delete_all(&rs) == count);
		if (report_store_free(&rs) != 7) {
			printf("FAIL cut %ld: free %d\n", cut, report_store_free(&rs));
			failures++;
		}
	}
}

static void report_time_lines(void)
{
	char b[48];

	report_time_format(b, sizeof b, 1767000660); /* 2025-12-29 09:31:00 UTC */
	EXPECT_STR(b, "2025-12-29T09:31:00Z");
	report_time_format(b, sizeof b, 1798536660); /* a year on */
	EXPECT_STR(b, "2026-12-29T09:31:00Z");
	report_time_format(b, sizeof b, 0);
	EXPECT_STR(b, "1970-01-01T00:00:00Z");
	report_time_format(b, sizeof b, 951868799); /* leap day */
	EXPECT_STR(b, "2000-02-29T23:59:59Z");
	report_time_format(b, sizeof b, 4102444800LL);
	EXPECT_STR(b, "2100-01-01T00:00:00Z");
	report_time_format(b, sizeof b, -1);
	EXPECT_STR(b, "time unknown");
}

static void report_list_lines(void)
{
	char b[96];
	struct report_meta m = {.number = 7, .start_unix = 1798536660, .pool_m = 50,
				.status = REPORT_COMPLETE, .pos = SWIM_POS_WRIST, .lengths = 12,
				.full = 12};

	report_list_format(b, sizeof b, &m, 600);
	EXPECT_STR(b, "report 7: 2026-12-29T09:31:00Z, complete, 12 lengths, 600 m");
	m.status = REPORT_INCOMPLETE;
	m.start_unix = -1;
	report_list_format(b, sizeof b, &m, 612.5f);
	EXPECT_STR(b, "report 7: time unknown, incomplete, 12 lengths, 612.5 m");
	m.status = REPORT_IN_PROGRESS;
	m.pool_m = 0;
	m.number = 123;
	m.lengths = 1;
	report_list_format(b, sizeof b, &m, 0);
	EXPECT_STR(b, "report 123: time unknown, in progress, 1 lengths, pool unset");
	m.pool_m = 33.3f;
	m.lengths = 0;
	report_list_format(b, sizeof b, &m, 0);
	EXPECT_STR(b, "report 123: time unknown, in progress, 0 lengths, 0 m");

	report_end_format(b, sizeof b, 3, 241);
	EXPECT_STR(b, "report end 3 reports, 241 free");
	report_end_format(b, sizeof b, 3, 0);
	EXPECT_STR(b, "report end 3 reports, full");
	report_end_format(b, sizeof b, 0, 256);
	EXPECT_STR(b, "report end 0 reports, 256 free");
}

static void report_temp_lines(void)
{
	char b[128];
	struct report_temps t = {{27.8f, 23.6f, 24.1f, 5}, {28.4f, 24.2f, 25.0f, 5}};

	report_temp_format(b, sizeof b, &t);
	EXPECT_STR(b, "report temp imu 24.1 C (start 27.8, end 23.6), chip 25.0 C (start 28.4, "
		      "end 24.2)");
	t.imu = (struct report_temp){NAN, NAN, NAN, 0};
	t.chip.start = -0.04f;
	report_temp_format(b, sizeof b, &t);
	EXPECT_STR(b, "report temp imu ? C (start ?, end ?), chip 25.0 C (start 0.0, end 24.2)");
	t.chip = t.imu;
	report_temp_format(b, sizeof b, &t);
	EXPECT_STR(b, "report temp none");
}

static void report_reading_lines(void)
{
	char b[96];

	report_reading_format(b, sizeof b, 1, 0, 25.0f, 34.2f);
	EXPECT_STR(b, "report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C");
	report_reading_format(b, sizeof b, 2, 305, NAN, 34.0f);
	EXPECT_STR(b, "report temp 2: 30.5 s, imu ? C, chip 34.0 C");
	report_reading_format(b, sizeof b, 66, 39007, 21.46f, NAN);
	EXPECT_STR(b, "report temp 66: 3900.7 s, imu 21.5 C, chip ? C");
	report_reading_format(b, sizeof b, 3, 1200, -0.04f, NAN);
	EXPECT_STR(b, "report temp 3: 120.0 s, imu 0.0 C, chip ? C");
	report_temps_end_format(b, sizeof b, 66);
	EXPECT_STR(b, "report temps end 66");
	report_temps_end_format(b, sizeof b, 0);
	EXPECT_STR(b, "report temps end 0");
}

static void report_reply_lines(void)
{
	char b[96];

	report_pool_format(b, sizeof b, 7, 50);
	EXPECT_STR(b, "report 7 pool 50 m");
	report_pool_format(b, sizeof b, 7, 33.3f);
	EXPECT_STR(b, "report 7 pool 33.3 m");
	report_pool_format(b, sizeof b, 7, 0);
	EXPECT_STR(b, "report 7 pool unset");
	report_deleted_format(b, sizeof b, 7);
	EXPECT_STR(b, "report 7 deleted");
	report_error_format(b, sizeof b, -EBUSY, 7);
	EXPECT_STR(b, "report: error, report 7 is in progress");
	report_error_format(b, sizeof b, -ENOENT, 9);
	EXPECT_STR(b, "report: error, no report 9");
	report_error_format(b, sizeof b, -ENOSPC, 9);
	EXPECT_STR(b, "report: error, report storage full");
	report_error_format(b, sizeof b, -EIO, 9);
	EXPECT_STR(b, "report: error, flash error (-5)");
	report_saving_format(b, sizeof b, 7);
	EXPECT_STR(b, "swim saving report 7");
	report_saving_format(b, sizeof b, -ENOSPC);
	EXPECT_STR(b, "swim not saved, report storage full");
	report_saving_format(b, sizeof b, -EIO);
	EXPECT_STR(b, "swim not saved, report storage error");
	/* a report that changed while `report show` read it (its position settled) */
	report_error_format(b, sizeof b, -EAGAIN, 7);
	EXPECT_STR(b, "report: error, report changed, run report show again");
	/* after a failed write: a part-report kept for want of space is still being saved as
	 * that report; nothing kept, or another error, is not saved */
	EXPECT_TRUE(report_saving_failed(7, -ENOSPC, 3) == 7);
	EXPECT_TRUE(report_saving_failed(7, -ENOSPC, 0) == -ENOSPC);
	EXPECT_TRUE(report_saving_failed(7, -EIO, 3) == -EIO);
	EXPECT_TRUE(report_saving_failed(7, -EIO, 0) == -EIO);
	EXPECT_TRUE(report_saving_failed(7, -ETIMEDOUT, 0) == -EIO);
	/* number 0: an error about no one report (report list) */
	report_error_format(b, sizeof b, -ENOENT, 0);
	EXPECT_STR(b, "report: error, flash error (-2)");
	report_error_format(b, sizeof b, -EBUSY, 0);
	EXPECT_STR(b, "report: error, flash error (-16)");
}

/* The shake rule as the board uses it: 8 rad/s, 2 reversals, 1.5 s. */
static const struct shake_cfg shake_c = {.rad_s = 8.0f, .reversals = 2, .window_ms = 1500};

#define SHAKE_DT_MS 10u

/* Feeds one sample with x and y rates, every SHAKE_DT_MS. */
static enum shake_verdict shake_xy(struct shake_state *s, float x, float y)
{
	const float g[3] = {x, y, 0.0f};

	return shake_feed(s, g, SHAKE_DT_MS);
}

/* A 4 Hz square-wave swing on x from from_ms, at rest before; feeds until the verdict is not
 * SHAKE_MORE and returns it, with its time in *at_ms.
 */
static enum shake_verdict shake_swing(struct shake_state *s, float amp, uint32_t from_ms,
				      uint32_t *at_ms)
{
	enum shake_verdict v = SHAKE_MORE;
	uint32_t t = 0;

	while (v == SHAKE_MORE && t < 3000) {
		t += SHAKE_DT_MS;
		float x = t <= from_ms ? 0.0f : (((t - from_ms - 1) / 125) % 2 ? -amp : amp);

		v = shake_xy(s, x, 0.0f);
	}
	*at_ms = t;
	return v;
}

static void shake_one_spin_is_no(void)
{
	struct shake_state s;
	enum shake_verdict v = SHAKE_MORE;
	uint32_t t = 0;

	shake_reset(&s, &shake_c);
	while (v == SHAKE_MORE && t < 3000) {
		t += SHAKE_DT_MS;
		v = shake_xy(&s, t <= 200 ? 12.0f : 0.0f, 0.0f);
	}
	EXPECT_TRUE(v == SHAKE_NO);
	EXPECT_TRUE(t == 1500);
	EXPECT_TRUE(shake_reversals(&s) == 0);
}

static void shake_bounce_is_no(void)
{
	struct shake_state s;
	enum shake_verdict v = SHAKE_MORE;
	uint32_t t = 0;

	shake_reset(&s, &shake_c);
	while (v == SHAKE_MORE && t < 3000) {
		t += SHAKE_DT_MS;
		v = shake_xy(&s, t <= 100 ? 12.0f : t <= 200 ? -9.0f : 0.0f, 0.0f);
	}
	EXPECT_TRUE(v == SHAKE_NO);
	EXPECT_TRUE(t == 1500);
	EXPECT_TRUE(shake_reversals(&s) == 1);
}

static void shake_back_and_forth_is_yes(void)
{
	struct shake_state s;
	uint32_t t;

	shake_reset(&s, &shake_c);
	EXPECT_TRUE(shake_swing(&s, 12.0f, 0, &t) == SHAKE_YES);
	EXPECT_TRUE(t < 1500);
	EXPECT_TRUE(shake_reversals(&s) == 2);
}

static void shake_slow_swings_ignored(void)
{
	struct shake_state s;
	uint32_t t;

	shake_reset(&s, &shake_c);
	EXPECT_TRUE(shake_swing(&s, 6.0f, 0, &t) == SHAKE_NO);
	EXPECT_TRUE(shake_reversals(&s) == 0);
}

static void shake_axes_not_mixed(void)
{
	struct shake_state s;
	enum shake_verdict v = SHAKE_MORE;
	uint32_t t = 0;

	shake_reset(&s, &shake_c);
	while (v == SHAKE_MORE && t < 3000) {
		t += SHAKE_DT_MS;
		v = shake_xy(&s, t <= 100 ? 12.0f : 0.0f, t > 100 && t <= 200 ? -12.0f : 0.0f);
	}
	EXPECT_TRUE(v == SHAKE_NO);
	EXPECT_TRUE(shake_reversals(&s) == 0);
}

static void shake_window_ends(void)
{
	struct shake_state s;
	uint32_t t;

	shake_reset(&s, &shake_c);
	EXPECT_TRUE(shake_swing(&s, 12.0f, 1600, &t) == SHAKE_NO);
	EXPECT_TRUE(t == 1500);
	/* swings after the window change nothing */
	for (int i = 0; i < 100; i++) {
		EXPECT_TRUE(shake_xy(&s, (i / 10) % 2 ? -12.0f : 12.0f, 0.0f) == SHAKE_NO);
	}
	EXPECT_TRUE(shake_reversals(&s) == 0);
}

/* Counting goes on to the window's end after the verdict is known, as the replay counts. */
static void shake_counts_on_after_yes(void)
{
	struct shake_state s;
	uint32_t t;

	shake_reset(&s, &shake_c);
	EXPECT_TRUE(shake_swing(&s, 12.0f, 0, &t) == SHAKE_YES);
	while (t < 1500) {
		t += SHAKE_DT_MS;
		EXPECT_TRUE(shake_xy(&s, ((t - 1) / 125) % 2 ? -12.0f : 12.0f, 0.0f) == SHAKE_YES);
	}
	EXPECT_TRUE(shake_reversals(&s) == 11);
	EXPECT_TRUE(shake_xy(&s, -12.0f, 0.0f) == SHAKE_YES);
	EXPECT_TRUE(shake_reversals(&s) == 11);
}

/* LSM6DS3TR-C gyro bytes at +/-2000 dps (70 mdps per LSB) to rad/s. */
static void gyro_raw_to_rad_s(void)
{
	const uint8_t raw[6] = {0x0F, 0x01, 0xF1, 0xFE, 0xFF, 0x7F}; /* 271, -271, 32767 */
	float g[3];

	gyro_2000dps_rad_s(raw, g);
	EXPECT_TRUE(fabsf(g[0] - 0.3311f) < 0.0001f);
	EXPECT_TRUE(fabsf(g[1] + 0.3311f) < 0.0001f);
	EXPECT_TRUE(fabsf(g[2] - 40.033f) < 0.001f);
}

static void wake_rejected_lines(void)
{
	struct wake_stats w = {0};
	char b[112];

	wake_rejected_format(b, sizeof b, &w);
	EXPECT_STR(b, "power: no wakes rejected since the last start");
	wake_stats_reject(&w, 2, 395);
	wake_rejected_format(b, sizeof b, &w);
	EXPECT_STR(b, "power: 1 wake rejected since the last start, last 2 reversals, first gyro "
		      "sample after 395 ms");
	wake_stats_reject(&w, 0, 420);
	wake_stats_reject(&w, 1, 412);
	wake_rejected_format(b, sizeof b, &w);
	EXPECT_STR(b, "power: 3 wakes rejected since the last start, last 1 reversals, first gyro "
		      "sample after 412 ms");
}

static void wake_rejected_count_saturates(void)
{
	struct wake_stats w = {.rejected = 65535};

	wake_stats_reject(&w, 300, 70000);
	EXPECT_TRUE(w.rejected == 65535);
	EXPECT_TRUE(w.last_reversals == 255);
	EXPECT_TRUE(w.last_first_ms == 65535);
}

static void wake_arm_retry_lines(void)
{
	struct wake_stats w = {0};
	char b[128];

	wake_stats_arm_retries(&w, 2);
	wake_rejected_format(b, sizeof b, &w);
	EXPECT_STR(b, "power: no wakes rejected since the last start, 2 arm retries");
	wake_stats_reject(&w, 1, 412);
	wake_stats_arm_retries(&w, 3);
	wake_rejected_format(b, sizeof b, &w);
	EXPECT_STR(b, "power: 1 wake rejected since the last start, last 1 reversals, first gyro "
		      "sample after 412 ms, 5 arm retries");
	w.arm_retries = 65534;
	wake_stats_arm_retries(&w, 3);
	EXPECT_TRUE(w.arm_retries == 65535);
	wake_stats_arm_retries(&w, -1);
	EXPECT_TRUE(w.arm_retries == 65535);
}

static void wake_usr_press_rules(void)
{
	EXPECT_TRUE(!wake_usr_pressed(0, 0));
	EXPECT_TRUE(wake_usr_pressed(1, 0));      /* held */
	EXPECT_TRUE(wake_usr_pressed(0, 1));      /* tapped and let go: the latch kept it */
	EXPECT_TRUE(wake_usr_pressed(-5, 0));     /* can't read the pin: start */
}

static void wake_start_lines(void)
{
	struct wake_start s = {.how = WAKE_BY_SHAKE, .reversals = 4, .took_ms = 380,
			       .first_ms = 410};
	char b[112];

	wake_start_format(b, sizeof b, &s);
	EXPECT_STR(b, "power: started by a shake, 4 reversals in 380 ms, first gyro sample after "
		      "410 ms");
	s = (struct wake_start){.how = WAKE_BY_BUTTON};
	wake_start_format(b, sizeof b, &s);
	EXPECT_STR(b, "power: started by the button");
	s = (struct wake_start){.how = WAKE_BY_RESET};
	wake_start_format(b, sizeof b, &s);
	EXPECT_STR(b, "power: started by power-up or reset");
	s = (struct wake_start){.how = WAKE_BY_SHAKE_UNCHECKED, .skipped = "gyro not answering"};
	wake_start_format(b, sizeof b, &s);
	EXPECT_STR(b, "power: started by a shake, not checked (gyro not answering)");
}

/* ---- Several recordings in 256 KB blocks (rec_blocks.h) and format-2 headers. ---- */

static void v2_header_round_trip(void)
{
	const struct rec_header_v2 h = {.rate_hz = 104, .samples = 21840, .start_ms = 1000,
					.stop_ms = 211000, .number = 70000, .part = 59};
	struct rec_header_v2 got = {0};
	uint8_t b[64];

	rec_header_encode_v2(b, &h);
	EXPECT_TRUE(b[0] == 'R' && b[1] == 'E' && b[2] == 'C' && b[3] == '1');
	EXPECT_TRUE(b[4] == 2 && b[5] == 0);
	EXPECT_TRUE(b[20] == 0x70 && b[21] == 0x11 && b[22] == 0x01 && b[23] == 0); /* 70000 */
	EXPECT_TRUE(b[24] == 59);
	EXPECT_TRUE(b[29] == 0xFF && b[REC_DOWNLOADED_OFFSET] == 0xFF && b[63] == 0xFF);
	EXPECT_TRUE(rec_header_decode_v2(b, &got));
	EXPECT_TRUE(got.rate_hz == 104 && got.samples == 21840 && got.start_ms == 1000 &&
		    got.stop_ms == 211000 && got.number == 70000 && got.part == 59);
	b[REC_DOWNLOADED_OFFSET] = REC_DOWNLOADED_MARK; /* outside the CRC */
	EXPECT_TRUE(rec_header_decode_v2(b, &got));
	b[24] ^= 1; /* the part is inside the CRC */
	EXPECT_TRUE(!rec_header_decode_v2(b, &got));
	b[24] ^= 1;
	b[21] ^= 1; /* so is the number */
	EXPECT_TRUE(!rec_header_decode_v2(b, &got));
}

/* A format-1 header (magic, version 1, rate, samples, start, stop, CRC of 0..19), by hand. */
static void v1_header(uint8_t b[64], uint16_t rate, uint32_t samples)
{
	uint32_t crc;

	memset(b, 0xFF, 64);
	memcpy(b, "REC1", 4);
	b[4] = 1, b[5] = 0;
	b[6] = rate & 0xFF, b[7] = rate >> 8;
	memset(b + 8, 0, 12);
	memcpy(b + 8, &samples, 4); /* the host is little-endian, as the board */
	crc = rec_crc32(b, 20);
	memcpy(b + 20, &crc, 4);
}

static void v1_header_is_free(void)
{
	struct rec_header_v2 got2;
	struct rec_block_info i;
	uint8_t b[64];

	v1_header(b, 52, 99);
	EXPECT_TRUE(!rec_header_decode_v2(b, &got2));
	EXPECT_TRUE(!rec_header_start_decode_v2(b, NULL, NULL, NULL));
	/* Older firmware's recording: a free block, to be erased when used. */
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && i.number == 0);
	memset(b + 8, 0xFF, 56); /* format 1 cut off: start bytes only */
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && i.number == 0);
	b[REC_DOWNLOADED_OFFSET] = REC_DOWNLOADED_MARK;
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && !i.downloaded);
}

static void v2_start_bytes(void)
{
	const struct rec_header_v2 h = {.rate_hz = 52, .samples = 7, .start_ms = 10, .stop_ms = 20,
					.number = 12, .part = 3};
	struct rec_header_v2 got;
	uint8_t s[64], f[64];
	uint16_t rate = 0;
	uint32_t number = 0;
	uint8_t part = 0;
	bool and_ok = true;

	rec_header_start_encode_v2(s, 52, 12, 3);
	EXPECT_TRUE(s[0] == 'R' && s[4] == 2 && s[6] == 52 && s[20] == 12 && s[24] == 3);
	for (int i = 8; i < 20; i++) {
		EXPECT_TRUE(s[i] == 0xFF);
	}
	for (int i = REC_HEADER_START_BYTES_V2; i < 64; i++) {
		EXPECT_TRUE(s[i] == 0xFF);
	}
	EXPECT_TRUE(!rec_header_decode_v2(s, &got)); /* no CRC yet: in progress or cut off */
	EXPECT_TRUE(rec_header_start_decode_v2(s, &rate, &number, &part));
	EXPECT_TRUE(rate == 52 && number == 12 && part == 3);
	/* The finished header programs over the start bytes: it only clears bits. */
	rec_header_encode_v2(f, &h);
	for (int i = 0; i < 64; i++) {
		if ((s[i] & f[i]) != f[i]) {
			and_ok = false;
		}
	}
	EXPECT_TRUE(and_ok);
	EXPECT_TRUE(rec_header_start_decode_v2(f, &rate, &number, &part) && number == 12);
	/* Not start bytes: erased, deleted, number 0 or erased, part over 59. */
	memset(s, 0xFF, sizeof s);
	EXPECT_TRUE(!rec_header_start_decode_v2(s, NULL, NULL, NULL));
	rec_header_start_encode_v2(s, 104, 12, 3);
	memset(s, 0, 4);
	EXPECT_TRUE(!rec_header_start_decode_v2(s, NULL, NULL, NULL));
	rec_header_start_encode_v2(s, 104, 0, 3);
	EXPECT_TRUE(!rec_header_start_decode_v2(s, NULL, NULL, NULL));
	rec_header_start_encode_v2(s, 104, 0xFFFFFFFFu, 3);
	EXPECT_TRUE(!rec_header_start_decode_v2(s, NULL, NULL, NULL));
	rec_header_start_encode_v2(s, 104, 1, 60);
	EXPECT_TRUE(!rec_header_start_decode_v2(s, NULL, NULL, NULL));
}

static void block_decode_kinds(void)
{
	struct rec_block_info i;
	uint8_t b[64];
	const struct rec_header_v2 h = {.rate_hz = 104, .samples = 21840, .start_ms = 100,
					.stop_ms = 210100, .number = 9, .part = 2};

	memset(b, 0xFF, sizeof b);
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && i.number == 0);

	rec_header_encode_v2(b, &h);
	EXPECT_TRUE(!rec_block_decode(b, &i));
	EXPECT_TRUE(i.kind == RB_PART && i.complete && !i.downloaded && !i.recording);
	EXPECT_TRUE(i.number == 9 && i.part == 2 && i.samples == 21840 && i.rate_hz == 104 &&
		    i.start_ms == 100 && i.stop_ms == 210100);
	b[REC_DOWNLOADED_OFFSET] = REC_DOWNLOADED_MARK;
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.downloaded);
	memset(b, 0, 4); /* deleted: the number still counts */
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && i.number == 9);

	rec_header_start_encode_v2(b, 52, 11, 0); /* in progress or cut off */
	EXPECT_TRUE(rec_block_decode(b, &i));
	EXPECT_TRUE(i.kind == RB_PART && !i.complete && i.number == 11 && i.part == 0 &&
		    i.samples == 0 && i.rate_hz == 52);
	memset(b, 0, 4);
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && i.number == 11);

	for (int k = 0; k < 64; k++) { /* old sample data */
		b[k] = (uint8_t)(k * 37 + 5);
	}
	EXPECT_TRUE(!rec_block_decode(b, &i) && i.kind == RB_FREE && i.number == 0);
}

/* A complete, full part, or the last one with n samples (complete or not). */
static struct rec_block_info part(uint32_t number, uint8_t p, uint32_t n, bool complete,
				  bool downloaded)
{
	return (struct rec_block_info){.kind = RB_PART,
				       .number = number,
				       .part = p,
				       .complete = complete,
				       .downloaded = downloaded,
				       .samples = n,
				       .rate_hz = 104,
				       .start_ms = complete ? 1000u + p * 210000u : 0,
				       .stop_ms = complete ? 1000u + p * 210000u + n * 1000u / 104u
							   : 0};
}

static void blocks_scattered(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};
	struct rec_summary r[4];

	b[10] = part(3, 0, REC_BLOCK_SAMPLES, true, false);
	b[2] = part(3, 1, REC_BLOCK_SAMPLES, true, false);
	b[40] = part(3, 2, 100, true, false);
	b[0] = part(5, 0, 1040, true, true);
	EXPECT_TRUE(rec_blocks_recordings(b, r, 4) == 2);
	EXPECT_TRUE(r[0].number == 3 && r[1].number == 5);
	EXPECT_TRUE(r[0].state == REC_STORED && !r[0].downloaded);
	EXPECT_TRUE(r[0].samples == 2 * 21840 + 100 && r[0].rate_hz == 104);
	EXPECT_TRUE(r[0].blocks == 3 && r[0].readable == 3);
	EXPECT_TRUE(r[0].block[0] == 10 && r[0].block[1] == 2 && r[0].block[2] == 40);
	EXPECT_TRUE(r[0].duration_ms == b[40].stop_ms - b[10].start_ms);
	EXPECT_TRUE(r[1].state == REC_STORED && r[1].downloaded && r[1].samples == 1040 &&
		    r[1].blocks == 1 && r[1].block[0] == 0 && r[1].duration_ms == 10000);
	/* Only max are written, the count is all of them. */
	EXPECT_TRUE(rec_blocks_recordings(b, r, 1) == 2 && r[0].number == 3);
	EXPECT_TRUE(rec_blocks_nth(b, 1, &r[2]) && r[2].number == 5);
	EXPECT_TRUE(!rec_blocks_nth(b, 2, &r[2]));
	EXPECT_TRUE(rec_blocks_find(b, 3, &r[3]) && r[3].samples == 2 * 21840 + 100);
	EXPECT_TRUE(!rec_blocks_find(b, 4, &r[3]));
	/* Downloaded only when every part carries the mark. */
	b[10].downloaded = b[40].downloaded = true;
	EXPECT_TRUE(rec_blocks_find(b, 3, &r[3]) && !r[3].downloaded);
	b[2].downloaded = true;
	EXPECT_TRUE(rec_blocks_find(b, 3, &r[3]) && r[3].downloaded);
}

static void blocks_missing_part(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};
	struct rec_summary r;

	b[5] = part(7, 0, REC_BLOCK_SAMPLES, true, false);
	b[6] = part(7, 1, REC_BLOCK_SAMPLES, true, false);
	b[1] = part(7, 3, 400, true, false);
	EXPECT_TRUE(rec_blocks_find(b, 7, &r));
	EXPECT_TRUE(r.state == REC_INCOMPLETE && r.samples == 2 * 21840);
	EXPECT_TRUE(r.blocks == 3 && r.readable == 2);
	EXPECT_TRUE(r.block[0] == 5 && r.block[1] == 6 && r.block[2] == 1);
	EXPECT_TRUE(r.duration_ms == 2u * 21840u * 1000u / 104u);
	/* Part 0 missing: nothing readable, still listed. */
	b[5] = (struct rec_block_info){0};
	EXPECT_TRUE(rec_blocks_find(b, 7, &r) && r.state == REC_INCOMPLETE && r.samples == 0 &&
		    r.readable == 0 && r.blocks == 2 && r.rate_hz == 104);
	/* A short part before the next one: readable up to its end. */
	b[5] = part(7, 0, 300, true, false);
	b[1] = (struct rec_block_info){0};
	EXPECT_TRUE(rec_blocks_find(b, 7, &r) && r.state == REC_INCOMPLETE && r.samples == 300 &&
		    r.readable == 1 && r.blocks == 2);
}

static void blocks_cut_off_last_part(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};
	struct rec_summary r;

	b[20] = part(4, 0, REC_BLOCK_SAMPLES, true, false);
	b[3] = part(4, 1, 500, false, false); /* the caller counted 500 samples */
	EXPECT_TRUE(rec_blocks_find(b, 4, &r));
	EXPECT_TRUE(r.state == REC_INCOMPLETE && r.samples == 21840 + 500 && r.readable == 2 &&
		    r.blocks == 2 && r.block[0] == 20 && r.block[1] == 3);
	EXPECT_TRUE(r.duration_ms == 22340u * 1000u / 104u);
	/* The same blocks while it runs. */
	b[3].recording = true;
	EXPECT_TRUE(rec_blocks_find(b, 4, &r) && r.state == REC_RECORDING &&
		    r.samples == 21840 + 500);
	/* A recording cut off in its first part. */
	b[3] = (struct rec_block_info){0};
	b[20] = part(4, 0, 77, false, false);
	EXPECT_TRUE(rec_blocks_find(b, 4, &r) && r.state == REC_INCOMPLETE && r.samples == 77);
}

static void blocks_choose(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};
	uint32_t del = 0;

	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == 0 && del == REC_NO_DELETE);
	EXPECT_TRUE(rec_blocks_free(b) == 60);
	b[0] = part(1, 0, 10, true, false);
	b[1] = (struct rec_block_info){.kind = RB_FREE, .number = 6}; /* deleted */
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == 1 && del == REC_NO_DELETE);

	/* Full: 1 (not downloaded) in 0..19, 2 (downloaded) in 20..39 and 50, 3 (downloaded) in
	 * 40..49 and 51..59.
	 */
	for (int i = 0; i < 20; i++) {
		b[i] = part(1, (uint8_t)i, REC_BLOCK_SAMPLES, true, false);
	}
	for (int i = 20; i < 40; i++) {
		b[i] = part(2, (uint8_t)(i - 20), REC_BLOCK_SAMPLES, true, true);
	}
	b[50] = part(2, 20, 5, true, true);
	for (int i = 40; i < 50; i++) {
		b[i] = part(3, (uint8_t)(i - 40), REC_BLOCK_SAMPLES, true, true);
	}
	for (int i = 51; i < 60; i++) {
		b[i] = part(3, (uint8_t)(i - 41), REC_BLOCK_SAMPLES, true, true);
	}
	EXPECT_TRUE(rec_blocks_free(b) == 40);
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == 20 && del == 2);
	/* 2 not fully marked: the next oldest downloaded one. */
	b[50].downloaded = false;
	EXPECT_TRUE(rec_blocks_free(b) == 19);
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == 40 && del == 3);
	/* Nothing downloaded: none, unless forced, which takes the oldest. */
	for (int i = 40; i < 60; i++) {
		b[i].downloaded = false;
	}
	del = 0;
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == -ENOSPC);
	EXPECT_TRUE(rec_blocks_free(b) == 0);
	EXPECT_TRUE(rec_blocks_choose(b, true, &del) == 0 && del == 1);
	/* The running recording is never taken, even by force or when marked downloaded. */
	for (int i = 0; i < 60; i++) {
		b[i] = part(1, (uint8_t)i, REC_BLOCK_SAMPLES, true, true);
	}
	b[59] = part(1, 59, 9000, false, true);
	b[59].recording = true;
	EXPECT_TRUE(rec_blocks_free(b) == 0);
	EXPECT_TRUE(rec_blocks_choose(b, true, &del) == -ENOSPC);

	/* A forced recording's join: the running one (1, the lowest number and not downloaded)
	 * is passed over; a downloaded one goes first, then the oldest of the rest.
	 */
	for (int i = 0; i < 20; i++) {
		b[i] = part(1, (uint8_t)i, REC_BLOCK_SAMPLES, true, false);
	}
	b[19] = part(1, 19, 9000, false, false);
	b[19].recording = true;
	for (int i = 20; i < 40; i++) {
		b[i] = part(2, (uint8_t)(i - 20), REC_BLOCK_SAMPLES, true, false);
	}
	for (int i = 40; i < 60; i++) {
		b[i] = part(3, (uint8_t)(i - 40), REC_BLOCK_SAMPLES, true, true);
	}
	EXPECT_TRUE(rec_blocks_choose(b, true, &del) == 40 && del == 3);
	for (int i = 40; i < 60; i++) {
		b[i].downloaded = false;
	}
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == -ENOSPC);
	EXPECT_TRUE(rec_blocks_choose(b, true, &del) == 20 && del == 2);
}

/* A recording with no readable samples (cut before its first ring half, or part 0 lost) can
 * never be read, so never marked downloaded: it is reused as if it were.
 */
static void blocks_choose_empty(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};
	uint32_t del = 0;

	for (int i = 0; i < 58; i++) {
		b[i] = part(1, (uint8_t)i, REC_BLOCK_SAMPLES, true, false);
	}
	b[58] = part(2, 0, 0, false, false); /* cut before its first half reached the flash */
	b[59] = part(3, 1, 500, true, false); /* part 0 lost */
	EXPECT_TRUE(rec_blocks_free(b) == 2);
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == 58 && del == 2);
	b[58] = part(4, 0, 0, false, false);
	b[58].recording = true; /* the running one, before its first half: never */
	EXPECT_TRUE(rec_blocks_free(b) == 1);
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == 59 && del == 3);
	b[59] = part(3, 0, 500, false, false); /* now it has samples: kept */
	EXPECT_TRUE(rec_blocks_free(b) == 0);
	EXPECT_TRUE(rec_blocks_choose(b, false, &del) == -ENOSPC);
}

static void blocks_numbering(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};

	EXPECT_TRUE(rec_blocks_next_number(b) == 1);
	b[4] = part(3, 0, 10, true, false);
	b[9] = part(7, 0, 10, false, false);
	EXPECT_TRUE(rec_blocks_next_number(b) == 8);
	b[30] = (struct rec_block_info){.kind = RB_FREE, .number = 9}; /* deleted 9 */
	EXPECT_TRUE(rec_blocks_next_number(b) == 10);
	b[30] = (struct rec_block_info){0}; /* erased since */
	EXPECT_TRUE(rec_blocks_next_number(b) == 8);
	/* Never past REC_NUMBER_MAX (a corrupt header): the lowest number not carried. */
	b[30] = part(REC_NUMBER_MAX - 1, 0, 10, true, false);
	EXPECT_TRUE(rec_blocks_next_number(b) == REC_NUMBER_MAX);
	b[30] = part(REC_NUMBER_MAX, 0, 10, true, false);
	EXPECT_TRUE(rec_blocks_next_number(b) == 1);
	b[0] = part(1, 0, 10, true, false);
	b[1] = (struct rec_block_info){.kind = RB_FREE, .number = 2}; /* deleted 2 */
	EXPECT_TRUE(rec_blocks_next_number(b) == 4); /* 3 is held */
	/* A number above REC_NUMBER_MAX is a corrupt header: the block is free, and its number
	 * counts for nothing (not even deleted).
	 */
	{
		struct rec_block_info i;
		uint8_t h[64];

		rec_header_start_encode_v2(h, 104, REC_NUMBER_MAX, 0);
		EXPECT_TRUE(rec_block_decode(h, &i) && i.kind == RB_PART &&
			    i.number == REC_NUMBER_MAX);
		rec_header_start_encode_v2(h, 104, REC_NUMBER_MAX + 1, 0);
		EXPECT_TRUE(!rec_block_decode(h, &i) && i.kind == RB_FREE && i.number == 0);
		rec_header_encode_v2(h, &(struct rec_header_v2){.rate_hz = 104, .samples = 5,
								.number = 0xFFFFFFFEu});
		EXPECT_TRUE(!rec_block_decode(h, &i) && i.kind == RB_FREE && i.number == 0);
		memset(h, 0, 4); /* deleted */
		EXPECT_TRUE(!rec_block_decode(h, &i) && i.kind == RB_FREE && i.number == 0);
	}
}

struct fake_block {
	uint32_t written;   /* samples written by this recording */
	uint32_t erased_to; /* block offset erased up to (whole sectors) */
	uint32_t reads;
};

/* Beyond erased_to: an older recording's data (never erased-looking). */
static bool fake_erased(void *ctx, uint32_t i)
{
	struct fake_block *f = ctx;
	uint32_t at = REC_HEADER_SIZE + i * REC_SAMPLE_SIZE;

	f->reads++;
	return i >= f->written && at + REC_SAMPLE_SIZE <= f->erased_to;
}

static void cut_off_part_count(void)
{
	struct fake_block f;
	bool all_ok = true;

	/* Every count a writer can leave: data, then a whole sector erased past it, then older
	 * data to the block's end.
	 */
	for (uint32_t n = 0; n <= REC_BLOCK_SAMPLES; n += (n < 400 ? 1 : 97)) {
		f = (struct fake_block){.written = n,
					.erased_to = rec_blocks_erase_to(n * REC_SAMPLE_SIZE)};
		if (rec_blocks_count_written(fake_erased, &f) != n || f.reads > 80) {
			all_ok = false;
		}
	}
	EXPECT_TRUE(all_ok);
	f = (struct fake_block){.written = REC_BLOCK_SAMPLES, .erased_to = REC_BLOCK_SIZE};
	EXPECT_TRUE(rec_blocks_count_written(fake_erased, &f) == REC_BLOCK_SAMPLES);
	f = (struct fake_block){.written = 0, .erased_to = 0x2000}; /* start bytes only */
	EXPECT_TRUE(rec_blocks_count_written(fake_erased, &f) == 0);
	/* Cut at a join between the start bytes and the second sector's erase: only sector 0
	 * erased, an older recording's data after it. None of that is this part's.
	 */
	f = (struct fake_block){.written = 0, .erased_to = 0x1000};
	EXPECT_TRUE(rec_blocks_count_written(fake_erased, &f) == 0);

	/* Rounded down to a whole ring half of the recording's data, then whole samples. */
	EXPECT_TRUE(rec_blocks_cut_samples(0, 0) == 0);
	EXPECT_TRUE(rec_blocks_cut_samples(0, 341) == 0);	   /* 4092 bytes */
	EXPECT_TRUE(rec_blocks_cut_samples(0, 342) == 341);   /* 4104: one half, 4096 */
	EXPECT_TRUE(rec_blocks_cut_samples(0, 683) == 682);   /* 8196: 8192 */
	/* Part 1 starts at 262080 = 63 x 4096 + 4032: its first half ends 64 bytes in. */
	EXPECT_TRUE(rec_blocks_cut_samples(1, 5) == 0);	 /* 262140: before 262144, nothing */
	EXPECT_TRUE(rec_blocks_cut_samples(1, 6) == 5);	 /* 262152: 262144, 64 bytes */
	EXPECT_TRUE(rec_blocks_cut_samples(1, 341) == 5);	 /* 266172: still 262144 */
	EXPECT_TRUE(rec_blocks_cut_samples(1, 347) == 346); /* 266244: 266240, 4160 bytes */
	/* Part 2 starts at 524160 = 127 x 4096 + 3968. */
	EXPECT_TRUE(rec_blocks_cut_samples(2, 0) == 0);
	EXPECT_TRUE(rec_blocks_cut_samples(2, 10) == 0);	 /* 524280: before 524288 */
	EXPECT_TRUE(rec_blocks_cut_samples(2, 11) == 10);	 /* 524292: 524288, 128 bytes */
	/* A full part: rounded too (at most a half less), unless it ends on a half. */
	EXPECT_TRUE(rec_blocks_cut_samples(0, REC_BLOCK_SAMPLES) == 258048 / 12);
	EXPECT_TRUE(rec_blocks_cut_samples(0, 99999) == 258048 / 12);
	EXPECT_TRUE(rec_blocks_cut_samples(59, REC_BLOCK_SAMPLES) <= REC_BLOCK_SAMPLES);
}

/* The writer at 60 joins from every alignment: halves of 4 KB of data, the current block
 * erased a sector past the data, the next block chosen and erased ahead. Checks the order and
 * the erases per pass.
 */
static void writer_join_ahead(void)
{
	const uint32_t D = REC_BLOCK_DATA_BYTES;
	uint32_t tail = 0, part = 0, erased = REC_SECTOR * 2; /* start: header + first sector */
	uint32_t choose_pass = 0, erase_pass = 0, pass = 0, joins = 0;
	bool chosen = false, next_erased = false, ok = true, choose_ok = true, order_ok = true;
	uint32_t most_erases = 0, most_join_erases = 0;

	while (part < 60) {
		uint32_t end = tail + REC_RING_HALF, erases = 0, left;
		bool join = end > (part + 1) * D;

		pass++;
		if (join) {
			uint32_t in_new = end - (part + 1) * D;

			/* The old block's tail needs nothing new erased. */
			if (rec_blocks_erase_to(D) > erased) {
				ok = false;
			}
			if (!chosen || !next_erased || choose_pass >= pass - 1 ||
			    erase_pass != pass - 1) {
				order_ok = false;
			}
			part++;
			joins++;
			erased = REC_SECTOR;
			erases += (rec_blocks_erase_to(in_new) - erased) / REC_SECTOR;
			erased = rec_blocks_erase_to(in_new);
			chosen = next_erased = false;
			if (erases > most_join_erases) {
				most_join_erases = erases;
			}
		} else {
			uint32_t to = rec_blocks_erase_to(end - part * D);

			if (to > erased) {
				erases += (to - erased) / REC_SECTOR;
				erased = to;
			}
		}
		tail = end;
		left = (part + 1) * D - tail;
		switch (rec_blocks_ahead(left, chosen, next_erased)) {
		case RA_CHOOSE:
			chosen = true;
			choose_pass = pass;
			/* The ring (2 halves past tail) has not reached the block's end. */
			if (left < 2 * REC_RING_HALF) {
				choose_ok = false;
			}
			break;
		case RA_ERASE:
			next_erased = true;
			erase_pass = pass;
			erases++;
			break;
		default:
			break;
		}
		if (!join && erases > most_erases) {
			most_erases = erases;
		}
	}
	EXPECT_TRUE(ok && order_ok && choose_ok);
	EXPECT_TRUE(joins == 60);
	EXPECT_TRUE(most_erases == 1);	   /* one 4 KB erase per pass */
	EXPECT_TRUE(most_join_erases <= 2); /* the new block's 2nd sector, its 3rd at worst */
	/* No look-ahead far from the end. */
	EXPECT_TRUE(rec_blocks_ahead(D, false, false) == RA_NONE);
	EXPECT_TRUE(rec_blocks_ahead(REC_CHOOSE_AHEAD, false, false) == RA_NONE);
	EXPECT_TRUE(rec_blocks_ahead(REC_CHOOSE_AHEAD - 1, false, false) == RA_CHOOSE);
	EXPECT_TRUE(rec_blocks_ahead(REC_RING_HALF, true, false) == RA_NONE);
	EXPECT_TRUE(rec_blocks_ahead(REC_RING_HALF - 1, true, false) == RA_ERASE);
	EXPECT_TRUE(rec_blocks_ahead(0, true, true) == RA_NONE);
	EXPECT_TRUE(rec_blocks_erase_to(0) == 0x2000 && rec_blocks_erase_to(4032) == 0x2000 &&
		    rec_blocks_erase_to(4033) == 0x3000 && rec_blocks_erase_to(D) == 0x40000);
}

static void block_info_is_small(void)
{
	EXPECT_TRUE(sizeof(struct rec_block_info) <= 24);
}

static void blocks_addr_across_edge(void)
{
	struct rec_block_info b[REC_BLOCKS] = {0};
	struct rec_summary r;
	uint32_t a = 0, c = 0;
	const uint32_t full = REC_BLOCK_DATA_BYTES;

	EXPECT_TRUE(full == 262080 && REC_BLOCK_SAMPLES == 21840);
	b[10] = part(2, 0, REC_BLOCK_SAMPLES, true, false);
	b[2] = part(2, 1, 100, true, false);
	EXPECT_TRUE(rec_blocks_find(b, 2, &r));
	EXPECT_TRUE(rec_blocks_addr(&r, 0, &a, &c) && a == 10 * 0x40000 + 64 && c == full);
	EXPECT_TRUE(rec_blocks_addr(&r, full - 12, &a, &c) && a == 10 * 0x40000 + 64 + full - 12 &&
		    c == 12);
	EXPECT_TRUE(a + c == 11 * 0x40000); /* the block's end */
	EXPECT_TRUE(rec_blocks_addr(&r, full, &a, &c) && a == 2 * 0x40000 + 64 && c == 1200);
	EXPECT_TRUE(rec_blocks_addr(&r, full + 1199, &a, &c) && a == 2 * 0x40000 + 64 + 1199 &&
		    c == 1);
	EXPECT_TRUE(!rec_blocks_addr(&r, full + 1200, &a, &c));
}

static void rec_list_lines(void)
{
	char b[160];
	struct rec_summary r = {.number = 8, .state = REC_STORED, .samples = 389376,
				.rate_hz = 104, .duration_ms = 3744030, .downloaded = true,
				.blocks = 18};

	rec_format_item(b, sizeof b, &r);
	EXPECT_STR(b, "rec item 8: stored, 389376 samples, 104 Hz, 3744.0 s, downloaded yes, "
		      "blocks 18");
	r = (struct rec_summary){.number = 0, .state = REC_INCOMPLETE, .samples = 812,
				 .rate_hz = 52, .duration_ms = 15615, .blocks = 1};
	rec_format_item(b, sizeof b, &r);
	EXPECT_STR(b, "rec item 0: stored (incomplete), 812 samples, 52 Hz, 15.6 s, downloaded no, "
		      "blocks 1");
	r = (struct rec_summary){.number = 9, .state = REC_RECORDING, .samples = 1234,
				 .rate_hz = 104, .duration_ms = 11865, .blocks = 1};
	rec_format_item(b, sizeof b, &r);
	EXPECT_STR(b, "rec item 9: recording, 1234 samples, 104 Hz, 11.9 s, downloaded no, blocks 1");
	EXPECT_TRUE(rec_format_item(b, 10, &r) > 10 && strlen(b) == 9);
	rec_format_list_end(b, sizeof b, 3, 42);
	EXPECT_STR(b, "rec list end 3, free 42 of 60 blocks");
	rec_format_list_end(b, sizeof b, 0, 60);
	EXPECT_STR(b, "rec list end 0, free 60 of 60 blocks");
}

static void status_line_with_free(void)
{
	char b[160];
	struct rec_status s = {.state = REC_STORED, .samples = 100, .rate_hz = 52,
			       .duration_ms = 1900, .dropped = 3, .downloaded = true};

	rec_format_status_free(b, sizeof b, &s, 57, 60, "2M, MTU 247, 30 ms");
	EXPECT_STR(b, "rec: stored, 100 samples, 52 Hz, 1.9 s, downloaded yes, dropped 3, "
		      "free 57 of 60 blocks, link 2M, MTU 247, 30 ms");
	s = (struct rec_status){.state = REC_IDLE};
	rec_format_status_free(b, sizeof b, &s, 60, 60, NULL);
	EXPECT_STR(b, "rec: idle, 0 samples, free 60 of 60 blocks");
	/* The old line is unchanged. */
	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: idle, 0 samples");
}

static bool still_n(struct rec_still *s, int n, const float a[3], const float g[3],
		    uint16_t minutes)
{
	bool r = false;

	for (int i = 0; i < n; i++) {
		r = rec_still_feed(s, a, g, 104, minutes);
	}
	return r;
}

static void still_detector(void)
{
	struct rec_still s;
	const float flat[3] = {0.1f, -0.2f, 9.75f}, rest[3] = {0.05f, 0.1f, -0.2f};
	const float tilted[3] = {6.9f, 0, 6.9f}; /* |a| 9.76: still, any way up */
	const float moving_g[3] = {0, 0.31f, 0}, heavy[3] = {0, 0, 10.4f}, light[3] = {0, 0, 9.2f};
	const int one_min = 60 * 104;

	rec_still_reset(&s);
	EXPECT_TRUE(!still_n(&s, one_min - 1, flat, rest, 1));
	EXPECT_TRUE(rec_still_feed(&s, tilted, rest, 104, 1)); /* the 6240th */
	EXPECT_TRUE(rec_still_feed(&s, flat, rest, 104, 1));  /* stays true */
	/* One movement starts the count again. */
	EXPECT_TRUE(!rec_still_feed(&s, flat, moving_g, 104, 1));
	EXPECT_TRUE(!still_n(&s, one_min - 1, flat, rest, 1));
	EXPECT_TRUE(rec_still_feed(&s, flat, rest, 104, 1));
	EXPECT_TRUE(!rec_still_feed(&s, heavy, rest, 104, 1));
	EXPECT_TRUE(!still_n(&s, 100, flat, rest, 1));
	EXPECT_TRUE(!rec_still_feed(&s, light, rest, 104, 1));
	/* Reset starts over. */
	still_n(&s, one_min, flat, rest, 1);
	rec_still_reset(&s);
	EXPECT_TRUE(!rec_still_feed(&s, flat, rest, 104, 1));
	/* Ten minutes. */
	rec_still_reset(&s);
	EXPECT_TRUE(!still_n(&s, 10 * one_min - 1, flat, rest, 10));
	EXPECT_TRUE(rec_still_feed(&s, flat, rest, 104, 10));
	/* 0 minutes: never. */
	rec_still_reset(&s);
	EXPECT_TRUE(!still_n(&s, 20 * one_min, flat, rest, 0));
	EXPECT_TRUE(!rec_still_feed(&s, flat, rest, 0, 1));
}

static void test_version_line(void)
{
	char buf[32];
	char small[10];

	EXPECT_TRUE(version_line(buf, sizeof(buf), 0, 0, 1) == 13);
	EXPECT_STR(buf, "version 0.0.1");
	EXPECT_TRUE(version_line(buf, sizeof(buf), 2, 13, 7) == 14);
	EXPECT_STR(buf, "version 2.13.7");
	EXPECT_TRUE(version_line(small, sizeof(small), 0, 0, 1) == -ENOSPC);
}

int main(void)
{
	label_is_trimmed_and_kept_byte_for_byte();
	label_takes_40_bytes_and_no_control_characters();
	line_pads_name_to_8();
	line_truncates_safely();
	tags();
	tally_counts_each_result();
	summary_omits_zero_skip_and_wait();
	imu_bounds();
	imu_out_of_range_message();
	ble_name_uses_last_two_bytes();
	crc32_check_value();
	sample_encodes_units_and_clamps();
	sample_nan_encodes_zero();
	sample_decode_inverts_encode();
	pool_parses_5_to_100_one_decimal();
	pool_line_matches_the_report();
	rest_parses_10_to_25_one_decimal();
	rest_line();
	clock_factor_from_a_long_recording_only();
	line_bytes_follow_mtu();
	data_line_format();
	status_lines();
	status_shows_dropped();
	report_round_trip();
	report_both_methods_until_settled();
	report_unknown_position_kept();
	report_power_cut_append();
	report_power_cut_pool();
	report_power_cut_delete();
	report_zero_lengths_erased();
	report_full_keeps_all();
	report_long_swim_spans_sectors();
	report_timed_temps_round_trip();
	report_old_temps_read_at_60s();
	report_temps_stop_at_512();
	report_numbers_never_reused();
	report_delete_in_progress_refused();
	report_delete_all_keeps_reports_after_its_mark();
	report_numbers_in_age_order();
	report_write_not_kept_is_an_error();
	report_unsettled_closed_incomplete();
	report_has_follows_deletes();
	report_power_cut_keeps_live_position();
	report_delete_stops_when_clearing_fails();
	report_mount_ignores_discard_erase_error();
	report_finish_returns_the_whole_error();
	report_power_cut_anywhere();
	clock_lines();
	clock_parses_unix_seconds();
	temp_lines();
	damaged_status_line();
	report_time_lines();
	report_list_lines();
	report_temp_lines();
	report_reading_lines();
	report_reply_lines();
	shake_one_spin_is_no();
	shake_bounce_is_no();
	shake_back_and_forth_is_yes();
	shake_slow_swings_ignored();
	shake_axes_not_mixed();
	shake_window_ends();
	shake_counts_on_after_yes();
	gyro_raw_to_rad_s();
	wake_rejected_lines();
	wake_rejected_count_saturates();
	wake_start_lines();
	wake_usr_press_rules();
	wake_arm_retry_lines();
	v2_header_round_trip();
	v1_header_is_free();
	v2_start_bytes();
	block_decode_kinds();
	blocks_scattered();
	blocks_missing_part();
	blocks_cut_off_last_part();
	blocks_choose();
	blocks_choose_empty();
	blocks_numbering();
	cut_off_part_count();
	writer_join_ahead();
	block_info_is_small();
	blocks_addr_across_edge();
	rec_list_lines();
	status_line_with_free();
	still_detector();
	test_version_line();

	if (failures) {
		printf("%d logic test failure(s)\n", failures);
		return 1;
	}
	printf("all logic tests passed\n");
	return 0;
}
