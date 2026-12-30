/* Saved swim reports in a flash area of 4 KB sectors, written as the swim goes and safe against
 * a power cut at any moment. Plain C, no Zephyr headers, no malloc; the flash is reached through
 * struct report_flash so the host tests can use RAM.
 *
 * Each report is a run of 32-byte records with their own CRC, appended into erased space: a
 * header (time and settings), each final length of both methods, temperature readings, pool
 * corrections and an end record. Nothing is rewritten in place, so a cut leaves the last
 * complete record valid. Report numbers count up and are never reused.
 *
 * Sizing: a sector holds 126 records (its header and the slot kept for END aside), a report
 * takes whole sectors, and 255 are for reports (one keeps the number floor). An hour's swim is
 * its lengths (both methods) and 120 readings at one every 30 s (60 before, about 1.9 KB less).
 * At 60 lengths per method an hour that is about 245 records, 2 sectors either way (about 125
 * one-hour swims fit); at 80 per method about 285, 3 sectors where it was 2 (about 85 fit). The
 * readings stop at REPORT_MAX_TEMPS: at most 5 sectors of them in a report.
 */
#ifndef REPORT_STORE_H
#define REPORT_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "swim.h"

#define REPORT_SECTOR_SIZE 4096
#define REPORT_MAX_SECTORS 256
/* Temperature readings kept per report: 4 h 16 min at one every 30 s (a recording is at most
 * about 3 h 29 min). */
#define REPORT_MAX_TEMPS 512

/* Sector-addressed flash: erased bytes read 0xFF and a write can only clear bits. Each call
 * returns 0 or a negative errno. */
struct report_flash {
	int (*read)(void *ctx, uint32_t off, void *buf, size_t len);
	int (*write)(void *ctx, uint32_t off, const void *buf, size_t len);
	int (*erase)(void *ctx, uint32_t sector);
	void *ctx;
	uint16_t sectors; /* 2 .. REPORT_MAX_SECTORS */
};

enum report_status { REPORT_IN_PROGRESS, REPORT_COMPLETE, REPORT_INCOMPLETE };

/* pos is the settled position (enum swim_pos): the one given at finish, or for a report that
 * was never finished (in progress, or cut by a power loss) the last one given to
 * report_store_set_position (? when none). lengths and full count that method's lengths (0 when pos is ?).
 * pool_m 0 means unset. In report_store_begin only start_unix, pool_m, rest_s, rate_hz and
 * clock_f are used. */
struct report_meta {
	uint32_t number;
	int64_t start_unix; /* < 0: unknown */
	float pool_m, rest_s, rate_hz, clock_f;
	uint8_t status; /* enum report_status */
	uint8_t pos;	/* enum swim_pos */
	uint16_t lengths, full;
	uint32_t dropped;
	bool truncated;
};

/* Per sensor: the first and last readings, the median of all and the number of readings that
 * did not fail; NAN where there are none. */
struct report_temp {
	float start, end, median;
	uint16_t count;
};
struct report_temps {
	struct report_temp imu, chip;
};

/* Small state only: two bytes and one byte per sector plus the writer's position. */
struct report_store {
	const struct report_flash *f;
	uint16_t tag[REPORT_MAX_SECTORS]; /* low 16 bits of the report number in the sector */
	uint8_t st[REPORT_MAX_SECTORS];	  /* kind (low 3 bits) and sector sequence (high 5 bits) */
	uint32_t next;			  /* the next report number */
	uint32_t floor;			  /* every number up to this one has been used */
	int16_t floor_sec;		  /* the sector holding floor records, -1: none */
	uint8_t floor_slot;		  /* its next free record slot (128: full) */
	uint16_t hint;			  /* where the next free-sector search starts */
	/* The report being written. */
	bool active;
	int lost; /* 0, or the error that closed it to further records */
	uint8_t cur_pos; /* the last position recorded */
	uint32_t cur;
	uint16_t cur_sec;
	uint8_t cur_slot, cur_seq;
	uint16_t n_len[2]; /* wrist, head */
	uint16_t n_temp;
};

/* Scans the area. A report left unfinished by a power loss reads as incomplete; one with no
 * length is erased. Creates the small record that keeps the numbers from going back. */
int report_store_mount(struct report_store *s, const struct report_flash *f);
/* Starts a report; returns its number, -EBUSY while one is being written, -ENOSPC when no
 * sector is free. */
int report_store_begin(struct report_store *s, const struct report_meta *m);
/* method: SWIM_POS_WRIST or SWIM_POS_HEAD. -ENOSPC once the report ran out of space (it is then
 * closed as incomplete and takes nothing more), -EINVAL with no report being written. */
int report_store_add_length(struct report_store *s, int method, const struct swim_length *l);
/* A temperature reading: t_ds its time in tenths of a second from the recording's start (the
 * lengths' time base), NAN for a sensor that failed. -ENOSPC past REPORT_MAX_TEMPS readings (the
 * report stays open for lengths) or out of space. */
int report_store_add_temp(struct report_store *s, uint32_t t_ds, float imu_c, float chip_c);
/* The position the live analysis has settled on (enum swim_pos); call it whenever it changes.
 * A record is written only when the value differs from the last one. A report cut by a power
 * loss reads with its last position, ? when none was set. */
int report_store_set_position(struct report_store *s, enum swim_pos pos);
/* Ends the report being written with the settled position. A report with no length in either
 * method is erased. -ENOSPC when lengths were lost for want of space (kept as incomplete). */
int report_store_finish(struct report_store *s, enum swim_pos pos, uint32_t dropped,
			bool truncated);
/* Ends the report being written as incomplete, with the position given (its analysis was
 * given up before it settled: its last lengths went with it), truncated and dropped 0. A
 * report with no length is erased. -EINVAL with no report being written. */
int report_store_close_incomplete(struct report_store *s, enum swim_pos pos);
/* Whether report number exists (being written or saved): reads one sector header at most. */
bool report_store_has(struct report_store *s, uint32_t number);
/* -EBUSY for the report being written, -ENOENT for no such report. */
int report_store_delete(struct report_store *s, uint32_t number);
/* Deletes every report except one being written; returns how many. */
int report_store_delete_all(struct report_store *s);
/* A `delete all` done a report at a time, the lock released between: it takes the mark when it
 * begins (the number of the report being written, else the next number) and deletes only
 * reports numbered below it, so a swim being written, or begun and finished, meanwhile is kept
 * (numbers are never reused). */
uint32_t report_store_mark(const struct report_store *s);
/* Deletes the oldest report numbered below mark that is not being written; returns its number,
 * 0 when there is none, or a negative errno. */
int report_store_delete_oldest_below(struct report_store *s, uint32_t mark);
/* Deletes every report numbered below mark (and any whose header is unreadable) except one being
 * written; returns how many. */
int report_store_delete_all_below(struct report_store *s, uint32_t mark);
/* Corrects a saved report's pool length: 0 (unset) or a positive finite value, else -EINVAL;
 * the 5 to 100 m, one-decimal rule is the caller's. -EBUSY for the report being written,
 * -ENOENT for no such report, -ENOSPC when the report's last sector is full and no sector is
 * free for the correction. */
int report_store_set_pool(struct report_store *s, uint32_t number, float pool_m);
/* Calls cb for each report, oldest first; a non-zero return from cb stops and is returned.
 * Returns the number of reports otherwise. */
int report_store_list(struct report_store *s, int (*cb)(const struct report_meta *, void *),
		      void *ctx);
/* Calls cb with each report's number, oldest first (the order of report_store_list), and
 * whether it is the one being written, reading only each report's first sector header: cheap
 * enough to hold the lock over while a recording may need it. A non-zero return from cb stops
 * and is returned; otherwise the count. */
int report_store_numbers(struct report_store *s, int (*cb)(uint32_t number, bool in_progress,
						      void *ctx),
			 void *ctx);
/* Free sectors (each new report needs at least one). */
int report_store_free(const struct report_store *s);
int report_store_meta(struct report_store *s, uint32_t number, struct report_meta *out);
/* The settled position's lengths, oldest first, i counting from 0; *pos is set to that position
 * (? gives no lengths). A non-zero return from cb stops and is returned; otherwise the count. */
int report_store_lengths(struct report_store *s, uint32_t number, enum swim_pos *pos,
			 int (*cb)(int i, const struct swim_length *, void *), void *ctx);
/* The per-sensor summary of a report's readings; uses a static 1 KB sort buffer (one store call
 * at a time). */
int report_store_temps(struct report_store *s, uint32_t number, struct report_temps *out);
/* Calls cb with each temperature reading, oldest first, i counting from 0: its time in tenths
 * of a second (i x 600 for a report saved before readings had a time: one a minute from the
 * start) and both sensors (NAN for a failed one). A non-zero return from cb stops and is
 * returned; otherwise the count, or a negative errno (-ENOENT for no such report). */
int report_store_readings(struct report_store *s, uint32_t number,
			  int (*cb)(int i, uint32_t t_ds, float imu_c, float chip_c, void *ctx),
			  void *ctx);

#endif
