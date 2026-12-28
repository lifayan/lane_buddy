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
python3 test_swim.py               # checks the length builder
```

What `detect` does:
- **Arm cycles:** peaks of the wrist |gyro|, low-passed at 1 Hz.
- **Bouts:** split where a gap between cycles is more than 2.8 s and more than 1.5× the
  neighbouring periods.
- **Stroke type:** head |gyro| 95th percentile above 2.5 rad/s means front crawl (breathing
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
  the head; a pause of 60 s or more is a rest whatever the angle.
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
- a change from front crawl to backstroke during a rest at the wall was called a stop (the
  heading doesn't follow a flip from front to back);
- turning away from the wall before the first push-off counts as a turn;
- a swim that ends at the side a few metres after a turn shows as that turn, not a stop.

Needs `numpy scipy matplotlib pillow`. On macOS, use a venv built from `/usr/bin/python3`; the
Nordic toolchain's Python can't import numpy.
