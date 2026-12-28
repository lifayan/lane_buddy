/* The report lines (see swim_report in swim.h). Numbers are formatted with integers only, so
 * the firmware needs no floating-point printf. */
#include <math.h>
#include <stdio.h>

#include "swim_lengths.h"

#define LINE_MAX SWIM_REPORT_LINE_MAX

static const char *const stroke_name[] = {"?", "freestyle", "backstroke"};

/* v >= 0 with one decimal */
static int put_tenths(char *buf, int size, float v)
{
	long t = lrintf(v * 10);

	if (t < 0) {
		t = 0;
	}
	return snprintf(buf, (size_t)size, "%ld.%ld", t / 10, t % 10);
}

/* metres: whole when whole, else one decimal */
static int put_metres(char *buf, int size, float v)
{
	long t = lrintf(v * 10);

	if (t < 0) {
		t = 0;
	}
	if (t % 10 == 0) {
		return snprintf(buf, (size_t)size, "%ld", t / 10);
	}
	return snprintf(buf, (size_t)size, "%ld.%ld", t / 10, t % 10);
}

/* appends to line at len, never past cap - 1 */
#define ADD(...)                                                                                   \
	do {                                                                                       \
		if (len < cap) {                                                                   \
			int w = snprintf(line + len, (size_t)(cap - len), __VA_ARGS__);            \
			len = w < 0 ? len : (len + w < cap ? len + w : cap - 1);                   \
		}                                                                                  \
	} while (0)
#define ADDF(fn, v)                                                                                \
	do {                                                                                       \
		if (len < cap) {                                                                   \
			int w = fn(line + len, cap - len, v);                                      \
			len = w < 0 ? len : (len + w < cap ? len + w : cap - 1);                   \
		}                                                                                  \
	} while (0)

/* The distance of length x: the pool for a full one, else build_lengths's partial = round(cycles
 * * pool * full count / full cycles), Python's round taking halves to even as rintf does. */
static float length_metres(const struct swim_length *x, float pool_m, int n_full, long full_cycles)
{
	return x->full ? pool_m
		       : rintf((float)x->cycles * pool_m * (float)n_full / (float)full_cycles);
}

int swim_report_count(enum swim_pos pos, int n)
{
	return (pos == SWIM_POS_WRIST || pos == SWIM_POS_HEAD ? n : 0) + 3;
}

int swim_report_format(enum swim_pos pos, const struct swim_length *l, int n, bool truncated,
		       float pool_m, uint32_t dropped, int i, char *line, int cap)
{
	int len = 0, n_full = 0;
	long full_cycles = 0;
	bool pool = pool_m > 0;

	if (pos != SWIM_POS_WRIST && pos != SWIM_POS_HEAD) {
		n = 0;
		truncated = false;
	}
	if (cap <= 0 || i < 0 || i >= n + 3) {
		return -1;
	}
	line[0] = '\0';
	for (int k = 0; k < n; k++) {
		if (l[k].full) {
			n_full++;
			full_cycles += l[k].cycles;
		}
	}

	if (i == 0) {
		ADD("%s", pos == SWIM_POS_WRIST ? "swim position wrist"
			  : pos == SWIM_POS_HEAD ? "swim position head"
						 : "swim position ?");
	} else if (i == 1) {
		if (pool) {
			ADD("swim pool ");
			ADDF(put_metres, pool_m);
			ADD(" m");
		} else {
			ADD("swim pool unset");
		}
	} else if (i < n + 2) {
		const struct swim_length *x = &l[i - 2];

		ADD("swim len %d: set %u, ", i - 1, (unsigned)x->set);
		ADDF(put_tenths, x->start);
		ADD(" s, ");
		ADDF(put_tenths, x->end - x->start);
		ADD(" s, %ld strokes, %s, stops %u, stroke %s", 2L * x->cycles,
		    x->full ? "full" : "part", (unsigned)x->stops,
		    stroke_name[x->stroke <= SWIM_STROKE_BACK ? x->stroke : 0]);
		if (x->breaths >= 0) {
			ADD(", breaths %d", x->breaths);
		}
		if (pool && (x->full || n_full > 0)) {
			ADD(", ");
			ADDF(put_metres, length_metres(x, pool_m, n_full, full_cycles));
			ADD(" m");
		}
	} else {
		ADD("swim end %d lengths, %d full, ", n, n_full);
		if (pool) {
			float metres = 0;

			for (int k = 0; k < n; k++) {
				if (l[k].full || n_full > 0) {
					metres += length_metres(&l[k], pool_m, n_full, full_cycles);
				}
			}
			ADDF(put_metres, metres);
			ADD(" m, ");
		}
		ADD("dropped %lu", (unsigned long)dropped);
		if (truncated) {
			ADD(", truncated");
		}
	}
	return len;
}

int swim_report_lines(enum swim_pos pos, const struct swim_length *l, int n, bool truncated,
		      float pool_m, uint32_t dropped, void (*emit)(const char *line, void *ctx),
		      void *ctx)
{
	char line[LINE_MAX];
	int count = swim_report_count(pos, n);

	for (int i = 0; i < count; i++) {
		swim_report_format(pos, l, n, truncated, pool_m, dropped, i, line, LINE_MAX);
		emit(line, ctx);
	}
	return count;
}
