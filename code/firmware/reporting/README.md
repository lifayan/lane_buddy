# Swim analysis library

On-board version of `code/scripts/swim/swim.py`: plain C11, no Zephyr include, no malloc, single
precision. It is to be compiled into the firmware in `../recording/bringup/`.

Tests on the Mac: `tests/run.sh` (also run by `code/scripts/build.sh`).

| File | Contents |
|---|---|
| `src/swim.h` | sizes and the board position |
| `src/swim_dsp.[ch]` | Butterworth sections, zero-phase filtering, peak finding |
| `src/swim_orient.[ch]` | Madgwick filter, twist about the vertical, running gyro bias |
| `src/swim_stream.[ch]` | raw ring, settle steps: peaks, head yaw, spike counts |

## Differences from scipy

- The band-pass is a 2nd-order low-pass and a 2nd-order high-pass in cascade, not
  `butter(2, [lo, hi], "band")`.
- `swim_filtfilt` runs `filtfilt` once per section, each with 9 samples of odd extension. For one
  section that is `scipy.signal.filtfilt`; for the band-pass it is two calls of it, not
  `sosfiltfilt` (15 samples, both sections in one pass).
- Single precision: on 20 s windows the output stays within 0.003 of scipy's on signals around
  10 (low-pass 0.3, 1 and 3 Hz; band-pass 0.25 to 1 Hz).
- `find_peaks`: `wlen` counts samples each side, and exactly equal peaks within `distance` keep
  the later one (numpy's order between them is not defined).

## Streaming

`swim_stream_push` keeps the last 20 s of raw samples (int16, accel x 100, gyro x 1000). Every
1 s it filters that window two-way and settles the samples older than 6 s: their peaks, then
bias, Madgwick, head yaw and spike counts, sample by sample. A result before the settle line
never changes, so it lags the swimmer by 6 to 7 s. `swim_stream_finish` settles the rest.
Differences from `swim.py`: the gyro bias is the stillest 10 s window so far, not of the whole
recording; head yaw medians use a 10 Hz history; spikes are counted per whole second.
