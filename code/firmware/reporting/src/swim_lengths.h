/* Lengths, sets and stroke type from the final events, by both methods, and the position
 * decision, following build_lengths and wrist_stroke_feature in code/scripts/swim/swim.py.
 *
 * Boundaries are turn and rest events plus every gap of 25 s or more between cycles (wrist: firm
 * peaks; head: roll peaks), which is a rest. Rests less than 10 s apart are one; a turn or stop
 * whose [end, next] overlaps a rest is absorbed into it (the rest widens), until none does; the
 * turns left over less than 10 s apart are one. The first length starts at the first cycle, the
 * last ends at the last; a length without a cycle is dropped (the set still goes up across it).
 *
 * A length is full when both of its boundaries are at a wall: a turn, or a rest where the swimmer
 * turned around (a rest event of |yaw| over SWIM_TURN_DEG, or one that absorbed a turn) or, on
 * the wrist, across which the stroke changes between freestyle and backstroke (at least 4 firm
 * cycles within 10 s on each side). A rest with no such sign (a long cycle gap, a stop, a rest
 * of small yaw) is mid-pool. A length next to a rest is full only if it also looks like a length:
 * at least half the cycles and at most twice the time of the median of the last 3 full lengths,
 * so that a stop a few strokes after a wall, turning back, is no length.
 *
 * A boundary is final, and with it the length that ends there, once nothing that becomes final
 * later can merge with it or absorb it: the method's next final event cannot start before its
 * next + 10 s (swim_events_pending), and a cycle at or after next + 10 s has settled far enough
 * that every gap before it is decided. Static state, one analysis at a time. */
#ifndef SWIM_LENGTHS_H
#define SWIM_LENGTHS_H

#include <stdbool.h>
#include <stdint.h>

#include "swim.h"
#include "swim_events.h"

/* Wrist stroke type: backstroke when the median gz / |g| at the length's firm peaks is below this
 * (Task 2, measured on 26 and 28 Dec 2026). */
#define SWIM_WRIST_BACK_THRESHOLD (-0.185f)

/* Forgets every length and the position; call with swim_stream_reset and swim_events_reset. */
void swim_lengths_reset(void (*on_length)(int method, const struct swim_length *l));

/* Call after swim_events_step (at_end false) or swim_events_finish (at_end true). now: the time
 * of the newest sample fed, stamped into final_at. Updates the position, then appends each
 * method's lengths that are final, calling on_length for each. */
void swim_lengths_step(float now, bool at_end);

enum swim_pos swim_lengths_position(void);
int swim_lengths_get(enum swim_pos method, const struct swim_length **out);
bool swim_lengths_truncated(enum swim_pos method);

/* build_lengths over a whole recording at once: ev the events (any order), cyc the cycle times
 * (ascending). Writes at most max lengths to out and returns their count; *truncated tells if
 * there were more, or if a chain of merges spanning more than one build's items (48) had to be
 * cut, so a boundary may differ from build_lengths. stroke is unknown, breaths -1 and final_at 0
 * (no stream behind them), so no rest is a wall by a stroke change here. */
int swim_build_lengths(const struct swim_event *ev, int nev, const float *cyc, int ncyc,
		       struct swim_length *out, int max, bool *truncated);

/* The line count of the report for this position and length count (in swim_report.c). */
int swim_report_count(enum swim_pos pos, int n);
/* Line i of that report into line (cap bytes, cut at cap - 1); its length, or -1 when i is out of
 * range. */
int swim_report_format(enum swim_pos pos, const struct swim_length *l, int n, bool truncated,
		       float pool_m, uint32_t dropped, int i, char *line, int cap);
/* The report lines of swim_report for the given position and lengths (in swim_report.c). */
int swim_report_lines(enum swim_pos pos, const struct swim_length *l, int n, bool truncated,
		      float pool_m, uint32_t dropped, void (*emit)(const char *line, void *ctx),
		      void *ctx);

#endif
