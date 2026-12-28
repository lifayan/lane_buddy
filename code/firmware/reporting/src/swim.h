/* On-board swim analysis: sizes shared by the library's parts. Plain C11, no Zephyr. */
#ifndef SWIM_H
#define SWIM_H

#define SWIM_RATE_HZ 104
#define SWIM_BUF_S 20
#define SWIM_SETTLE_S 6
#define SWIM_STEP_S 1
#define SWIM_MAX_PEAKS 256
#define SWIM_MAX_EVENTS 128
#define SWIM_MAX_LENGTHS 200

enum swim_pos { SWIM_POS_UNKNOWN, SWIM_POS_WRIST, SWIM_POS_HEAD };

#endif
