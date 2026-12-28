/* Motion recorder: imu0 accelerometer and gyro samples into the zephyr,rec-partition flash area.
 * Recording starts and stops on command (or stops by itself when full); one recording is kept
 * until it is erased or a new one starts. Formats are in logic/rec_format.h.
 */
#ifndef REC_H
#define REC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rec_format.h"

/* The board has both a recording partition and imu0. Otherwise every call fails with -ENODEV. */
bool rec_present(void);

/* Erases the partition and starts sampling at rate_hz (104 or 52).
 * -EINVAL rate, -EBUSY already recording, -EEXIST a recording not yet downloaded (and not
 * force), -ENODEV sensor not ready, -EIO flash or sensor error.
 */
int rec_start(uint16_t rate_hz, bool force);

/* Flushes the samples and writes the header. -EALREADY when not recording, -EIO when a flash
 * write failed (the status then says what the flash holds).
 */
int rec_stop(void);

/* Forgets the stored recording (invalidates its header). -EBUSY while recording, -EIO on a
 * flash error.
 */
int rec_erase(void);

/* Copies up to len bytes of sample data from offset; returns the number copied.
 * -EBUSY while recording, -EINVAL when offset is at or past the end. A read that reaches the
 * last byte marks the recording downloaded, in RAM and in the flash header, so the mark
 * survives a power-off.
 */
int rec_read(uint32_t offset, uint8_t *buf, size_t len);

/* As rec_read, but never marks the recording downloaded: for the board's own use (the swim
 * report's recompute), which must not let an undownloaded recording be overwritten.
 */
int rec_scan(uint32_t offset, uint8_t *buf, size_t len);

/* While recording: copies the samples from index `from` up to the newest, at most max_n of
 * them (the newest max_n when from is further back), into buf (max_n * REC_SAMPLE_SIZE bytes).
 * Sets *first to the index of the first one copied and returns the count (0 when none is new
 * yet). -EALREADY when not recording, -EINVAL when max_n exceeds what RAM keeps (256).
 */
int rec_live(uint32_t from, uint8_t *buf, size_t max_n, uint32_t *first);

void rec_get_status(struct rec_status *s);

bool rec_is_recording(void);

/* Starts a recording at rate_hz when nothing would be lost (rec_autostart_ok): no recording,
 * or a downloaded one. -EEXIST when the stored recording has not been downloaded; otherwise
 * as rec_start.
 */
int rec_autostart(uint16_t rate_hz);

#endif
