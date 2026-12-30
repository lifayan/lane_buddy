/* Motion recorder: imu0 accelerometer and gyro samples into the zephyr,rec-partition flash area,
 * kept as several recordings in 256 KB blocks (logic/rec_blocks.h). Recording starts and stops
 * on command, or stops by itself when storage is full or the board has lain still for
 * CONFIG_BRINGUP_REC_STILL_STOP_MIN minutes. Each recording is kept until it is erased, or
 * until its blocks are needed after it was downloaded (or by a forced start). Formats are in
 * logic/rec_format.h and logic/rec_blocks.h.
 */
#ifndef REC_H
#define REC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rec_blocks.h"
#include "rec_format.h"

/* The board has both a recording partition and imu0. Otherwise every call fails with -ENODEV. */
bool rec_present(void);

/* Starts a new recording at rate_hz (104 or 52) in the lowest free block, else in the oldest
 * downloaded recording's (deleted as a whole first), else, with force only, the oldest
 * recording's. A forced recording chooses the same way at each join (never itself), so the
 * swim is recorded even if it outgrows the first recording it deletes. -EINVAL rate, -EBUSY
 * already recording, -ENOSPC no block free or reusable (and not force), -ENODEV sensor not
 * ready, -EIO flash or sensor error.
 */
int rec_start(uint16_t rate_hz, bool force);

/* Flushes the samples and finishes the last part's header. -EALREADY when not recording, -EIO
 * when a flash write failed (the status then says what the flash holds).
 */
int rec_stop(void);

/* Deletes the recording with this number (zeroes its blocks' header magic, last part first).
 * -ENOENT no such recording, -EBUSY it is the one recording, -EIO on a flash error.
 */
int rec_erase_n(uint32_t number);

/* Deletes every recording. Refused (-EBUSY) while recording, running one included: stop
 * first. -EIO on a flash error.
 */
int rec_erase_all(void);

/* Deletes the newest recording; 0 when there is none. As rec_erase_n otherwise. */
int rec_erase(void);

/* The newest recording's number. -ENOENT when there is none, -EIO when the headers cannot be
 * read.
 */
int rec_newest(uint32_t *number);

/* Copies up to len bytes of the recording's sample data from offset (its parts joined in
 * order); returns the number copied, which stops at a block's end. -EBUSY while recording,
 * -ENOENT no such recording, -EINVAL offset at or past the end, -EIO flash error. A read that
 * reaches the last byte marks every part downloaded in the flash headers, so the mark survives
 * a power-off.
 */
int rec_read_n(uint32_t number, uint32_t offset, uint8_t *buf, size_t len);

/* rec_read_n on the newest recording. */
int rec_read(uint32_t offset, uint8_t *buf, size_t len);

/* As rec_read, but never marks the recording downloaded: for the board's own use (the swim
 * report's recompute), which must not let an undownloaded recording be reused.
 */
int rec_scan(uint32_t offset, uint8_t *buf, size_t len);

/* The index-th oldest recording (from 0) into *out when there is one, and the free and
 * reusable blocks into *free_blocks. Returns how many recordings there are, or -EIO. The
 * running recording shows its samples and duration so far.
 */
int rec_list(int index, struct rec_summary *out, uint32_t *free_blocks);

/* While recording: copies the samples from index `from` up to the newest, at most max_n of
 * them (the newest max_n when from is further back), into buf (max_n * REC_SAMPLE_SIZE bytes).
 * Sets *first to the index of the first one copied and returns the count (0 when none is new
 * yet). -EALREADY when not recording, -EINVAL when max_n exceeds what RAM keeps (256).
 */
int rec_live(uint32_t from, uint8_t *buf, size_t max_n, uint32_t *first);

/* The running recording, else the newest one (idle when there is none). Never waits. */
void rec_get_status(struct rec_status *s);

/* Blocks a new recording could use: free, plus those of downloaded recordings. Never waits. */
uint32_t rec_free_blocks(void);

bool rec_is_recording(void);

/* Starts a recording at rate_hz when nothing would be lost: as rec_start without force
 * (-ENOSPC when no block is free or reusable).
 */
int rec_autostart(uint16_t rate_hz);

#endif
