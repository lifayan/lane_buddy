#include "swim_orient.h"

#include <math.h>
#include <string.h>

void swim_madgwick(float q[4], const float acc[3], const float gyr[3], float beta, float dt)
{
	float q0 = q[0], q1 = q[1], q2 = q[2], q3 = q[3];
	float gx = gyr[0], gy = gyr[1], gz = gyr[2];
	float qd0 = 0.5f * (-q1 * gx - q2 * gy - q3 * gz);
	float qd1 = 0.5f * (q0 * gx + q2 * gz - q3 * gy);
	float qd2 = 0.5f * (q0 * gy - q1 * gz + q3 * gx);
	float qd3 = 0.5f * (q0 * gz + q1 * gy - q2 * gx);
	float n = sqrtf(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);

	if (n > 0) { /* gradient step pulling the estimated gravity towards the measured one */
		float ax = acc[0] / n, ay = acc[1] / n, az = acc[2] / n;
		float s0 = 4 * q0 * q2 * q2 + 2 * q2 * ax + 4 * q0 * q1 * q1 - 2 * q1 * ay;
		float s1 = 4 * q1 * q3 * q3 - 2 * q3 * ax + 4 * q0 * q0 * q1 - 2 * q0 * ay - 4 * q1 +
			   8 * q1 * q1 * q1 + 8 * q1 * q2 * q2 + 4 * q1 * az;
		float s2 = 4 * q0 * q0 * q2 + 2 * q0 * ax + 4 * q2 * q3 * q3 - 2 * q3 * ay - 4 * q2 +
			   8 * q2 * q1 * q1 + 8 * q2 * q2 * q2 + 4 * q2 * az;
		float s3 = 4 * q1 * q1 * q3 - 2 * q1 * ax + 4 * q2 * q2 * q3 - 2 * q2 * ay;
		float sn = sqrtf(s0 * s0 + s1 * s1 + s2 * s2 + s3 * s3);

		if (sn > 0) {
			qd0 -= beta * s0 / sn;
			qd1 -= beta * s1 / sn;
			qd2 -= beta * s2 / sn;
			qd3 -= beta * s3 / sn;
		}
	}
	q0 += qd0 * dt;
	q1 += qd1 * dt;
	q2 += qd2 * dt;
	q3 += qd3 * dt;
	n = sqrtf(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3);
	q[0] = q0 / n;
	q[1] = q1 / n;
	q[2] = q2 / n;
	q[3] = q3 / n;
}

float swim_twist_deg(const float qa[4], const float qb[4])
{
	float w1 = qb[0], x1 = qb[1], y1 = qb[2], z1 = qb[3];
	float w2 = qa[0], x2 = -qa[1], y2 = -qa[2], z2 = -qa[3];
	float w = w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2;
	float z = w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2;

	if (w < 0) {
		w = -w;
		z = -z;
	}
	return 2 * atan2f(z, w) * (180.0f / 3.14159265358979f);
}

void swim_bias_init(struct swim_bias *b, const float start[3])
{
	memset(b, 0, sizeof(*b));
	memcpy(b->bias, start, sizeof(b->bias));
}

void swim_bias_add(struct swim_bias *b, const float gyr[3], float rate)
{
	int len = (int)(SWIM_BIAS_WIN_S * rate); /* swim.py: int(win_s * FS) */

	if (len < 2) {
		len = 2;
	}
	float mag = sqrtf(gyr[0] * gyr[0] + gyr[1] * gyr[1] + gyr[2] * gyr[2]);

	/* window 0 starts at sample 0, window 1 half a window later; each restarts when full */
	for (int j = 0; j < 2; j++) {
		struct swim_bias_win *w = &b->win[j];

		if (j == 1 && b->count < len / 2) {
			continue;
		}
		w->n++;
		for (int k = 0; k < 3; k++) {
			w->sum[k] += gyr[k];
		}
		float d = mag - w->mean;

		w->mean += d / (float)w->n;
		w->m2 += d * (mag - w->mean);
		if (w->n == len) {
			float sd = sqrtf(w->m2 > 0 ? w->m2 / (float)len : 0);

			if (sd < SWIM_BIAS_STILL_STD && (!b->have || sd < b->best_std)) {
				b->have = 1;
				b->best_std = sd;
				for (int k = 0; k < 3; k++) {
					b->bias[k] = w->sum[k] / (float)len;
				}
			}
			memset(w, 0, sizeof(*w));
		}
	}
	b->count++;
}

void swim_bias_get(const struct swim_bias *b, float out[3])
{
	memcpy(out, b->bias, sizeof(b->bias));
}
