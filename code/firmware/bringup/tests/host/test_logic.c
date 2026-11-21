/* Host unit tests for the plain-C logic in src/logic/. Run with tests/host/run.sh. */
#include <stdio.h>
#include <string.h>

#include "report_fmt.h"
#include "imu_math.h"
#include "ble_name.h"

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

int main(void)
{
	line_pads_name_to_8();
	line_truncates_safely();
	tags();
	tally_counts_each_result();
	summary_omits_zero_skip_and_wait();
	imu_bounds();
	imu_out_of_range_message();
	ble_name_uses_last_two_bytes();

	if (failures) {
		printf("%d logic test failure(s)\n", failures);
		return 1;
	}
	printf("all logic tests passed\n");
	return 0;
}
