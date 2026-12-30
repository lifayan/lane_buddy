/* The public API: samples go to the stream; after every settle step both event methods re-run,
 * then the lengths and the position; finish settles and finalises the rest. */
#include "swim.h"

#include <stddef.h>

#include "swim_events.h"
#include "swim_lengths.h"
#include "swim_stream.h"

static struct {
	uint32_t samples;
	bool finished;
} g;

static float now_s(void)
{
	return (float)g.samples / swim_stream_rate();
}

void swim_reset(const struct swim_cfg *c)
{
	g.samples = 0;
	g.finished = false;
	swim_stream_reset(c->rate_hz, c->bias);
	swim_events_reset();
	swim_events_set_turn_rest(c->turn_rest_s);
	swim_lengths_reset(c->on_length);
}

void swim_feed(const float acc[3], const float gyr[3])
{
	if (g.finished) {
		return;
	}
	g.samples++;
	if (swim_stream_push(acc, gyr)) {
		swim_events_step();
		swim_lengths_step(now_s(), false);
	}
}

void swim_finish(void)
{
	if (g.finished) {
		return;
	}
	g.finished = true;
	swim_stream_finish();
	swim_events_finish();
	swim_lengths_step(now_s(), true);
}

uint32_t swim_samples(void)
{
	return g.samples;
}

float swim_time_s(void)
{
	return now_s();
}

enum swim_pos swim_position(void)
{
	return swim_lengths_position();
}

int swim_lengths(enum swim_pos method, const struct swim_length **out)
{
	return swim_lengths_get(method, out);
}

bool swim_truncated(enum swim_pos method)
{
	return swim_lengths_truncated(method);
}

void swim_get_bias(float out[3])
{
	swim_stream_bias(out);
}

int swim_report(void (*emit)(const char *line, void *ctx), void *ctx, float pool_m,
		uint32_t dropped)
{
	enum swim_pos pos = swim_position();
	const struct swim_length *l = NULL;
	int n = swim_lengths(pos, &l);

	return swim_report_lines(pos, l, n, swim_truncated(pos), pool_m, dropped, emit, ctx);
}

int swim_report_begin(struct swim_report_view *v)
{
	const struct swim_length *l;

	v->pos = swim_position();
	v->n = swim_lengths(v->pos, &l);
	v->truncated = swim_truncated(v->pos);
	return swim_report_count(v->pos, v->n);
}

int swim_report_line(const struct swim_report_view *v, int i, char *buf, int size, float pool_m,
		     uint32_t dropped)
{
	const struct swim_length *l = NULL;

	(void)swim_lengths(v->pos, &l);
	return swim_report_format(v->pos, l, v->n, v->truncated, pool_m, dropped, i, buf, size);
}
