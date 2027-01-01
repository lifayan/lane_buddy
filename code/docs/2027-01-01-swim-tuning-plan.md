# Swim Analysis Tuning (1 Jan 2027 swim) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The board's wrist swim report gets the 1 Jan swim right for both swimmers: turns
found, lengths that end at a wall rest counted full, and the weaker swimmer's strokes counted. It
must still pass every earlier filmed swim.

**Architecture:** Rule changes in the reporting library (`code/firmware/reporting/src`, C, which
the bring-up firmware links). The acceptance contract is `code/scripts/swim/replay_check.py`. It
replays each recording through the library with `tools/swim_replay.c` at 104 and 52 Hz and
checks the result against the video labels. Unit tests live in `code/firmware/reporting/tests/test_swim.c`.

**Tech Stack:** C11 (host `cc` and Zephyr/NCS for the board), Python 3 with numpy and scipy for
the contract.

**Spec:** `code/docs/2027-01-01-swim-tuning-design.md`

## Global Constraints

- The contract must end with `CONTRACT PASS` at both rates. Every check that passes on main today
  (20, 26, 28 Dec) still passes.
- 1 Jan wrist, blocking checks:
  - Ryan's touches: at least 7 of 8 found;
  - her touches: at least 6 of 7 found;
  - Ryan's 5 clean full lengths: all full;
  - her 5 filmed freestyle and backstroke wall-to-wall lengths: all full.

  Start and end must be within `LEN_TOL_S` (3 s) of the labels. 1 Jan cycle counts are printed,
  not checked.
- Breaststroke is out of scope. `breast` labels are never checked for stroke type.
- The head method: 1 Jan head results are printed only.
- RAM: no buffer over 256 B added to the library. The bring-up firmware (`code/scripts/build.sh`)
  must build with 0 warnings and RAM ≤ 180,224 B (today 178,304).
- The recordings live in the main checkout: `/Users/ryan/Code/ryan/lanebuddy/records/records`
  (git-ignored; never commit anything under `records/`). Run the contract with
  `--records /Users/ryan/Code/ryan/lanebuddy/records/records`.
- Python for the contract: `P=/private/tmp/claude-501/s/171020839920/scratchpad; env -i PATH=/usr/bin:/bin HOME=$HOME $P/venvpil/bin/python`
  (it has numpy, scipy and matplotlib).
- Stroke names: "freestyle", "backstroke", "?"; never "front crawl".
- Commits end with a `Co-Authored-By:` trailer naming the implementer's model. `git add` named
  paths only.

## Review Focus

1. **Arm movement at the wall during a rest must not become strokes.** Lowering the firm
   threshold must not turn her fiddling at the wall (wrist 1757–1809) into a swimming bout or a
   length. Task 3's unit test pins a low-amplitude "fiddle" stretch.
2. **A mid-pool stop with no turn stays partial.** Ryan's rest at the side wall (wrist 692–763,
   yaw ≈ −6°) and the 28 Dec mid-length stops must not become wall boundaries. Task 2's unit test
   pins a long rest with no turn.
3. **A stroke change across a rest.** Her freestyle → backstroke rests (wrist 1878–1922) make the
   wrist orientation at firm cycles a poor heading. A rest there must still count as a wall.
   Task 2 decides the signal and tests it.
4. **A swimmer change within one recording.** The relative threshold must adapt within a few
   lengths after the stronger swimmer stops (wrist ~1150 s), and must not stay stuck low or high.
   Task 3's test drives a strong stretch, then a weak one.
5. **52 Hz.** Every new time or threshold must hold at 52 Hz (every second sample). The contract
   runs both rates.

---

### Task 1: Labels refined, and the contract adds 1 Jan (expected to fail)

**Files:**
- Modify: `records/records/01012027/labels.csv` (main checkout, not committed)
- Modify: `code/scripts/swim/replay_check.py`

**Interfaces:**
- Produces: recordings `"1 Jan wrist"` (seeded from `"28 Dec wrist"`, folder `01012027`) and
  `"1 Jan head"` (seeded from `"28 Dec head"`). Checks named `wrist 1 Jan touches (man)`,
  `wrist 1 Jan touches (woman)` and `wrist 1 Jan full lengths`.

- [ ] **Step 1:** Refine each `wrist_s` in labels.csv to the last firm arm cycle before a touch
  or stop, and the first after a push. Use the wrist board and swim.py's `firm_peaks`, or the
  visible stroke onset for her weaker strokes, as the 28 Dec labels did. Keep `clip_s`. Recompute
  `head_s = wrist_s + 7.58`, and note "time = first/last arm stroke from the wrist board, +-1 s".
  Move no time by more than 8 s; if one must move further, say so in the report.
- [ ] **Step 2:** Mark the full lengths in the notes with the existing marker, "big pool length
  N (full)" on the push row:
  - Ryan: the pushes at clip 204.5, 388, 634, 724 and 826;
  - her: IMG_1058 87, and IMG_1059 108, 221, 386 and 682.
- [ ] **Step 3:** Add both recordings to `recordings()`. Add a 1 Jan block to `evaluate()`:
  - touches per swimmer (the labels' `swimmer` column), with the thresholds from Global
    Constraints;
  - full lengths: start/end within `LEN_TOL_S` and `full`, cycles printed only;
  - her stops printed only.

  The existing 26/28 Dec checks and their counts (22 touches, 3 stops, 8 full lengths) stay as
  they are. 1 Jan labels must not enter them.
- [ ] **Step 4:** Run the contract. Expected: `CONTRACT FAIL` naming only the new 1 Jan checks.
  Every 20/26/28 Dec check is unchanged from main. Save the full output to the report.
- [ ] **Step 5:** Commit `replay_check.py`: "swim: replay contract adds the 1 Jan swim (two swimmers)".

### Task 2: A length that ends at a wall rest is full

**Files:**
- Modify: `code/firmware/reporting/src/swim_lengths.c` (the `.full =` rule near line 304) and, if
  needed, `swim_events.c` / `swim_events.h` (what a rest carries)
- Test: `code/firmware/reporting/tests/test_swim.c`

**Interfaces:**
- Consumes: events with `kind` (`SWIM_TURN`, `SWIM_STOP`, `SWIM_REST`) and `yaw` (degrees).
- Produces: a rest event counts as a wall when the swimmer turned around across it. The turn is
  judged as for turns (|yaw| > `TURN_DEG`, 100°), or by a signal that holds across a stroke
  change (Review Focus 3). Say in the report which one.

- [ ] **Step 1:** Write the tests first:
  - `test_length_full_after_wall_rest`: turn, length, a rest with yaw 175°, length, turn. Both
    lengths are full.
  - `test_length_partial_next_to_midpool_rest`: the same with a rest of yaw −6°. The length
    before the rest and the one after are partial.
  - `test_rest_wall_across_stroke_change`: her case, freestyle before and backstroke after the
    rest. It counts as a wall.
  - The existing full/partial tests stay unchanged and pass.
- [ ] **Step 2:** Run `code/firmware/reporting/tests/run.sh`. Expected: the new tests fail.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run run.sh (all pass), then the contract. Expected: no 20/26/28 Dec check
  worse than after Task 1; 1 Jan full lengths improve. Record the numbers.
- [ ] **Step 5:** Commit: "swim: a length that ends at a wall rest is full".

### Task 3: Firm arm cycles relative to the swimmer

**Files:**
- Modify: `code/firmware/reporting/src/swim_stream.c` (`chunk_peaks`, near lines 236–259:
  firm = `span_peaks(n, 4.0f, 2.0f, …)`)
- Test: `code/firmware/reporting/tests/test_swim.c`

**Interfaces:**
- Produces: the firm height and prominence follow a running level of the recent loose-peak
  heights while swimming. Keep it small: a ring of at most 32 heights, or an exponential level.
  The floor must not drop below what rejects arm movement at the wall (Review Focus 1). Report
  the chosen fraction, floor and window.

- [ ] **Step 1:** Write the tests first:
  - `test_firm_follows_weak_swimmer`: a synthetic |gyro| stroke train with peaks about 5 rad/s
    (her level; 27% under 4.0). At least 95% are firm after the first 10 cycles.
  - `test_firm_rejects_wall_fiddle`: after a weak swimming stretch, 30 s of low, irregular
    movement (peaks 1.5–3 rad/s, gaps 1–4 s). No firm cycles.
  - `test_firm_adapts_after_swimmer_change`: a strong train (peaks ~7.5), a 60 s pause, then a
    weak train (~5). The weak train is firm within 10 cycles.
- [ ] **Step 2:** Run run.sh. Expected: the new tests fail.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run run.sh (all pass), then the contract. Expected: 20/26/28 Dec all still
  pass; the 1 Jan touches and full lengths improve. Record the numbers at both rates.
- [ ] **Step 5:** Commit: "swim: firm arm cycles follow the swimmer's own stroke level".

### Task 4: Ryan's missed turn, and the contract passes

**Files:**
- Modify: whatever the cause needs, in `code/firmware/reporting/src/`
- Test: `code/firmware/reporting/tests/test_swim.c`, if the cause can be pinned as a unit test

**Interfaces:**
- Consumes: Tasks 2–3.

- [ ] **Step 1:** Find why the wrist method misses Ryan's turn at his touch near wrist 409 s
  (clip 1057 202 s; swim.py's wrist-alone method finds 414.6 → 418.6). Replay with `swim_replay`
  and print the candidate pause and why it is rejected. Write the cause in the report.
- [ ] **Step 2:** Write a failing test that pins it, where the cause allows; otherwise the
  contract is the test.
- [ ] **Step 3:** Fix it. Then run the contract until it gives `CONTRACT PASS` at both rates.
  Any threshold moved to pass must be explained in the report, with what it costs on the other
  days.
- [ ] **Step 4:** Run `code/scripts/build.sh`. Expected: host tests pass, 0 warnings, RAM ≤
  180,224 B.
- [ ] **Step 5:** Commit: "swim: wrist turn near a short pause found (1 Jan 409 s)", or a message
  naming the real cause.

### Task 5: Both boards updated

**Files:** none (board work, done by the controller).

- [ ] **Step 1:** Build `code/scripts/build.sh` and update XIAO-7D74 and XIAO-F89D over BLE.
  F89D is on old firmware; its recording may be dropped by the multi-recording format change
  (Ryan: old recordings are not kept).
- [ ] **Step 2:** Check `rec info`, `swim` status and `report list` on both. Ryan checks the report
  at the next swim.
