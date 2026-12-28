#include "label_text.h"

#include <string.h>

int label_text_clean(char *out, size_t len, const char *in)
{
	size_t n;

	for (const char *p = in; *p != '\0'; p++) {
		if ((unsigned char)*p < 0x20 || *p == 0x7F) {
			return -1;
		}
	}
	while (*in == ' ') {
		in++;
	}
	n = strlen(in);
	while (n > 0 && in[n - 1] == ' ') {
		n--;
	}
	if (n > LABEL_MAX || n >= len) {
		return -1;
	}
	memcpy(out, in, n);
	out[n] = '\0';
	return (int)n;
}
