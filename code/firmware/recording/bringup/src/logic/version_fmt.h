/* The `version` shell line. Plain C, no Zephyr headers. The web page and the apps parse this
 * exact format.
 */
#ifndef VERSION_FMT_H
#define VERSION_FMT_H

#include <stddef.h>

/* "version 0.0.1". Returns its length, or -ENOSPC if buf is too small for all of it. */
int version_line(char *buf, size_t size, unsigned major, unsigned minor, unsigned patch);

#endif
