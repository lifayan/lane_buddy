#include "shake_check.h"

#include <string.h>

void shake_reset(struct shake_state *s, const struct shake_cfg *c)
{
	memset(s, 0, sizeof *s);
	s->cfg = *c;
}

int shake_reversals(const struct shake_state *s)
{
	int best = 0;

	for (int axis = 0; axis < 3; axis++) {
		if (s->count[axis] > best) {
			best = s->count[axis];
		}
	}
	return best;
}

enum shake_verdict shake_feed(struct shake_state *s, const float g[3], uint32_t dt_ms)
{
	s->elapsed_ms += dt_ms;
	if (s->elapsed_ms <= s->cfg.window_ms) {
		for (int axis = 0; axis < 3; axis++) {
			int8_t sign = g[axis] > s->cfg.rad_s    ? 1
				      : g[axis] < -s->cfg.rad_s ? -1
								: 0;

			if (sign == 0) {
				continue;
			}
			if (s->sign[axis] == -sign) {
				s->count[axis]++;
			}
			s->sign[axis] = sign;
		}
	}
	if (shake_reversals(s) >= s->cfg.reversals) {
		return SHAKE_YES;
	}
	return s->elapsed_ms >= s->cfg.window_ms ? SHAKE_NO : SHAKE_MORE;
}
