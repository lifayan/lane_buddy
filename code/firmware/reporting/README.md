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
| `src/swim_events.[ch]` | wall turns, stops and rests by both methods, frozen once final |
| `src/swim_lengths.[ch]` | lengths, sets, stroke type, the position |
| `src/swim_report.c` | the report lines |
| `src/swim.c` | the public API in `swim.h` |
| `tools/swim_replay.c` | host tool: a board CSV through the library, as JSON lines |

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
Differences from `swim.py`: the gyro bias starts from the bias stored from the board's last
recording (`swim_cfg.bias`, read back with `swim_get_bias`) and is replaced only by a 10 s window
lying still (|gyro| std below 0.01 rad/s), then by the stillest such window so far; swim.py takes
the stillest window of the whole recording. Head yaw medians use a 10 Hz history; spikes are
counted per whole second.

## Rests and position

- A wrist pause is a rest (a new set) when it lasts 60 s or more, when the firm cycles either side
  are 25 s or more apart, or when it is a wall turn lasting `swim_cfg.turn_rest_s` or more (default
  15 s, 10 to 60, though above 25 s it changes nothing because of the firm-cycle rule; the board
  setting `swim/rest`; as a watch's auto rest; filmed wall turns took 1.6 to 9.7 s, wall rests 27.5 and 34 s). Same rule in
  `swim.py`'s `pause_kind`.
- Position: only 10 s blocks in which the wrist peaks show swimming count; the others (standing,
  a wall pause on a short length) are skipped and do not break a run. Wrist after 3 of them in a
  row with more than 70% of the 1 Hz low-passed |gyro| above 2 rad/s; head after 8 with less
  than 50%. On the filmed swims the wrist's blocks have a median of 87 to 100% above, the head's
  34 to 47%. A head that never turns to breathe (backstroke) leaves the position unknown.

## Status

`code/scripts/swim/replay_check.py` replays the filmed swims through the library (via
`tools/swim_replay.c`) and checks them against the video labels. 29 Dec 2026, both rates
(`blocks` = part of the contract; wrist only and freestyle only for now):

```
check                                    blocks 104 Hz                             52 Hz
position 20 Dec wrist                    yes    ok   wrist                         ok   wrist
position 26 Dec wrist                    yes    ok   wrist                         ok   wrist
position 28 Dec wrist                    yes    ok   wrist                         ok   wrist
position 28 Dec wrist mirrored           yes    ok   wrist                         ok   wrist
position 26 Dec head                     no     ok   head                          ok   head
position 28 Dec head                     no     ok   head                          ok   head
position 28 Dec small pool 1640-1850 s   yes    ok   wrist                         ok   wrist
position 28 Dec small pool 1665-1850 s   yes    ok   wrist                         ok   wrist
position 28 Dec small pool 1690-1850 s   yes    ok   wrist                         ok   wrist
wrist touches                            yes    ok   22/22 (>= 21)                 ok   22/22 (>= 21)
wrist mid-length stops                   yes    ok   2/3 (>= 2)                    ok   2/3 (>= 2)
wrist 28 Dec full lengths                yes    ok   8/8                           ok   8/8
wrist freestyle stroke                   yes    ok   21/21                         ok   21/21
wrist backstroke stroke                  no     ok   1/1                           ok   1/1
head touches                             no     ok   20/22 (>= 20)                 ok   20/22 (>= 20)
head mid-length stops                    no     FAIL 0/3 (>= 3)                    FAIL 0/3 (>= 3)
head 28 Dec full lengths                 no     FAIL 2/8                           FAIL 2/8
head freestyle stroke                    no     ok   21/21                         ok   21/21
head backstroke stroke                   no     ok   1/1                           ok   1/1
wrist mirror = unmirrored (28 Dec)       yes    ok   31 vs 31 events               ok   31 vs 31 events

CONTRACT PASS
```

Latency (a wall turn's final_at − the next labelled push, wrist): 17.8 s median, 30.2 s max over
22 turns, at both rates.

Lengths (wrist method on the wrist board, head method on the head board, 104 / 52 Hz): 20 Dec
15 / 16, 26 Dec 18 / 18, 28 Dec 29 / 29; head 26 Dec 25 / 25, 28 Dec 44 / 44.

Known gaps:
- the wrist misses the mid-length stop at 1746 s on 28 Dec (in the small pool);
- the head method (roll cycles as the strokes) finds none of the 3 mid-length stops (the head
  keeps rolling while standing), and only 2 of the 8 full lengths pass (ends within 3 s,
  cycles within 2 of the wrist's firm peaks);
- set numbers on 28 Dec are one higher than the labels: a short swim before the filmed start
  (32.8 s) is set 1.

Limits:
- a recompute after a reboot is seeded with the recording's final stored bias, not the seed the
  live run started from, so it can differ slightly from the live report;
- capacity is 200 lengths and 256 events per method (`SWIM_MAX_LENGTHS`, `SWIM_MAX_EVENTS`): a
  fast swimmer in a 25 m pool reaches it after about 50 to 60 min, and the report's end line then
  says `, truncated`.
