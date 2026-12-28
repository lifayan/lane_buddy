/* Replays a board CSV through the swim analysis library, as the board would run it, and prints
 * what it found as JSON lines (one object per line). Host tool for code/scripts/swim/replay_check.py.
 *
 *   swim_replay [--mirror] [--rate 52] [--bias bx,by,bz] <file.csv>
 *
 * The CSV is the board download: '#' header lines (samples and duration_s give the real rate),
 * the column-name row, then t_s,ax,ay,az,gx,gy,gz. The rate passed to swim_reset is samples /
 * duration_s, so library times are in the CSV's t_s clock. --mirror negates ax, gy and gz (the
 * board on the other arm); --rate 52 keeps every second row and runs at half the real rate;
 * --bias seeds the gyro bias (rad/s, as the board's stored one; mirrored with the samples).
 *
 * Output, in this order:
 *   {"rate": ..., "samples": ...}
 *   {"position": "wrist"|"head"|"?"}
 *   {"event": "turn"|"stop"|"rest", "method": "wrist"|"head", "end": ..., "next": ..., "yaw": ...,
 *    "final_at": ...}                                     per final event, wrist method first
 *   {"length": n, "method": ..., "set": ..., "start": ..., "end": ..., "cycles": ...,
 *    "full": true|false, "stops": ..., "stroke": "freestyle"|"backstroke"|"?", "breaths": ...,
 *    "final_at": ...}                                     per length, wrist method first
 *   {"truncated": {"wrist": ..., "head": ...}}
 *   {"bias": [bx, by, bz]}                                the final gyro bias, unmirrored
 *   {"report": "<line>"}                                  per swim_report line, pool 50 m
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "swim.h"
#include "swim_events.h"

static const char *const kind_name[] = {"?", "turn", "stop", "rest"};
static const char *const stroke_name[] = {"?", "freestyle", "backstroke"};
static const char *const method_name[] = {"?", "wrist", "head"};

static void usage(void)
{
	fprintf(stderr, "usage: swim_replay [--mirror] [--rate 52] [--bias bx,by,bz] <file.csv>\n");
	exit(2);
}

static void print_report_line(const char *line, void *ctx)
{
	(void)ctx;
	printf("{\"report\": \"");
	for (const char *p = line; *p; p++) {
		if (*p == '"' || *p == '\\') {
			putchar('\\');
		}
		putchar(*p);
	}
	printf("\"}\n");
}

int main(int argc, char **argv)
{
	int mirror = 0, half = 0;
	float seed[3] = {0, 0, 0};
	const char *path = NULL;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--mirror")) {
			mirror = 1;
		} else if (!strcmp(argv[i], "--rate") && i + 1 < argc) {
			int r = atoi(argv[++i]);

			if (r == 52) {
				half = 1;
			} else if (r != 104) {
				usage();
			}
		} else if (!strcmp(argv[i], "--bias") && i + 1 < argc) {
			if (sscanf(argv[++i], "%f,%f,%f", &seed[0], &seed[1], &seed[2]) != 3) {
				usage();
			}
		} else if (argv[i][0] == '-' || path) {
			usage();
		} else {
			path = argv[i];
		}
	}
	if (!path) {
		usage();
	}
	FILE *f = fopen(path, "r");

	if (!f) {
		perror(path);
		return 1;
	}
	char line[256];
	double samples = 0, duration = 0;

	while (fgets(line, sizeof(line), f)) {
		if (line[0] != '#') {
			break; /* the column-name row */
		}
		sscanf(line, "# samples %lf", &samples);
		sscanf(line, "# duration_s %lf", &duration);
	}
	if (samples <= 0 || duration <= 0) {
		fprintf(stderr, "%s: no samples / duration_s in the header\n", path);
		return 1;
	}
	float rate = (float)(samples / duration) / (half ? 2.0f : 1.0f);
	const float sign[3] = {mirror ? -1.0f : 1.0f, 1.0f, 1.0f};
	const float gsign[3] = {1.0f, mirror ? -1.0f : 1.0f, mirror ? -1.0f : 1.0f};
	struct swim_cfg cfg = {rate, {seed[0] * gsign[0], seed[1] * gsign[1], seed[2] * gsign[2]},
			       NULL, 0}; /* 0: the default turn rest */
	long row = 0;

	swim_reset(&cfg);
	while (fgets(line, sizeof(line), f)) {
		float t, a[3], g[3];

		if (sscanf(line, "%f,%f,%f,%f,%f,%f,%f", &t, &a[0], &a[1], &a[2], &g[0], &g[1],
			   &g[2]) != 7) {
			continue;
		}
		if (half && row++ % 2) {
			continue;
		}
		for (int k = 0; k < 3; k++) {
			a[k] *= sign[k];
			g[k] *= gsign[k];
		}
		swim_feed(a, g);
	}
	fclose(f);
	swim_finish();

	printf("{\"rate\": %.4f, \"samples\": %u}\n", rate, (unsigned)swim_samples());
	printf("{\"position\": \"%s\"}\n", method_name[swim_position()]);
	for (int m = SWIM_POS_WRIST; m <= SWIM_POS_HEAD; m++) {
		int n;
		const struct swim_event *ev = swim_final_events((enum swim_pos)m, &n);

		for (int i = 0; i < n; i++) {
			printf("{\"event\": \"%s\", \"method\": \"%s\", \"end\": %.3f, \"next\": %.3f, "
			       "\"yaw\": %d, \"final_at\": %.3f}\n",
			       kind_name[ev[i].kind <= SWIM_REST ? ev[i].kind : 0], method_name[m],
			       ev[i].end, ev[i].next, ev[i].yaw, ev[i].final_at);
		}
	}
	for (int m = SWIM_POS_WRIST; m <= SWIM_POS_HEAD; m++) {
		const struct swim_length *l;
		int n = swim_lengths((enum swim_pos)m, &l);

		for (int i = 0; i < n; i++) {
			printf("{\"length\": %d, \"method\": \"%s\", \"set\": %u, \"start\": %.3f, "
			       "\"end\": %.3f, \"cycles\": %u, \"full\": %s, \"stops\": %u, "
			       "\"stroke\": \"%s\", \"breaths\": %d, \"final_at\": %.3f}\n",
			       i + 1, method_name[m], (unsigned)l[i].set, l[i].start, l[i].end,
			       (unsigned)l[i].cycles, l[i].full ? "true" : "false",
			       (unsigned)l[i].stops,
			       stroke_name[l[i].stroke <= SWIM_STROKE_BACK ? l[i].stroke : 0],
			       l[i].breaths, l[i].final_at);
		}
	}
	printf("{\"truncated\": {\"wrist\": %s, \"head\": %s}}\n",
	       swim_truncated(SWIM_POS_WRIST) ? "true" : "false",
	       swim_truncated(SWIM_POS_HEAD) ? "true" : "false");
	float b[3];

	swim_get_bias(b);
	printf("{\"bias\": [%.6f, %.6f, %.6f]}\n", b[0] * gsign[0], b[1] * gsign[1], b[2] * gsign[2]);
	swim_report(print_report_line, NULL, 50.0f, 0);
	return 0;
}
