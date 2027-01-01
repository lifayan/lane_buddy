#include "version_fmt.h"

#include <errno.h>
#include <stdio.h>

int version_line(char *buf, size_t size, unsigned major, unsigned minor, unsigned patch)
{
	int n = snprintf(buf, size, "version %u.%u.%u", major, minor, patch);

	return n < 0 || (size_t)n >= size ? -ENOSPC : n;
}
