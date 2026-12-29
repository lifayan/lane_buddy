/* Motion recording formats: sample, header, transfer lines and status text.
 * Plain C, no Zephyr headers. The web page parses these exact formats.
 */
#ifndef REC_FORMAT_H
#define REC_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REC_SAMPLE_SIZE 12
#define REC_HEADER_SIZE 64
#define REC_MAGIC 0x31434552u /* "REC1" little-endian */
#define REC_FORMAT_VERSION 1

struct rec_header {
	uint16_t rate_hz;
	uint32_t samples, start_ms, stop_ms;
};

/* REC_DAMAGED: a recording on flash that runs past the end of the partition (made before the
 * partition shrank). It cannot be read and needs `rec erase`.
 */
enum rec_state { REC_IDLE, REC_RECORDING, REC_STORED, REC_INCOMPLETE, REC_DAMAGED };

struct rec_status {
	enum rec_state state;
	uint32_t samples;
	uint16_t rate_hz;
	uint32_t duration_ms;
	uint32_t dropped;
	bool downloaded;
	uint32_t max_samples; /* while recording: where it stops by itself (0: not shown) */
};

/* Standard CRC-32 (IEEE, reflected, as in zlib). */
uint32_t rec_crc32(const uint8_t *p, size_t n);

/* Six little-endian int16: accel in 0.01 m/s^2, gyro in 0.001 rad/s, rounded and clamped. */
void rec_encode_sample(uint8_t out[REC_SAMPLE_SIZE], const float accel[3], const float gyro[3]);

/* The inverse of rec_encode_sample: accel in m/s^2 (/ 100), gyro in rad/s (/ 1000). */
void rec_decode_sample(const uint8_t in[REC_SAMPLE_SIZE], float accel[3], float gyro[3]);

/* True when all 12 bytes are 0xFF (unwritten flash). */
bool rec_sample_is_erased(const uint8_t s[REC_SAMPLE_SIZE]);

/* magic, version, rate, samples, start, stop, CRC of bytes 0..19, then 0xFF padding. */
void rec_header_encode(uint8_t out[REC_HEADER_SIZE], const struct rec_header *h);

/* False on wrong magic, version or CRC. */
bool rec_header_decode(const uint8_t in[REC_HEADER_SIZE], struct rec_header *h);

/* Rate from a header with the right magic and version, even when the rest was never written
 * (a recording cut off by a reset); 0 otherwise.
 */
uint16_t rec_header_rate(const uint8_t in[REC_HEADER_SIZE]);

/* True when a recording of this many samples, with its header, fits a partition of part_size
 * bytes.
 */
bool rec_fits(uint32_t samples, uint32_t part_size);

/* "Downloaded" is kept in the header's padding, outside the CRC: the byte at
 * REC_DOWNLOADED_OFFSET goes from erased 0xFF to REC_DOWNLOADED_MARK when a download reaches
 * the end. Programming bits to 0 needs no erase, so the rest of the header is untouched.
 */
#define REC_DOWNLOADED_OFFSET 32
#define REC_DOWNLOADED_MARK 0x00

/* True when the header has the right magic and version and carries the downloaded mark. */
bool rec_header_downloaded(const uint8_t in[REC_HEADER_SIZE]);

/* A recording may start by itself (on wake) only when nothing would be lost: no recording,
 * or one that has been downloaded. Never while recording.
 */
bool rec_autostart_ok(const struct rec_status *s);

/* Data bytes per transfer line for an ATT MTU (0 = serial). */
size_t rec_line_data_bytes(uint16_t att_mtu);

/* "rec data <offset> <base64> <crc32 hex of data>". snprintf semantics. */
int rec_format_data_line(char *out, size_t cap, uint32_t offset, const uint8_t *data, size_t n);

/* "rec live <first sample index> <base64> <crc32 hex of data>": the newest samples while
 * recording. snprintf semantics.
 */
int rec_format_live_line(char *out, size_t cap, uint32_t first, const uint8_t *data, size_t n);

/* Status line; "link" is appended when non-NULL. snprintf semantics. */
int rec_format_status(char *out, size_t cap, const struct rec_status *s, const char *link);

#endif
