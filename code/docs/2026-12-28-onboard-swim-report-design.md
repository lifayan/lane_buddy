# On-board swim report (lengths, strokes, turns) in the one firmware

Design, 2026-12-28. Status: for Ryan's approval.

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
- The board counts live, a fixed **15 s behind the swimmer** (Ryan's choice), using the same
  method as `swim.py`'s `find_events_wrist` plus the length builder.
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
| **A'. Live on the board, 15 s behind, a rolling buffer** | Same method as `swim.py` (two-way filtering, 10 s checks); a lap is known ~15 s after the push-off; ~19 KB RAM | **Chosen** |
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
   holding the last 15 s plus the context the method needs before it (about 10 s), all at the
   recording rate.
3. Each step it filters the buffer (two-way, as `swim.py`), finds arm-cycle peaks, updates the
   Madgwick orientation, and settles everything older than 15 s: pauses, turn or stop by the
   same-phase heading, rests, and lengths. Settled results never change afterwards.
4. Each finished length goes into a RAM list (start, end, arm cycles, stops, full/partial,
   stroke) and fires the "length finished" event (today: a log line).
5. When recording stops, the last 15 s are settled at once.

**Lengths and sets** (the rules of the 28 Dec wrist-only comparison, today only in a scratch
script; the builder moves them into `swim.py` too, so offline and board share one definition):
- Boundaries are turns and rests. A gap of 25 s or more between firm arm cycles is a rest even
  when the pause test didn't see one (the swimmer left the water or stood).
- Turns less than 10 s apart are one turn; a turn is never merged into a rest.
- A length runs from the first stroke after one boundary to the last stroke before the next.
  It is **full** when both boundaries are turns, otherwise **partial** (the swim to or from the
  rest spot). Stops inside a length don't end it.
- A **set** is the lengths between two rests, numbered from 1.
- Times are seconds since the recording started, the same clock as the CSV.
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

The offline method takes the bias from the stillest 10 s of the file. On the board: a running
estimate from the most recent still period of at least 10 s before or during the recording
(builder's call on the exact test); with none yet, the bias stored from the last still period.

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

When the RAM list is empty but a recording is stored (after a power-off), `swim report` first
replays the stored recording from flash through the same code (`swim: recomputing ...`), then
prints. A one-hour recording should take seconds on the nRF54L15; the builder measures it.

### Android app

Added by Ryan on 2026-12-28: the app's Swims tab (today a placeholder) shows the same report as
the web page for each connected board: position, pool length (editable), Refresh, and the length
table with the stroke on every length. It parses the lines with the same shared cases as the page.

### Web page

Each board card gains a Report section under the recording area: the pool length (editable,
sends `swim pool`), the position the board detected, a Refresh button (`swim report`), and the
table: length, set, stroke, time, strokes, full/part, stops, breaths (head), distance. Shared parsing cases go in `bt-web/test/protocol-cases.json`
as today, so the app can use them later.

## Tests

- **Host unit tests** (`reporting/tests`): each stage on synthetic signals: filter, peak finding,
  Madgwick against known rotations, turn vs stop on a synthetic 180° turn and a 0° stop, the
  length builder, the report line format.
- **Replay test (the contract):** a Mac tool feeds each board CSV through the C library sample
  by sample, as the board would, knowing nothing of its position or label, and compares with
  `labels.csv` and `swim.py`. Kept as a script in `code/scripts/swim/`.
  - Position: right on all five recordings (20 Dec wrist; 26 and 28 Dec wrist and head), and on
    the 28 Dec wrist recording mirrored (left arm).
  - Wrist (26 and 28 Dec, and mirrored): at least 21 of 22 turns and 2 of 3 stops; the 8 full
    lengths of 28 Dec within 3 s and 2 arm cycles of the offline values.
  - Head alone (26 and 28 Dec): at least 20 of 22 turns and 3 of 3 stops; the same 8 lengths
    within 3 s and 2 cycles; stroke type right on every filmed length (26 Dec has backstroke).
- **On a board:** CPU load and stack with recording running (no dropped recording samples, no
  dropped analysis samples), `swim report` during and after a recording, after a power-off
  (recompute), pool setting kept across power-off, Bluetooth and USB give the same lines.

## Left to the builder

- Buffer sizes and step length, within the 15 s delay.
- Thread priorities and queue depth, provided recording never loses samples.
- The still-period test for the gyro bias.
- The position test and when it counts as settled; the head's roll-axis choice.
- The wrist backstroke test and its threshold, or `stroke ?`.
- Fixed-point vs float (the nRF54L15 has a single-precision FPU; float is expected).
