/* The swim analysis (code/firmware/reporting) run live on the samples being recorded, and the
 * report over the shell. The recorder calls start, offer, stop and reset; the shell calls the
 * rest. The pool length, the rest threshold, the gyro bias and the IMU's clock factor are kept in settings
 * (swim/pool, swim/rest, swim/bias, swim/clock), so they survive power-off.
 */
#ifndef SWIM_RUN_H
#define SWIM_RUN_H

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/shell/shell.h>

#include "rec_format.h"

/* A recording starts at rate_hz (nominal): a new analysis, at the board's real rate (nominal
 * x the stored clock factor) and seeded with the stored gyro bias. Called before the first
 * sample; it may wait (up to a few seconds) for the last recording's analysis to settle. The
 * analysis thread then saves the swim as a report on the board (time, settings, lengths,
 * temperatures), finished when the analysis settles; it never touches the flash here.
 */
void swim_run_start(uint16_t rate_hz);

/* One recorded sample, from the sampling thread. Never waits: a full queue counts a drop. */
void swim_run_offer(const uint8_t s[REC_SAMPLE_SIZE]);

/* The recording has ended, any cause, and no sample follows. Never waits: the analysis
 * thread settles the rest, finishes the saved report, then stores the gyro bias and (after
 * 60 s or more) the clock factor.
 */
void swim_run_stop(void);

/* Waits (up to a few seconds) until a stopped recording's analysis has settled and stored its
 * values: before power-off. False when it had not settled by then.
 */
bool swim_run_wait(void);

/* The recording is gone (erased, or a start failed): forget the analysis. */
void swim_run_reset(void);

/* `swim report`: the report lines to sh. With no analysis and a recording on flash (after a
 * reset or power-off), it first recomputes it from the flash. 0, or a negative error after a
 * "swim: error, ..." line.
 */
int swim_run_report(const struct shell *sh);

/* The pool length in metres (5 .. 100, or <= 0 to unset), stored. 0 or -EIO. */
int swim_run_set_pool(float m);

/* The pool length in metres, 0 when unset. */
float swim_run_pool(void);

/* The turn rest threshold in seconds (10 .. 25, or <= 0 for the default), stored; it applies
 * from the next recording or recompute. 0 or -EIO.
 */
int swim_run_set_rest(float s);

/* The turn rest threshold in use for the next analysis, seconds. */
float swim_run_rest(void);

#endif
