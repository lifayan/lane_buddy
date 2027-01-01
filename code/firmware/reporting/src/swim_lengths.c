#include "swim_lengths.h"

#include <math.h>
#include <string.h>

#include "swim_stream.h"

#define MERGE_S 10.0f     /* rests (turns) this close are one */
#define REST_GAP_S 25.0f  /* a gap between cycles this long is a rest */
#define TOL 0.01f         /* build_lengths' cycle window margin */
#define FIN_TOL 0.1f
#define DECIDE_S 10.0f    /* swim_events: a gap is decided once 10 s after it settled */
#define SCAN_FINAL_S 22.0f /* swim_events: a head scan turn is final 22 s after it */
#define ITEM_MAX 48       /* boundary items built at once */
#define GAP_MAX 16        /* long cycle gaps waiting for their boundary */
#define BLOCK_S 10.0f
/* position: per BLOCK_S block in which the wrist peaks show swimming, the share of samples whose
 * low-passed |gyro| is above SWIM_LP_RAD_S. Filmed swims 26 and 28 Dec 2026: wrist blocks have a
 * median 0.87 to 1.0, the head's 0.34 to 0.47; no head file has two such blocks above 0.7 in a
 * row, no wrist file more than two below 0.5 before its first three in a row above 0.7. */
#define WRIST_PCT 70      /* a wrist block: more than this % above */
#define WRIST_RUN 3       /* wrist after this many wrist blocks in a row */
#define HEAD_PCT 50       /* a head block: fewer than this % above */
#define HEAD_BLOCKS 8     /* head after this many head blocks (not wrist yet) */
#define B_START 8 /* boundary kinds beside SWIM_TURN and SWIM_REST */
#define B_END 9
#define STROKE_WIN_S 10.0f /* wrist: the stroke either side of a rest, over this long, */
#define STROKE_MIN 4       /* from at least this many firm cycles each side */
#define REF_N 3            /* full lengths behind the reference (their median) */

/* wall: the swimmer turned around across it (a turn; a rest holding a turn-around, see wall_of) */
struct span {
	float e, n;
	uint8_t kind;
	bool wall;
};

/* Where the cycles are counted: an array, or a ring with the count ever added to it. */
struct cycles {
	const float *arr;
	int n;
	const struct swim_peaks *ring;
	uint32_t total;
};

/* A peak list as it is observed after every step. */
struct seen {
	uint32_t total;
	bool have;
	float first, last;
};

/* One method's length builder. The newest boundary emitted (or the start, the first cycle) is
 * prev; ev_from is the first final event not yet part of an emitted boundary. */
struct builder {
	struct swim_length *out;
	int max, n;
	bool truncated;
	uint8_t prev_kind;
	bool prev_wall; /* prev is at a wall: a turn, or a rest judged so by wall_of */
	/* the last REF_N full lengths, newest at ref_at - 1: cycles and time (0.1 s) */
	uint16_t ref_cyc[REF_N], ref_ds[REF_N];
	uint8_t ref_n, ref_at;
	float prev_next;
	uint32_t cyc_before, br_before; /* cycles before prev_next - TOL; breaths before prev_next
					 * (before the first cycle at the start) */
	uint16_t set;
	bool rested;
	int kept; /* lengths built, also past max */
	int ev_from;
	struct span gaps[GAP_MAX];
	int ngaps;
	struct seen cyc;
};

/* What a builder reads: the method (0 for swim_build_lengths, which has no stream behind it), the
 * final events, the cycles, and the lists that must hold a settled cycle after a boundary. */
struct ctx {
	int method;
	const struct swim_event *ev;
	int nev;
	struct cycles cyc;
	float now;
	const struct swim_peaks *need[2];
	int nneed;
	float lag;
};

static struct {
	struct builder b[2]; /* wrist, head */
	struct swim_length len[2][SWIM_MAX_LENGTHS];
	struct seen br;
	void (*on_length)(int method, const struct swim_length *l);
	enum swim_pos pos;
	int32_t block;
	int wrist_run, head_blocks;
} L;

/* scratch for one build */
static struct span items[ITEM_MAX], rests[ITEM_MAX], loose[ITEM_MAX], bounds[ITEM_MAX];
static float zs[SWIM_MAX_PEAKS];

static float ring_at(const struct swim_peaks *p, int j)
{
	return p->t[(p->first + j) % SWIM_MAX_PEAKS];
}

/* Cycles with time < t, or <= t when incl. A ring answers for t inside it (or after). */
static uint32_t count_to(const struct cycles *c, float t, bool incl)
{
	if (c->arr) {
		uint32_t k = 0;

		while ((int)k < c->n && (incl ? c->arr[k] <= t : c->arr[k] < t)) {
			k++;
		}
		return k;
	}
	uint32_t after = 0;

	for (int j = c->ring->n - 1; j >= 0; j--) {
		float x = ring_at(c->ring, j);

		if (incl ? x <= t : x < t) {
			break;
		}
		after++;
	}
	return c->total - after;
}

/* ---- boundaries: build_lengths' rules ---- */

static bool span_less(const struct span *a, const struct span *b)
{
	if (a->e != b->e) {
		return a->e < b->e;
	}
	if (a->n != b->n) {
		return a->n < b->n;
	}
	return a->kind == SWIM_REST && b->kind != SWIM_REST; /* Python: "rest" < "turn" */
}

static void sort_spans(struct span *a, int n)
{
	for (int i = 1; i < n; i++) {
		struct span v = a[i];
		int j = i - 1;

		while (j >= 0 && span_less(&v, &a[j])) {
			a[j + 1] = a[j];
			j--;
		}
		a[j + 1] = v;
	}
}

/* swim.py's merge_close: the union of spans that overlap or are less than MERGE_S apart. */
static int merge_close(struct span *a, int n)
{
	int m = 0;

	sort_spans(a, n);
	for (int i = 0; i < n; i++) {
		if (m > 0 && (double)a[i].e - (double)a[m - 1].n < (double)MERGE_S) {
			a[m - 1].n = fmaxf(a[m - 1].n, a[i].n);
			a[m - 1].wall |= a[i].wall;
		} else {
			a[m++] = a[i];
		}
	}
	return m;
}

/* The boundaries of items[0..ni), sorted, into bounds; returns their count. */
static int build_bounds(int ni)
{
	int nr = 0, nl = 0, nb = 0;

	for (int i = 0; i < ni; i++) {
		if (items[i].kind == SWIM_REST) {
			rests[nr++] = items[i];
		} else {
			loose[nl++] = items[i];
		}
	}
	nr = merge_close(rests, nr);
	for (;;) { /* until no rest reaches another turn or stop */
		bool inside[ITEM_MAX];
		int moved = 0, keep = 0;

		for (int i = 0; i < nl; i++) {
			inside[i] = false;
			for (int r = 0; r < nr && !inside[i]; r++) {
				inside[i] = loose[i].e <= rests[r].n && loose[i].n >= rests[r].e;
			}
		}
		for (int i = 0; i < nl; i++) {
			if (inside[i]) {
				/* an absorbed turn is a turn-around in the rest; a stop is not */
				rests[nr + moved++] = (struct span){loose[i].e, loose[i].n, SWIM_REST,
								    loose[i].kind == SWIM_TURN};
			} else {
				loose[keep++] = loose[i];
			}
		}
		if (!moved) {
			break;
		}
		nl = keep;
		nr = merge_close(rests, nr + moved);
	}
	int nt = 0;

	for (int i = 0; i < nl; i++) {
		if (loose[i].kind == SWIM_TURN) {
			loose[nt++] = loose[i];
		}
	}
	nt = merge_close(loose, nt);
	for (int i = 0; i < nt; i++) {
		bounds[nb++] = loose[i];
	}
	for (int i = 0; i < nr; i++) {
		bounds[nb++] = rests[i];
	}
	sort_spans(bounds, nb);
	return nb;
}

/* ---- stroke type ---- */

static float median(float *x, int n)
{
	for (int i = 1; i < n; i++) {
		float v = x[i];
		int j = i - 1;

		while (j >= 0 && x[j] > v) {
			x[j + 1] = x[j];
			j--;
		}
		x[j + 1] = v;
	}
	return n % 2 ? x[n / 2] : (x[n / 2 - 1] + x[n / 2]) / 2;
}

/* wrist_stroke_feature over the firm peaks in [a, b] still in the ring, then the threshold;
 * unknown from fewer than min peaks */
static uint8_t wrist_stroke_min(float a, float b, int min)
{
	const struct swim_peaks *p = swim_wrist_firm();
	const float *z = swim_wrist_firm_z();
	int n = 0;

	for (int j = 0; j < p->n; j++) {
		int i = (p->first + j) % SWIM_MAX_PEAKS;

		if (p->t[i] >= a && p->t[i] <= b && z[i] == z[i]) {
			zs[n++] = z[i];
		}
	}
	if (n == 0 || n < min) {
		return SWIM_STROKE_UNKNOWN;
	}
	return median(zs, n) < SWIM_WRIST_BACK_THRESHOLD ? SWIM_STROKE_BACK : SWIM_STROKE_FREE;
}

static uint8_t wrist_stroke(float a, float b)
{
	return wrist_stroke_min(a, b, 1);
}

/* freestyle when more than 5% of the length's samples exceed 2.5 rad/s (breathing spikes) */
static uint8_t head_stroke(float a, float b)
{
	int total, spikes = swim_spike_count(a, b, &total);

	if (total == 0) {
		return SWIM_STROKE_UNKNOWN;
	}
	return spikes * 20 > total ? SWIM_STROKE_FREE : SWIM_STROKE_BACK;
}

/* ---- the builder ---- */

static float start_of(const struct builder *b)
{
	return b->prev_kind == B_START ? b->cyc.first : b->prev_next;
}

/* Whether boundary bd is at a wall: a turn; a rest where the swimmer turned around (bd->wall);
 * and on the wrist a rest across which the stroke changes between freestyle and backstroke, as
 * told by at least STROKE_MIN firm cycles within STROKE_WIN_S on each side (swimming, not arm
 * movement at the wall): swimmers change stroke at the wall, and the wrist orientation at firm
 * cycles is no heading across that change. The start and end of the swim are not. */
static bool wall_of(const struct ctx *c, const struct span *bd)
{
	if (bd->kind == SWIM_TURN || (bd->kind == SWIM_REST && bd->wall)) {
		return true;
	}
	if (bd->kind != SWIM_REST || c->method != SWIM_POS_WRIST) {
		return false;
	}
	uint8_t before = wrist_stroke_min(bd->e - STROKE_WIN_S, bd->e + TOL, STROKE_MIN);
	uint8_t after = wrist_stroke_min(bd->n - TOL, bd->n + STROKE_WIN_S, STROKE_MIN);

	return before != SWIM_STROKE_UNKNOWN && after != SWIM_STROKE_UNKNOWN && before != after;
}

static float median3(const uint16_t *v, int n)
{
	if (n < 3) {
		return n == 1 ? v[0] : ((float)v[0] + (float)v[1]) / 2;
	}
	uint16_t lo = v[0] < v[1] ? v[0] : v[1], hi = v[0] < v[1] ? v[1] : v[0];

	return v[2] < lo ? lo : v[2] > hi ? hi : v[2];
}

/* Whether a length next to a rest looks like a length: at least half the cycles of the
 * reference and at most twice its time, the reference being the median of the last REF_N full
 * lengths (any length before the first). A swimmer who stops a few strokes after a wall and
 * turns back (28 Dec 2026), or who drifts and stands for a minute in a small pool, has not swum
 * a length. */
static bool like_a_length(const struct builder *b, uint32_t cycles, float dur)
{
	if (b->ref_n == 0) {
		return true;
	}
	return 2.0f * (float)cycles >= median3(b->ref_cyc, b->ref_n) &&
	       dur * 10.0f <= 2.0f * median3(b->ref_ds, b->ref_n);
}

static void add_ref(struct builder *b, uint32_t cycles, float dur)
{
	float ds = dur * 10.0f;

	b->ref_cyc[b->ref_at] = (uint16_t)(cycles > UINT16_MAX ? UINT16_MAX : cycles);
	b->ref_ds[b->ref_at] = (uint16_t)(ds >= (float)UINT16_MAX ? UINT16_MAX : ds > 0 ? ds : 0);
	b->ref_at = (uint8_t)((b->ref_at + 1) % REF_N);
	if (b->ref_n < REF_N) {
		b->ref_n++;
	}
}

/* The length from prev to boundary bd, then bd becomes prev. */
static void emit(struct builder *b, const struct ctx *c, const struct span *bd)
{
	float a = start_of(b);
	bool wall = wall_of(c, bd);
	uint32_t before = b->prev_kind == B_START ? 0 : b->cyc_before;
	uint32_t to = count_to(&c->cyc, bd->e + TOL, true);
	uint32_t cycles = to > before ? to - before : 0;

	b->rested |= b->prev_kind == SWIM_REST;
	if (cycles) {
		bool next_to_rest = b->prev_kind == SWIM_REST || bd->kind == SWIM_REST;
		float dur = bd->e - a;
		bool full = b->prev_wall && wall && (!next_to_rest || like_a_length(b, cycles, dur));

		if (full) {
			add_ref(b, cycles, dur);
		}
		if (b->rested && b->kept) {
			b->set++;
		}
		b->rested = false;
		b->kept++;
		if (b->n < b->max) {
			struct swim_length *l = &b->out[b->n++];
			int stops = 0;

			for (int i = 0; i < c->nev; i++) {
				const struct swim_event *e = &c->ev[i];

				stops += e->kind == SWIM_STOP && a < e->end && e->next < bd->e;
			}
			*l = (struct swim_length){
				.set = b->set,
				.start = a,
				.end = bd->e,
				.cycles = (uint16_t)(cycles > UINT16_MAX ? UINT16_MAX : cycles),
				.full = full,
				.stops = (uint8_t)(stops > UINT8_MAX ? UINT8_MAX : stops),
				.stroke = SWIM_STROKE_UNKNOWN,
				.breaths = -1,
				.final_at = c->now,
			};
			if (c->method == SWIM_POS_WRIST) {
				l->stroke = wrist_stroke(a - TOL, bd->e + TOL);
			} else if (c->method == SWIM_POS_HEAD) {
				const struct cycles br = {NULL, 0, swim_head_breaths(), L.br.total};
				uint32_t nb = count_to(&br, bd->e, true);

				nb = nb > b->br_before ? nb - b->br_before : 0;
				l->stroke = head_stroke(a, bd->e);
				l->breaths = (int16_t)(nb > INT16_MAX ? INT16_MAX : nb);
			}
			if (c->method && L.on_length) {
				L.on_length(c->method, l);
			}
		} else {
			b->truncated = true;
		}
	}
	if (bd->kind == B_END) {
		return;
	}
	b->prev_kind = bd->kind;
	b->prev_wall = wall;
	b->prev_next = bd->n;
	b->cyc_before = count_to(&c->cyc, bd->n - TOL, false);
	if (c->method == SWIM_POS_HEAD) {
		const struct cycles br = {NULL, 0, swim_head_breaths(), L.br.total};

		b->br_before = count_to(&br, bd->n, false);
	}
	while (b->ev_from < c->nev && c->ev[b->ev_from].end <= bd->n) {
		b->ev_from++;
	}
	int k = 0;

	for (int i = 0; i < b->ngaps; i++) {
		if (b->gaps[i].e > bd->n) {
			b->gaps[k++] = b->gaps[i];
		}
	}
	b->ngaps = k;
}

/* The newest cycle at or before hi that every list in c->need has (the oldest of their newest);
 * -INFINITY when a list has none. Every gap starting before it is closed and decided. */
static float newest_settled(const struct ctx *c, float hi)
{
	float t = INFINITY;

	for (int k = 0; k < c->nneed; k++) {
		const struct swim_peaks *p = c->need[k];
		float best = -INFINITY;

		for (int j = p->n - 1; j >= 0; j--) {
			float x = ring_at(p, j);

			if (x <= hi) {
				best = x;
				break;
			}
		}
		t = fminf(t, best);
	}
	return t;
}

/* How far back what is still unknown (from u on) can reach into the known items: a rest
 * starting at or after u absorbs any turn or stop of items[0..ni) whose next reaches u and widens
 * to its end; it merges with any rest of bounds[0..nb) ending less than MERGE_S before it. Each
 * of those pulls u back to its start, until nothing moves. */
static float reach_back(int ni, int nb, float u)
{
	for (bool moved = true; moved;) {
		moved = false;
		for (int i = 0; i < ni; i++) {
			if (items[i].kind != SWIM_REST && items[i].n >= u && items[i].e < u) {
				u = items[i].e;
				moved = true;
			}
		}
		for (int i = 0; i < nb; i++) {
			if (bounds[i].kind == SWIM_REST &&
			    (double)u - (double)bounds[i].n < (double)MERGE_S && bounds[i].e < u) {
				u = bounds[i].e;
				moved = true;
			}
		}
	}
	return u;
}

/* Inserts s into items[0..*n), kept sorted by end, at most ITEM_MAX; what falls out lowers *cap. */
static void keep_item(struct span s, int *n, float *cap)
{
	if (*n == ITEM_MAX) {
		if (s.e >= items[ITEM_MAX - 1].e) {
			*cap = fminf(*cap, s.e);
			return;
		}
		*cap = fminf(*cap, items[ITEM_MAX - 1].e);
		(*n)--;
	}
	int j = *n - 1;

	while (j >= 0 && items[j].e > s.e) {
		items[j + 1] = items[j];
		j--;
	}
	items[j + 1] = s;
	(*n)++;
}

/* The items not yet consumed (events, in any order, and long gaps), the ITEM_MAX with the
 * oldest ends, sorted by end; *cap gets the oldest end left out (INFINITY if none). An event is
 * consumed once it ends at or before the newest emitted boundary's next. */
static int gather(const struct builder *b, const struct ctx *c, float *cap)
{
	int n = 0;

	*cap = INFINITY;
	for (int i = b->ev_from; i < c->nev; i++) {
		const struct swim_event *e = &c->ev[i];

		if ((e->kind != SWIM_TURN && e->kind != SWIM_STOP && e->kind != SWIM_REST) ||
		    (b->prev_kind != B_START && e->end <= b->prev_next)) {
			continue;
		}
		bool turned = fabsf((float)e->yaw) > SWIM_TURN_DEG;

		keep_item((struct span){e->end, e->next, e->kind,
					e->kind == SWIM_TURN || (e->kind == SWIM_REST && turned)},
			  &n, cap);
	}
	for (int g = 0; g < b->ngaps; g++) {
		keep_item(b->gaps[g], &n, cap);
	}
	return n;
}

/* Emits every length whose end boundary is final: all of them at the end. horizon: no event that
 * becomes final later starts before it. */
static void advance(struct builder *b, const struct ctx *c, bool at_end, float upto,
		    float horizon)
{
	for (;;) {
		float cap;
		int ni = gather(b, c, &cap), nb = build_bounds(ni), done = 0;
		/* unknown from u on: events not yet final, items left out of this build, and (while
		 * streaming) gaps not yet decided, which start at or after the newest settled cycle */
		float known = horizon;

		if (!at_end) {
			/* TOL clear of it: an event can end up to TOL before the cycle opening its gap */
			known = fminf(known, newest_settled(c, upto - c->lag) - TOL);
		}
		float u = reach_back(ni, nb, fminf(known, cap));
		/* nothing at or after u merges with a boundary MERGE_S or more before it (Python's
		 * test, e - n < 10, in double) */
		for (; done < nb; done++) {
			const struct span *bd = &bounds[done];

			if ((double)u - (double)bd->n < (double)MERGE_S) {
				break;
			}
			emit(b, c, bd);
		}
		if (cap == INFINITY) {
			break; /* every item was in: the rest waits for what is unknown */
		}
		if (done == 0) {
			if (!at_end || nb == 0 ||
			    (double)reach_back(ni, nb, known) - (double)bounds[0].n < (double)MERGE_S) {
				break; /* waits for more to become final, or for the next gap batch */
			}
			/* a chain of merges longer than ITEM_MAX items reaches back to the first
			 * boundary: it cannot be decided within the build, so emit it and say so */
			b->truncated = true;
			emit(b, c, &bounds[0]);
		}
	}
}

static void builder_init(struct builder *b, struct swim_length *out, int max)
{
	memset(b, 0, sizeof(*b));
	b->out = out;
	b->max = max;
	b->set = 1;
	b->prev_kind = B_START;
}

/* Adds the gap (a, t) to the builder when it is a rest; false when the list is full. A gap less
 * than MERGE_S after the previous one widens it instead, as merge_close would. */
static bool add_gap(struct builder *b, float a, float t)
{
	if (t - a < REST_GAP_S) {
		return true;
	}
	if (b->ngaps > 0 && a - b->gaps[b->ngaps - 1].n < MERGE_S) {
		b->gaps[b->ngaps - 1].n = fmaxf(b->gaps[b->ngaps - 1].n, t);
		return true;
	}
	if (b->ngaps == GAP_MAX) {
		return false;
	}
	b->gaps[b->ngaps++] = (struct span){a, t, SWIM_REST, false}; /* no heading known */
	return true;
}

/* ---- the whole recording at once ---- */

int swim_build_lengths(const struct swim_event *ev, int nev, const float *cyc, int ncyc,
		       struct swim_length *out, int max, bool *truncated)
{
	struct builder b;
	struct ctx c = {0, ev, nev, {cyc, ncyc, NULL, 0}, 0, {NULL, NULL}, 0, 0};

	builder_init(&b, out, max);
	if (ncyc > 0) {
		int i = 0;

		b.cyc = (struct seen){(uint32_t)ncyc, true, cyc[0], cyc[ncyc - 1]};
		for (;;) { /* the long gaps GAP_MAX at a time; the next one holds the rest back */
			while (i + 1 < ncyc && add_gap(&b, cyc[i], cyc[i + 1])) {
				i++;
			}
			if (i + 1 >= ncyc) {
				advance(&b, &c, true, 0, INFINITY);
				break;
			}
			int had = b.ngaps;

			advance(&b, &c, true, 0, cyc[i]);
			if (b.ngaps == had) {
				b.truncated = true; /* no rest emitted: events chain them all (not seen) */
				break;
			}
		}
		const struct span end = {cyc[ncyc - 1], cyc[ncyc - 1], B_END, false};

		emit(&b, &c, &end);
	}
	*truncated = b.truncated;
	return b.n;
}

/* ---- streaming ---- */

/* Counts the peaks of p added since the last call; gaps of them go to b (if not NULL). */
static void observe(struct seen *s, const struct swim_peaks *p, struct builder *b)
{
	int k = 0;

	while (k < p->n && (!s->have || ring_at(p, p->n - 1 - k) > s->last)) {
		k++;
	}
	for (int j = p->n - k; j < p->n; j++) {
		float t = ring_at(p, j);

		if (!s->have) {
			s->first = t;
			s->have = true;
		} else if (b && !add_gap(b, s->last, t)) {
			b->truncated = true; /* GAP_MAX rests waiting for their boundary */
		}
		s->last = t;
		s->total++;
	}
}

/* swim.py's swimming(a, b): at least 4 peaks in [a, b], none 4 s or more apart. */
static bool swimming(const struct swim_peaks *p, float a, float b)
{
	int c = 0;
	float prev = 0;

	for (int j = 0; j < p->n; j++) {
		float t = ring_at(p, j);

		if (t < a || t > b) {
			continue;
		}
		if (c > 0 && t - prev >= 4.0f) {
			return false;
		}
		prev = t;
		c++;
	}
	return c >= 4;
}

/* Position: per settled 10 s block in which the wrist loose peaks show swimming (a swimmer's
 * arm, or the head's breathing turns), wrist after WRIST_RUN such blocks in a row with more than
 * WRIST_PCT % of the low-passed |gyro| above SWIM_LP_RAD_S, head after HEAD_BLOCKS blocks with
 * less than HEAD_PCT %. Blocks without those peaks (standing, a flat head, a wall pause on a
 * short length) never count, for or against: they are skipped and do not break the run. */
static void position_step(float upto)
{
	while (L.pos == SWIM_POS_UNKNOWN && (float)(L.block + 1) * BLOCK_S <= upto) {
		float a = (float)L.block * BLOCK_S, b = a + BLOCK_S;
		int above, total;

		swim_gyro_lp_counts(a, b, &above, &total);
		if (total == 0 || !swimming(swim_wrist_loose(), a, b)) {
			L.block++;
			continue;
		}
		L.wrist_run = above * 100 > total * WRIST_PCT ? L.wrist_run + 1 : 0;
		L.head_blocks += above * 100 < total * HEAD_PCT;
		if (L.wrist_run >= WRIST_RUN) {
			L.pos = SWIM_POS_WRIST;
		} else if (L.head_blocks >= HEAD_BLOCKS) {
			L.pos = SWIM_POS_HEAD;
		}
		L.block++;
	}
}

void swim_lengths_reset(void (*on_length)(int method, const struct swim_length *l))
{
	memset(&L, 0, sizeof(L));
	L.on_length = on_length;
	builder_init(&L.b[0], L.len[0], SWIM_MAX_LENGTHS);
	builder_init(&L.b[1], L.len[1], SWIM_MAX_LENGTHS);
}

void swim_lengths_step(float now, bool at_end)
{
	float upto = swim_stream_settled_s();
	bool head_had = L.b[1].cyc.have;

	observe(&L.b[0].cyc, swim_wrist_firm(), &L.b[0]);
	observe(&L.b[1].cyc, swim_head_roll(), &L.b[1]);
	observe(&L.br, swim_head_breaths(), NULL);
	if (!head_had && L.b[1].cyc.have) { /* the first length counts breaths from its first cycle */
		const struct cycles br = {NULL, 0, swim_head_breaths(), L.br.total};

		L.b[1].br_before = count_to(&br, L.b[1].cyc.first, false);
	}
	position_step(upto);

	for (int k = 0; k < 2; k++) {
		enum swim_pos m = k == 0 ? SWIM_POS_WRIST : SWIM_POS_HEAD;
		struct builder *b = &L.b[k];
		struct ctx c = {m, NULL, 0, {NULL, 0, NULL, b->cyc.total}, now, {NULL, NULL}, 0, 0};
		/* a wrist event's end can lie TOL before its pause's start s: keep FIN_TOL clear */
		float horizon = swim_events_pending(m) - FIN_TOL;

		c.ev = swim_final_events(m, &c.nev);
		c.cyc.ring = k == 0 ? swim_wrist_firm() : swim_head_roll();
		if (k == 0) { /* wrist events come from loose and firm gaps */
			c.need[0] = swim_wrist_firm();
			c.need[1] = swim_wrist_loose();
			c.nneed = 2;
			c.lag = DECIDE_S + 0.5f;
		} else { /* head scan turns are found up to 22 s late */
			c.need[0] = swim_head_roll();
			c.nneed = 1;
			c.lag = SCAN_FINAL_S + 0.5f;
			horizon -= MERGE_S; /* a scan turn near a pending event may still appear */
		}
		bool full = c.nev >= SWIM_MAX_EVENTS;

		if (full) {
			b->truncated = true; /* later events are lost: no length after the last one */
		}
		if (!b->cyc.have) {
			continue;
		}
		advance(b, &c, at_end, upto, at_end ? INFINITY : horizon);
		if (at_end && !full) {
			const struct span end = {b->cyc.last, b->cyc.last, B_END, false};

			emit(b, &c, &end);
		}
	}
}

enum swim_pos swim_lengths_position(void)
{
	return L.pos;
}

int swim_lengths_get(enum swim_pos method, const struct swim_length **out)
{
	if (method != SWIM_POS_WRIST && method != SWIM_POS_HEAD) {
		*out = NULL;
		return 0;
	}
	*out = L.len[method == SWIM_POS_HEAD];
	return L.b[method == SWIM_POS_HEAD].n;
}

bool swim_lengths_truncated(enum swim_pos method)
{
	if (method != SWIM_POS_WRIST && method != SWIM_POS_HEAD) {
		return false;
	}
	return L.b[method == SWIM_POS_HEAD].truncated;
}
