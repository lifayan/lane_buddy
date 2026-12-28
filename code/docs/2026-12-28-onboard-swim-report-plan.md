# On-board swim report Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The one firmware counts lengths, strokes, turns and stops live, behind the swimmer
(as built: a wall turn is final 17.8 s median, 30.2 s max after the next push-off; peaks lag
6–7 s), worn on either wrist or the back of the head (position found from the motion), and
`swim report` gives the after-swim report over USB, Bluetooth and the web page.

**Architecture:** A Zephyr-free C11 library in `code/firmware/reporting/` ports the offline method
of `code/scripts/swim/swim.py`. It keeps a rolling buffer of raw samples and, once a second,
filters it both ways and settles everything older than a fixed line: peaks, orientation, head
heading, then events and lengths, which are re-decided over a trailing window and frozen once
final. The recording firmware feeds it the same decoded samples it records, through a queue that
can only drop analysis input. A Mac replay tool runs the same library over the filmed recordings;
`code/scripts/swim/replay_check.py` is the contract.

**Tech Stack:** C11 (single-precision float), NCS v3.4.2 / Zephyr (settings on ZMS), Python 3 with
numpy/scipy (offline reference, replay check), plain JS modules with `node --test` (web page).

**Spec:** `code/docs/2026-12-28-onboard-swim-report-design.md`

## Global Constraints

- One firmware: `code/firmware/recording/bringup` compiles `code/firmware/reporting/src/*.c` in.
  `code/scripts/build.sh` runs both host test suites, then the firmware build; any compiler
  warning fails it. Host tests build with `-std=c11 -Wall -Wextra -Werror`.
- The library has no Zephyr include and no dynamic allocation; all state is static, sized by the
  `SWIM_*` constants in `swim.h`.
- The analysis must never cost a recorded sample: the sampler offers each sample with
  `K_NO_WAIT`; a full queue increments `swim dropped`, never the recorder's `dropped`.
- Stroke names in every output: `freestyle`, `backstroke`, `?`. Never "front crawl".
- Position comes from the motion only. Nothing reads the board's label.
- Every time is seconds since the recording started (sample index / rate), as in the CSV.
- Firmware RAM stays under 176 KiB in the build log's `RAM:` line (72 KB before this plan;
  raised from 160 KB in Task 6 for a library of about 86 KB; built 168.5 KiB).
- Recordings live in `records/records/` (git-ignored). Never commit `records/`, `orders/`,
  `91954.pdf` or the JLC order files; `git add` named paths only.
- Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. A recording with no swimming (on the desk, in a bag): `swim position ?`, zero lengths,
   `swim end 0 lengths, 0 full, dropped 0`, no event from noise. Test in Task 6.
2. A recording shorter than the settle delay (6 s) or stopped mid-turn: `swim_finish()`
   settles what there is without reading outside the buffer. Test in Task 4.
3. A swim longer than the lists (more than `SWIM_MAX_LENGTHS` lengths): lengths stop being added
   and the end line says `, truncated`; nothing overwrites memory. Test in Task 6.
4. `swim report` while recording: the shell reads while the analysis thread writes. The report
   copies under a mutex. Checked on the board in Task 9 (report every second during a recording,
   no fault, monotonically growing lists).
5. A 52 Hz recording: filters and windows scale with the rate and nothing indexes past a buffer.
   Test in Task 7 (every recording decimated to 52 Hz must pass the same contract as at 104 Hz).

---

## File structure

```
code/firmware/reporting/
  README.md                 what the library does, how to test and replay
  src/swim.h                public API, types, size constants
  src/swim_dsp.c/.h         biquad design, two-way filtering, peak finding
  src/swim_orient.c/.h      Madgwick 6-axis, twist about vertical, gyro bias estimator
  src/swim_stream.c/.h      rolling buffer, settle step, peak lists, head yaw, per-second counters
  src/swim_events.c/.h      wrist and head event finders over peak lists, finalisation
  src/swim_lengths.c/.h     length builder, position decision, stroke type
  src/swim_report.c         report lines
  src/swim.c                swim_reset/feed/finish glue, the two methods side by side
  tests/run.sh              host build and run
  tests/test_swim.c         unit tests
  tools/swim_replay.c       CSV in, JSON lines out (Mac only)
code/firmware/recording/bringup/
  CMakeLists.txt            + reporting sources and include dir
  prj.conf                  + settings/ZMS
  src/logic/rec_format.c/.h + rec_decode_sample
  src/rec.c                 sampler offers each sample to swim_run
  src/swim_run.c/.h         queue, analysis thread, settings, recompute from flash
  src/swim_shell.c          `swim report`, `swim pool`
code/scripts/build.sh       + reporting host tests
code/scripts/swim/swim.py   + build_lengths, wrist_stroke_feature
code/scripts/swim/replay_check.py   the contract
code/bt-web/js/protocol.js, js/board.js, index.html, style.css, test/protocol-cases.json, test/protocol.test.js
```

---

### Task 1: Length builder in swim.py

**Files:**
- Modify: `code/scripts/swim/swim.py` (new function after `find_events_wrist`; `detect` prints it)
- Modify: `code/scripts/swim/README.md`
- Test: `code/scripts/swim/test_swim.py` (new, plain asserts, run with `python3 -m pytest` or
  `python3 test_swim.py`)

**Interfaces:**
- Produces: `build_lengths(events, firm, pool_m=None) -> list[dict]`; `events` as returned by
  `find_events_wrist` (`(end, next, kind, yaw)`), `firm` a sorted array of firm-peak times.
  Each dict: `set, start, end, cycles, full, stops, metres` (metres `None` when `pool_m` is None
  or the length is partial and there is no full length). This is the reference the C port
  (Task 6) must match.

- [ ] **Step 1: Write the failing tests** in `test_swim.py`:

```python
firm = np.arange(0, 300, 1.4)                     # steady strokes
firm = firm[(firm < 100) | (firm > 104)]          # a 4 s gap at 100-104 (turn)
firm = firm[(firm < 150) | (firm > 190)]          # a 40 s gap (rest, from the 25 s rule)
ev = [(99.9, 104.1, "turn", 175), (120.0, 126.0, "stop", 2)]
L = build_lengths(ev, firm, pool_m=50)
assert [l["full"] for l in L] == [False, False, False]   # start->turn, turn->rest, rest->end
assert [l["set"] for l in L] == [1, 1, 2]
assert L[1]["stops"] == 1 and L[0]["stops"] == 0
assert abs(L[1]["start"] - 104.1) < 0.2
# two turns 6 s apart are one turn (as built: a rest absorbs the turns and stops overlapping it)
ev2 = [(99.9, 101.0, "turn", 170), (104.0, 107.0, "turn", 10)]
assert len([l for l in build_lengths(ev2, firm) if l["start"] > 100]) == 2
# full lengths: turn -> turn
ev3 = [(50.0, 53.0, "turn", 170), (99.9, 104.1, "turn", -170)]
L3 = build_lengths(ev3, firm, pool_m=50)
assert L3[1]["full"] and L3[1]["metres"] == 50
assert L3[0]["metres"] == round(L3[0]["cycles"] * 50 / L3[1]["cycles"])
```

- [ ] **Step 2: Run** `cd code/scripts/swim && python test_swim.py` with a Python that has numpy
  and scipy (on Ryan's Mac, run it with `env -i PATH=/usr/bin:/bin HOME=$HOME`).
  Expected: `NameError: build_lengths`.

- [ ] **Step 3: Implement `build_lengths`** with the spec's rules ("Lengths and sets"):
  boundaries are turn and rest events plus every firm gap of 25 s or more (a rest); boundaries
  less than 10 s apart merge only with their own kind; rests that overlap merge. As built: a
  wall turn lasting 15 s or more is a rest (`TURN_REST_S`, wrist method only), and a turn or stop overlapping a
  rest's span is absorbed into the rest. A length runs
  from one boundary's `next` to the following boundary's `end`; `cycles` = firm peaks inside
  (±0.01 s); `full` when both boundaries are turns; `stops` = stop events strictly inside; the
  first length starts at the first firm peak and the last ends at the last one; `set` increments
  after each rest. Partial metres = `round(cycles * pool_m * n_full / full_cycles)`.

- [ ] **Step 4: Run the tests.** Expected: all pass. Then
  `python swim.py detect <records>/records/28_dec` prints a "lengths from the wrist alone"
  table: 8 full lengths between 180 s and 1450 s whose starts and ends are within 3 s of the
  labelled pushes and touches (the 9th, 50 m from 121 s, is the known first-length limit).

- [ ] **Step 5: Commit** `swim.py`, `test_swim.py`, `README.md`:
  "scripts/swim: build lengths and sets from the wrist events".

### Task 2: Wrist stroke-type feature (decision)

**Files:**
- Modify: `code/scripts/swim/swim.py` (`wrist_stroke_feature`), `code/scripts/swim/README.md`

**Interfaces:**
- Produces: either constants `WRIST_BACK_FEATURE` (name), `WRIST_BACK_THRESHOLD` (float) used by
  Task 6, or the ruling "wrist stroke is `?`". Recorded in the README and the ledger.

- [ ] **Step 1:** Implement `wrist_stroke_feature(wrist, a, b) -> float`: the median, over the
  firm peaks in [a, b], of the accelerometer's z component divided by its norm, low-passed at
  0.3 Hz (the board face's tilt against gravity at the stroke peak). It is unchanged by a mirror
  across the board's x axis (only x flips), so it works on either arm.
- [ ] **Step 2:** Evaluate it on every labelled push→touch length of 26 and 28 Dec (stroke from
  the label's `stroke` column; the 26 Dec backstroke length is the only `back`), print a table.
- [ ] **Step 3: Decide.** If a threshold separates every `back` from every `free` length with a
  margin of at least 0.2, record it as `WRIST_BACK_THRESHOLD`; otherwise the wrist reports `?`.
  Either way, write the table and decision into the README and commit:
  "scripts/swim: wrist stroke-type feature, measured".

### Task 3: Library skeleton, filters and peaks (swim_dsp)

**Files:**
- Create: `code/firmware/reporting/src/swim.h`, `src/swim_dsp.c`, `src/swim_dsp.h`,
  `tests/run.sh`, `tests/test_swim.c`, `README.md`
- Modify: `code/scripts/build.sh` (run `reporting/tests/run.sh` after the bring-up host tests)

**Interfaces:**
- Produces (`swim_dsp.h`):
  - `struct swim_biquad { float b[3], a[3]; };`
  - `void swim_butter_low(struct swim_biquad *f, float fc_hz, float fs_hz);` 2nd-order Butterworth,
    same coefficients as `scipy.signal.butter(2, fc/(fs/2))`.
  - `void swim_butter_band(struct swim_biquad f[2], float lo_hz, float hi_hz, float fs_hz);` the
    band-pass as two cascaded biquads (a low-pass at `hi` and a high-pass at `lo`).
  - `void swim_filtfilt(const struct swim_biquad *f, int nsec, float *x, int n, float *tmp);`
    forward then backward in place, with scipy's odd extension of `3 * 3` samples at both ends.
  - `int swim_find_peaks(const float *x, int n, float height, float prominence, int distance,
    int wlen, int *out, int max);` scipy semantics: local maxima ≥ height, prominence searched at
    most `wlen` samples each side, then lower peaks within `distance` removed in height order.
    Returns the count, indices ascending.
- `swim.h` holds the public API of Task 8 and the constants: `SWIM_RATE_HZ 104`,
  `SWIM_BUF_S 20`, `SWIM_SETTLE_S 6`, `SWIM_STEP_S 1`, `SWIM_MAX_PEAKS 256`,
  `SWIM_MAX_EVENTS 128`, `SWIM_MAX_LENGTHS 200`.

- [ ] **Step 1: Write failing tests** in `test_swim.c` (same style as
  `recording/bringup/tests/host/test_logic.c`: `static void name(void)` plus `CHECK` asserts):
  - `butter_low_matches_scipy`: `swim_butter_low(&f, 1.0, 104)` gives
    b = {8.9819e-4, 1.7964e-3, 8.9819e-4}, a = {1, -1.91464, 0.918233} within 1e-5.
  - `filtfilt_passes_dc_and_has_no_lag`: a 0.5 Hz sine through the 1 Hz low-pass keeps its peak
    positions within 1 sample.
  - `peaks_respect_height_prominence_distance`: a 0.7 Hz sine of amplitude 5 plus 1 gives 7
    peaks in 10 s; height 7 gives 0; a small bump of prominence 0.5 next to a big peak is dropped
    at prominence 0.8; two peaks 0.5 s apart keep only the higher at distance 0.9 s.
- [ ] **Step 2: Run** `code/firmware/reporting/tests/run.sh`. Expected: compile errors for the
  missing functions.
- [ ] **Step 3: Implement** `swim_dsp.c`.
- [ ] **Step 4: Run** `run.sh`, then `code/scripts/build.sh`. Expected: `all swim tests passed`,
  then the firmware builds as before.
- [ ] **Step 5: Commit**: "reporting: filters and peak finding for the on-board swim analysis".

### Task 4: Orientation and the streaming front end (swim_orient, swim_stream)

**Files:**
- Create: `src/swim_orient.c/.h`, `src/swim_stream.c/.h`; Modify: `tests/test_swim.c`

**Interfaces:**
- Produces (`swim_orient.h`):
  - `void swim_madgwick(float q[4], const float acc[3], const float gyr[3], float beta, float dt);`
    one step of `swim.py`'s `madgwick` (beta 0.03), `q` = (w, x, y, z), updated in place.
  - `float swim_twist_deg(const float qa[4], const float qb[4]);` as `twist_deg`.
  - `struct swim_bias` with `void swim_bias_init(struct swim_bias *b, const float start[3]);`,
    `void swim_bias_add(struct swim_bias *b, const float gyr[3], float rate);`,
    `void swim_bias_get(const struct swim_bias *b, float out[3]);` — 10 s windows, half
    overlapping; the mean of the window with the lowest |gyro| standard deviation so far;
    `start` until the first window completes. As built: `start` is the seed stored at the last
    recording's end (`swim/bias`), replaced only by a window with |gyro| std below 0.01 rad/s,
    then by the stillest such window.
- Produces (`swim_stream.h`), all in seconds since the start:
  - `struct swim_peaks { float t[SWIM_MAX_PEAKS]; float q[SWIM_MAX_PEAKS][4]; int n; int first; };`
    a ring; `q` only filled for wrist firm peaks.
  - `void swim_stream_reset(float rate_hz, const float bias[3]);`
  - `void swim_stream_push(const float acc[3], const float gyr[3]);` appends to the 20 s raw ring;
    every `SWIM_STEP_S` of samples it runs one settle step.
  - `void swim_stream_finish(void);` settles up to the last sample.
  - `float swim_stream_settled_s(void);` the settle line.
  - Accessors: `const struct swim_peaks *swim_wrist_loose(void)`, `swim_wrist_firm(void)`,
    `swim_head_roll(void)`, `swim_head_breaths(void)`;
    `float swim_head_yaw_median(float a, float b);` (median of the 10 Hz yaw history in [a, b),
    NAN when empty; history 120 s);
    `int swim_spike_count(float a, float b, int *total);` samples with |gyro| > 2.5 rad/s in
    [a, b) from per-second counters kept 600 s.
- Settle step (the algorithm the tests don't fix): copy the ring's last
  `SWIM_BUF_S` window into a float scratch, two-way filter it (|gyro| low-pass 1 Hz; gyro x, y, z
  band-pass 0.25–1 Hz; accel x, y, z low-pass 0.3 Hz; |gyro| low-pass 3 Hz), find peaks in the
  span (previous settle line, now − `SWIM_SETTLE_S`] with `wlen` = 8 s: wrist loose (height 2,
  prominence 0.8, distance 0.9 s), wrist firm (4, 2.0, 0.9 s), head roll on the gyro axis with the
  largest band-pass energy over the last 60 s (prominence 0.15, distance 0.9 s, no height),
  breaths (height 3.0, distance 1.5 s). A new peak within `distance` of the last settled one of
  its list is dropped. Then walk the settled span's samples in order: bias, Madgwick (bias
  removed), head yaw (gyro minus bias, dotted with the normalised filtered accel, integrated),
  spike counters; store the quaternion at each wrist firm peak.

- [ ] **Step 1: Write failing tests:**
  - `madgwick_tracks_a_known_yaw`: gravity on z, 0.5 rad/s about z for 2 s at 104 Hz from
    identity: `swim_twist_deg(identity, q)` within 2° of 57.3°.
  - `twist_ignores_tilt`: a pure 90° rotation about x gives twist within 1° of 0.
  - `bias_finds_the_still_window`: 30 s of noise σ 0.5 then 15 s constant (0.01, −0.02, 0.03):
    bias within 1e-3 of that constant.
  - `stream_settles_peaks_with_fixed_delay`: a synthetic wrist (|gyro| a 0.7 Hz pulse train of
    peak 8 rad/s) for 60 s: firm peaks every 1.43 s ±1 sample, none later than the settle line,
    settle line = 54 s after 60 s of samples, 60 s after `swim_stream_finish()`.
  - `short_recording_finishes_safely` (Review Focus 2): 5 s of samples then finish: no crash,
    settle line 5 s, no peaks.
  - `head_yaw_turns_180`: gravity on x (board on the back of the head), 180° about x over 3 s
    between 20 s and 23 s: `swim_head_yaw_median(25, 30) - swim_head_yaw_median(10, 15)` within
    10° of ±180.
- [ ] **Step 2: Run** `run.sh`. Expected: compile errors.
- [ ] **Step 3: Implement** `swim_orient.c`, `swim_stream.c` (raw ring as int16 in the
  recording's units: accel × 100, gyro × 1000, 12 bytes a sample).
- [ ] **Step 4: Run** `run.sh`. Expected: all pass.
- [ ] **Step 5: Commit**: "reporting: orientation, gyro bias and the 15 s rolling buffer".

### Task 5: Events for wrist and head (swim_events)

**Files:**
- Create: `src/swim_events.c/.h`; Modify: `tests/test_swim.c`

**Interfaces:**
- Consumes: Task 4 accessors.
- Produces:
  - `struct swim_event { float end, next; uint8_t kind; int16_t yaw; float final_at; };` kinds
    `SWIM_TURN`, `SWIM_STOP`, `SWIM_REST`.
  - `int swim_events_wrist(float upto, struct swim_event *out, int max);` port of
    `find_events_wrist` (k = 3, turn 100°, stop 5 s, rest 60 s or a wall turn of 15 s or more
    (`SWIM_TURN_REST_S`, as built), merge within 10 s, span and gap
    under 30 s, pause = longest gap, rest before turn before stop) over the peak rings, using the
    stored quaternions at firm peaks.
  - `int swim_events_head(float upto, struct swim_event *out, int max);` port of `find_events`
    with the head roll peaks as both loose and firm lists and `swim_head_yaw_median` as heading,
    including the no-pause heading scan (> 120°) and the turn merge.
  - `void swim_events_step(void);` called after each settle step: re-runs both finders over the
    trailing 180 s (from the last final event's `next`), and appends newly final events to two
    frozen lists. `const struct swim_event *swim_final_events(int method, int *n);`
- Finalisation rule (the tests pin it): an event is final when
  `upto >= next + 10` and no loose gap ≥ 2 s and no firm gap ≥ 5 s starts in `[next, next + 10)`;
  a scan turn at t is final when `upto >= t + 22`. As built (Task 5 ruling): `final_at` = the time of the newest sample fed when the event froze.

- [ ] **Step 1: Write failing tests** (synthetic peak trains driven through `swim_stream_push`
  with a wrist model: 0.7 Hz pulses, orientation rotated 180° about the vertical across a 4 s
  gap; 0° across a 7 s gap; a 70 s gap):
  - `wrist_turn_stop_rest`: three events, kinds turn/stop/rest, |yaw| > 170 for the turn,
    < 10 for the stop.
  - `wrist_turn_is_final_about_16_s_after_push`: `final_at - next` between 10 and 18 s (as built).
  - `mirror_gives_same_events`: the same run with accel x and gyro y, z negated: same kinds and
    times, yaw sign flipped.
  - `head_turn_from_heading`: the head model (roll 0.7 Hz ± 0.6 rad/s about x, heading +180°
    during a 4 s pause): one turn.
- [ ] **Step 2: Run** `run.sh`. Expected: compile errors.
- [ ] **Step 3: Implement** `swim_events.c`.
- [ ] **Step 4: Run** `run.sh`. Expected: all pass.
- [ ] **Step 5: Commit**: "reporting: wrist and head turn, stop and rest detection".

### Task 6: Lengths, position, stroke type and the report (swim_lengths, swim_report, swim.c)

**Files:**
- Create: `src/swim_lengths.c/.h`, `src/swim_report.c`, `src/swim.c`; Modify: `src/swim.h`,
  `tests/test_swim.c`

**Interfaces:**
- Produces (`swim.h`, the public API):
  - `enum swim_pos { SWIM_POS_UNKNOWN, SWIM_POS_WRIST, SWIM_POS_HEAD };`
  - `enum swim_stroke { SWIM_STROKE_UNKNOWN, SWIM_STROKE_FREE, SWIM_STROKE_BACK };`
  - `struct swim_length { uint16_t set; float start, end; uint16_t cycles; bool full;
    uint8_t stops; uint8_t stroke; int16_t breaths; float final_at; };` (`breaths` −1 on wrist)
  - `struct swim_cfg { float rate_hz; float bias[3]; void (*on_length)(int method,
    const struct swim_length *l); };`
  - `void swim_reset(const struct swim_cfg *c);` `void swim_feed(const float acc[3],
    const float gyr[3]);` `void swim_finish(void);` `uint32_t swim_samples(void);`
    `enum swim_pos swim_position(void);` `int swim_lengths(enum swim_pos method,
    const struct swim_length **out);` `bool swim_truncated(enum swim_pos method);`
    `void swim_get_bias(float out[3]);`
  - `int swim_report(void (*emit)(const char *line, void *ctx), void *ctx, float pool_m,
    uint32_t dropped);` pool_m ≤ 0 means unset; returns the line count.
- Lengths: a C port of Task 1's `build_lengths`, per method, run in `swim_events_step` on final
  events; a length is final (and `on_length` fires) when its end boundary is final.
  Wrist cycles = firm peaks; head cycles = roll peaks. Strokes printed = 2 × cycles.
- Stroke type: head — `swim_spike_count` over the length, `freestyle` when more than 5% of its
  samples exceed 2.5 rad/s, else `backstroke`; head breaths = breath peaks inside. Wrist — Task
  2's threshold if one was recorded, else `?`.
- Position (initial rule; thresholds may be tuned only to pass Task 7, with a ledgered ruling):
  per settled 10 s block, *wrist-swim* when it holds ≥ 4 wrist loose peaks with no gap ≥ 4 s and
  the 90th percentile of low-passed |gyro| exceeds 3 rad/s; *head-swim* when it holds ≥ 4 head
  roll peaks with no gap ≥ 4 s and that percentile is under 2 rad/s. Wrist after 3 wrist-swim
  blocks; head after 6 head-swim blocks and no wrist-swim block. Once set it never changes.
  As built: only blocks whose wrist loose peaks show swimming (≥ 4, no gap ≥ 4 s) count, the
  others are skipped and do not break a run; wrist after 3 such blocks in a row with more than
  70% of the 1 Hz low-passed |gyro| above 2 rad/s, head after 8 with less than 50%.
- Report lines (exact):

```
swim position wrist|head|?
swim pool 50 m                       (or: swim pool unset)
swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle, 50 m
swim len 2: set 1, 255.6 s, 86.9 s, 80 strokes, full, stops 1, stroke freestyle, breaths 21, 50 m
swim end 9 lengths, 8 full, 527 m, dropped 0[, truncated]
```
  Times one decimal; `, breaths <b>` only with head lengths; `, <m> m` only with a pool and a
  computable distance (partial = cycles × pool × full count / full cycles, rounded); the end
  line's metres only with a pool. Lengths come from the settled position's method; with
  `position ?` no `swim len` lines.

- [ ] **Step 1: Write failing tests:**
  - `lengths_match_python_reference`: the event/peak lists of Task 1's first test, fed to the C
    builder directly: same `full`, `set`, `stops`, `start` within 0.01.
  - `no_swimming_reports_nothing` (Review Focus 1): 120 s of desk noise (σ 0.02 rad/s):
    position ?, lines exactly `swim position ?`, `swim pool unset`,
    `swim end 0 lengths, 0 full, dropped 0`.
  - `report_lines_exact`: two synthetic lengths with pool 50: the line strings above, character
    for character, including `, truncated` absent.
  - `truncates_at_max_lengths` (Review Focus 3): feed `SWIM_MAX_LENGTHS + 5` turns (short
    synthetic lengths): exactly `SWIM_MAX_LENGTHS` lengths, end line ends `, truncated`.
  - `position_wrist_and_head`: the Task 5 wrist model settles `wrist`, the head model `head`.
- [ ] **Step 2: Run** `run.sh`. Expected: compile errors.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `run.sh` and `build.sh`. Expected: all pass, firmware builds.
- [ ] **Step 5: Commit**: "reporting: lengths, position, stroke type and the report lines".

### Task 7: Replay tool and the contract

**Files:**
- Create: `code/firmware/reporting/tools/swim_replay.c`, `code/scripts/swim/replay_check.py`
- Modify: `code/firmware/reporting/README.md`, `code/scripts/swim/README.md`

**Interfaces:**
- `swim_replay [--mirror] [--rate 52] <file.csv>`: reads the board CSV (`#` lines skipped,
  then `t_s,ax,ay,az,gx,gy,gz`), feeds every row through `swim_feed` (`--mirror` negates ax, gy,
  gz; `--rate 52` keeps every second row and resets at 52 Hz), `swim_finish`, then prints JSON
  lines: `{"position": ...}`, one `{"event": ..., "method": ...}` per final event of each method,
  one `{"length": ...}` per length of each method, then the `swim report` lines as
  `{"report": "<line>"}` with pool 50.
- `replay_check.py [--records <dir>]` (default `<repo>/records/records`): builds the tool with
  `cc -O2 -std=c11 -Wall -Wextra -Werror`, runs it, compares with `labels.csv` via
  `swim.load_folder` (head times converted to wrist time with its offset), prints a table per
  recording and `CONTRACT PASS` or `CONTRACT FAIL: <reasons>`; exit code 1 on fail.

- [ ] **Step 1: Write `replay_check.py`** with these checks (the spec's contract):
  - Position: `wrist` for 20 Dec, 26 Dec and 28 Dec wrist and the 28 Dec wrist `--mirror`;
    `head` for 26 Dec and 28 Dec head.
  - A labelled `touch` is found when a final turn's `[end − 8, next + 8]` holds it; a labelled
    `stop` likewise with a final stop. Wrist (26 + 28 Dec): ≥ 21 of 22 touches, ≥ 2 of 3 stops;
    the mirrored 28 Dec gives the same events as unmirrored (kinds equal, times within 0.1 s).
    Head (26 + 28 Dec): ≥ 20 of 22, 3 of 3.
  - The 8 labelled 28 Dec pushes whose note holds `big pool` and `(full`: each has a full length,
    from both methods, whose start is within 3 s of the push, end within 3 s of the next touch,
    and cycles within 2 of `swim.py`'s firm peaks between push and touch.
  - Head stroke type right on every labelled push→touch length of 26 and 28 Dec (`free` →
    freestyle, `back` → backstroke); wrist too if Task 2 recorded a threshold.
  - 52 Hz (Ryan's decision, 2026-12-28): every check above runs a second time with `--rate 52`
    on every recording and must pass with the same thresholds (Review Focus 5); the table shows
    both rates side by side.
  - Printed, not judged: for each found turn, `final_at − next labelled push` (median and max);
    lengths per recording.
  - As built (Ryan: wrist and freestyle focus for now): only the wrist checks block, at both
    rates; head checks and backstroke are printed only. Also blocking: position `wrist` on the
    28 Dec wrist small-pool part cut from 1640, 1665 and 1690 s to 1850 s.
- [ ] **Step 2: Run** `python replay_check.py`. Expected first: `CONTRACT FAIL` with the
  reasons (the tool doesn't exist yet → build error, then real misses).
- [ ] **Step 3: Write `swim_replay.c`**, then iterate on the library until the contract passes.
  Any threshold changed from the values in Tasks 4–6 gets a ledger ruling with the before/after
  counts, and the host tests keep passing.
- [ ] **Step 4: Run** `python replay_check.py` and `reporting/tests/run.sh`. Expected:
  `CONTRACT PASS`, all host tests pass. Paste the table and latency line into
  `reporting/README.md` ("Status").
- [ ] **Step 5: Commit** tool, script, READMEs and any library changes:
  "reporting: replay the filmed swims through the board's analysis".

### Task 8: Into the firmware

**Files:**
- Modify: `recording/bringup/CMakeLists.txt`, `prj.conf`, `src/rec.c` (sampler),
  `src/logic/rec_format.c/.h`, `tests/host/test_logic.c`
- Create: `recording/bringup/src/swim_run.c/.h`, `src/swim_shell.c`

**Interfaces:**
- `void rec_decode_sample(const uint8_t in[REC_SAMPLE_SIZE], float accel[3], float gyro[3]);`
  the inverse of `rec_encode_sample` (accel / 100, gyro / 1000, little-endian int16).
- `swim_run.h`: `void swim_run_start(uint16_t rate_hz);` (called by `rec_start` on success),
  `void swim_run_offer(const uint8_t s[REC_SAMPLE_SIZE]);` (sampler, `K_NO_WAIT`),
  `void swim_run_stop(void);` (called when recording ends, any cause: settles, stores the bias),
  `void swim_run_reset(void);` (called by `rec_erase`),
  `int swim_run_report(const struct shell *sh);` `int swim_run_set_pool(float m);`
  `float swim_run_pool(void);`
- Thread `swim_an`, stack 2048, `K_PRIO_PREEMPT(14)` (below the writer's 12); queue
  `K_MSGQ_DEFINE(swim_q, REC_SAMPLE_SIZE, 512, 4)`; a mutex around every library call.
- Settings (`CONFIG_SETTINGS=y`, `CONFIG_SETTINGS_ZMS=y`, `CONFIG_ZMS=y`, on the internal
  `storage` partition): keys `swim/pool` (float), `swim/bias` (float[3]) and `swim/clock`
  (float, measured rate ÷ nominal, default 1.0; added later so every time is real seconds).
- Recompute: when `swim_samples()` is 0 and `rec_get_status` shows a stored recording, `swim
  report` prints `swim: recomputing <n> samples`, reads the flash in 4 KB chunks with `rec_read`,
  decodes and feeds every sample, finishes, prints `swim: recomputed in <s> s`, then the report.
- Shell (`swim_shell.c`): `swim report`; `swim pool <m>` (5–100, one decimal, replies
  `swim pool 50 m`), `swim pool off` (replies `swim pool unset`), `swim pool` (shows);
  errors `swim: error, <reason>` like `rec`. Each length that becomes final logs
  `swim: length <n> done` at info level (the hook for the future screen and buzz).

- [ ] **Step 1: Write the failing host test** `sample_decode_inverts_encode` in `test_logic.c`:
  encode (9.81, −0.5, 0.0) m/s² and (1.234, −2.0, 0.001) rad/s, decode: within 0.005 and 0.0005.
- [ ] **Step 2: Run** `recording/bringup/tests/host/run.sh`. Expected: compile error.
- [ ] **Step 3: Implement** `rec_decode_sample`; run; expected pass.
- [ ] **Step 4: Implement** `swim_run.c`, `swim_shell.c`, the CMake and prj.conf changes, the
  hooks in `rec.c`.
- [ ] **Step 5: Run** `code/scripts/build.sh`. Expected: host tests pass, the firmware builds
  with no warning, the log's `RAM:` line under 176 KiB.
- [ ] **Step 6: Commit**: "bringup: run the swim analysis while recording; swim report and pool".

### Task 9: On the board

Manual, with Ryan's XIAO-7D74 over Bluetooth (`smpmgr` upgrade, as in
`code/docs/2026-12-26-ble-dfu.md`). XIAO-F89D needs one USB flash first.

- [ ] **Step 1:** Upgrade 7D74; `swim pool 50`; power off and on; `swim pool` → `swim pool 50 m`.
- [ ] **Step 2:** `rec start`; move the board through arm strokes and two half-turns for about
  3 minutes; during it, `swim report` every second for 30 s (Review Focus 4): no fault, the
  lists only grow. `rec stop`; `rec info` shows `dropped` absent; `swim end ... dropped 0`.
- [ ] **Step 3:** Download the recording as CSV (`rec_download.py`), run `swim_replay` on it:
  its report lines equal the board's `swim report` lines (same library, same samples).
- [ ] **Step 4:** Power off and on; `swim report` recomputes and prints the same lines; note the
  `recomputed in` time and scale it to one hour in the README.
- [ ] **Step 5:** Same lines over USB shell and BLE shell. Write the results into
  `reporting/README.md` ("On the board") and commit: "reporting: checked on the board".

### Task 10: Report on the web page

**Files:**
- Modify: `code/bt-web/js/protocol.js`, `js/board.js`, `index.html` (card template),
  `style.css`, `test/protocol-cases.json`, `test/protocol.test.js`, `README.md`

**Interfaces:**
- `parseSwimLine(line) -> {kind: 'position', position} | {kind: 'pool', metres: number|null}
  | {kind: 'len', n, set, start, secs, strokes, full, stops, stroke,
  breaths: number|null, metres: number|null} | {kind: 'end', lengths, full, metres: number|null,
  dropped, truncated} | null` (null for anything else, including `swim: recomputing ...`).
- Card: a Report section under the copy row: pool length input (sends `swim pool <m>` on
  change, `swim pool off` when emptied), the detected position, a Refresh button (`swim
  report`, lines collected until `swim end` the same way `download.js` collects until
  `rec end`), and a table: Length, Set, Stroke, Time, Strokes, Full/part, Stops, Breaths (only
  when the position is head), Distance.

- [ ] **Step 1: Write failing cases** in `protocol-cases.json` under a new `"swim"` key (the
  Android `ProtocolTest` reads sections by name, so a new key leaves it unchanged): one per line
  kind of Task 6's exact lines, the `, truncated` variant, `swim pool unset`, and
  `swim: recomputing 1000 samples` → null. Add the loop in `protocol.test.js`.
- [ ] **Step 2: Run** `cd code/bt-web && npm test`. Expected: fails, `parseSwimLine` not exported.
- [ ] **Step 3: Implement** `parseSwimLine`, then the card section in `board.js`, `index.html`,
  `style.css`.
- [ ] **Step 4: Run** `npm test`. Expected: all pass. Then `python3 serve.py`, connect 7D74,
  Refresh: the table shows the same lengths as the shell.
- [ ] **Step 5: Commit**: "bt-web: show the board's swim report".

### Task 11: Board label kept on the board

Spec: `code/docs/2026-12-28-board-label-design.md` (approved). Runs after Task 10; Task 9 (on the
board) then checks it too.

**Files:**
- Create: `code/firmware/recording/bringup/src/logic/label_text.c/.h`,
  `code/firmware/recording/bringup/src/label.c`
- Modify: `recording/bringup/tests/host/test_logic.c`, `code/bt-web/js/protocol.js`,
  `js/board.js`, `test/protocol-cases.json`, `test/protocol.test.js`, `README.md`;
  `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Protocol.kt`, `rec/BoardHub.kt`,
  `rec/Labels.kt`, `ui/BoardCard.kt`, `app/src/test/.../rec/ProtocolTest.kt`

**Interfaces:**
- `int label_text_clean(char *out, size_t len, const char *in);` (logic, host-tested): trims
  spaces, rejects control characters (< 0x20, 0x7F) and more than 40 bytes; bytes ≥ 0x80 pass
  (UTF-8). Returns the length, or −1 with nothing written.
- Shell (`label.c`, settings key `board/label`): `label` → `label: <text>` or `label: none`;
  `label set <text…>` (the rest of the line, words joined by single spaces) → the same reply;
  `label clear` → `label: none`; invalid → `label: error, <reason>`.
- Web: `parseLabel(line) -> {label: string|null} | null` (null for non-label lines; `none` → null
  label). App: `Protocol.parseLabel(line): LabelReply?` with the same cases.

- [ ] **Step 1: Write failing tests:** `label_text_clean` cases in `test_logic.c` (trims; 40 bytes
  pass, 41 fail; a tab fails; `左手腕` passes with its 9 bytes); the `"label"` section in
  `protocol-cases.json` (`label: left wrist`, `label: none`, `label: error, too long`, `rec info`
  → null) with the loop in `protocol.test.js` and in `ProtocolTest.kt`.
- [ ] **Step 2: Run** `recording/bringup/tests/host/run.sh`, `cd code/bt-web && npm test`, and
  `cd code/apps/android && ./gradlew testDebugUnitTest`. Expected: failures for the missing code.
- [ ] **Step 3: Implement** `label_text_clean`, `label.c`, `parseLabel` (both), then the page: on
  connect send `label`, fill the box; on blur or Enter send `label set`/`label clear`; if the
  board answers `label: none` and `localStorage` has `board-label:<name>`, write it to the board
  once and remove the local key; the CSV `# label` comes from the board's reply. The app does the
  same with `PrefsLabels`.
- [ ] **Step 4: Run** all three test commands and `code/scripts/build.sh`; expected: all pass, no
  warning. Build the APK (`./gradlew assembleDebug`); expected: success.
- [ ] **Step 5: Commit**: "board label kept on the board, shown by the page and the app".

### Task 12: Report in the Android app

Added by Ryan, 2026-12-28 (design: "Android app"). Runs after Task 11; Task 9 then checks it too.

**Files:**
- Modify: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Protocol.kt`,
  `rec/BoardHub.kt` (send `swim report` / `swim pool`, collect lines until `swim end`),
  `ui/SwimsScreen.kt` (replace the placeholder),
  `app/src/test/java/dev/lapbuddy/bringup/rec/ProtocolTest.kt`

**Interfaces:**
- Consumes: Task 6's exact report lines; Task 10's `"swim"` section of
  `code/bt-web/test/protocol-cases.json`.
- Produces: `Protocol.parseSwimLine(line: String): SwimLine?` — a sealed class with `Position`,
  `Pool(metres: Double?)`, `Length(n, set, start, secs, strokes, full, stops, stroke,
  breaths: Int?, metres: Double?)`, `End(lengths, full, metres: Double?, dropped, truncated)`
  (partial lengths carry one decimal); the same
  results as the page's `parseSwimLine` for every case.

- [ ] **Step 1: Write the failing test:** a loop over the `"swim"` cases in `ProtocolTest.kt`,
  comparing `parseSwimLine` with each case's `want` (null cases included).
- [ ] **Step 2: Run** `cd code/apps/android && ./gradlew testDebugUnitTest`. Expected: compile
  failure for the missing `parseSwimLine`.
- [ ] **Step 3: Implement** `parseSwimLine`; then the screen: one section per connected board
  (name and label), detected position, pool length field (sends `swim pool <m>` on Done,
  `swim pool off` when emptied), Refresh (sends `swim report`; a `swim: recomputing ...` line
  shows as a progress note), the table: Length, Set, Stroke, Time, Strokes, Full/part, Stops,
  Breaths (head only), Distance. No board connected: "Connect a board on the Boards tab to see
  its swim report."
- [ ] **Step 4: Run** `./gradlew testDebugUnitTest` and `./gradlew assembleDebug`. Expected: all
  pass; the APK builds.
- [ ] **Step 5: Commit**: "app: show the board's swim report".
