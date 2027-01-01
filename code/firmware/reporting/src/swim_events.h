/* Wall turns, stops and rests from the settled peak lists of swim_stream, by both methods of
 * code/scripts/swim/swim.py: find_events_wrist (the wrist orientation at firm arm cycles) and
 * find_events (head roll peaks as the cycles, the head yaw as the heading).
 *
 * After every settle step the finders re-run over a trailing window (wrist: from the newest
 * decided pause on, so that it can keep merging gaps, else from the oldest peak in the rings;
 * head: 100 s, from the newest final event's next, as the head yaw is kept 120 s) and the
 * events that can no longer change
 * are appended, oldest first, to a frozen list per method. An event is final once the settle
 * line is 10 s past its next (22 s past a head scan turn), and no gap between cycles that is
 * still undecided (its end, or the 10 s after it, not settled) could change it:
 *  - wrist: merge into the pause and be at least as long as its own gap, or start inside the
 *    pause and split it; also the first 3 firm cycles after the pause have settled, however
 *    late, as its yaw uses them. A pause that is no event is decided the same way before any
 *    later one, as it may still become one;
 *  - head: become a turn less than 10 s after a turn, a turn or rest within 2 s of a stop, or
 *    any event within 10 s of a scan turn.
 * Gaps that can no longer be pause candidates (no swimming before them, or cycles 4 s apart
 * already settled after them) never hold an event back. Final events never change.
 *
 * Times are seconds since the start of the recording. Static state, one stream at a time. */
#ifndef SWIM_EVENTS_H
#define SWIM_EVENTS_H

#include <stdint.h>

#include "swim.h"

enum swim_event_kind { SWIM_TURN = 1, SWIM_STOP, SWIM_REST };

/* A pause is a turn-around when the heading changes by more than this, degrees: a turn, or a rest
 * at a wall (swim_lengths). */
#define SWIM_TURN_DEG 100.0f

/* end: the last cycle before the pause; next: the first cycle after it (equal for a head turn
 * found by the heading scan alone); yaw: degrees turned; final_at: the time of the newest
 * sample fed when the event became final (0 for an event that is not final). */
struct swim_event {
	float end, next;
	uint8_t kind;
	int16_t yaw;
	float final_at;
};

/* Forgets every event; call with swim_stream_reset. */
void swim_events_reset(void);

/* The wrist's turn rest threshold, seconds, as swim_cfg.turn_rest_s has it; swim_events_reset
 * puts back the default. */
void swim_events_set_turn_rest(float s);

/* The events the wrist (head) method decides now over the trailing window, from the peaks
 * settled up to upto (normally swim_stream_settled_s()), final or not, oldest first, at most
 * max of them; returns their count. final_at is 0. Not to be called from inside push. */
int swim_events_wrist(float upto, struct swim_event *out, int max);
int swim_events_head(float upto, struct swim_event *out, int max);

/* Call whenever swim_stream_push returns true: re-runs both methods and freezes what is final. */
void swim_events_step(void);

/* Call after swim_stream_finish: every event decided by then becomes final. */
void swim_events_finish(void);

/* The frozen events of a method (SWIM_POS_WRIST or SWIM_POS_HEAD), oldest first, at most
 * SWIM_MAX_EVENTS; NULL and *n = 0 for any other value. */
const struct swim_event *swim_final_events(enum swim_pos method, int *n);

/* Where the method's next final events can start, after the latest step: the start of the first
 * pause (wrist: its first gap; head: the event's end, or the scan turn's time) that was decided
 * but not yet final, INFINITY when every decided one is final (always after finish), -INFINITY
 * before the first step. An event not yet final either starts there or later, or comes from a
 * gap whose end (head scan turn: whose time + 12 s) has not yet settled 10 s. */
float swim_events_pending(enum swim_pos method);

#endif
