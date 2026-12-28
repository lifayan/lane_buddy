# On-board swim report (lengths, strokes, turns) in the one firmware

Design, 2026-12-28. Status: approved 2026-12-28; updated with build-time decisions.

## Why

Today a board only records raw motion; lengths, strokes and turns are worked out afterwards on
the Mac (`code/scripts/swim/swim.py`). The final product counts laps during the swim and shows
them on a screen with a buzz. This step puts the counting on the board now, while the report is
still read after the swim, so the live counting can be built and checked against filmed swims
before the screen exists.

The wrist-only method is proven offline (26 and 28 Dec 2026, filmed): 21 of 22 wall turns and
2 of 3 mid-length stops, the 8 full 50 m lengths of 28 Dec matching the video-checked times
within 3 s and strokes within a few.

## Goals

- One firmware (Ryan's choice): it records raw samples exactly as today **and** counts at the
  same time, so every on-board report can be checked against the offline analysis of the same
  recording.
- The board counts live, behind the swimmer (Ryan's choice: about 15 s), using the same
  method as `swim.py`'s `find_events_wrist` plus the length builder. As built: peaks lag the
  swimmer by 6 to 7 s; a wall turn becomes final 17.8 s (median) and at most 30.2 s after the
  next push-off (22 filmed turns, both rates).
- It works worn on **either wrist or on the back of the head** (Ryan: both, now). The board
  works out where it is from the motion itself, **not from its label** (Ryan), and every report
  says which position it used.
- After the swim, `swim report` over USB or Bluetooth gives one line per length: time, strokes,
  stroke type, full or partial, stops, plus distance when the pool length is set.
- The web page shows that report for each connected board.
- The report survives a power-off: if the live results are gone, the board recomputes them from
  the stored recording with the same code.
- A "length finished" event exists in the code, ready for the future screen and buzz.

## Non-goals

- Screen, buzz, any feedback during the swim (later, on this event).
- Stroke types beyond freestyle and backstroke.
- Multiple recordings (separate design, 27 Dec); this works on the one recording a board holds.

## Anti-goals

- The analysis must never cost a recorded sample: recording keeps its priority, and a full
  analysis queue drops analysis input, never recording input.
- The board's counts must not silently diverge from `swim.py`: the replay test below is the
  contract.

## Approaches considered

| Approach | Trade-off | Verdict |
|---|---|---|
| A. Live on the board, filters that only look back | Earliest feedback; every threshold needs re-tuning, results differ from the validated method | Rejected |
| **A'. Live on the board, behind the swimmer, a rolling buffer** | Same method as `swim.py` (two-way filtering, 10 s checks); a turn is final 17.8 s (median, max 30.2 s) after the push-off; the library takes about 86 KB RAM | **Chosen** |
| B. Analyse the stored recording after stopping | Closest to offline; nothing carries over to the live product | Rejected (but the same code recomputes a lost report) |
| C. The phone analyses the download | The app has no download; the product needs on-board counting | Rejected |

## How it works

### Where the code lives

- `code/firmware/reporting/`: the analysis as plain C11 with no Zephyr dependency (`swim_*`):
  filters, stroke peaks, Madgwick fusion, pauses, turn/stop/rest, lengths, report lines. Its own
  host tests in `reporting/tests/`, run by `code/scripts/build.sh` before the firmware build.
- `code/firmware/recording/bringup/`: compiles `reporting/src/*.c` in, feeds it samples, and adds
  the `swim` shell commands. One build, one image.

### Data path on the board

1. The sampler already decodes each IMU sample and appends it to the recording ring. It also
   offers the sample to the analysis through a small queue; if the queue is full the sample is
   dropped from the analysis only and a counter increments (reported by `swim report`).
2. An analysis thread at lower priority than the recorder takes samples into a rolling buffer
   holding the last 20 s of raw samples at the recording rate.
3. Every 1 s it filters the buffer (two-way, as `swim.py`) and settles the samples older than
   6 s: arm-cycle peaks, then bias, Madgwick orientation and head heading (so peaks lag the
   swimmer by 6 to 7 s). Pauses, turn or stop by the same-phase heading, rests and lengths are
   re-decided over a trailing window and frozen once final. Settled and final results never
   change afterwards.
4. Each finished length goes into a RAM list (start, end, arm cycles, stops, full/partial,
   stroke) and fires the "length finished" event (today: a log line).
5. When recording stops, everything not yet settled is settled at once.

**Lengths and sets** (the rules of the 28 Dec wrist-only comparison, today only in a scratch
script; the builder moves them into `swim.py` too, so offline and board share one definition):
- Boundaries are turns and rests. A gap of 25 s or more between firm arm cycles is a rest even
  when the pause test didn't see one (the swimmer left the water or stood).
- Turns less than 10 s apart are one turn. A wall turn lasting the rest threshold or more (default
  15 s, board setting `swim/rest`, 10–25 s; above 25 s the 25 s no-stroke rule already makes it a rest) is a
  rest (wrist method only; head sets split at the 60 s and 25 s rules; `swim.py` has the default as
  `TURN_REST_S`) (Ryan, 2026-12-29),
  as well as any pause of 60 s or more. A rest absorbs the turns and stops that overlap it (the
  rest's span widens to cover them).
- A length runs from the first stroke after one boundary to the last stroke before the next.
  It is **full** when both boundaries are turns, otherwise **partial** (the swim to or from the
  rest spot). Stops inside a length don't end it.
- A **set** is the lengths between two rests, numbered from 1.
- Times are seconds since the recording started, the same clock as the CSV. They are real
  seconds: the board stores a clock factor (settings `swim/clock`, measured rate ÷ nominal,
  updated when a complete recording ends) and runs the analysis at nominal rate × factor.
- Known limit, kept: a swimmer who turns away from the wall before the first push-off makes the
  first length look full (28 Dec: 50 m reported for about 40 m).

Analysis runs only while recording, at either recording rate. Both 104 Hz and 52 Hz are tested
rates (Ryan, 2026-12-28): the replay contract below must pass at both, so the product can move to
52 Hz for twice the storage. Offline on 28 Dec, 52 Hz gave the same wrist events as 104 Hz.

### Position: wrist or head

The board decides its position from the motion, never from the label:
- While swimming, a wrist turns fast every stroke (|gyro| peaks of 7–10 rad/s on 26 and 28 Dec)
  and swings through large angles; a head mostly turns under 1 rad/s, with short breathing
  spikes, and its gravity direction stays nearly fixed.
- Both methods (below) run side by side from the start of the recording; they share the
  filters and the fusion and cost little. Once the position is settled, the report uses that
  method's results for the whole recording, including the lengths before it settled, so
  nothing is lost or recomputed.
- Until it is settled the report says `position ?`. If it never settles (no swimming), there
  are no lengths anyway.
- As built: only settled 10 s blocks in which the wrist |gyro| peaks show swimming (at least 4
  peaks, none 4 s or more apart) count; the others (standing, a wall pause on a short length)
  are skipped and do not break a run. Wrist after 3 such blocks in a row with more than 70% of
  the 1 Hz low-passed |gyro| above 2 rad/s; head after 8 with less than 50%. A head that never
  turns to breathe (backstroke) leaves the position unknown.
- Either wrist works with no setting: the detector uses only sizes of rotations, gravity and
  twists about the vertical, which a mirror image (the other arm) doesn't change. Checked by
  mirroring the 28 Dec right-wrist recording: the same 24 turns and 5 stops at the same times,
  only the turn angles' signs flipped. Anything added later that depends on the hand (such as
  "palm up") must be mirror-proof.

### Wrist method

As `find_events_wrist`: arm cycles are peaks of the wrist |gyro|; turns and stops by the wrist's
Madgwick orientation sampled at the same point of the stroke before and after a pause.

### Head method

- **Cycles:** the body rolls once per arm cycle and the head with it. The roll is the head's
  rotation about the swimmer's long axis, band-passed at 0.25–1 Hz; on 28 Dec, counting its
  peaks on the board's x axis matched the wrist's arm cycles within ±1 on all 7 full or
  stop-split lengths. The axis depends on how the board sits on the head, so the board picks
  it while swimming (the axis carrying most of the roll; builder's call on the test).
- **Turns and stops:** as `find_events` (the head's heading about gravity, 5 s before vs after a
  pause, bias removed), with the head's roll cycles in place of the wrist's arm cycles for the
  pauses and the swimming checks.
- **Breaths:** spikes in the head |gyro| (as the offline report), counted per length.
- **Stroke type:** freestyle when the head shows breathing spikes (95th percentile of |gyro|
  over the length above 2.5 rad/s), otherwise backstroke, as `swim.py` does today.

### Gyro bias

The offline method takes the bias from the stillest 10 s of the file. On the board, as built:
it starts from the seed stored at the end of the board's last recording (settings `swim/bias`;
0 with none), replaced only by a 10 s window lying still (|gyro| std below 0.01 rad/s), then by
the stillest such window so far.

### Stroke type

Every report line names the stroke (Ryan's standing rule; "freestyle", never "front crawl").
On the head it comes from breathing spikes (above). On the wrist the builder adds a test for
backstroke that is mirror-proof (works on either arm), for example how far the wrist's
orientation at the stroke peak is from palm-down, and checks it on the 26 Dec backstroke length
plus the freestyle lengths. If it can't separate them reliably, wrist lines say `stroke ?`, not
a guess.

### Pool length

`swim pool <metres>` sets it, kept across power-offs (the RRAM storage partition, through
Zephyr settings; builder's call on the mechanism). Unset means the report gives lengths,
times and strokes but no distance or pace. A partial length's distance is estimated from its arm
cycles at the session's metres per cycle, as in the offline report.

### Shell

| Command | Reply |
|---|---|
| `swim report` | `swim position <wrist\|head\|?>`, `swim pool 50 m` (or `swim pool unset`), then one line per length, oldest first: `swim len <n>: set <s>, <start> s, <secs> s, <strokes> strokes, <full\|part>, stops <k>, stroke <freestyle\|backstroke\|?>[, breaths <b>][, <m> m]` (breaths only from the head), then `swim end <lengths> lengths, <full> full, <metres> m, dropped <d>`. During a recording, the settled lengths so far. |
| `swim pool <m>` / `swim pool` | Set / show the pool length. |
| `swim rest <s>` / `swim rest default` / `swim rest` | `swim rest 15 s`: set (10 to 25) / put back the default / show the rest threshold. Applies to the next recording or a recompute. |

When the RAM list is empty but a recording is stored (after a power-off), `swim report` first
replays the stored recording from flash through the same code (`swim: recomputing ...`), then
prints. A one-hour recording should take seconds on the nRF54L15; the builder measures it.

### Android app

Added by Ryan on 2026-12-28: the app's Swims tab (today a placeholder) shows the same report as
the web page for each connected board: position, pool length and rest time (both editable), Refresh, and the length
table with the stroke on every length. It parses the lines with the same shared cases as the page.

### Web page

Each board card gains a Report section under the recording area: the pool length (editable,
sends `swim pool`), the rest time ("Rest after (s)", `swim rest`), the position the board detected, a Refresh button (`swim report`), and the
table: length, set, stroke, time, strokes, full/part, stops, breaths (head), distance. Shared parsing cases go in `bt-web/test/protocol-cases.json`
as today, so the app can use them later.

## Tests

- **Host unit tests** (`reporting/tests`): each stage on synthetic signals: filter, peak finding,
  Madgwick against known rotations, turn vs stop on a synthetic 180° turn and a 0° stop, the
  length builder, the report line format.
- **Replay test (the contract):** a Mac tool feeds each board CSV through the C library sample
  by sample, as the board would, knowing nothing of its position or label, and compares with
  `labels.csv` and `swim.py`. Kept as a script in `code/scripts/swim/`.
  - As built, the wrist checks block at both 104 and 52 Hz; the head checks are run and printed
    only (Ryan: wrist and freestyle focus for now).
  - Position: `wrist` on every wrist recording (20, 26, 28 Dec) and on the 28 Dec wrist
    recording mirrored (left arm); `wrist` on the 28 Dec small-pool part cut from 1640, 1665
    and 1690 s to 1850 s (short lengths at three offsets of the block grid). Head recordings
    `head`: printed.
  - Wrist (26 and 28 Dec, and mirrored): at least 21 of 22 turns and 2 of 3 stops; the 8 full
    lengths of 28 Dec within 3 s and 2 arm cycles of the offline values; freestyle right on
    every filmed freestyle length.
  - Head alone (26 and 28 Dec), printed: at least 20 of 22 turns and 3 of 3 stops; the same 8
    lengths within 3 s and 2 cycles; stroke type right on every filmed length (26 Dec has
    backstroke).
- **On a board:** CPU load and stack with recording running (no dropped recording samples, no
  dropped analysis samples), `swim report` during and after a recording, after a power-off
  (recompute), pool setting kept across power-off, Bluetooth and USB give the same lines.

## Known limits

- A recompute after a reboot is seeded with the recording's final stored bias, not the seed the
  live run started from, so it can differ slightly from the live report.
- Capacity: 200 lengths and 256 events per method. A fast swimmer in a 25 m pool reaches that
  after about 50 to 60 min; the report then ends `, truncated`.
- A swimmer who turns away from the wall before the first push-off makes the first length look
  full (above).

## Left to the builder

- Buffer sizes and step length. As built: 20 s raw buffer, 1 s step, 6 s settle line; RAM:
  library about 86 KB, firmware cap 176 KiB (built 168.5 KiB of the 256 KB).
- Thread priorities and queue depth, provided recording never loses samples.
- The still-period test for the gyro bias.
- The position test and when it counts as settled; the head's roll-axis choice.
- The wrist backstroke test and its threshold, or `stroke ?`.
- Fixed-point vs float (the nRF54L15 has a single-precision FPU; float is expected).
