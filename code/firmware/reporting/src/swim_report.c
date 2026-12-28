/* The report lines (see swim_report in swim.h). Numbers are formatted with integers only, so
 * the firmware needs no floating-point printf. */
#include <math.h>
#include <stdio.h>

#include "swim_lengths.h"

#define LINE_MAX 160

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

/* appends to line at *len, never past LINE_MAX - 1 */
#define ADD(...)                                                                                   \
	do {                                                                                       \
		if (len < LINE_MAX) {                                                              \
			int w = snprintf(line + len, (size_t)(LINE_MAX - len), __VA_ARGS__);       \
			len = w < 0 ? len : (len + w < LINE_MAX ? len + w : LINE_MAX - 1);         \
		}                                                                                  \
	} while (0)
#define ADDF(fn, v)                                                                                \
	do {                                                                                       \
		if (len < LINE_MAX) {                                                              \
			int w = fn(line + len, LINE_MAX - len, v);                                 \
			len = w < 0 ? len : (len + w < LINE_MAX ? len + w : LINE_MAX - 1);         \
		}                                                                                  \
	} while (0)

int swim_report_lines(enum swim_pos pos, const struct swim_length *l, int n, bool truncated,
		      float pool_m, uint32_t dropped, void (*emit)(const char *line, void *ctx),
		      void *ctx)
{
	char line[LINE_MAX];
	int len, lines = 0, n_full = 0;
	long full_cycles = 0;
	float metres = 0;
	bool pool = pool_m > 0;

	if (pos != SWIM_POS_WRIST && pos != SWIM_POS_HEAD) {
		n = 0;
		truncated = false;
	}
	for (int i = 0; i < n; i++) {
		if (l[i].full) {
			n_full++;
			full_cycles += l[i].cycles;
		}
	}

	emit(pos == SWIM_POS_WRIST ? "swim position wrist"
	     : pos == SWIM_POS_HEAD ? "swim position head"
				    : "swim position ?",
	     ctx);
	lines++;

	len = 0;
	if (pool) {
		ADD("swim pool ");
		ADDF(put_metres, pool_m);
		ADD(" m");
	} else {
		ADD("swim pool unset");
	}
	emit(line, ctx);
	lines++;

	for (int i = 0; i < n; i++) {
		const struct swim_length *x = &l[i];

		len = 0;
		ADD("swim len %d: set %u, ", i + 1, (unsigned)x->set);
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
			/* build_lengths: partial = round(cycles * pool * full count / full cycles),
			 * Python's round takes halves to even, as rintf does */
			float m = x->full ? pool_m
					  : rintf((float)x->cycles * pool_m * (float)n_full /
						  (float)full_cycles);

			metres += m;
			ADD(", ");
			ADDF(put_metres, m);
			ADD(" m");
		}
		emit(line, ctx);
		lines++;
	}

	len = 0;
	ADD("swim end %d lengths, %d full, ", n, n_full);
	if (pool) {
		ADDF(put_metres, metres);
		ADD(" m, ");
	}
	ADD("dropped %lu", (unsigned long)dropped);
	if (truncated) {
		ADD(", truncated");
	}
	emit(line, ctx);
	lines++;
	return lines;
}
