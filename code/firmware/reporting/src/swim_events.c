#include "swim_events.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#include "swim_orient.h"
#include "swim_stream.h"

#define TURN_DEG SWIM_TURN_DEG
#define SCAN_DEG 120.0f
#define STOP_S 5.0f
#define REST_S 60.0f
/* A wall turn (twist over TURN_DEG) whose pause lasts turn_rest_s or longer is a rest, a new set,
 * as a watch's auto rest; by default 15 s: the filmed wall turns took 1.6 to 9.7 s, the wall rests
 * 27.5 and 34 s. */
#define FIRM_REST_S 25.0f /* firm cycles this far apart around a pause: a rest (build_lengths') */
#define GAP_S 2.0f      /* a loose gap this long is a pause */
#define K_CYCLES 3      /* wrist: firm cycles each side of a pause */
#define MERGE_S 10.0f   /* pauses (turns) this close are one */
#define SPAN_S 30.0f    /* wrist: a merged pause stays shorter than this */
#define SWIM_WIN_S 10.0f /* swimming is checked over this long each side */
#define YAW_HIST_S 119.5f /* swim_head_yaw_median keeps 120 s */
#define HEAD_WINDOW_S 100.0f /* the head finder: every yaw it reads stays in that history */
#define DECIDE_S 10.0f  /* a pause is decided once this much after it has settled */
#define SCAN_FINAL_S 22.0f
#define SCAN_STEP_S 0.5f
#define TOL 0.01f
#define RUN_MAX 64
#define PI_F 3.14159265358979f

/* An event as a finder decides it, with what the finalisation needs: the span [s, x] it covers
 * (a wrist pause can merge several gaps), whether it is a head scan turn, and whether a wrist
 * pause still waits for firm cycles after it. A wrist pause that is no event (yet) is kept with
 * kind 0: it must be decided before any later pause, as it may still become one. */
struct run_ev {
	struct swim_event ev;
	float s, x;
	float n0; /* the end of its first gap: two wrist pauses can start at the same cycle */
	bool scan, wait;
};

/* A peak ring as a plain array of its first m entries (those up to upto). */
struct pk {
	const struct swim_peaks *p;
	int m;
};

struct method_state {
	struct swim_event fin[SWIM_MAX_EVENTS];
	int n;
	bool have;      /* s, n0 and x are set */
	float s, n0, x; /* the newest decided pause (wrist) or final event (head) */
	float pending;  /* s of the first decided pause or event not yet final; INFINITY if none */
};

static struct {
	struct method_state wrist, head;
	bool have_anchor;
	float anchor;   /* head scan grid: the first head roll peak ever + 8 s */
	int32_t scan_k; /* head scan grid points before this are settled non-turns */
	float turn_rest_s; /* see swim_events_set_turn_rest */
} st;

static struct run_ev run[RUN_MAX];

static float at(const struct pk *l, int j)
{
	return l->p->t[(l->p->first + j) % SWIM_MAX_PEAKS];
}

static struct pk pk_of(const struct swim_peaks *p, float upto)
{
	struct pk l = {p, p->n};

	while (l.m > 0 && at(&l, l.m - 1) > upto) {
		l.m--;
	}
	return l;
}

/* The first index whose time is >= t (m when none). */
static int lower(const struct pk *l, float t)
{
	int lo = 0, hi = l->m;

	while (lo < hi) {
		int mid = (lo + hi) / 2;

		if (at(l, mid) < t) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo;
}

/* The first index whose time is > t (m when none). */
static int upper(const struct pk *l, float t)
{
	int j = lower(l, t);

	while (j < l->m && at(l, j) <= t) {
		j++;
	}
	return j;
}

/* swim.py's swimming(a, b): at least 4 cycles in [a, b], none 4 s or more apart. */
static bool swimming(const struct pk *l, float a, float b)
{
	int j = lower(l, a), c = 0;
	float prev = 0;

	for (; j < l->m && at(l, j) <= b; j++, c++) {
		float t = at(l, j);

		if (c > 0 && t - prev >= 4.0f) {
			return false;
		}
		prev = t;
	}
	return c >= 4;
}

/* A gap (e, n) of the list that is a pause candidate: at least min_s, swimming both sides. */
static bool candidate(const struct pk *loose, float e, float n, float min_s)
{
	return n - e >= min_s && swimming(loose, e - SWIM_WIN_S, e) &&
	       swimming(loose, n, n + SWIM_WIN_S);
}

static float wrap180(float d)
{
	return d - 360.0f * floorf((d + 180.0f) / 360.0f); /* Python's ((d + 180) % 360) - 180 */
}

static int16_t round_deg(float d)
{
	return d == d ? (int16_t)lrintf(d) : 0;
}

static float turn_of(float a, float b, float c, float d)
{
	return wrap180(swim_head_yaw_median(c, d) - swim_head_yaw_median(a, b));
}

static int push_run(int n, float e, float nx, uint8_t kind, float yaw, float s, float x, bool scan,
		    bool wait)
{
	if (n >= RUN_MAX) {
		return n;
	}
	run[n] = (struct run_ev){{e, nx, kind, round_deg(yaw), 0}, s, x, x, scan, wait};
	return n + 1;
}

/* ---- wrist ---- */

static bool q_usable(const float q[4])
{
	return q[0] != 0 || q[1] != 0 || q[2] != 0 || q[3] != 0;
}

static const float *firm_q(const struct pk *f, int j)
{
	return swim_wrist_firm_q()[(f->p->first + j) % SWIM_MAX_PEAKS];
}

/* The longest gap (by length, then start, then end, as Python's max on tuples) of list l lying
 * inside [s - TOL, x + TOL]; *len stays as it was when none is longer. */
static void longest_gap(const struct pk *l, float s, float x, float *len, float *a, float *b)
{
	for (int j = lower(l, s - TOL); j + 1 < l->m; j++) {
		float ga = at(l, j), gb = at(l, j + 1), g = gb - ga;

		if (gb > x + TOL) {
			break;
		}
		if (g > *len || (g == *len && (ga > *a || (ga == *a && gb > *b)))) {
			*len = g;
			*a = ga;
			*b = gb;
		}
	}
}

/* Decides one merged wrist pause [s, x] (find_events_wrist's loop over pauses). */
static int wrist_pause(int n, const struct pk *loose, const struct pk *firm, float s, float n0,
		       float x)
{
	float len = -1, e = s, nx = x;

	longest_gap(loose, s, x, &len, &e, &nx);
	longest_gap(firm, s, x, &len, &e, &nx);

	int before[K_CYCLES], after[K_CYCLES], nb = 0, na = 0;

	for (int j = upper(firm, e + TOL) - 1; j >= 0 && nb < K_CYCLES; j--) {
		if (q_usable(firm_q(firm, j))) {
			before[nb++] = j;
		}
	}
	for (int j = lower(firm, nx - TOL); j < firm->m && na < K_CYCLES; j++) {
		if (q_usable(firm_q(firm, j))) {
			after[na++] = j;
		}
	}
	/* the first K_CYCLES firm cycles after the pause count however late they come */
	bool wait = nb >= 2 && na < K_CYCLES;

	if (nb < 2 || na < 2) {
		n = push_run(n, e, nx, 0, NAN, s, x, false, wait);
		run[n - 1].n0 = n0;
		return n;
	}
	float zr = 0, zi = 0;

	for (int i = 0; i < nb; i++) {
		for (int j = 0; j < na; j++) {
			float d = swim_twist_deg(firm_q(firm, before[i]), firm_q(firm, after[j]));

			zr += cosf(d * (PI_F / 180.0f));
			zi += sinf(d * (PI_F / 180.0f));
		}
	}
	float dy = atan2f(zi, zr) * (180.0f / PI_F);
	float firm_gap = 0;

	for (int j = lower(firm, e - TOL); j + 1 < firm->m && at(firm, j + 1) <= nx + TOL; j++) {
		float g = at(firm, j + 1) - at(firm, j);

		if (g > firm_gap) {
			firm_gap = g;
		}
	}
	/* how far apart the firm cycles either side of the pause are */
	float around = at(firm, lower(firm, nx - TOL)) - at(firm, upper(firm, e + TOL) - 1);
	bool turn = fabsf(dy) > TURN_DEG;
	uint8_t kind = nx - e >= REST_S || around >= FIRM_REST_S ||
				       (turn && nx - e >= st.turn_rest_s)
			       ? SWIM_REST
		       : turn		    ? SWIM_TURN
		       : firm_gap >= STOP_S ? SWIM_STOP
					    : 0;
	n = push_run(n, e, nx, kind, dy, s, x, false, wait);
	run[n - 1].n0 = n0;
	return n;
}

/* The next candidate gap of l at or after index *j that starts at e_lo or later and ends after
 * n_lo; false when none. */
static bool next_cand(const struct pk *l, const struct pk *loose, int *j, float e_lo, float n_lo,
		      float min_s, float *e, float *n)
{
	for (; *j + 1 < l->m; (*j)++) {
		float a = at(l, *j), b = at(l, *j + 1);

		if (a >= e_lo && b > n_lo && candidate(loose, a, b, min_s)) {
			*e = a;
			*n = b;
			(*j)++;
			return true;
		}
	}
	return false;
}

static int first_gap(const struct pk *l, float e_lo, float n_lo)
{
	int j = lower(l, n_lo) - 1, k = lower(l, e_lo);

	j = j > k ? j : k;
	return j < 0 ? 0 : j;
}

/* find_events_wrist over the candidate gaps that start at e_lo or later and end after n_lo;
 * returns the count in run. */
static int wrist_run(float upto, float e_lo, float n_lo)
{
	struct pk loose = pk_of(swim_wrist_loose(), upto), firm = pk_of(swim_wrist_firm(), upto);
	int jl = first_gap(&loose, e_lo, n_lo), jf = first_gap(&firm, e_lo, n_lo);
	float le, ln, fe, fn;
	bool hl = next_cand(&loose, &loose, &jl, e_lo, n_lo, GAP_S, &le, &ln);
	bool hf = next_cand(&firm, &loose, &jf, e_lo, n_lo, STOP_S, &fe, &fn);
	bool open = false;
	float s = 0, n0 = 0, x = 0;
	int n = 0;

	while (hl || hf) { /* the two candidate lists merged in (e, n) order */
		float e, nx;

		if (hl && (!hf || le < fe || (le == fe && ln <= fn))) {
			e = le;
			nx = ln;
			hl = next_cand(&loose, &loose, &jl, e_lo, n_lo, GAP_S, &le, &ln);
		} else {
			e = fe;
			nx = fn;
			hf = next_cand(&firm, &loose, &jf, e_lo, n_lo, STOP_S, &fe, &fn);
		}
		/* a turn holds several short gaps; never merge into a long pause */
		if (open && e - x < MERGE_S && fmaxf(nx, x) - s < SPAN_S && nx - e < SPAN_S) {
			x = fmaxf(nx, x);
		} else {
			if (open) {
				n = wrist_pause(n, &loose, &firm, s, n0, x);
			}
			open = true;
			s = e;
			n0 = nx;
			x = nx;
		}
	}
	if (open) {
		n = wrist_pause(n, &loose, &firm, s, n0, x);
	}
	return n;
}

/* ---- head ---- */

static bool within(float t0, float t1, float a, float b)
{
	return (a <= t0 && t0 <= b) || (a <= t1 && t1 <= b);
}

/* Whether t0 or t1 lies within margin of one of the first n events of the run. */
static bool near_run(int n, float t0, float t1, float margin)
{
	for (int i = 0; i < n; i++) {
		if (within(t0, t1, run[i].ev.end - margin, run[i].ev.next + margin)) {
			return true;
		}
	}
	return false;
}

/* The same for the final events of m. */
static bool near_final(float t0, float t1, float margin, const struct method_state *m)
{
	for (int i = m->n - 1; i >= 0; i--) { /* newest first */
		float a = m->fin[i].end - margin, b = m->fin[i].next + margin;

		if (m->fin[i].end < t0 - 10 * REST_S) {
			break; /* sorted by end; no pause is that long between cycles */
		}
		if (within(t0, t1, a, b)) {
			return true;
		}
	}
	return false;
}

static float scan_t(float anchor, int32_t k)
{
	return anchor + SCAN_STEP_S * (float)k;
}

/* find_events with the head roll peaks as both cycle lists; returns the count in run. When
 * advance, moves the scan watermark past grid points that can never be turns. */
static int head_run(float upto, float lo, bool advance)
{
	struct pk l = pk_of(swim_head_roll(), upto);
	int n = 0;

	if (l.m < 2) {
		return 0;
	}
	int j0 = lower(&l, lo) - 1;
	float oldest = upto - YAW_HIST_S; /* the yaw before this is gone */

	j0 = j0 < 0 ? 0 : j0;
	for (int j = j0; j + 1 < l.m; j++) { /* pauses: rests and turns */
		float e = at(&l, j), nx = at(&l, j + 1);

		/* a gap starting before the yaw history was decided long ago, unless a rest */
		if (nx <= lo || (e - 5 < oldest && nx - e < REST_S) || !candidate(&l, e, nx, GAP_S)) {
			continue;
		}
		float dy = e - 5 < oldest ? NAN : turn_of(e - 5, e, nx, nx + 5);

		if (nx - e >= REST_S) {
			n = push_run(n, e, nx, SWIM_REST, dy, e, nx, false, false);
		} else if (fabsf(dy) > TURN_DEG) {
			n = push_run(n, e, nx, SWIM_TURN, dy, e, nx, false, false);
		}
	}
	for (int j = j0; j + 1 < l.m; j++) { /* stops: firm gaps (the same list here) */
		float e = at(&l, j), nx = at(&l, j + 1);

		if (nx <= lo || nx - e >= REST_S || e - 5 < oldest || !candidate(&l, e, nx, STOP_S)) {
			continue;
		}
		if (near_run(n, e, nx, 2.0f) || near_final(e, nx, 2.0f, &st.head)) {
			continue;
		}
		float dy = turn_of(e - 5, e, nx, nx + 5);

		uint8_t kind = fabsf(dy) > TURN_DEG ? SWIM_TURN : SWIM_STOP;

		n = push_run(n, e, nx, kind, dy, e, nx, false, false);
	}

	/* turns with no pause: the heading 7..2 s before against 2..7 s after, while swimming */
	float anchor = st.have_anchor ? st.anchor : at(&l, 0) + 8;
	float t_end = at(&l, l.m - 1) - 8, from = lo;

	if (st.head.have && st.head.x + MERGE_S > from) {
		from = st.head.x + MERGE_S;
	}
	int32_t k = from > anchor ? (int32_t)floorf((from - anchor) / SCAN_STEP_S) : 0;
	bool moving = advance && st.have_anchor;

	if (st.have_anchor && k < st.scan_k) {
		k = st.scan_k;
	}
	for (; scan_t(anchor, k) < t_end; k++) {
		float t = scan_t(anchor, k);
		bool settled = t + SWIM_WIN_S <= upto;

		if (near_final(t, t, MERGE_S, &st.head)) {
			if (moving) {
				st.scan_k = k + 1; /* excluded for good */
			}
			continue;
		}
		/* as in swim.py, the scan turns found so far count: they are > 10 s apart */
		if (near_run(n, t, t, MERGE_S)) {
			moving = false;
			continue;
		}
		float dy = turn_of(t - 7, t - 2, t + 2, t + 7);
		bool turn = fabsf(dy) > SCAN_DEG && swimming(&l, t - 10, t - 2) &&
			    swimming(&l, t + 2, t + 10);

		if (!turn) {
			if (moving && settled) {
				st.scan_k = k + 1;
			} else {
				moving = false;
			}
			continue;
		}
		moving = false;
		n = push_run(n, t, t, SWIM_TURN, dy, t, t, true, false);
	}

	/* sort by (end, next), then merge turns less than 10 s apart */
	for (int i = 1; i < n; i++) {
		struct run_ev v = run[i];
		int j = i - 1;

		while (j >= 0 && (run[j].ev.end > v.ev.end ||
				  (run[j].ev.end == v.ev.end && run[j].ev.next > v.ev.next))) {
			run[j + 1] = run[j];
			j--;
		}
		run[j + 1] = v;
	}
	int m = 0;

	for (int i = 0; i < n; i++) {
		struct run_ev *p = m > 0 ? &run[m - 1] : NULL;

		if (p && run[i].ev.kind == SWIM_TURN && p->ev.kind == SWIM_TURN &&
		    run[i].ev.end - p->ev.next < MERGE_S) {
			float e0 = p->ev.end, nx = run[i].ev.next;

			p->ev.next = nx;
			p->x = nx;
			p->scan = p->scan && run[i].scan;
			p->ev.yaw = round_deg(turn_of(e0 - 5, e0, nx, nx + 5));
		} else {
			run[m++] = run[i];
		}
	}
	return m;
}

/* ---- finalisation ---- */

/* Whether the gap (a, b) of a list (b only a lower bound when open) can never be a pause
 * candidate whatever settles later: no swimming before it, or cycles 4 s or more apart already
 * settled in the 10 s after it. */
static bool never_candidate(const struct pk *loose, float a, float b, bool open, float upto)
{
	if (!swimming(loose, a - SWIM_WIN_S, a)) {
		return true;
	}
	if (open) {
		return false;
	}
	float hi = fminf(b + SWIM_WIN_S, upto);

	for (int j = lower(loose, b); j + 1 < loose->m && at(loose, j + 1) <= hi; j++) {
		if (at(loose, j + 1) - at(loose, j) >= 4.0f) {
			return true;
		}
	}
	return false;
}

/* Whether the wrist pause r, merged over [s, x], gives the same event whatever settles later:
 * its own gap and the K_CYCLES firm cycles after it settled, and no gap that could still merge
 * into the pause (directly or through other short gaps) and be at least as long as its own. */
static bool wrist_final(const struct run_ev *r, float upto)
{
	struct pk loose = pk_of(swim_wrist_loose(), upto), firm = pk_of(swim_wrist_firm(), upto);
	const struct pk *lists[2] = {&loose, &firm};
	/* each list is settled this far: the firm list holds back a peak waiting for a neighbour */
	const float settled[2] = {upto, fminf(upto, swim_wrist_firm_settled_s())};
	const float min_s[2] = {GAP_S, STOP_S};
	float len = r->ev.next - r->ev.end, reach = r->x;

	if (r->wait || upto < r->ev.next + SWIM_WIN_S) {
		return false;
	}
	bool tail = false; /* an open gap after x that may merge and carry the pause on */

	for (bool grew = true; grew;) {
		grew = false;
		for (int i = 0; i < 2; i++) {
			const struct pk *l = lists[i];
			int j0 = lower(l, r->x) - 1; /* the gap holding x; earlier ones end before */

			for (int j = j0 < 0 ? 0 : j0; j < l->m; j++) {
				float a = at(l, j);
				bool open = j + 1 >= l->m;
				float b = open ? settled[i] : at(l, j + 1); /* open: a lower bound */
				/* one starting inside the pause sorts among its gaps: unless it merges
				 * there, it splits the pause and everything after it re-merges */
				bool inside = a < r->x;

				if (a >= reach + MERGE_S) {
					break;
				}
				if (b <= r->x) {
					continue;
				}
				if (open) {
					if (never_candidate(&loose, a, b, true, upto)) {
						continue;
					}
					if (inside) {
						return false;
					}
					if (upto - r->s < SPAN_S) {
						/* may yet be long enough and merge (it ends after upto) */
						if (a + fmaxf(len, min_s[i]) < r->s + SPAN_S) {
							return false;
						}
						tail = true;
					}
					continue;
				}
				bool decided = b + DECIDE_S <= upto;

				/* a decided gap is in the run already, unless undecided gaps may yet
				 * carry the pause on to it */
				if (b - a < min_s[i] || (decided && (inside || reach <= r->x))) {
					continue;
				}
				if (decided ? !candidate(&loose, a, b, min_s[i])
					    : never_candidate(&loose, a, b, false, upto)) {
					continue;
				}
				if (inside) {
					if (b - a >= len || b - r->s >= SPAN_S || b - a >= SPAN_S) {
						return false; /* would be the pause's own gap, or split it */
					}
				} else {
					if (b - a >= SPAN_S || fmaxf(b, reach) - r->s >= SPAN_S) {
						continue; /* too long to merge: a pause of its own after */
					}
					if (b - a >= len) {
						return false; /* would become the pause's own gap */
					}
				}
				if (b > reach) {
					reach = b; /* may merge and carry the pause further */
					grew = true;
				}
			}
		}
	}
	/* a gap starting after the newest settled cycle merges only before reach + MERGE_S, and
	 * is as long as the pause's own only if it starts before s + SPAN_S - len */
	return (!tail && upto >= reach + MERGE_S) || upto >= r->s + SPAN_S - len;
}

/* Whether the head gap (a, b) of l (b a lower bound when open) can still become an event that
 * merges into r or removes it: a turn less than MERGE_S after a turn; a turn or rest within 2 s
 * of a stop; any event within MERGE_S of a scan turn. A gap decided (its end and DECIDE_S after
 * it settled) is in the run already. */
static bool head_gap_matters(const struct pk *l, float a, float b, bool open, float upto,
			     const struct run_ev *r)
{
	float len = b - a;

	/* the open gap counts however short yet: it may still grow past GAP_S */
	if ((!open && (len < GAP_S || b + DECIDE_S <= upto)) || never_candidate(l, a, b, open, upto)) {
		return false;
	}
	/* the turn test needs the heading to 5 s after the gap */
	bool turn = len < REST_S &&
		    (open || b + 5 > upto || fabsf(turn_of(a - 5, a, b, b + 5)) > TURN_DEG);
	bool rest = open || len >= REST_S;
	bool stop = len < REST_S && (open || len >= STOP_S);

	if (r->scan) {
		return (turn || rest || stop) && a - MERGE_S <= r->x && b + MERGE_S >= r->s;
	}
	if (r->ev.kind == SWIM_STOP) {
		return (turn || rest) && a - 2 <= r->x && b + 2 >= r->s;
	}
	return r->ev.kind == SWIM_TURN && turn && a < r->x + MERGE_S;
}

static bool head_final(const struct run_ev *r, float upto)
{
	if (upto < r->x + (r->scan ? SCAN_FINAL_S : DECIDE_S)) {
		return false;
	}
	struct pk l = pk_of(swim_head_roll(), upto);
	int j0 = lower(&l, r->s - MERGE_S) - 1; /* earlier gaps end before s - MERGE_S */

	for (int j = j0 < 0 ? 0 : j0; j < l.m; j++) {
		float a = at(&l, j);
		bool open = j + 1 >= l.m;

		if (a >= r->x + MERGE_S) {
			break;
		}
		if (head_gap_matters(&l, a, open ? upto : at(&l, j + 1), open, upto, r)) {
			return false;
		}
	}
	return true;
}

static bool is_final(const struct run_ev *r, float upto, int method)
{
	if (method == SWIM_POS_WRIST) {
		return wrist_final(r, upto);
	}
	return head_final(r, upto);
}

static int find(int method, float upto, bool advance)
{
	if (method == SWIM_POS_WRIST) {
		/* from the newest decided pause on (re-merged, so that it can still grow), else from
		 * the oldest peak in the rings */
		const struct method_state *m = &st.wrist;

		return wrist_run(upto, m->have ? m->s : -INFINITY, -INFINITY);
	}
	float lo = upto - HEAD_WINDOW_S;

	return head_run(upto, st.head.have && st.head.x > lo ? st.head.x : lo, advance);
}

static int copy_out(int n, struct swim_event *out, int max)
{
	int c = 0;

	for (int i = 0; i < n && c < max; i++) {
		if (run[i].ev.kind) {
			out[c] = run[i].ev;
			out[c++].final_at = 0;
		}
	}
	return c;
}

int swim_events_wrist(float upto, struct swim_event *out, int max)
{
	return copy_out(find(SWIM_POS_WRIST, upto, false), out, max);
}

int swim_events_head(float upto, struct swim_event *out, int max)
{
	return copy_out(find(SWIM_POS_HEAD, upto, false), out, max);
}

/* Re-runs a method and appends its events that are final (all of them when at_end), oldest
 * first, stopping at the first that is not. */
static void freeze(int method, float upto, float now, bool at_end)
{
	struct method_state *m = method == SWIM_POS_WRIST ? &st.wrist : &st.head;
	int n = find(method, upto, !at_end);

	m->pending = INFINITY;
	for (int i = 0; i < n && m->n < SWIM_MAX_EVENTS; i++) {
		const struct run_ev *r = &run[i];

		bool older = r->s < m->s - 1e-3f || (r->s <= m->s + 1e-3f && r->n0 <= m->n0 + 1e-3f);

		if (m->have && older) {
			continue; /* the newest decided pause (by its first gap), or older */
		}
		if (!at_end && !is_final(r, upto, method)) {
			m->pending = r->s;
			break;
		}
		if (r->ev.kind) {
			m->fin[m->n] = r->ev;
			m->fin[m->n].final_at = now;
			m->n++;
		}
		m->have = true;
		m->s = r->s;
		m->n0 = r->n0;
		m->x = r->x;
	}
}

static void update_anchor(void)
{
	const struct swim_peaks *p = swim_head_roll();

	if (!st.have_anchor && p->n > 0) {
		st.anchor = p->t[p->first] + 8;
		st.have_anchor = true;
		st.scan_k = 0;
	}
}

void swim_events_reset(void)
{
	memset(&st, 0, sizeof(st));
	st.turn_rest_s = SWIM_TURN_REST_DEFAULT_S;
	st.wrist.pending = st.head.pending = -INFINITY; /* nothing decided before the first step */
}

void swim_events_set_turn_rest(float s)
{
	st.turn_rest_s = !isfinite(s) || s <= 0 ? SWIM_TURN_REST_DEFAULT_S
			 : fminf(fmaxf(s, SWIM_TURN_REST_MIN_S), SWIM_TURN_REST_MAX_S);
}

void swim_events_step(void)
{
	float upto = swim_stream_settled_s();

	update_anchor();
	freeze(SWIM_POS_WRIST, upto, upto + SWIM_SETTLE_S, false);
	freeze(SWIM_POS_HEAD, upto, upto + SWIM_SETTLE_S, false);
}

void swim_events_finish(void)
{
	float upto = swim_stream_settled_s();

	update_anchor();
	freeze(SWIM_POS_WRIST, upto, upto, true);
	freeze(SWIM_POS_HEAD, upto, upto, true);
}

const struct swim_event *swim_final_events(enum swim_pos method, int *n)
{
	const struct method_state *m = method == SWIM_POS_WRIST ? &st.wrist
				       : method == SWIM_POS_HEAD ? &st.head
								 : NULL;

	*n = m ? m->n : 0;
	return m ? m->fin : NULL;
}

float swim_events_pending(enum swim_pos method)
{
	return method == SWIM_POS_WRIST ? st.wrist.pending
	       : method == SWIM_POS_HEAD ? st.head.pending
					 : -INFINITY;
}
