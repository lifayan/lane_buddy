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

enum rec_state { REC_IDLE, REC_RECORDING, REC_STORED, REC_INCOMPLETE };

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
