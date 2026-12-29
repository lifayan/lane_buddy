/* The shake check at wake (src/shake_wake.c): how this start came about, and the wakes it
 * sent back to off before it.
 */
#ifndef SHAKE_WAKE_H
#define SHAKE_WAKE_H

#include <stddef.h>

/* The two `power wakes` lines (src/logic/wake_fmt.h): the wakes rejected since the last start,
 * then this start.
 */
void shake_wake_lines(char *rejected, size_t rejected_cap, char *start, size_t start_cap);

#endif
