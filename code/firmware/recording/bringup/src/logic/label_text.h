/* A board's label as typed: what is allowed, and trimmed how. Plain C, tested on the host. */
#ifndef LABEL_TEXT_H
#define LABEL_TEXT_H

#include <stddef.h>

/* Bytes, not characters: the web page's input limit. Bytes >= 0x80 pass, so UTF-8 works. */
#define LABEL_MAX 40

/* Copies in to out without its leading and trailing spaces and returns the length. Returns -1,
 * with out untouched, for a control character (< 0x20 or 0x7F) anywhere in in, more than
 * LABEL_MAX bytes, or an out (len bytes) too small for the text and its NUL.
 */
int label_text_clean(char *out, size_t len, const char *in);

#endif
