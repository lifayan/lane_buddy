# Swim analysis library

On-board version of `code/scripts/swim/swim.py`: plain C11, no Zephyr include, no malloc, single
precision. It is to be compiled into the firmware in `../recording/bringup/`.

Tests on the Mac: `tests/run.sh` (also run by `code/scripts/build.sh`).

| File | Contents |
|---|---|
| `src/swim.h` | sizes and the board position |
| `src/swim_dsp.[ch]` | Butterworth sections, zero-phase filtering, peak finding |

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
