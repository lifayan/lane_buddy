/* Host unit tests for the plain-C logic in src/logic/. Run with tests/host/run.sh. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "report_fmt.h"
#include "imu_math.h"
#include "ble_name.h"
#include "rec_format.h"
#include "swim_cfg.h"
#include "label_text.h"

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

static void header_round_trip_and_corruption(void)
{
	const struct rec_header h = {.rate_hz = 104, .samples = 6240, .start_ms = 1000, .stop_ms = 61000};
	struct rec_header got;
	uint8_t b[64];

	rec_header_encode(b, &h);
	EXPECT_TRUE(b[0] == 'R' && b[1] == 'E' && b[2] == 'C' && b[3] == '1' && b[63] == 0xFF);
	EXPECT_TRUE(rec_header_decode(b, &got) && got.samples == 6240 && got.rate_hz == 104 &&
		    got.stop_ms == 61000);
	b[9] ^= 1;
	EXPECT_TRUE(!rec_header_decode(b, &got));
	memset(b, 0xFF, sizeof b);
	EXPECT_TRUE(!rec_header_decode(b, &got));
}

static void partial_header_gives_rate(void)
{
	const struct rec_header h = {.rate_hz = 52};
	struct rec_header got;
	uint8_t b[64];

	/* What a start writes: magic, version and rate; the rest is written at stop. */
	rec_header_encode(b, &h);
	memset(b + 8, 0xFF, sizeof b - 8);
	EXPECT_TRUE(!rec_header_decode(b, &got));
	EXPECT_TRUE(rec_header_rate(b) == 52);
	memset(b, 0xFF, sizeof b);
	EXPECT_TRUE(rec_header_rate(b) == 0);
}

static void downloaded_mark_survives_in_header(void)
{
	const struct rec_header h = {.rate_hz = 104, .samples = 10, .start_ms = 0, .stop_ms = 100};
	struct rec_header got;
	uint8_t b[64];

	rec_header_encode(b, &h);
	EXPECT_TRUE(!rec_header_downloaded(b)); /* a fresh header: not downloaded */
	b[REC_DOWNLOADED_OFFSET] = REC_DOWNLOADED_MARK;
	EXPECT_TRUE(rec_header_downloaded(b));
	EXPECT_TRUE(rec_header_decode(b, &got) && got.samples == 10); /* outside the CRC */
	/* An incomplete recording (start bytes only) can be marked too. */
	memset(b + 8, 0xFF, sizeof b - 8);
	EXPECT_TRUE(!rec_header_downloaded(b));
	b[REC_DOWNLOADED_OFFSET] = REC_DOWNLOADED_MARK;
	EXPECT_TRUE(rec_header_downloaded(b) && rec_header_rate(b) == 104);
	/* Erased flash is not a downloaded recording. */
	memset(b, 0xFF, sizeof b);
	EXPECT_TRUE(!rec_header_downloaded(b));
}

static void autostart_only_when_nothing_is_lost(void)
{
	struct rec_status s = {.state = REC_IDLE};

	EXPECT_TRUE(rec_autostart_ok(&s));
	s = (struct rec_status){.state = REC_STORED, .samples = 5};
	EXPECT_TRUE(!rec_autostart_ok(&s));
	s.downloaded = true;
	EXPECT_TRUE(rec_autostart_ok(&s));
	s = (struct rec_status){.state = REC_INCOMPLETE, .samples = 5};
	EXPECT_TRUE(!rec_autostart_ok(&s));
	s.downloaded = true;
	EXPECT_TRUE(rec_autostart_ok(&s));
	s = (struct rec_status){.state = REC_RECORDING, .downloaded = true};
	EXPECT_TRUE(!rec_autostart_ok(&s));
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
	header_round_trip_and_corruption();
	partial_header_gives_rate();
	downloaded_mark_survives_in_header();
	autostart_only_when_nothing_is_lost();
	line_bytes_follow_mtu();
	data_line_format();
	status_lines();
	status_shows_dropped();

	if (failures) {
		printf("%d logic test failure(s)\n", failures);
		return 1;
	}
	printf("all logic tests passed\n");
	return 0;
}
