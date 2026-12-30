/* Several motion recordings in one partition of fixed 256 KB blocks. Plain C, no Zephyr headers,
 * no flash access: the caller reads the 60 block headers, decodes each with rec_block_decode,
 * and these functions work out the recordings, where to record next and where a recording's
 * data lies. Also the still detector that stops a recording left lying still.
 *
 * Layout: the `rec` partition is REC_BLOCKS blocks of REC_BLOCK_SIZE bytes. Each block is a
 * 64-byte format-2 header (rec_format.h) and REC_BLOCK_SAMPLES samples of 12 bytes, which fills
 * it exactly. A recording takes as many blocks as it needs, anywhere: its parts 0, 1, 2, ... in
 * that order make its data. Every part but the last is full.
 *
 * A block is:
 * - free (RB_FREE): its header is erased, deleted (magic zeroed), or anything else that is not
 *   a part (old sample data, say): it is erased when it is next used;
 * - a part (RB_PART): valid start bytes; complete when its CRC is valid, otherwise in progress
 *   or cut off by a reset;
 * - a format-1 recording (RB_V1), honoured at block 0 only (anywhere else it counts as free):
 *   a board upgraded with its old recording on it. That one is recording number 0 and covers
 *   ceil((64 + samples x 12) / REC_BLOCK_SIZE) blocks from block 0, whatever their headers say
 *   (they hold its samples); a v2 part inside that span is ignored.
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

/* *delete_number from rec_blocks_choose when nothing needs deleting (0 is a real number: the
 * format-1 recording).
 */
#define REC_NO_DELETE UINT32_MAX

enum rec_block_kind { RB_FREE, RB_PART, RB_V1 };

/* One block, as rec_block_decode reads its header. */
struct rec_block_info {
	enum rec_block_kind kind;
	/* RB_PART: its recording's number. RB_FREE: the number a deleted format-2 header still
	 * carries (so numbers are not reused until the block is erased), else 0. RB_V1: 0.
	 */
	uint32_t number;
	uint8_t part;	 /* RB_PART only */
	bool complete;	 /* RB_PART, RB_V1: the CRC is valid (finished) */
	bool downloaded; /* RB_PART, RB_V1: the downloaded mark is set */
	/* RB_PART: this part's samples. RB_V1: the whole recording's. From the header when
	 * complete; otherwise rec_block_decode sets 0 and returns true, and the caller sets the
	 * count of whole samples before the first erased one (for RB_V1 counted from block 0
	 * across the partition, as rec.c's count_written does today; for RB_PART within this
	 * block). For the running recording's current part: the samples written so far.
	 */
	uint32_t samples;
	uint16_t rate_hz;	   /* RB_PART, RB_V1 (also when cut off) */
	uint32_t start_ms, stop_ms; /* complete only: uptimes at the part's start and stop */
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
	bool v1;	      /* the format-1 recording: its data runs on from block 0 */
	uint8_t blocks;	      /* blocks held, readable or not (what deleting it frees) */
	uint8_t readable;     /* block[0 .. readable-1] are parts 0, 1, ... with the data */
	/* Held block indexes: the readable ones in part order, then the rest by part and index.
	 * For the format-1 recording: 0, 1, ... in order.
	 */
	uint8_t block[REC_BLOCKS];
};

/* Decodes one block header into *out (recording is false). Returns true when the block is a
 * part or a format-1 recording without a valid CRC: then out->samples is 0 and the caller must
 * set it (see struct rec_block_info).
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
 *    (*delete_number = its number); the lowest of its blocks is returned;
 * 3. else, with force only, the oldest recording, downloaded or not, deleted the same way.
 * The running recording is never chosen.
 */
int rec_blocks_choose(const struct rec_block_info b[REC_BLOCKS], bool force,
		      uint32_t *delete_number);

/* Blocks a new recording could use: free, plus those of downloaded recordings (not running). */
uint32_t rec_blocks_free(const struct rec_block_info b[REC_BLOCKS]);

/* The number for a new recording: 1 + the highest number in any header, deleted ones
 * included; 1 with none.
 */
uint32_t rec_blocks_next_number(const struct rec_block_info b[REC_BLOCKS]);

/* Maps a byte offset in the recording's data (0 = its first sample) to an offset in the
 * partition, and *contiguous to how many bytes of readable data follow there before the block
 * (or, for the format-1 recording, the data) ends. False at or past the readable end.
 */
bool rec_blocks_addr(const struct rec_summary *r, uint32_t data_offset, uint32_t *flash_addr,
		     uint32_t *contiguous);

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
