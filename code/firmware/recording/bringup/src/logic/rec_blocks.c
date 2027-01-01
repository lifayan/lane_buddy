#include "rec_blocks.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static uint32_t get_u32(const uint8_t *i)
{
	return (uint32_t)i[0] | ((uint32_t)i[1] << 8) | ((uint32_t)i[2] << 16) |
	       ((uint32_t)i[3] << 24);
}

static bool all_ff(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0xFF) {
			return false;
		}
	}
	return true;
}

/* A deleted format-2 header: magic zeroed, the rest as it was. Its number counts when the header
 * is otherwise intact: finished (the CRC matches with the magic put back) or start bytes only
 * (the finishing fields still erased). Old sample data rarely passes either.
 */
static uint32_t deleted_number(const uint8_t hdr[REC_HEADER_SIZE])
{
	uint8_t t[REC_HEADER_SIZE];
	struct rec_header_v2 h;
	uint32_t number;

	if (get_u32(hdr) != 0) {
		return 0;
	}
	memcpy(t, hdr, sizeof t);
	t[0] = REC_MAGIC & 0xFF;
	t[1] = (REC_MAGIC >> 8) & 0xFF;
	t[2] = (REC_MAGIC >> 16) & 0xFF;
	t[3] = REC_MAGIC >> 24;
	if (!rec_header_start_decode_v2(t, NULL, &number, NULL) || number > REC_NUMBER_MAX) {
		return 0;
	}
	if (rec_header_decode_v2(t, &h) || (all_ff(t + 8, 12) && all_ff(t + 25, 4))) {
		return number;
	}
	return 0;
}

bool rec_block_decode(const uint8_t hdr[REC_HEADER_SIZE], struct rec_block_info *out)
{
	struct rec_header_v2 h2;
	uint16_t rate;
	uint32_t number;
	uint8_t part;

	*out = (struct rec_block_info){.kind = RB_FREE};
	if (rec_header_start_decode_v2(hdr, &rate, &number, &part) && number <= REC_NUMBER_MAX) {
		out->kind = RB_PART;
		out->number = number;
		out->part = part;
		out->rate_hz = rate;
		out->downloaded = hdr[REC_DOWNLOADED_OFFSET] == REC_DOWNLOADED_MARK;
		if (!rec_header_decode_v2(hdr, &h2)) {
			return true;
		}
		out->complete = true;
		/* More than a block holds cannot be: keep what the block can. */
		out->samples = h2.samples < REC_BLOCK_SAMPLES ? h2.samples : REC_BLOCK_SAMPLES;
		out->start_ms = h2.start_ms;
		out->stop_ms = h2.stop_ms;
		return false;
	}
	out->number = deleted_number(hdr);
	return false;
}

/* The lowest recording number above `after` (-1: any); false when there is none. */
static bool next_recording(const struct rec_block_info b[REC_BLOCKS], int64_t after,
			   uint32_t *number)
{
	bool found = false;

	for (uint32_t i = 0; i < REC_BLOCKS; i++) {
		uint32_t n = b[i].number;

		if (b[i].kind == RB_PART && (int64_t)n > after && (!found || n < *number)) {
			*number = n;
			found = true;
		}
	}
	return found;
}

static uint32_t duration_from_samples(uint32_t samples, uint16_t rate_hz)
{
	return rate_hz == 0 ? 0 : (uint32_t)((uint64_t)samples * 1000u / rate_hz);
}

static void summary_of(const struct rec_block_info b[REC_BLOCKS], uint32_t number,
		       struct rec_summary *r)
{
	bool recording = false, last_complete = false;

	*r = (struct rec_summary){.number = number, .downloaded = true};
	/* Its blocks by part, then index (an insertion sort keeps index order within a part). */
	for (uint32_t i = 0; i < REC_BLOCKS; i++) {
		int k;

		if (b[i].kind != RB_PART || b[i].number != number) {
			continue;
		}
		for (k = r->blocks; k > 0 && b[r->block[k - 1]].part > b[i].part; k--) {
			r->block[k] = r->block[k - 1];
		}
		r->block[k] = (uint8_t)i;
		r->blocks++;
		recording |= b[i].recording;
		r->downloaded &= b[i].downloaded;
	}
	if (r->blocks == 0) {
		return;
	}
	/* Readable: parts 0, 1, ... with no gap; every one but the last complete and full. */
	for (uint32_t k = 0; k < r->blocks; k++) {
		const struct rec_block_info *p = &b[r->block[k]];

		if (p->part != k) {
			break;
		}
		r->readable++;
		r->samples += p->samples < REC_BLOCK_SAMPLES ? p->samples : REC_BLOCK_SAMPLES;
		last_complete = p->complete;
		if (!p->complete || p->samples < REC_BLOCK_SAMPLES) {
			break;
		}
	}
	r->rate_hz = b[r->block[0]].rate_hz;
	if (recording) {
		r->state = REC_RECORDING;
	} else if (r->readable == r->blocks && last_complete) {
		r->state = REC_STORED;
	} else {
		r->state = REC_INCOMPLETE;
	}
	r->duration_ms = r->state == REC_STORED
				 ? b[r->block[r->readable - 1]].stop_ms - b[r->block[0]].start_ms
				 : duration_from_samples(r->samples, r->rate_hz);
}

bool rec_blocks_nth(const struct rec_block_info b[REC_BLOCKS], int index, struct rec_summary *out)
{
	int64_t after = -1;
	uint32_t number = 0;

	if (index < 0) {
		return false;
	}
	for (int k = 0; k <= index; k++) {
		if (!next_recording(b, after, &number)) {
			return false;
		}
		after = number;
	}
	summary_of(b, number, out);
	return true;
}

int rec_blocks_recordings(const struct rec_block_info b[REC_BLOCKS], struct rec_summary *out,
			  int max)
{
	int64_t after = -1;
	uint32_t number;
	int count = 0;

	while (next_recording(b, after, &number)) {
		if (count < max) {
			summary_of(b, number, &out[count]);
		}
		count++;
		after = number;
	}
	return count;
}

bool rec_blocks_find(const struct rec_block_info b[REC_BLOCKS], uint32_t number,
		     struct rec_summary *out)
{
	uint32_t found;

	if (!next_recording(b, (int64_t)number - 1, &found) || found != number) {
		return false;
	}
	summary_of(b, number, out);
	return true;
}

/* Reusable without force: not running, and downloaded or with no readable samples (cut before
 * its first ring half, or part 0 lost), which can never be read, so never marked downloaded.
 */
static bool reusable(const struct rec_summary *r)
{
	return r->state != REC_RECORDING && (r->downloaded || r->samples == 0);
}

static uint8_t lowest_block(const struct rec_summary *r)
{
	uint8_t lo = r->block[0];

	for (uint32_t k = 1; k < r->blocks; k++) {
		if (r->block[k] < lo) {
			lo = r->block[k];
		}
	}
	return lo;
}

int rec_blocks_choose(const struct rec_block_info b[REC_BLOCKS], bool force,
		      uint32_t *delete_number)
{
	struct rec_summary r;
	int64_t after;
	uint32_t n;

	*delete_number = REC_NO_DELETE;
	for (uint32_t i = 0; i < REC_BLOCKS; i++) {
		if (b[i].kind != RB_PART) {
			return (int)i;
		}
	}
	for (int pass = 0; pass < (force ? 2 : 1); pass++) {
		after = -1;
		while (next_recording(b, after, &n)) {
			after = n;
			summary_of(b, n, &r);
			if (reusable(&r) || (pass == 1 && r.state != REC_RECORDING)) {
				*delete_number = n;
				return lowest_block(&r);
			}
		}
	}
	return -ENOSPC;
}

uint32_t rec_blocks_free(const struct rec_block_info b[REC_BLOCKS])
{
	uint32_t n, count = 0;
	struct rec_summary r;
	int64_t after = -1;

	for (uint32_t i = 0; i < REC_BLOCKS; i++) {
		if (b[i].kind != RB_PART) {
			count++;
		}
	}
	while (next_recording(b, after, &n)) {
		after = n;
		summary_of(b, n, &r);
		if (reusable(&r)) {
			count += r.blocks;
		}
	}
	return count;
}

uint32_t rec_blocks_next_number(const struct rec_block_info b[REC_BLOCKS])
{
	uint32_t top = 0;

	for (uint32_t i = 0; i < REC_BLOCKS; i++) {
		if (b[i].number > top) {
			top = b[i].number;
		}
	}
	if (top < REC_NUMBER_MAX) {
		return top + 1;
	}
	/* At most 60 numbers are carried, so one of 1 .. 61 is free. */
	for (uint32_t n = 1;; n++) {
		bool used = false;

		for (uint32_t i = 0; i < REC_BLOCKS && !used; i++) {
			used = b[i].number == n;
		}
		if (!used) {
			return n;
		}
	}
}

bool rec_blocks_addr(const struct rec_summary *r, uint32_t data_offset, uint32_t *flash_addr,
		     uint32_t *contiguous)
{
	uint32_t total = r->samples * REC_SAMPLE_SIZE, k, within, left;

	if (data_offset >= total) {
		return false;
	}
	left = total - data_offset;
	k = data_offset / REC_BLOCK_DATA_BYTES;
	within = data_offset % REC_BLOCK_DATA_BYTES;
	if (k >= r->readable) {
		return false;
	}
	*flash_addr = r->block[k] * REC_BLOCK_SIZE + REC_HEADER_SIZE + within;
	*contiguous = REC_BLOCK_DATA_BYTES - within < left ? REC_BLOCK_DATA_BYTES - within : left;
	return true;
}

uint32_t rec_blocks_erase_to(uint32_t data_end)
{
	uint32_t end = REC_HEADER_SIZE + data_end + REC_SECTOR;

	end = (end + REC_SECTOR - 1) / REC_SECTOR * REC_SECTOR;
	return end < REC_BLOCK_SIZE ? end : REC_BLOCK_SIZE;
}

enum rec_ahead rec_blocks_ahead(uint32_t left, bool chosen, bool erased)
{
	if (!chosen) {
		return left < REC_CHOOSE_AHEAD ? RA_CHOOSE : RA_NONE;
	}
	return !erased && left < REC_RING_HALF ? RA_ERASE : RA_NONE;
}

uint32_t rec_blocks_count_written(bool (*erased)(void *ctx, uint32_t i), void *ctx)
{
	uint32_t lo = 0, hi = REC_BLOCK_SAMPLES; /* the first erased sample is in [lo, hi] */

	if (erased(ctx, 0)) {
		return 0;
	}
	for (uint32_t at = REC_SECTOR; at < REC_BLOCK_SIZE; at += REC_SECTOR) {
		/* The first whole sample in the sector at `at`. */
		uint32_t i = (at - REC_HEADER_SIZE + REC_SAMPLE_SIZE - 1) / REC_SAMPLE_SIZE;

		if (i >= REC_BLOCK_SAMPLES) {
			break;
		}
		if (erased(ctx, i)) {
			hi = i;
			break;
		}
		lo = i + 1;
	}
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;

		if (erased(ctx, mid)) {
			hi = mid;
		} else {
			lo = mid + 1;
		}
	}
	return lo;
}

uint32_t rec_blocks_cut_samples(uint8_t part, uint32_t counted)
{
	uint64_t base = (uint64_t)part * REC_BLOCK_DATA_BYTES;
	uint64_t end;

	if (counted > REC_BLOCK_SAMPLES) {
		counted = REC_BLOCK_SAMPLES;
	}
	end = (base + (uint64_t)counted * REC_SAMPLE_SIZE) / REC_RING_HALF * REC_RING_HALF;
	return end <= base ? 0 : (uint32_t)((end - base) / REC_SAMPLE_SIZE);
}

void rec_still_reset(struct rec_still *s)
{
	s->still = 0;
}

bool rec_still_feed(struct rec_still *s, const float a[3], const float g[3], uint16_t rate_hz,
		    uint16_t minutes)
{
	uint64_t target = (uint64_t)minutes * 60u * rate_hz;
	float g2 = g[0] * g[0] + g[1] * g[1] + g[2] * g[2];
	float am = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);

	if (target == 0 || !(g2 < REC_STILL_GYRO * REC_STILL_GYRO) ||
	    !(fabsf(am - REC_STILL_G) < REC_STILL_ACCEL)) {
		s->still = 0; /* a NaN reads as moving */
		return false;
	}
	if (s->still < UINT32_MAX && s->still < target) {
		s->still++;
	}
	return s->still >= target;
}

static const char *state_text(enum rec_state st)
{
	switch (st) {
	case REC_RECORDING:
		return "recording";
	case REC_STORED:
		return "stored";
	default:
		return "stored (incomplete)";
	}
}

int rec_format_item(char *out, size_t cap, const struct rec_summary *r)
{
	uint32_t tenths = r->duration_ms / 100 + (r->duration_ms % 100 >= 50 ? 1 : 0);

	return snprintf(out, cap,
			"rec item %" PRIu32 ": %s, %" PRIu32 " samples, %u Hz, %" PRIu32 ".%" PRIu32
			" s, downloaded %s, blocks %u",
			r->number, state_text(r->state), r->samples, (unsigned)r->rate_hz,
			tenths / 10, tenths % 10, r->downloaded ? "yes" : "no", (unsigned)r->blocks);
}

int rec_format_list_end(char *out, size_t cap, uint32_t count, uint32_t free_blocks)
{
	return snprintf(out, cap, "rec list end %" PRIu32 ", free %" PRIu32 " of %d blocks", count,
			free_blocks, REC_BLOCKS);
}
