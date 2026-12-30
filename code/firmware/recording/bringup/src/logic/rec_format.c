#include "rec_format.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

uint32_t rec_crc32(const uint8_t *p, size_t n)
{
	uint32_t crc = 0xFFFFFFFFu;

	for (size_t i = 0; i < n; i++) {
		crc ^= p[i];
		for (int b = 0; b < 8; b++) {
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
		}
	}
	return ~crc;
}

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

static uint16_t get_u16(const uint8_t *i)
{
	return (uint16_t)(i[0] | (i[1] << 8));
}

static uint32_t get_u32(const uint8_t *i)
{
	return get_u16(i) | ((uint32_t)get_u16(i + 2) << 16);
}

static int16_t scale_clamp(float v, float scale)
{
	float x = v * scale;

	if (isnan(x)) {
		return 0; /* a NaN would make the int16 cast below undefined */
	}
	if (x >= 32767.0f) {
		return 32767;
	}
	if (x <= -32768.0f) {
		return -32768;
	}
	return (int16_t)(x >= 0 ? x + 0.5f : x - 0.5f);
}

void rec_encode_sample(uint8_t out[REC_SAMPLE_SIZE], const float accel[3], const float gyro[3])
{
	for (int i = 0; i < 3; i++) {
		put_u16(out + 2 * i, (uint16_t)scale_clamp(accel[i], 100.0f));
		put_u16(out + 6 + 2 * i, (uint16_t)scale_clamp(gyro[i], 1000.0f));
	}
}

void rec_decode_sample(const uint8_t in[REC_SAMPLE_SIZE], float accel[3], float gyro[3])
{
	for (int i = 0; i < 3; i++) {
		accel[i] = (float)(int16_t)get_u16(in + 2 * i) / 100.0f;
		gyro[i] = (float)(int16_t)get_u16(in + 6 + 2 * i) / 1000.0f;
	}
}

bool rec_sample_is_erased(const uint8_t s[REC_SAMPLE_SIZE])
{
	for (int i = 0; i < REC_SAMPLE_SIZE; i++) {
		if (s[i] != 0xFF) {
			return false;
		}
	}
	return true;
}

void rec_header_encode(uint8_t out[REC_HEADER_SIZE], const struct rec_header *h)
{
	put_u32(out, REC_MAGIC);
	put_u16(out + 4, REC_FORMAT_VERSION);
	put_u16(out + 6, h->rate_hz);
	put_u32(out + 8, h->samples);
	put_u32(out + 12, h->start_ms);
	put_u32(out + 16, h->stop_ms);
	put_u32(out + 20, rec_crc32(out, 20));
	for (int i = 24; i < REC_HEADER_SIZE; i++) {
		out[i] = 0xFF;
	}
}

bool rec_header_decode(const uint8_t in[REC_HEADER_SIZE], struct rec_header *h)
{
	if (get_u32(in) != REC_MAGIC || get_u16(in + 4) != REC_FORMAT_VERSION ||
	    get_u32(in + 20) != rec_crc32(in, 20)) {
		return false;
	}
	h->rate_hz = get_u16(in + 6);
	h->samples = get_u32(in + 8);
	h->start_ms = get_u32(in + 12);
	h->stop_ms = get_u32(in + 16);
	return true;
}

void rec_header_encode_v2(uint8_t out[REC_HEADER_SIZE], const struct rec_header_v2 *h)
{
	put_u32(out, REC_MAGIC);
	put_u16(out + 4, REC_FORMAT_VERSION_2);
	put_u16(out + 6, h->rate_hz);
	put_u32(out + 8, h->samples);
	put_u32(out + 12, h->start_ms);
	put_u32(out + 16, h->stop_ms);
	put_u32(out + 20, h->number);
	out[24] = h->part;
	put_u32(out + 25, rec_crc32(out, 25));
	for (int i = 29; i < REC_HEADER_SIZE; i++) {
		out[i] = 0xFF;
	}
}

bool rec_header_decode_v2(const uint8_t in[REC_HEADER_SIZE], struct rec_header_v2 *h)
{
	if (!rec_header_start_decode_v2(in, NULL, NULL, NULL) ||
	    get_u32(in + 25) != rec_crc32(in, 25)) {
		return false;
	}
	h->rate_hz = get_u16(in + 6);
	h->samples = get_u32(in + 8);
	h->start_ms = get_u32(in + 12);
	h->stop_ms = get_u32(in + 16);
	h->number = get_u32(in + 20);
	h->part = in[24];
	return true;
}

void rec_header_start_encode_v2(uint8_t out[REC_HEADER_SIZE], uint16_t rate_hz, uint32_t number,
				uint8_t part)
{
	for (int i = 0; i < REC_HEADER_SIZE; i++) {
		out[i] = 0xFF;
	}
	put_u32(out, REC_MAGIC);
	put_u16(out + 4, REC_FORMAT_VERSION_2);
	put_u16(out + 6, rate_hz);
	put_u32(out + 20, number);
	out[24] = part;
}

bool rec_header_start_decode_v2(const uint8_t in[REC_HEADER_SIZE], uint16_t *rate_hz,
				uint32_t *number, uint8_t *part)
{
	uint32_t n = get_u32(in + 20);

	if (get_u32(in) != REC_MAGIC || get_u16(in + 4) != REC_FORMAT_VERSION_2 || n == 0 ||
	    n == UINT32_MAX || in[24] > 59) {
		return false;
	}
	if (rate_hz != NULL) {
		*rate_hz = get_u16(in + 6);
	}
	if (number != NULL) {
		*number = n;
	}
	if (part != NULL) {
		*part = in[24];
	}
	return true;
}

uint16_t rec_header_rate(const uint8_t in[REC_HEADER_SIZE])
{
	if (get_u32(in) != REC_MAGIC || get_u16(in + 4) != REC_FORMAT_VERSION) {
		return 0;
	}
	return get_u16(in + 6);
}

bool rec_fits(uint32_t samples, uint32_t part_size)
{
	/* By division, so a nonsense count cannot wrap round. */
	return part_size >= REC_HEADER_SIZE &&
	       samples <= (part_size - REC_HEADER_SIZE) / REC_SAMPLE_SIZE;
}

bool rec_header_downloaded(const uint8_t in[REC_HEADER_SIZE])
{
	return rec_header_rate(in) != 0 && in[REC_DOWNLOADED_OFFSET] == REC_DOWNLOADED_MARK;
}

bool rec_autostart_ok(const struct rec_status *s)
{
	switch (s->state) {
	case REC_IDLE:
		return true;
	case REC_STORED:
	case REC_INCOMPLETE:
		return s->downloaded;
	default:
		return false;
	}
}

size_t rec_line_data_bytes(uint16_t att_mtu)
{
	size_t n;

	if (att_mtu == 0) {
		return 192;
	}
	n = att_mtu > 30 ? 3 * (size_t)((att_mtu - 30) / 4) : 0;
	return n < 48 ? 48 : n;
}

/* "rec <tag> <at> <base64> <crc32>". */
static int format_line(char *out, size_t cap, const char *tag, uint32_t at, const uint8_t *data,
		       size_t n)
{
	static const char b64[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t pos;
	int w = snprintf(out, cap, "rec %s %" PRIu32 " ", tag, at);

	if (w < 0) {
		return w;
	}
	pos = (size_t)w;
	/* Encoded length is 4 * ceil(n / 3); each char is counted even when truncated. */
	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)data[i] << 16;
		char q[4];

		if (i + 1 < n) {
			v |= (uint32_t)data[i + 1] << 8;
		}
		if (i + 2 < n) {
			v |= data[i + 2];
		}
		q[0] = b64[(v >> 18) & 63];
		q[1] = b64[(v >> 12) & 63];
		q[2] = i + 1 < n ? b64[(v >> 6) & 63] : '=';
		q[3] = i + 2 < n ? b64[v & 63] : '=';
		for (int k = 0; k < 4; k++, pos++) {
			if (pos + 1 < cap) {
				out[pos] = q[k];
			}
		}
	}
	if (cap > 0) {
		out[pos < cap ? pos : cap - 1] = '\0';
	}
	w = snprintf(cap > pos ? out + pos : NULL, cap > pos ? cap - pos : 0, " %08" PRIx32,
		     rec_crc32(data, n));
	return w < 0 ? w : (int)pos + w;
}

int rec_format_data_line(char *out, size_t cap, uint32_t offset, const uint8_t *data, size_t n)
{
	return format_line(out, cap, "data", offset, data, n);
}

int rec_format_live_line(char *out, size_t cap, uint32_t first, const uint8_t *data, size_t n)
{
	return format_line(out, cap, "live", first, data, n);
}

/* Appends to out at *pos with snprintf semantics; *pos keeps counting past cap. */
static void append(char *out, size_t cap, size_t *pos, const char *fmt, ...)
	__attribute__((format(printf, 4, 5)));

static void append(char *out, size_t cap, size_t *pos, const char *fmt, ...)
{
	va_list ap;
	int w;

	va_start(ap, fmt);
	w = vsnprintf(*pos < cap ? out + *pos : NULL, *pos < cap ? cap - *pos : 0, fmt, ap);
	va_end(ap);
	if (w > 0) {
		*pos += (size_t)w;
	}
}

static int format_status(char *out, size_t cap, const struct rec_status *s,
			 const uint32_t *free_blocks, uint32_t total_blocks, const char *link)
{
	size_t pos = 0;
	uint32_t tenths = s->duration_ms / 100 + (s->duration_ms % 100 >= 50 ? 1 : 0);

	if (cap > 0) {
		out[0] = '\0';
	}
	switch (s->state) {
	case REC_RECORDING:
		append(out, cap, &pos, "rec: recording, %" PRIu32 " samples, %" PRIu32 ".%" PRIu32 " s",
		       s->samples, tenths / 10, tenths % 10);
		if (s->max_samples > 0) {
			append(out, cap, &pos, ", max %" PRIu32 " samples", s->max_samples);
		}
		break;
	case REC_STORED:
		append(out, cap, &pos,
		       "rec: stored, %" PRIu32 " samples, %u Hz, %" PRIu32 ".%" PRIu32
		       " s, downloaded %s",
		       s->samples, (unsigned)s->rate_hz, tenths / 10, tenths % 10,
		       s->downloaded ? "yes" : "no");
		break;
	case REC_INCOMPLETE:
		append(out, cap, &pos, "rec: stored (incomplete), %" PRIu32 " samples, %u Hz",
		       s->samples, (unsigned)s->rate_hz);
		break;
	case REC_DAMAGED:
		/* Starts like an incomplete one with nothing to download, so the page reads it
		 * and offers Delete.
		 */
		append(out, cap, &pos,
		       "rec: stored (incomplete), 0 samples, %u Hz, damaged, erase needed",
		       (unsigned)s->rate_hz);
		break;
	case REC_IDLE:
	default:
		append(out, cap, &pos, "rec: idle, 0 samples");
		break;
	}
	if (s->dropped > 0) {
		append(out, cap, &pos, ", dropped %" PRIu32, s->dropped);
	}
	if (free_blocks != NULL) {
		append(out, cap, &pos, ", free %" PRIu32 " of %" PRIu32 " blocks", *free_blocks,
		       total_blocks);
	}
	if (link != NULL) {
		append(out, cap, &pos, ", link %s", link);
	}
	return (int)pos;
}

int rec_format_status(char *out, size_t cap, const struct rec_status *s, const char *link)
{
	return format_status(out, cap, s, NULL, 0, link);
}

int rec_format_status_free(char *out, size_t cap, const struct rec_status *s,
			   uint32_t free_blocks, uint32_t total_blocks, const char *link)
{
	return format_status(out, cap, s, &free_blocks, total_blocks, link);
}

