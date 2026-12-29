# Wake on a real shake, not a knock

Short design, 2026-12-29. Status: approved by Ryan ("yes build it", after the data below).

## Why

While off, the board wakes when the IMU's accelerometer sees a jump of more than 2 g between two
samples (`imu_dev_arm_wake`, `CONFIG_BRINGUP_SHAKE_WAKE_MG` = 2000, 26 Hz low-power, gyro off,
`WAKE_UP_DUR` 0). A single knock — dropping the board on a table, a bag bumping — looks the same
as a shake and powers it on. Ryan's observation, confirmed in the code.

## Idea (Ryan)

Check rotation as well as acceleration: power on only when the rotation goes **both ways** and is
reasonably fast. A drop tumbles mostly one way and then stops (a short, small ringing at impact);
a hand shake swings back and forth several times a second.

## Approach

The gyro can't watch while the board is off (≈0.5 mA, 20–50× the accelerometer watch; the IMU has
no gyro wake), so the check is two-stage:

1. **Stage 1, unchanged:** the accelerometer jump wakes the chip from System OFF.
2. **Stage 2, new:** before Bluetooth, LEDs or anything visible, the firmware turns the gyro on
   for about 1.5 s and powers on fully only if it sees a real shake — the rotation reversing
   direction at least 2–3 times, each swing above a speed threshold (first guess 3 rad/s).
   Otherwise it re-arms the wake and goes straight back to System OFF.
- The button wakes the board as today, with no check.
- The check's logic goes in `src/logic` (host-tested on recorded drops and shakes).

What changes for Ryan: a shake of 1–2 s instead of one flick; knocks and drops no longer wake it.

## First step: data

Record, with the board on (104 Hz): several drops onto a table and onto something soft, knocks,
setting it down hard, carrying it in a bag, and real wake shakes of different strength. Pick the
reversal count, speed threshold and window from those, so every drop fails and every shake passes,
with margin.

## Open (for the build): answered

- Thresholds and window: 2 reversals faster than 8 rad/s within 1.5 s (data below), kept after
  the board test.
- Logging rejected wakes: yes, counted across System OFF in retained RAM and shown by
  `power wakes`.
- How long stage 2 may take: the window plus 300 ms after the first gyro sample, or 300 ms with
  no sample. Past that the board starts anyway (fails open), so a dead gyro never keeps it off.

## Data, 2026-12-29 (XIAO-7D74, 104 Hz; files in records/records/29_dec_shake/, not committed)

A: 8 drops (5 on the table from 10–20 cm, 3 on a cushion). B: 3 hard put-downs, 3 sharp taps, 20 s
walking. C: 5 wake shakes (2 strong, 2 gentle, 1 normal), 1–2 s each. Stage 1 emulated as today
(26 Hz, any axis jumps > 2 g): 12 drop/knock events (as `code/scripts/shake_replay.py` finds
them) and all 5 shakes trigger it; walking never did.

Stage 2 measure: on any gyro axis, the number of direction reversals between swings faster than a
threshold, in a window starting when the gyro is ready after the wake.

| gyro ready after | window | threshold | drops/knocks (max) | shakes |
|---|---|---|---|---|
| 0.1 s | 1.5 s | 8 rad/s | 1 | 3, 7, 4, 5, 7 |
| 0.3 s | 1.5 s | 8 rad/s | 1 | 2, 6, 3, 5, 6 |
| 0.5 s | 1.5 s | 8 rad/s | 2 | 1, 5, 2, 4, 5 |

Proposed rule: wake when the rotation reverses at least 2 times faster than 8 rad/s within 1.5 s.
It separates every event if the gyro is checking within ~0.3 s of the wake; the shortest shake (C1)
is the weak case, so the guidance becomes "shake for about 2 s". First build step: measure the time
from a System OFF wake to the first gyro sample (MCUboot + init); if it is well over 0.3 s, the check
must start earlier (e.g. the IMU's own gyro turned on by the app before System OFF is too costly —
so instead shorten boot to the check, or lengthen the window and ask for a longer shake).
Only 5 shakes and 12 knocks from one person: thresholds get a second data round before release.

## Board test, 2026-12-29

XIAO-7D74 on battery, sealed in a box. The first gyro sample came 102 ms after the wake. 11
drops and knocks were all rejected. Normal, gentle and strong 2 s shakes were accepted, in
0.34–0.45 s, often after 1–2 rejected wakes from picking the box up. A 1 s shake was rejected.
USR was not tested (sealed box). Ryan kept the rule: "do not want it easier to wake".
