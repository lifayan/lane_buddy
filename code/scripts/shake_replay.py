#!/usr/bin/env python3
"""Replays the shake-to-wake check over recorded drops, knocks and shakes.

usage: shake_replay.py <dir> [--start S]

<dir> holds A_drops.bin, B_knocks.bin and C_shakes.bin: raw 12-byte samples at 104 Hz, six
int16 LE (accel in 0.01 m/s^2, gyro in 0.001 rad/s). Each stage-1 trigger (the board's
accelerometer wake, emulated) is judged by the rule of
firmware/recording/bringup/src/logic/shake_check.h on the gyro, from S seconds after it.
Prints SHAKE PASS (exit 0) if every A and B event is NO and every C event is YES.
"""
import argparse
import os
import sys

import numpy as np

FS = 104
# Stage 1: every 4th sample (26 Hz), any axis jumping more than 2 g between two of them.
STAGE1_STEP = 4
STAGE1_JUMP = 19.6  # m/s^2
STAGE1_HOLD_S = 3.0  # one event per this long
# Stage 2, the same values as the firmware's struct shake_cfg.
RAD_S = 8.0
REVERSALS = 2
WINDOW_S = 1.5
FILES = (("A_drops.bin", False), ("B_knocks.bin", False), ("C_shakes.bin", True))


def load(path):
    raw = np.fromfile(path, dtype="<i2")
    if raw.size == 0 or raw.size % 6:
        sys.exit(f"{path}: not a whole number of 12-byte samples")
    s = raw.reshape(-1, 6).astype(float)
    return s[:, :3] / 100.0, s[:, 3:] / 1000.0


def triggers(accel):
    """Times (s) of the stage-1 events."""
    jumps = np.abs(np.diff(accel[::STAGE1_STEP], axis=0)).max(axis=1)
    out = []
    for i in np.flatnonzero(jumps > STAGE1_JUMP):
        t = (i + 1) * STAGE1_STEP / FS
        if not out or t - out[-1] >= STAGE1_HOLD_S:
            out.append(t)
    return out


def reversals(gyro):
    """Reversals on the best axis, as shake_check.h defines them."""
    best = 0
    for axis in gyro.T:
        sign = count = 0
        for v in axis:
            now = 1 if v > RAD_S else -1 if v < -RAD_S else 0
            if now:
                count += sign == -now
                sign = now
        best = max(best, count)
    return best


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("dir")
    parser.add_argument("--start", type=float, default=0.1,
                        help="gyro ready this long after the trigger, s (default 0.1)")
    args = parser.parse_args()

    passed = True
    for name, is_shake in FILES:
        accel, gyro = load(os.path.join(args.dir, name))
        events = triggers(accel)
        print(f"{name}: {len(accel) / FS:.1f} s, {len(events)} events, "
              f"expected {'YES' if is_shake else 'NO'}")
        passed &= bool(events)
        for t in events:
            first = int((t + args.start) * FS)
            end = int((t + args.start + WINDOW_S) * FS)
            n = reversals(gyro[first:end])
            yes = n >= REVERSALS
            notes = "" if yes == is_shake else "  <- wrong"
            if end > len(gyro):
                # A cut window can't show that an event stays quiet for all of it.
                notes += "  <- window cut short by the end of the file"
                passed = False
            passed &= yes == is_shake
            print(f"  t={t:6.1f} s  reversals {n:2d}  {'YES' if yes else 'NO'}{notes}")

    print("SHAKE PASS" if passed else "SHAKE FAIL")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
