#include "report_store.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#include "rec_format.h" /* rec_crc32 */

/* Layout. Every sector is 128 slots of 32 bytes. A record is a type byte, up to 27 bytes of
 * payload and a CRC-32 of the first 28 bytes in the last 4. Slot 0 of a sector is its header:
 * magic, kind, report number and sequence (0 for a report's first sector, then 1, 2, ... for
 * the sectors it continues into). A report's first sector has its HEAD record in slot 1; then
 * come its lengths, temperatures and live positions in order, possibly continued in further
 * sectors, then its END and any POOL corrections. Lengths and temperatures never take a sector's last slot, so
 * END always has room. The floor sector holds FLOOR records: every number up to the largest
 * one has been used, which keeps numbers going up after reports are deleted.
 *
 * A TEMP record is the IMU's and the chip's reading (f32 at 1 and 5, NAN for a failed sensor),
 * then TEMP_TIMED at 9 and the time at 10: tenths of a second from the recording's start (u32).
 * The firmware before timed readings left 9 on erased (0xFF): those readings were one a minute
 * from the start, so reading i reads as i x 600 tenths. Older firmware reading a timed record
 * sees the same two floats.
 *
 * Erased slots are all 0xFF; a slot that is neither erased nor a valid record is a write cut by
 * a power loss and is skipped. Records are only ever added after the last written slot. */

#define REC_SZ 32
#define SLOTS (REPORT_SECTOR_SIZE / REC_SZ)
#define LAST_SLOT (SLOTS - 1)
#define MAX_SEQ 31
#define CRC_AT 28
#define MAGIC 0x31545052u /* "RPT1" little-endian */
#define CHUNK 8		  /* slots read at a time */
#define TEMP_TIMED 0x01	  /* a TEMP record with its time */
#define UNTIMED_DS 600u	  /* tenths between readings saved without a time */

enum { T_SECTOR = 0x01, T_HEAD, T_LEN, T_TEMP, T_POOL, T_END, T_FLOOR, T_POS };
enum { K_FREE, K_FIRST, K_CONT, K_FLOOR };

#define KIND(s, i) ((s)->st[i] & 7)
#define SEQ(s, i) ((s)->st[i] >> 3)

/* ---- bytes */

static void put_u16(uint8_t *o, uint16_t v)
{
	o[0] = v & 0xFF;
	o[1] = v >> 8;
}

static void put_u32(uint8_t *o, uint32_t v)
{
	put_u16(o, v & 0xFFFF);
	put_u16(o + 2, v >> 16);
}

static void put_f32(uint8_t *o, float v)
{
	uint32_t u;

	memcpy(&u, &v, 4);
	put_u32(o, u);
}

static uint16_t get_u16(const uint8_t *i)
{
	return (uint16_t)(i[0] | (i[1] << 8));
}

static uint32_t get_u32(const uint8_t *i)
{
	return get_u16(i) | ((uint32_t)get_u16(i + 2) << 16);
}

static float get_f32(const uint8_t *i)
{
	uint32_t u = get_u32(i);
	float v;

	memcpy(&v, &u, 4);
	return v;
}

static bool blank(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0xFF) {
			return false;
		}
	}
	return true;
}

/* ---- records */

static void rec_init(uint8_t *r, uint8_t type)
{
	memset(r, 0xFF, REC_SZ);
	r[0] = type;
}

static void seal(uint8_t *r)
{
	put_u32(r + CRC_AT, rec_crc32(r, CRC_AT));
}

static bool valid(const uint8_t *r)
{
	return r[0] != 0xFF && r[0] != 0 && get_u32(r + CRC_AT) == rec_crc32(r, CRC_AT);
}

static uint32_t addr(int sec, int slot)
{
	return (uint32_t)sec * REPORT_SECTOR_SIZE + (uint32_t)slot * REC_SZ;
}

static int read_rec(struct report_store *s, int sec, int slot, uint8_t *r)
{
	return s->f->read(s->f->ctx, addr(sec, slot), r, REC_SZ);
}

/* Seals and writes a record, then reads it back. */
static int write_rec(struct report_store *s, int sec, int slot, uint8_t *r)
{
	uint8_t back[REC_SZ];
	int e;

	seal(r);
	e = s->f->write(s->f->ctx, addr(sec, slot), r, REC_SZ);
	if (e == 0) {
		e = read_rec(s, sec, slot, back);
	}
	if (e == 0 && memcmp(r, back, REC_SZ) != 0) {
		e = -EIO;
	}
	return e;
}

static bool parse_header(const uint8_t *r, uint8_t *kind, uint32_t *number, uint8_t *seq)
{
	if (!valid(r) || r[0] != T_SECTOR || get_u32(r + 1) != MAGIC || r[5] < K_FIRST ||
	    r[5] > K_FLOOR || r[10] > MAX_SEQ) {
		return false;
	}
	*kind = r[5];
	*number = get_u32(r + 6);
	*seq = r[10];
	return true;
}

/* The report number in a sector's header; 0 when it has none (numbers start at 1). */
static uint32_t header_number(struct report_store *s, int sec)
{
	uint8_t r[REC_SZ], kind, seq;
	uint32_t number;

	if (read_rec(s, sec, 0, r) != 0 || !parse_header(r, &kind, &number, &seq)) {
		return 0;
	}
	return number;
}

/* ---- sectors */

static int sector_blank(struct report_store *s, int sec)
{
	uint8_t buf[CHUNK * REC_SZ];

	for (uint32_t off = 0; off < REPORT_SECTOR_SIZE; off += sizeof buf) {
		int e = s->f->read(s->f->ctx, addr(sec, 0) + off, buf, sizeof buf);

		if (e) {
			return e;
		}
		if (!blank(buf, sizeof buf)) {
			return 0;
		}
	}
	return 1;
}

/* Takes a free sector, erased (free sectors may hold leftovers of a cut write or delete), with
 * its header written. Searches on from the last one taken, to spread the wear. */
static int new_sector(struct report_store *s, uint8_t kind, uint32_t number, uint8_t seq)
{
	int n = s->f->sectors;

	for (int k = 0; k < n; k++) {
		int i = (s->hint + k) % n;
		uint8_t r[REC_SZ];
		int e;

		if (KIND(s, i) != K_FREE) {
			continue;
		}
		e = sector_blank(s, i);
		if (e == 0) {
			e = s->f->erase(s->f->ctx, (uint32_t)i);
			if (e) {
				continue; /* try another */
			}
		} else if (e < 0) {
			return e;
		}
		s->hint = (uint16_t)((i + 1) % n);
		rec_init(r, T_SECTOR);
		put_u32(r + 1, MAGIC);
		r[5] = kind;
		put_u32(r + 6, number);
		r[10] = seq;
		e = write_rec(s, i, 0, r);
		if (e) {
			return e;
		}
		s->st[i] = (uint8_t)(kind | (seq << 3));
		s->tag[i] = (uint16_t)number;
		return i;
	}
	return -ENOSPC;
}

/* A report's sector of a given sequence, or -ENOENT. */
static int sector_of(struct report_store *s, uint32_t number, int seq)
{
	uint8_t kind = seq ? K_CONT : K_FIRST;

	for (int i = 0; i < s->f->sectors; i++) {
		if (KIND(s, i) == kind && SEQ(s, i) == seq && s->tag[i] == (uint16_t)number &&
		    header_number(s, i) == number) {
			return i;
		}
	}
	return -ENOENT;
}

/* The slot after the last written one in a sector (SLOTS when full). */
static int next_slot(struct report_store *s, int sec)
{
	uint8_t r[REC_SZ];

	for (int slot = LAST_SLOT; slot > 0; slot--) {
		if (read_rec(s, sec, slot, r) != 0 || !blank(r, REC_SZ)) {
			return slot + 1;
		}
	}
	return 1;
}

/* Calls fn for each valid record of a report, in the order written. */
static int walk(struct report_store *s, uint32_t number, int (*fn)(const uint8_t *, void *),
		void *ctx)
{
	uint8_t buf[CHUNK * REC_SZ];

	for (int seq = 0; seq <= MAX_SEQ; seq++) {
		int sec = sector_of(s, number, seq);

		if (sec < 0) {
			return seq == 0 ? sec : 0;
		}
		for (int slot = 1; slot < SLOTS; slot += CHUNK) {
			int n = SLOTS - slot < CHUNK ? SLOTS - slot : CHUNK;
			int e = s->f->read(s->f->ctx, addr(sec, slot), buf, (size_t)n * REC_SZ);

			if (e) {
				return e;
			}
			for (int j = 0; j < n; j++) {
				const uint8_t *r = buf + j * REC_SZ;

				if (valid(r) && r[0] != T_SECTOR && (e = fn(r, ctx)) != 0) {
					return e;
				}
			}
		}
	}
	return 0;
}

/* ---- what a report holds */

struct summary {
	bool head, end, lost, truncated;
	int64_t start_unix;
	float pool_m, rest_s, rate_hz, clock_f;
	uint16_t n[2], full[2]; /* wrist, head */
	uint8_t pos;	   /* from END */
	uint8_t live_pos; /* from the last POS record */
	uint32_t dropped;
};

static int sum_visit(const uint8_t *r, void *ctx)
{
	struct summary *u = ctx;

	switch (r[0]) {
	case T_HEAD:
		u->head = true;
		u->start_unix = (int64_t)((uint64_t)get_u32(r + 1) | ((uint64_t)get_u32(r + 5) << 32));
		u->pool_m = get_f32(r + 9);
		u->rest_s = get_f32(r + 13);
		u->rate_hz = get_f32(r + 17);
		u->clock_f = get_f32(r + 21);
		break;
	case T_LEN:
		if (r[1] == SWIM_POS_WRIST || r[1] == SWIM_POS_HEAD) {
			u->n[r[1] - 1]++;
			u->full[r[1] - 1] += r[14] != 0;
		}
		break;
	case T_POOL:
		u->pool_m = get_f32(r + 1);
		break;
	case T_POS:
		u->live_pos = r[1] <= SWIM_POS_HEAD ? r[1] : SWIM_POS_UNKNOWN;
		break;
	case T_END:
		u->end = true;
		u->pos = r[1] <= SWIM_POS_HEAD ? r[1] : SWIM_POS_UNKNOWN;
		u->dropped = get_u32(r + 2);
		u->truncated = r[6] != 0;
		u->lost = r[7] != 0;
		break;
	}
	return 0;
}

static int summarise(struct report_store *s, uint32_t number, struct summary *u)
{
	int e;

	memset(u, 0, sizeof *u);
	e = walk(s, number, sum_visit, u);
	return e ? e : u->head ? 0 : -EIO;
}

/* The finish's position; for a report never finished, the live analysis's last one. */
static uint8_t settled(const struct summary *u)
{
	return u->end ? u->pos : u->live_pos;
}

/* ---- numbers and deleting */

/* Whether a report newer than number exists. */
static bool newer_report(struct report_store *s, uint32_t number)
{
	for (int i = 0; i < s->f->sectors; i++) {
		if (KIND(s, i) == K_FIRST && header_number(s, i) > number) {
			return true;
		}
	}
	return false;
}

/* Records that every number up to n is used. Called only while report n still exists, so a
 * full floor sector can be erased and begun again in place: until the new record is down,
 * report n itself keeps the numbers from going back. */
static int write_floor(struct report_store *s, uint32_t n)
{
	uint8_t r[REC_SZ];
	int e;

	if (s->floor_sec >= 0 && s->floor_slot > LAST_SLOT) {
		int sec = s->floor_sec;

		s->st[sec] = K_FREE;
		s->floor_sec = -1;
		s->hint = (uint16_t)sec; /* take this same sector again */
	}
	if (s->floor_sec < 0) {
		e = new_sector(s, K_FLOOR, 0, 0);
		if (e < 0) {
			return e;
		}
		s->floor_sec = (int16_t)e;
		s->floor_slot = 1;
	}
	rec_init(r, T_FLOOR);
	put_u32(r + 1, n);
	e = write_rec(s, s->floor_sec, s->floor_slot++, r);
	if (e == 0) {
		s->floor = n;
	}
	return e;
}

/* Removes a report: first its header is cleared (from then on it is gone, whatever happens
 * next; its other sectors are leftovers that mount frees), then its sectors are erased. */
static int erase_report(struct report_store *s, uint32_t number)
{
	static const uint8_t zero[REC_SZ];
	int first = sector_of(s, number, 0);
	int e = 0;

	if (first < 0) {
		return first;
	}
	if (number > s->floor && !newer_report(s, number)) {
		e = write_floor(s, number);
		if (e) {
			return e;
		}
	}
	e = s->f->write(s->f->ctx, addr(first, 0), zero, REC_SZ);
	if (e) {
		return e; /* nothing erased: the report is whole, or gone if the clearing took */
	}
	s->st[first] = K_FREE;
	for (int seq = 1; seq <= MAX_SEQ; seq++) {
		int sec = sector_of(s, number, seq);

		if (sec < 0) {
			break;
		}
		s->st[sec] = K_FREE;
		if (s->f->erase(s->f->ctx, (uint32_t)sec) != 0) {
			e = -EIO;
		}
	}
	if (s->f->erase(s->f->ctx, (uint32_t)first) != 0) {
		e = -EIO;
	}
	return e;
}

/* ---- the API */

int report_store_mount(struct report_store *s, const struct report_flash *f)
{
	uint32_t max = 0, newest = 0;
	struct summary u;

	if (!f || f->sectors < 2 || f->sectors > REPORT_MAX_SECTORS) {
		return -EINVAL;
	}
	memset(s, 0, sizeof *s);
	s->f = f;
	s->floor_sec = -1;

	for (int i = 0; i < f->sectors; i++) {
		uint8_t r[REC_SZ], kind, seq;
		uint32_t number;
		int e = read_rec(s, i, 0, r);

		if (e) {
			return e;
		}
		if (!parse_header(r, &kind, &number, &seq)) {
			continue; /* free: erased, or leftovers erased when taken */
		}
		if (kind == K_FLOOR) {
			uint32_t v = 0;
			int last = 0;

			for (int slot = 1; slot < SLOTS; slot++) {
				if ((e = read_rec(s, i, slot, r)) != 0) {
					return e;
				}
				if (!blank(r, REC_SZ)) {
					last = slot;
				}
				if (valid(r) && r[0] == T_FLOOR && get_u32(r + 1) > v) {
					v = get_u32(r + 1);
				}
			}
			if (s->floor_sec >= 0 && v <= s->floor) {
				continue; /* a spare one: free */
			}
			if (s->floor_sec >= 0) {
				s->st[s->floor_sec] = K_FREE;
			}
			s->floor_sec = (int16_t)i;
			s->floor_slot = (uint8_t)(last + 1);
			s->floor = v;
			s->st[i] = K_FLOOR;
			continue;
		}
		if (number > max) {
			max = number;
		}
		if (kind == K_FIRST) {
			if ((e = read_rec(s, i, 1, r)) != 0) {
				return e;
			}
			if (!valid(r) || r[0] != T_HEAD) {
				continue; /* cut while beginning */
			}
			if (number > newest) {
				newest = number;
			}
		}
		s->st[i] = (uint8_t)(kind | (seq << 3));
		s->tag[i] = (uint16_t)number;
	}
	/* Continuation sectors whose report is gone are free. */
	for (int i = 0; i < f->sectors; i++) {
		if (KIND(s, i) == K_CONT && sector_of(s, header_number(s, i), 0) < 0) {
			s->st[i] = K_FREE;
		}
	}
	s->next = (max > s->floor ? max : s->floor) + 1;
	if (s->floor_sec < 0) {
		int e = new_sector(s, K_FLOOR, 0, 0);

		if (e >= 0) {
			s->floor_sec = (int16_t)e;
			s->floor_slot = 1;
		}
	}
	/* The power went while the newest report was written, before its first length. */
	if (newest && summarise(s, newest, &u) == 0 && !u.end && !u.n[0] && !u.n[1]) {
		erase_report(s, newest); /* on failure it is left whole or gone, and RAM agrees */
	}
	return 0;
}

int report_store_begin(struct report_store *s, const struct report_meta *m)
{
	uint8_t r[REC_SZ];
	uint32_t number = s->next;
	uint64_t t = (uint64_t)m->start_unix;
	int sec, e;

	if (s->active) {
		return -EBUSY;
	}
	sec = new_sector(s, K_FIRST, number, 0);
	if (sec < 0) {
		return sec;
	}
	s->next = number + 1;
	rec_init(r, T_HEAD);
	put_u32(r + 1, (uint32_t)t);
	put_u32(r + 5, (uint32_t)(t >> 32));
	put_f32(r + 9, m->pool_m);
	put_f32(r + 13, m->rest_s);
	put_f32(r + 17, m->rate_hz);
	put_f32(r + 21, m->clock_f);
	e = write_rec(s, sec, 1, r);
	if (e) {
		s->st[sec] = K_FREE; /* as mount would find it */
		return e;
	}
	s->active = true;
	s->lost = 0;
	s->cur = number;
	s->cur_sec = (uint16_t)sec;
	s->cur_slot = 2;
	s->cur_seq = 0;
	s->n_len[0] = s->n_len[1] = 0;
	s->n_temp = 0;
	s->cur_pos = SWIM_POS_UNKNOWN;
	return (int)number;
}

/* Appends a length or temperature to the report being written, continuing into a new sector
 * when this one is full but for the slot kept for END. Any failure closes the report to further
 * records, so it never has a gap. */
static int append(struct report_store *s, uint8_t *r)
{
	int e;

	if (!s->active) {
		return -EINVAL;
	}
	if (s->lost) {
		return -ENOSPC;
	}
	if (s->cur_slot >= LAST_SLOT) {
		e = s->cur_seq < MAX_SEQ ? new_sector(s, K_CONT, s->cur, s->cur_seq + 1) : -ENOSPC;
		if (e < 0) {
			s->lost = e;
			return e;
		}
		s->cur_sec = (uint16_t)e;
		s->cur_seq++;
		s->cur_slot = 1;
	}
	e = write_rec(s, s->cur_sec, s->cur_slot++, r);
	if (e) {
		s->lost = e;
	}
	return e;
}

int report_store_add_length(struct report_store *s, int method, const struct swim_length *l)
{
	uint8_t r[REC_SZ];
	int e;

	if (method != SWIM_POS_WRIST && method != SWIM_POS_HEAD) {
		return -EINVAL;
	}
	rec_init(r, T_LEN);
	r[1] = (uint8_t)method;
	put_u16(r + 2, l->set);
	put_f32(r + 4, l->start);
	put_f32(r + 8, l->end);
	put_u16(r + 12, l->cycles);
	r[14] = l->full;
	r[15] = l->stops;
	r[16] = l->stroke;
	put_u16(r + 17, (uint16_t)l->breaths);
	put_f32(r + 19, l->final_at);
	e = append(s, r);
	if (e == 0) {
		s->n_len[method - 1]++;
	}
	return e;
}

int report_store_add_temp(struct report_store *s, uint32_t t_ds, float imu_c, float chip_c)
{
	uint8_t r[REC_SZ];
	int e;

	if (s->active && s->n_temp >= REPORT_MAX_TEMPS) {
		return -ENOSPC;
	}
	rec_init(r, T_TEMP);
	put_f32(r + 1, imu_c);
	put_f32(r + 5, chip_c);
	r[9] = TEMP_TIMED;
	put_u32(r + 10, t_ds);
	e = append(s, r);
	if (e == 0) {
		s->n_temp++;
	}
	return e;
}

int report_store_set_position(struct report_store *s, enum swim_pos pos)
{
	uint8_t r[REC_SZ];
	int e;

	if (!s->active || pos > SWIM_POS_HEAD) {
		return -EINVAL;
	}
	if (pos == s->cur_pos) {
		return 0;
	}
	rec_init(r, T_POS);
	r[1] = (uint8_t)pos;
	e = append(s, r);
	if (e == 0) {
		s->cur_pos = (uint8_t)pos;
	}
	return e;
}

/* The END record; incomplete marks it as a report that lost lengths, whatever s->lost says. */
static int end_report(struct report_store *s, enum swim_pos pos, uint32_t dropped,
		      bool truncated, bool incomplete)
{
	uint8_t r[REC_SZ];
	int e;

	if (!s->active) {
		return -EINVAL;
	}
	s->active = false;
	if (!s->n_len[0] && !s->n_len[1]) {
		return erase_report(s, s->cur);
	}
	rec_init(r, T_END);
	r[1] = (uint8_t)pos;
	put_u32(r + 2, dropped);
	r[6] = truncated;
	r[7] = incomplete || s->lost != 0; /* lengths lost: incomplete, but the position is known */
	e = s->cur_slot <= LAST_SLOT ? write_rec(s, s->cur_sec, s->cur_slot, r) : -ENOSPC;
	return s->lost ? s->lost : e;
}

int report_store_finish(struct report_store *s, enum swim_pos pos, uint32_t dropped,
			bool truncated)
{
	return end_report(s, pos, dropped, truncated, false);
}

int report_store_close_incomplete(struct report_store *s, enum swim_pos pos)
{
	return end_report(s, pos, 0, true, true);
}

bool report_store_has(struct report_store *s, uint32_t number)
{
	return number != 0 && sector_of(s, number, 0) >= 0;
}

int report_store_delete(struct report_store *s, uint32_t number)
{
	if (s->active && number == s->cur) {
		return -EBUSY;
	}
	return erase_report(s, number);
}

int report_store_delete_all(struct report_store *s)
{
	return report_store_delete_all_below(s, UINT32_MAX);
}

uint32_t report_store_mark(const struct report_store *s)
{
	return s->active ? s->cur : s->next;
}

struct below_walk {
	uint32_t mark, found;
};

static int below_visit(uint32_t number, bool in_progress, void *ctx)
{
	struct below_walk *w = ctx;

	if (in_progress || number >= w->mark) {
		return 0;
	}
	w->found = number;
	return 1;
}

int report_store_delete_oldest_below(struct report_store *s, uint32_t mark)
{
	struct below_walk w = {mark, 0};
	int e;

	(void)report_store_numbers(s, below_visit, &w);
	if (w.found == 0) {
		return 0;
	}
	e = erase_report(s, w.found);
	return e ? e : (int)w.found;
}

int report_store_delete_all_below(struct report_store *s, uint32_t mark)
{
	int n = 0;

	for (int i = 0; i < s->f->sectors; i++) {
		uint32_t number;

		if (KIND(s, i) != K_FIRST) {
			continue;
		}
		number = header_number(s, i);
		if ((s->active && number == s->cur) || number >= mark) {
			continue;
		}
		if (erase_report(s, number) == 0) {
			n++;
		}
	}
	return n;
}

int report_store_set_pool(struct report_store *s, uint32_t number, float pool_m)
{
	uint8_t r[REC_SZ];
	int sec, seq = 0, slot;

	if (!isfinite(pool_m) || pool_m < 0) {
		return -EINVAL;
	}
	if (s->active && number == s->cur) {
		return -EBUSY;
	}
	sec = sector_of(s, number, 0);
	if (sec < 0) {
		return sec;
	}
	for (int next; seq < MAX_SEQ && (next = sector_of(s, number, seq + 1)) >= 0; seq++) {
		sec = next;
	}
	slot = next_slot(s, sec);
	if (slot > LAST_SLOT) {
		sec = seq < MAX_SEQ ? new_sector(s, K_CONT, number, (uint8_t)(seq + 1)) : -ENOSPC;
		if (sec < 0) {
			return sec;
		}
		slot = 1;
	}
	rec_init(r, T_POOL);
	put_f32(r + 1, pool_m);
	return write_rec(s, sec, slot, r);
}

int report_store_meta(struct report_store *s, uint32_t number, struct report_meta *out)
{
	struct summary u;
	int e = summarise(s, number, &u);
	uint8_t pos;

	if (e) {
		return e;
	}
	pos = settled(&u);
	memset(out, 0, sizeof *out);
	out->number = number;
	out->start_unix = u.start_unix;
	out->pool_m = u.pool_m;
	out->rest_s = u.rest_s;
	out->rate_hz = u.rate_hz;
	out->clock_f = u.clock_f;
	out->status = s->active && number == s->cur ? REPORT_IN_PROGRESS
		      : u.end && !u.lost	    ? REPORT_COMPLETE
						    : REPORT_INCOMPLETE;
	out->pos = pos;
	out->lengths = pos == SWIM_POS_UNKNOWN ? 0 : u.n[pos - 1];
	out->full = pos == SWIM_POS_UNKNOWN ? 0 : u.full[pos - 1];
	out->dropped = u.dropped;
	out->truncated = u.truncated;
	return 0;
}

int report_store_numbers(struct report_store *s, int (*cb)(uint32_t number, bool in_progress,
						      void *ctx),
			 void *ctx)
{
	/* Oldest first, by how far each number lies below the newest (numbers within 65535 of
	 * each other, so the 16-bit tags order them). */
	uint16_t top = (uint16_t)(s->next - 1);
	long prev = 0x10000;
	int n = 0;

	for (;;) {
		long best_d = -1;
		int best = -1;
		uint32_t number;
		int e;

		for (int i = 0; i < s->f->sectors; i++) {
			long d = (uint16_t)(top - s->tag[i]);

			if (KIND(s, i) == K_FIRST && d < prev && d > best_d) {
				best_d = d;
				best = i;
			}
		}
		if (best < 0) {
			return n;
		}
		prev = best_d;
		number = header_number(s, best);
		if (number == 0) {
			continue;
		}
		n++;
		if ((e = cb(number, s->active && number == s->cur, ctx)) != 0) {
			return e;
		}
	}
}

struct list_walk {
	struct report_store *s;
	int (*cb)(const struct report_meta *, void *);
	void *ctx;
	int n;
	int stop; /* cb's non-zero return */
};

static int list_visit(uint32_t number, bool in_progress, void *ctx)
{
	struct list_walk *w = ctx;
	struct report_meta m;

	(void)in_progress;
	if (report_store_meta(w->s, number, &m) != 0) {
		return 0;
	}
	w->n++;
	w->stop = w->cb(&m, w->ctx);
	return w->stop;
}

int report_store_list(struct report_store *s, int (*cb)(const struct report_meta *, void *),
		      void *ctx)
{
	struct list_walk w = {s, cb, ctx, 0, 0};

	(void)report_store_numbers(s, list_visit, &w);
	return w.stop != 0 ? w.stop : w.n;
}

int report_store_free(const struct report_store *s)
{
	int n = 0;

	for (int i = 0; i < s->f->sectors; i++) {
		n += KIND(s, i) == K_FREE;
	}
	return n;
}

struct len_walk {
	uint8_t method;
	int i;
	int (*cb)(int i, const struct swim_length *, void *);
	void *ctx;
};

static int len_visit(const uint8_t *r, void *ctx)
{
	struct len_walk *w = ctx;
	struct swim_length l;

	if (r[0] != T_LEN || r[1] != w->method) {
		return 0;
	}
	l.set = get_u16(r + 2);
	l.start = get_f32(r + 4);
	l.end = get_f32(r + 8);
	l.cycles = get_u16(r + 12);
	l.full = r[14] != 0;
	l.stops = r[15];
	l.stroke = r[16];
	l.breaths = (int16_t)get_u16(r + 17);
	l.final_at = get_f32(r + 19);
	return w->cb(w->i++, &l, w->ctx);
}

int report_store_lengths(struct report_store *s, uint32_t number, enum swim_pos *pos,
			 int (*cb)(int i, const struct swim_length *, void *), void *ctx)
{
	struct summary u;
	struct len_walk w = {0, 0, cb, ctx};
	int e = summarise(s, number, &u);

	if (e) {
		return e;
	}
	w.method = settled(&u);
	*pos = (enum swim_pos)w.method;
	if (w.method == SWIM_POS_UNKNOWN) {
		return 0;
	}
	e = walk(s, number, len_visit, &w);
	return e ? e : w.i;
}

/* One sensor's readings in tenths of a degree, kept sorted for the median. Static rather than
 * on the caller's stack (1 KB): store calls are made one at a time (report_flash.h's lock). */
static int16_t sorted[REPORT_MAX_TEMPS];

/* One sensor's readings: the first, the last and how many (at most REPORT_MAX_TEMPS). */
struct temp_walk {
	int which; /* 0: IMU, 1: chip */
	float first, last;
	uint16_t n;
};

static int temp_visit(const uint8_t *r, void *ctx)
{
	struct temp_walk *w = ctx;
	float v, d;
	int16_t t;
	int j;

	if (r[0] != T_TEMP) {
		return 0;
	}
	v = get_f32(r + 1 + 4 * w->which);
	if (!isfinite(v) || w->n >= REPORT_MAX_TEMPS) {
		return 0;
	}
	if (w->n == 0) {
		w->first = v;
	}
	w->last = v;
	d = roundf(v * 10.0f);
	t = (int16_t)(d > 32767.0f ? 32767 : d < -32768.0f ? -32768 : d);
	for (j = w->n; j > 0 && sorted[j - 1] > t; j--) {
		sorted[j] = sorted[j - 1];
	}
	sorted[j] = t;
	w->n++;
	return 0;
}

int report_store_temps(struct report_store *s, uint32_t number, struct report_temps *out)
{
	struct report_temp *dst[2] = {&out->imu, &out->chip};
	struct temp_walk w;

	for (int k = 0; k < 2; k++) {
		int e;

		w.which = k;
		w.n = 0;
		e = walk(s, number, temp_visit, &w);
		if (e) {
			return e;
		}
		dst[k]->count = w.n;
		if (w.n == 0) {
			dst[k]->start = dst[k]->end = dst[k]->median = NAN;
			continue;
		}
		dst[k]->start = w.first;
		dst[k]->end = w.last;
		dst[k]->median = w.n % 2 ? sorted[w.n / 2] / 10.0f
					 : (sorted[w.n / 2 - 1] + sorted[w.n / 2]) / 20.0f;
	}
	return 0;
}

struct reading_walk {
	int i;
	int (*cb)(int i, uint32_t t_ds, float imu_c, float chip_c, void *ctx);
	void *ctx;
};

static int reading_visit(const uint8_t *r, void *ctx)
{
	struct reading_walk *w = ctx;
	uint32_t t;

	if (r[0] != T_TEMP) {
		return 0;
	}
	t = r[9] == TEMP_TIMED ? get_u32(r + 10) : (uint32_t)w->i * UNTIMED_DS;
	return w->cb(w->i++, t, get_f32(r + 1), get_f32(r + 5), w->ctx);
}

int report_store_readings(struct report_store *s, uint32_t number,
			  int (*cb)(int i, uint32_t t_ds, float imu_c, float chip_c, void *ctx),
			  void *ctx)
{
	struct reading_walk w = {0, cb, ctx};
	int e = walk(s, number, reading_visit, &w);

	return e ? e : w.i;
}
