/* On-board swim analysis: the public API and the sizes shared by the library's parts.
 * Plain C11, no Zephyr, no malloc. One analysis at a time (static state, no locking).
 *
 * Feed it the samples of a recording; it finds wall turns, stops and rests and builds lengths by
 * two methods side by side (the wrist's arm cycles and orientation, the head's roll and heading),
 * decides from the motion which position the board is worn in, and gives the report lines. Times
 * are seconds since the first sample (sample index / rate). */
#ifndef SWIM_H
#define SWIM_H

#include <stdbool.h>
#include <stdint.h>

#define SWIM_RATE_HZ 104     /* the nominal recording rate */
#define SWIM_MAX_RATE_HZ 110 /* buffers are sized for this; a board's real rate may be 2% fast */
#define SWIM_BUF_S 20
#define SWIM_SETTLE_S 6
#define SWIM_STEP_S 1
#define SWIM_MAX_PEAKS 256
#define SWIM_MAX_EVENTS 256 /* per method: turns, stops and rests; more than the lengths */
#define SWIM_MAX_LENGTHS 200
/* swim_cfg.turn_rest_s: the default and the range it is clamped to, seconds. */
#define SWIM_TURN_REST_DEFAULT_S 15.0f
#define SWIM_TURN_REST_MIN_S 10.0f
#define SWIM_TURN_REST_MAX_S 25.0f

enum swim_pos { SWIM_POS_UNKNOWN, SWIM_POS_WRIST, SWIM_POS_HEAD };

enum swim_stroke { SWIM_STROKE_UNKNOWN, SWIM_STROKE_FREE, SWIM_STROKE_BACK };

/* One length: from the first cycle after one boundary (turn or rest) to the last cycle before
 * the next. set counts from 1 and goes up after every rest; cycles are arm cycles (wrist firm
 * peaks, head roll peaks), strokes are twice that; full when both boundaries are turns; stops
 * strictly inside; stroke an enum swim_stroke; breaths counted on the head, -1 on the wrist;
 * final_at the time of the newest sample fed when the length became final. */
struct swim_length {
	uint16_t set;
	float start, end;
	uint16_t cycles;
	bool full;
	uint8_t stops;
	uint8_t stroke;
	int16_t breaths;
	float final_at;
};

/* rate_hz: the board's real sample rate (nominal x its clock factor), 1 .. SWIM_MAX_RATE_HZ.
 * bias: gyro bias (rad/s) to use until the stream measures one. on_length (may be NULL): called
 * once per length as it becomes final, by either method (method is an enum swim_pos), from
 * inside swim_feed or swim_finish. turn_rest_s: a wrist wall turn whose pause lasts this long or
 * longer is a rest (a new set), clamped to SWIM_TURN_REST_MIN_S .. SWIM_TURN_REST_MAX_S; 0 or
 * less, or not finite: SWIM_TURN_REST_DEFAULT_S. */
struct swim_cfg {
	float rate_hz;
	float bias[3];
	void (*on_length)(int method, const struct swim_length *l);
	float turn_rest_s;
};

/* Starts a new analysis. */
void swim_reset(const struct swim_cfg *c);
/* One sample: acc in m/s^2, gyr in rad/s. */
void swim_feed(const float acc[3], const float gyr[3]);
/* Settles and finalises everything up to the last sample; feed nothing after it. */
void swim_finish(void);
/* Samples fed since swim_reset. */
uint32_t swim_samples(void);
/* The analysis's time in seconds: the samples fed over its rate (the lengths' time base). */
float swim_time_s(void);
/* The position decided from the motion; SWIM_POS_UNKNOWN until it settles. Once set it stays. */
enum swim_pos swim_position(void);
/* The final lengths of a method (SWIM_POS_WRIST or SWIM_POS_HEAD), oldest first; returns their
 * count (0 and *out NULL for any other method). */
int swim_lengths(enum swim_pos method, const struct swim_length **out);
/* Whether a method's lengths stopped at SWIM_MAX_LENGTHS (or its events at SWIM_MAX_EVENTS), or
 * a boundary had to be decided without all it depends on (a merge chain over too many items). */
bool swim_truncated(enum swim_pos method);
/* The gyro bias in use now (rad/s). */
void swim_get_bias(float out[3]);

/* The report as lines (no newline), each passed to emit, with the settled position's lengths:
 *   swim position wrist|head|?
 *   swim pool 50 m                      (or: swim pool unset)
 *   swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle[, breaths
 *     21][, 50 m]
 *   swim end 9 lengths, 8 full[, 527 m], dropped 0[, truncated]
 * pool_m <= 0 means unset; dropped is the count of samples the caller could not feed. Returns
 * the number of lines. */
int swim_report(void (*emit)(const char *line, void *ctx), void *ctx, float pool_m,
		uint32_t dropped);

/* The same report, one line at a time, so a caller can print each line without holding its lock
 * on the analysis. swim_report_begin fixes what the report covers (the position, the final lengths
 * so far, truncation) and returns the line count; swim_report_line writes line i (0 .. count - 1)
 * of that report, exactly as swim_report emits it, into buf (size bytes; SWIM_REPORT_LINE_MAX
 * always fits) and returns its length, or -1 when i is out of range. Final lengths never change,
 * so a view stays valid while more samples are fed, until the next swim_reset. */
#define SWIM_REPORT_LINE_MAX 160
struct swim_report_view {
	enum swim_pos pos;
	int n;
	bool truncated;
};
int swim_report_begin(struct swim_report_view *v);
int swim_report_line(const struct swim_report_view *v, int i, char *buf, int size, float pool_m,
		     uint32_t dropped);

/* The same report streamed: for lengths read one at a time (a saved report on flash), with
 * nothing held but the totals. Add every length to a sum (oldest first), then for each line i
 * (0 .. swim_report_sum_count - 1) call swim_report_stream_line, giving length i - 2 as x for the
 * length lines (NULL otherwise) and, for the last line, metres: the sum of swim_report_metres
 * over all the lengths, oldest first. The lines equal swim_report_format's byte for byte. */
struct swim_report_sum {
	enum swim_pos pos;
	int n, n_full;
	long full_cycles;
	bool truncated;
};
void swim_report_sum_init(struct swim_report_sum *s, enum swim_pos pos, bool truncated);
void swim_report_sum_add(struct swim_report_sum *s, const struct swim_length *l);
int swim_report_sum_count(const struct swim_report_sum *s);
/* The distance length x counts for in the report (0 when the pool is unset, or when x is a part
 * and no length is full): the rule the length lines and the end line use. */
float swim_report_metres(const struct swim_report_sum *s, const struct swim_length *x,
			 float pool_m);
/* Line i into line (cap bytes, cut at cap - 1); its length, or -1 when i is out of range or a
 * length line has no x. */
int swim_report_stream_line(const struct swim_report_sum *s, int i, const struct swim_length *x,
			    float pool_m, float metres, uint32_t dropped, char *line, int cap);

#endif
