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

void swim_report_sum_init(struct swim_report_sum *s, enum swim_pos pos, bool truncated)
{
	s->pos = pos;
	s->n = 0;
	s->n_full = 0;
	s->full_cycles = 0;
	s->truncated = truncated;
}

void swim_report_sum_add(struct swim_report_sum *s, const struct swim_length *l)
{
	s->n++;
	if (l->full) {
		s->n_full++;
		s->full_cycles += l->cycles;
	}
}

int swim_report_sum_count(const struct swim_report_sum *s)
{
	return swim_report_count(s->pos, s->n);
}

float swim_report_metres(const struct swim_report_sum *s, const struct swim_length *x,
			 float pool_m)
{
	if (!(pool_m > 0) || !(x->full || s->n_full > 0)) {
		return 0;
	}
	return length_metres(x, pool_m, s->n_full, s->full_cycles);
}

int swim_report_stream_line(const struct swim_report_sum *s, int i, const struct swim_length *x,
			    float pool_m, float metres, uint32_t dropped, char *line, int cap)
{
	bool known = s->pos == SWIM_POS_WRIST || s->pos == SWIM_POS_HEAD;
	int n = known ? s->n : 0, n_full = known ? s->n_full : 0;
	bool truncated = known && s->truncated;
	int len = 0;
	bool pool = pool_m > 0;

	if (cap <= 0 || i < 0 || i >= n + 3 || (i >= 2 && i < n + 2 && x == NULL)) {
		return -1;
	}
	line[0] = '\0';

	if (i == 0) {
		ADD("%s", s->pos == SWIM_POS_WRIST ? "swim position wrist"
			  : s->pos == SWIM_POS_HEAD ? "swim position head"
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
			ADDF(put_metres, swim_report_metres(s, x, pool_m));
			ADD(" m");
		}
	} else {
		ADD("swim end %d lengths, %d full, ", n, n_full);
		if (pool) {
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

int swim_report_format(enum swim_pos pos, const struct swim_length *l, int n, bool truncated,
		       float pool_m, uint32_t dropped, int i, char *line, int cap)
{
	struct swim_report_sum s;
	float metres = 0;

	swim_report_sum_init(&s, pos, truncated);
	for (int k = 0; k < n; k++) {
		swim_report_sum_add(&s, &l[k]);
	}
	if (i == swim_report_sum_count(&s) - 1) {
		for (int k = 0; k < s.n && swim_report_sum_count(&s) > 3; k++) {
			metres += swim_report_metres(&s, &l[k], pool_m);
		}
	}
	return swim_report_stream_line(&s, i, i >= 2 && i - 2 < n ? &l[i - 2] : NULL, pool_m,
				       metres, dropped, line, cap);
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
