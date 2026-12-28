# Swim recording tools

For lining up board recordings with phone video, labelling wall touches, and a first pass at
stroke, turn and length detection. First used on the 26 Dec 2026 swim (wrist + back-of-head boards).

## A recording folder

```
26_dec_video/
  IMG_0941.MOV ...          phone clips
  recording/*.csv           board downloads (from the web page or the app)
  sync.json                 boards, where they were worn, clip offsets      (you write it)
  labels.csv                push / touch / stop times                      (you write it)
```

The format of both files is in the docstring at the top of `swim.py`.

## 1. Sync the boards to the video

Start the boards, then shake them hard 3 times on camera. The shake is a burst of peaks above
3 g on the board. For each clip, find the frame of the shake and work out
`offset = board time - clip time`.

```sh
swiftc -O -o frames frames.swift                   # once; uses macOS AVFoundation, no ffmpeg
./frames CLIP.MOV 0 5 0.1 /tmp/f 240               # frames 0-5 s, every 0.1 s, max 240 px
python3 sheet.py /tmp/f /tmp/sheet.jpg 12 130      # contact sheet with clip times
```

If both boards get shaken together (or worn together), their bursts give the head-to-wrist offset;
cross-correlating |accel| around a shared burst gets it to about 0.01 s.

## 2. Label

Step through the swim with `frames` + `sheet.py` and write one `labels.csv` row per push-off,
wall touch and mid-pool stop, with the clip time and both board times.

## 3. Analyse

```sh
python3 swim.py detect <folder>    # bouts, stroke type, wall turns and stops; checks labels
python3 swim.py plot   <folder>    # labels over both boards -> labels_overlay.png
python3 test_swim.py               # checks the length builder and the pause kinds
python3 replay_check.py            # the board's analysis on the filmed swims (see below)
```

What `detect` does:
- **Arm cycles:** peaks of the wrist |gyro|, low-passed at 1 Hz.
- **Bouts:** split where a gap between cycles is more than 2.8 s and more than 1.5× the
  neighbouring periods.
- **Stroke type:** head |gyro| 95th percentile above 2.5 rad/s means freestyle (breathing
  spikes); a flat head means backstroke.
- **Heading:** head yaw about gravity, with the gyro bias removed (the bias comes from the
  stillest 10 s of the recording).
- **Turns, stops and rests** (`find_events`): a pause in the arm cycles with swimming on both
  sides (4 cycles in 10 s, none more than 4 s apart). Heading 5 s after vs 5 s before: more
  than 100° is a wall turn, a pause of 60 s or more is a rest, otherwise a stop (at least 5 s
  between firm cycles, since arm movements while standing are weaker). A quick turn with no
  pause is found by scanning the heading while swimming (more than 120° across 2–7 s). Turns
  less than 10 s apart are merged.
- **Wrist alone** (`find_events_wrist`): the wrist's full orientation from a 6-axis Madgwick
  filter, sampled at the same point of the stroke (the last 3 arm-cycle peaks before a pause
  against the first 3 after it), as a rotation about the vertical. A heading averaged over time
  is useless on the wrist: the arm swings through a large arc every stroke. Same thresholds as
  the head, but more rests (`pause_kind`): a pause is a rest when it lasts 60 s or more, when the
  firm arm cycles either side of it are 25 s or more apart, or when it is a turn lasting 15 s or
  more (`TURN_REST_S`, like a watch's auto rest: the filmed wall turns took 1.6 to 9.7 s, the
  wall rests 27.5 and 34 s).
- **Lengths and sets** (`build_lengths`, from the wrist events):
  - Rests are the rest events and any gap of 25 s or more between firm arm cycles. Rests that
    overlap or are less than 10 s apart are one.
  - A turn or stop whose `[end, next]` overlaps a rest is part of it: the rest widens to cover it.
  - The other turns, less than 10 s apart, are one turn. A turn never merges into a rest.
  - Boundaries are these turns and rests, at the event times; cycles count the firm peaks from
    one boundary's `next` to the following boundary's `end` (±0.01 s). A length with no firm
    cycle is dropped.
  - A length is full when both boundaries are turns, so a length next to a rest is partial.
    A rest starts a new set.
  - A partial length's metres are estimated from the cycles per metre of the full lengths (needs
    `pool_m` in `sync.json`).
- With `labels.csv`, each labelled touch or stop is printed next to what the head and the wrist
  each detected.
- Writes `bouts.json` with `bouts`, `events` (head) and `events_wrist`.

**Status (28 Dec):** stroke counts and stroke type are reliable. On the filmed swims of 26 and
28 Dec, 21 of 22 wall turns and 3 of 3 mid-length stops were found from the head, each turn
once; from the wrist alone, 21 of 22 turns and 2 of 3 stops (turns 143–178°, mid-length stops
within 3°). Wall turns
measured 102–179°, stops under 66°. Known gaps:
- a change from freestyle to backstroke during a rest at the wall was called a stop (the
  heading doesn't follow a flip from front to back);
- turning away from the wall before the first push-off counts as a turn;
- a swim that ends at the side a few metres after a turn shows as that turn, not a stop.

## Stroke type from the wrist alone

`wrist_stroke_feature(wrist, a, b)` is the tilt of the board's face at the stroke peaks: the median,
over the firm arm cycles, of the z share of gravity (accel low-passed at 0.3 Hz). Wearing the board
on the other arm mirrors it across its x axis (accel x, gyro y and z flip), which leaves this
unchanged. **Backstroke when the value is below `WRIST_BACK_THRESHOLD` = -0.185, else freestyle.**

| day | swimmer | stroke | push → touch (wrist s) | cycles | feature |
|---|---|---|---|---|---|
| 26 Dec | man | freestyle | 57.5 → 131.9 | 39 | +0.137 |
| 26 Dec | man | freestyle | 133.5 → 231.4 | 51 | +0.255 |
| 26 Dec | woman | freestyle | 1314.8 → 1374.3 | 29 | +0.016 |
| 26 Dec | woman | backstroke | 1401.8 → 1503.8 | 33 | -0.386 |
| 28 Dec | man | freestyle | 121.1 → 174.3 | 32 | +0.167 |
| 28 Dec | man | freestyle | 180.7 → 246.4 | 37 | +0.314 |
| 28 Dec | man | freestyle | 301.3 → 336.0 | 19 | +0.136 |
| 28 Dec | man | freestyle | 342.6 → 430.0 | 49 | +0.248 |
| 28 Dec | man | freestyle | 596.8 → 600.4 | 2 | +0.206 |
| 28 Dec | man | freestyle | 607.6 → 678.0 | 39 | +0.070 |
| 28 Dec | man | freestyle | 687.7 → 775.6 | 45 | +0.184 |
| 28 Dec | man | freestyle | 939.1 → 985.1 | 24 | +0.144 |
| 28 Dec | man | freestyle | 992.5 → 1074.6 | 41 | +0.200 |
| 28 Dec | man | freestyle | 1183.8 → 1195.8 | 6 | +0.323 |
| 28 Dec | man | freestyle | 1201.9 → 1277.6 | 38 | +0.138 |
| 28 Dec | man | freestyle | 1337.9 → 1378.7 | 20 | +0.234 |
| 28 Dec | man | freestyle | 1671.2 → 1681.9 | 7 | +0.351 |
| 28 Dec | man | freestyle | 1689.5 → 1702.0 | 7 | +0.126 |
| 28 Dec | man | freestyle | 1707.9 → 1718.6 | 6 | +0.307 |
| 28 Dec | man | freestyle | 1726.0 → 1737.3 | 6 | +0.175 |
| 28 Dec | man | freestyle | 1759.4 → 1761.2 | 2 | +0.122 |
| 28 Dec | man | freestyle | 1768.7 → 1781.8 | 8 | +0.114 |

Backstroke -0.386, lowest freestyle +0.016: a margin of 0.40 (0.2 was required), with the threshold
midway. The other labelled swimming is all freestyle and also above it: parts that end in a stop
+0.047 to +0.544, and push-to-touch spans with a stop inside +0.139 to +0.311.

Limits: there is **one** backstroke length, from one swimmer, so the threshold is provisional until
more backstroke is filmed. The lowest freestyle length is the same swimmer's (+0.016). Single
arm cycles are noisier than the median (1 of its 29 is below the threshold, 31 of the backstroke's 33).
The board must be worn face out; a board turned over changes the sign.

Needs `numpy scipy matplotlib pillow`. On macOS, use a venv built from `/usr/bin/python3`; the
Nordic toolchain's Python can't import numpy.

## The board's analysis on the filmed swims

`replay_check.py [--records <dir>]` is the acceptance contract of the on-board analysis
(`code/firmware/reporting`). It builds `reporting/tools/swim_replay.c` with `cc`, replays every
board CSV through the C library (as the board would, at the CSV's real rate, samples ÷
duration_s) at 104 Hz and again at 52 Hz (every second row), and checks the result against
`labels.csv`. Each board's recordings run in date order, each seeded with the previous one's
final gyro bias, as the board stores it. The records default to `records/records` of the main
checkout. It prints a table per recording, the checks side by side for both rates, and ends with
`CONTRACT PASS`, or `CONTRACT FAIL: <reasons>` and exit code 1.

What blocks (wrist only and freestyle only for now; both rates):
- position `wrist` on every wrist recording (20, 26, 28 Dec and 28 Dec mirrored), and on the
  28 Dec wrist small-pool part cut from 1640, 1665 and 1690 s to 1850 s (short lengths at three
  offsets of the 10 s block grid; the cuts are made in a temp dir);
- at least 21 of the 22 filmed wall touches inside a final wrist turn or rest (±8 s), and 2 of the
  3 mid-length stops inside a final stop;
- 28 Dec mirrored (the other arm) gives the same events;
- each of the 8 labelled 28 Dec full big-pool lengths has a full length within 3 s at both ends,
  with cycles within 2 of `swim.py`'s firm peaks;
- every labelled freestyle push → touch is `freestyle`.

The head board's checks (position, touches, stops, lengths, stroke type), wrist backstroke, the
set numbers and how long after the next push each turn became final are printed, not judged.
Results: `code/firmware/reporting/README.md`, "Status".
