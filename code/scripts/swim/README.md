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
python3 swim.py detect <folder>    # bouts, pauses, head turn angle, stroke type; checks labels
python3 swim.py plot   <folder>    # labels over both boards -> labels_overlay.png
```

What `detect` does:
- **Arm cycles:** peaks of the wrist |gyro|, low-passed at 1 Hz.
- **Bouts:** split where a gap between cycles is more than 2.8 s and more than 1.5× the
  neighbouring periods.
- **Stroke type:** head |gyro| 95th percentile above 2.5 rad/s means front crawl (breathing
  spikes); a flat head means backstroke.
- **Turn vs stop:** head yaw about gravity, with the gyro bias removed (the bias comes from the
  stillest 10 s of the recording). Compare the 6 s before a pause with the 6 s after it:
  more than 90° means a turn.

**Status (26 Dec):** stroke counts and stroke type are reliable. Turn vs stop fitted the 3 filmed
turns, but that is too few to trust. Film about 20 wall turns plus a few mid-pool stops before
tuning it.

Needs `numpy scipy matplotlib pillow`. On macOS, use a venv built from `/usr/bin/python3`; the
Nordic toolchain's Python can't import numpy.
