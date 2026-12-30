#include "report_lines.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

#include "clock_temp_fmt.h"

/* Whole when whole, else one decimal, as the swim report writes metres. */
static void metres_text(char out[24], float m)
{
	long t = lrintf(m * 10);

	if (t < 0) {
		t = 0;
	}
	if (t % 10 == 0) {
		snprintf(out, 24, "%ld", t / 10);
	} else {
		snprintf(out, 24, "%ld.%ld", t / 10, t % 10);
	}
}

/* Days since 1970-01-01 to a civil date (H. Hinnant's days_from_civil, inverted). */
static void civil(int64_t days, int64_t *y, unsigned *m, unsigned *d)
{
	int64_t z = days + 719468;
	int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;

	*d = doy - (153 * mp + 2) / 5 + 1;
	*m = mp < 10 ? mp + 3 : mp - 9;
	*y = (int64_t)yoe + era * 400 + (*m <= 2);
}

int report_time_format(char *out, size_t cap, int64_t s)
{
	int64_t y;
	unsigned mo, d, sec;

	if (s < 0) {
		return snprintf(out, cap, "time unknown");
	}
	civil(s / 86400, &y, &mo, &d);
	sec = (unsigned)(s % 86400);
	return snprintf(out, cap, "%04" PRId64 "-%02u-%02uT%02u:%02u:%02uZ", y, mo, d, sec / 3600,
			sec / 60 % 60, sec % 60);
}

static const char *status_text(uint8_t st)
{
	return st == REPORT_IN_PROGRESS ? "in progress"
	       : st == REPORT_COMPLETE	? "complete"
					: "incomplete";
}

int report_list_format(char *out, size_t cap, const struct report_meta *m, float metres)
{
	char when[32], dist[24];

	report_time_format(when, sizeof when, m->start_unix);
	if (m->pool_m > 0) {
		metres_text(dist, metres);
		return snprintf(out, cap, "report %" PRIu32 ": %s, %s, %u lengths, %s m", m->number,
				when, status_text(m->status), (unsigned)m->lengths, dist);
	}
	return snprintf(out, cap, "report %" PRIu32 ": %s, %s, %u lengths, pool unset", m->number,
			when, status_text(m->status), (unsigned)m->lengths);
}

int report_end_format(char *out, size_t cap, int count, int free)
{
	if (free <= 0) {
		return snprintf(out, cap, "report end %d reports, full", count);
	}
	return snprintf(out, cap, "report end %d reports, %d free", count, free);
}

int report_temp_format(char *out, size_t cap, const struct report_temps *t)
{
	char v[6][16];

	if (t->imu.count == 0 && t->chip.count == 0) {
		return snprintf(out, cap, "report temp none");
	}
	temp_degrees(v[0], t->imu.count ? t->imu.median : NAN);
	temp_degrees(v[1], t->imu.count ? t->imu.start : NAN);
	temp_degrees(v[2], t->imu.count ? t->imu.end : NAN);
	temp_degrees(v[3], t->chip.count ? t->chip.median : NAN);
	temp_degrees(v[4], t->chip.count ? t->chip.start : NAN);
	temp_degrees(v[5], t->chip.count ? t->chip.end : NAN);
	return snprintf(out, cap,
			"report temp imu %s C (start %s, end %s), chip %s C (start %s, end %s)",
			v[0], v[1], v[2], v[3], v[4], v[5]);
}

int report_reading_format(char *out, size_t cap, int i, uint32_t t_ds, float imu_c,
			  float chip_c)
{
	char imu[16], chip[16];

	temp_degrees(imu, imu_c);
	temp_degrees(chip, chip_c);
	return snprintf(out, cap, "report temp %d: %" PRIu32 ".%" PRIu32 " s, imu %s C, chip %s C",
			i, t_ds / 10, t_ds % 10, imu, chip);
}

int report_temps_end_format(char *out, size_t cap, int count)
{
	return snprintf(out, cap, "report temps end %d", count);
}

int report_pool_format(char *out, size_t cap, uint32_t number, float pool_m)
{
	char dist[24];

	if (!(pool_m > 0) || lrintf(pool_m * 10) <= 0) {
		return snprintf(out, cap, "report %" PRIu32 " pool unset", number);
	}
	metres_text(dist, pool_m);
	return snprintf(out, cap, "report %" PRIu32 " pool %s m", number, dist);
}

int report_deleted_format(char *out, size_t cap, uint32_t number)
{
	return snprintf(out, cap, "report %" PRIu32 " deleted", number);
}

int report_error_format(char *out, size_t cap, int err, uint32_t number)
{
	if (number == 0 && err != -ENOSPC) {
		return snprintf(out, cap, "report: error, flash error (%d)", err);
	}
	switch (err) {
	case -EBUSY:
		return snprintf(out, cap, "report: error, report %" PRIu32 " is in progress", number);
	case -ENOENT:
		return snprintf(out, cap, "report: error, no report %" PRIu32, number);
	case -ENOSPC:
		return snprintf(out, cap, "report: error, report storage full");
	case -EAGAIN:
		return snprintf(out, cap, "report: error, report changed, run report show again");
	default:
		return snprintf(out, cap, "report: error, flash error (%d)", err);
	}
}

int report_saving_format(char *out, size_t cap, int number)
{
	if (number > 0) {
		return snprintf(out, cap, "swim saving report %d", number);
	}
	if (number == -ENOSPC) {
		return snprintf(out, cap, "swim not saved, report storage full");
	}
	return snprintf(out, cap, "swim not saved, report storage error");
}

int report_saving_failed(int number, int err, unsigned int kept)
{
	if (err == -ENOSPC) {
		return kept > 0 ? number : -ENOSPC;
	}
	return -EIO;
}
