/* Decides whether a wake was a real shake: the rotation must go back and forth, fast, unlike a
 * knock or a drop. Plain C, no Zephyr headers. code/scripts/shake_replay.py mirrors this rule
 * over recordings.
 *
 * A reversal: on one gyro axis, a swing beyond +rad_s after one beyond -rad_s (or the reverse).
 * Samples from -rad_s to +rad_s, both included, leave the last swing's direction as it was. The
 * first swing is not a reversal, and swings on different axes are never paired.
 */
#ifndef SHAKE_CHECK_H
#define SHAKE_CHECK_H

#include <stdint.h>

struct shake_cfg {
	float rad_s;        /* a swing is faster than this */
	int reversals;      /* this many on one axis is a shake */
	uint32_t window_ms; /* counted from shake_reset */
};

struct shake_state {
	struct shake_cfg cfg;
	uint32_t elapsed_ms;
	int8_t sign[3]; /* direction of each axis's last swing: +1, -1, or 0 for none yet */
	int count[3];   /* reversals on each axis */
};

enum shake_verdict {
	SHAKE_MORE, /* undecided: feed the next sample */
	SHAKE_YES,
	SHAKE_NO,
};

void shake_reset(struct shake_state *s, const struct shake_cfg *c);

/* One gyro sample (rad/s, x y z) dt_ms after the previous one (the first: after shake_reset).
 * Returns SHAKE_YES as soon as an axis reaches the reversal count, and SHAKE_NO once window_ms
 * has passed without that. A sample at exactly window_ms counts. Samples up to the window's end
 * are still counted after SHAKE_YES; later ones are ignored and the verdict stays.
 */
enum shake_verdict shake_feed(struct shake_state *s, const float g[3], uint32_t dt_ms);

/* Reversals on the best axis so far. */
int shake_reversals(const struct shake_state *s);

#endif
