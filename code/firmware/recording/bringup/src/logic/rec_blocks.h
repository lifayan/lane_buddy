/* Several motion recordings in one partition of fixed 256 KB blocks. Plain C, no Zephyr headers,
 * no flash access: the caller reads the 60 block headers, decodes each with rec_block_decode,
 * and these functions work out the recordings, where to record next and where a recording's
 * data lies. Also the writer's look-ahead at a block's end, and the still detector that stops a
 * recording left lying still.
 *
 * Layout: the `rec` partition is REC_BLOCKS blocks of REC_BLOCK_SIZE bytes. Each block is a
 * 64-byte format-2 header (rec_format.h) and REC_BLOCK_SAMPLES samples of 12 bytes, which fills
 * it exactly. A recording takes as many blocks as it needs, anywhere: its parts 0, 1, 2, ... in
 * that order make its data. Every part but the last is full.
 *
 * A block is:
 * - free (RB_FREE): its header is not valid format-2 start bytes: erased, deleted (magic
 *   zeroed), a format-1 header left from older firmware, or old sample data. It is erased when
 *   it is next used. (Format-1 recordings are not kept: the boards are still for debugging.)
 * - a part (RB_PART): valid start bytes; complete when its CRC is valid, otherwise in progress
 *   or cut off by a reset.
 */
#ifndef REC_BLOCKS_H
#define REC_BLOCKS_H

#include <stdbool.h>
#include <stdint.h>

#include "rec_format.h"

#define REC_BLOCKS 60
#define REC_BLOCK_SIZE 0x40000u
#define REC_BLOCK_SAMPLES ((REC_BLOCK_SIZE - REC_HEADER_SIZE) / REC_SAMPLE_SIZE) /* 21840 */
#define REC_BLOCK_DATA_BYTES (REC_BLOCK_SAMPLES * REC_SAMPLE_SIZE)		   /* 262080 */

/* *delete_number from rec_blocks_choose when nothing needs deleting. */
#define REC_NO_DELETE UINT32_MAX

/* The highest recording number. A header carrying a higher one is corrupt: rec_block_decode
 * takes its block as free, with no number, so it upsets neither the order nor the numbering.
 */
#define REC_NUMBER_MAX 0xFFFFFFFDu

enum rec_block_kind { RB_FREE, RB_PART };

/* One block, as rec_block_decode reads its header. 24 bytes: rec.c keeps 60 of them. */
struct rec_block_info {
	/* RB_PART: its recording's number. RB_FREE: the number a deleted format-2 header still
	 * carries (so numbers are not reused until the block is erased), else 0.
	 */
	uint32_t number;
	/* RB_PART: this part's samples. From the header when complete; otherwise
	 * rec_block_decode sets 0 and returns true, and the caller sets the count of whole
	 * samples within this block before the first erased one (rec_blocks_count_written),
	 * rounded with rec_blocks_cut_samples. For the running recording's current part: the
	 * samples written so far.
	 */
	uint32_t samples;
	uint32_t start_ms, stop_ms; /* complete only: uptimes at the part's start and stop */
	uint16_t rate_hz;	    /* RB_PART (also when cut off) */
	uint8_t kind;		    /* enum rec_block_kind */
	uint8_t part;		    /* RB_PART only */
	bool complete;		    /* RB_PART: the CRC is valid (finished) */
	bool downloaded;	    /* RB_PART: the downloaded mark is set */
	/* Set by the caller on the running recording's current part (never by decode): an
	 * incomplete part is otherwise taken as cut off.
	 */
	bool recording;
};

/* A recording made from its blocks. */
struct rec_summary {
	uint32_t number;
	enum rec_state state; /* REC_STORED, REC_INCOMPLETE or REC_RECORDING */
	/* Readable samples: the parts 0, 1, 2, ... with no gap, stopping after the first part
	 * that is not complete and full (a cut-off or running last part counts with its
	 * samples). Parts after a gap are held but not readable.
	 */
	uint32_t samples;
	uint16_t rate_hz;     /* part 0's (or the first held part's when part 0 is missing) */
	uint32_t duration_ms; /* stored: last part's stop - part 0's start; else from samples */
	bool downloaded;      /* every held block carries the mark */
	uint8_t blocks;	      /* blocks held, readable or not (what deleting it frees) */
	uint8_t readable;     /* block[0 .. readable-1] are parts 0, 1, ... with the data */
	/* Held block indexes: the readable ones in part order, then the rest by part and index. */
	uint8_t block[REC_BLOCKS];
};

/* Decodes one block header into *out (recording is false). Returns true when the block is a
 * part without a valid CRC: then out->samples is 0 and the caller must set it (see struct
 * rec_block_info).
 */
bool rec_block_decode(const uint8_t hdr[REC_HEADER_SIZE], struct rec_block_info *out);

/* The recordings, oldest (lowest number) first, into out[0 .. max-1]. Returns how many there
 * are, which may be more than max (then only the oldest max are written).
 * A missing part, or a part held after a part that is not complete and full, makes it
 * REC_INCOMPLETE, readable up to there; so does a last part that is not complete (cut off). A
 * recording with a part marked recording is REC_RECORDING.
 */
int rec_blocks_recordings(const struct rec_block_info b[REC_BLOCKS], struct rec_summary *out,
			  int max);

/* The index-th oldest recording (from 0); false when there are not that many. */
bool rec_blocks_nth(const struct rec_block_info b[REC_BLOCKS], int index, struct rec_summary *out);

/* The recording with this number; false when there is none. */
bool rec_blocks_find(const struct rec_block_info b[REC_BLOCKS], uint32_t number,
		     struct rec_summary *out);

/* The block to record into next (a start, or a join), or -ENOSPC:
 * 1. the lowest free block (*delete_number = REC_NO_DELETE);
 * 2. else the oldest downloaded recording, which the caller must delete as a whole first
 *    (*delete_number = its number); the lowest of its blocks is returned. A recording with no
 *    readable samples counts as downloaded: it can never be read, so never marked;
 * 3. else, with force only, the oldest recording, downloaded or not, deleted the same way.
 * The running recording is never chosen.
 */
int rec_blocks_choose(const struct rec_block_info b[REC_BLOCKS], bool force,
		      uint32_t *delete_number);

/* Blocks a new recording could use: free, plus those of downloaded recordings and of ones with
 * no readable samples (not running).
 */
uint32_t rec_blocks_free(const struct rec_block_info b[REC_BLOCKS]);

/* The number for a new recording: 1 + the highest number in any header, deleted ones
 * included; 1 with none. Never wraps: when the highest is REC_NUMBER_MAX (a corrupt header,
 * in practice), the lowest number no header carries.
 */
uint32_t rec_blocks_next_number(const struct rec_block_info b[REC_BLOCKS]);

/* Maps a byte offset in the recording's data (0 = its first sample) to an offset in the
 * partition, and *contiguous to how many bytes of readable data follow there before the block
 * ends. False at or past the readable end.
 */
bool rec_blocks_addr(const struct rec_summary *r, uint32_t data_offset, uint32_t *flash_addr,
		     uint32_t *contiguous);

/* ---- the writer (rec.c) ----
 *
 * Sample data goes to flash in ring halves of REC_RING_HALF bytes of the recording's data
 * stream (not aligned to blocks: a half may end in the next block). Before writing, the writer
 * erases one whole REC_SECTOR past the data in the block, so the first erased sample bounds
 * what was written, whatever an older recording left further on.
 */
#define REC_SECTOR 4096u
#define REC_RING_HALF 4096u
/* Bytes left in the block when the writer chooses the next block (deleting a downloaded
 * recording if it must): 3 to 4 halves ahead, about 10 to 13 s at 104 Hz. Then the ring
 * (2 halves) cannot have passed the block's end, so a full partition can still stop the
 * recording exactly there.
 */
#define REC_CHOOSE_AHEAD (4u * REC_RING_HALF)

/* The block offset to have erased up to before data ending at data_end (bytes of this block's
 * data) is written: one whole sector past it, at most the block's end.
 */
uint32_t rec_blocks_erase_to(uint32_t data_end);

/* What the writer does after a pass that leaves `left` data bytes in the current block:
 * choose the next block (when it has none yet and left < REC_CHOOSE_AHEAD), or erase the
 * chosen block's first sector (left < REC_RING_HALF: the next pass joins; no erase in this
 * block is due then), or nothing. One sector erase per pass at most; the join pass erases the
 * new block's second sector (and third when under 64 bytes were left in the old one).
 */
enum rec_ahead { RA_NONE, RA_CHOOSE, RA_ERASE };
enum rec_ahead rec_blocks_ahead(uint32_t left, bool chosen, bool erased);

/* Whole samples at the start of a block's data before the first erased one, for a part cut
 * off by a reset. erased(ctx, i) says whether sample i of the block reads erased (or cannot be
 * read). Samples are written in order with a whole sector erased past them, so the first
 * sector whose first whole sample is erased bounds the count; data from an older recording
 * may follow further on, so a plain binary search over the block would not do.
 */
uint32_t rec_blocks_count_written(bool (*erased)(void *ctx, uint32_t i), void *ctx);
/* (Sample 0 is looked at first: with it erased the count is 0, whatever follows, as after a
 * cut between a part's start bytes and the erase of its second sector.)
 */

/* A cut-off part's sample count to keep: only whole ring halves reached the flash, and the
 * last one usually ends partway through a sample, which counts as written. Rounds the data
 * offset within the recording (part x REC_BLOCK_DATA_BYTES + counted x 12) down to a whole
 * half, then to whole samples of this part (0 when that is before the part).
 */
uint32_t rec_blocks_cut_samples(uint8_t part, uint32_t counted);

/* Still detector: still is |gyro| < REC_STILL_GYRO and ||accel| - REC_STILL_G| <
 * REC_STILL_ACCEL. Any sample that is not still starts the count again.
 */
#define REC_STILL_GYRO 0.3f   /* rad/s */
#define REC_STILL_G 9.81f     /* m/s^2 */
#define REC_STILL_ACCEL 0.5f  /* m/s^2 */

struct rec_still {
	uint32_t still; /* samples still in a row (stops counting at the target) */
};

void rec_still_reset(struct rec_still *s);

/* Feeds one sample: accel a in m/s^2, gyro g in rad/s. True once the last minutes x 60 x rate_hz
 * samples were all still (and for each still sample after that); minutes 0 or rate_hz 0: never.
 */
bool rec_still_feed(struct rec_still *s, const float a[3], const float g[3], uint16_t rate_hz,
		    uint16_t minutes);

/* "rec item <number>: <state>, <samples> samples, <rate> Hz, <s.t> s, downloaded yes|no,
 * blocks <count>", state "stored", "stored (incomplete)" or "recording". snprintf semantics.
 */
int rec_format_item(char *out, size_t cap, const struct rec_summary *r);

/* "rec list end <count>, free <free_blocks> of 60 blocks". snprintf semantics. */
int rec_format_list_end(char *out, size_t cap, uint32_t count, uint32_t free_blocks);

#endif
