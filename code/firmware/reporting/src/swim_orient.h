/* Orientation, following code/scripts/swim/swim.py: the 6-axis Madgwick filter, the twist about
 * the vertical between two orientations, and the gyro bias, here kept as the samples arrive.
 * Plain C11, single precision. */
#ifndef SWIM_ORIENT_H
#define SWIM_ORIENT_H

/* Length of a bias window; windows start every half of it. */
#define SWIM_BIAS_WIN_S 10.0f
/* A window replaces the bias only when its |gyro| standard deviation is below this (rad/s): the
 * board lying still. Still windows on the filmed swims measure 0.0065 to 0.0084. */
#define SWIM_BIAS_STILL_STD 0.01f

/* One step of swim.py's madgwick: q = (w, x, y, z), sensor to world, updated in place. acc in
 * any unit (only its direction is used), gyr in rad/s with the bias removed, dt in seconds.
 * swim.py uses beta 0.03. */
void swim_madgwick(float q[4], const float acc[3], const float gyr[3], float beta, float dt);

/* Rotation about the world vertical that takes orientation qa to qb, in degrees (-180, 180]. */
float swim_twist_deg(const float qa[4], const float qb[4]);

/* Running Welford sums over one window. */
struct swim_bias_win {
	int n;
	float sum[3];
	float mean, m2; /* of |gyro| */
};

/* Gyro bias from the samples so far: windows of SWIM_BIAS_WIN_S, half overlapping. The start
 * value (the bias stored from the board's last recording, or 0) stays until a window completes
 * with a |gyro| standard deviation (ddof 0) below SWIM_BIAS_STILL_STD; then the mean gyro of the
 * stillest such window so far, the earlier one on a tie. (swim.py's gyro_bias takes the stillest
 * window of the whole recording, still or not.) */
struct swim_bias {
	int count; /* samples added */
	struct swim_bias_win win[2];
	int have;
	float best_std;
	float bias[3];
};

void swim_bias_init(struct swim_bias *b, const float start[3]);
/* rate in Hz sets the window length; keep it the same for every call. */
void swim_bias_add(struct swim_bias *b, const float gyr[3], float rate);
void swim_bias_get(const struct swim_bias *b, float out[3]);

#endif
