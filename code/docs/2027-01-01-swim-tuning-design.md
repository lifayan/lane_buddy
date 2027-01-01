# Swim analysis tuned on the 1 Jan 2027 swim (short design)

Approved by Ryan on 2027-01-01 ("yes", to changes 1–4 below).

## Why

On 1 Jan 2027, Ryan and then a second swimmer (a woman) wore both boards in a 50 m pool. There
are 35 filmed minutes: Ryan in IMG_1057, then her in IMG_1058/1059, after he handed the boards
over. The board's wrist report got Ryan's part nearly right: it missed one turn and merged two
lengths. It got hers badly wrong: 7 lengths, all partial, two of them merged across missed rests,
and no full length, so no distance estimate either.

Labels, with times from the video, are in `records/records/01012027/labels.csv`, and the clip
offsets are in `sync.json`:
- Ryan: 8 wall turns, 4 stops, a rest at the side wall.
- Her: 8 lengths (3 freestyle, 3 backstroke, 2 breaststroke), resting at the wall after almost
  every one.

## What changes (the reporting library, `code/firmware/reporting`, which the board runs)

1. **A length that ends at a wall rest is full.** Today a length is full only when both of its
   boundaries are turns (`swim_lengths.c`: `prev_kind == SWIM_TURN && kind == SWIM_TURN`). A
   swimmer who rests at the wall after every length never gets one. The new rule:
   - a rest where the swimmer turned around (heading change > 100°, as for turns) is at a wall,
     and counts as a wall boundary for "full";
   - a rest or stop with no turn stays mid-pool: the length either side of it stays partial.

   Ryan's rest at the side wall (no turn, yaw −6°) stays partial.
2. **Stroke thresholds that follow the swimmer.** Firm arm cycles are low-passed |gyro| peaks of
   at least 4.0 rad/s height and 2.0 prominence, fixed (`swim_stream.c`). Her median peak is
   5.4 against Ryan's 7.4, and 27% of her peaks are under 4.0 (Ryan: 3%). The firm threshold
   becomes relative to the swimmer's recent stroke peaks, with a floor. Arm movements while
   standing at the wall must still not count as swimming.
3. **Ryan's missed turn** near wrist 409–412 s (clip 1057 3:22), which merged lengths 2 and 3.
4. **The acceptance test grows.** `replay_check.py` adds 1 Jan:
   - wrist: at least 7 of Ryan's 8 touches and 6 of her 7 wall touches found;
   - her filmed freestyle and backstroke lengths come out full;
   - nothing that passes on 20, 26 and 28 Dec may fail.

   Both rates (104 and 52 Hz), as today.

## Not in scope

- Breaststroke as a stroke type: it shows as `?` or a wrong type, and labels mark it `breast`.
- The head method (printed, not tuned).
- Merging the two boards.

## Constraints

- RAM on the board: no new large buffers (recording firmware about 1.9 KB free; the reporting
  library's buffers are sized at 110 Hz).
- The Python prototype (`swim.py`) is not required to follow. `replay_check.py` is the contract.

## Approaches

- **Chosen:** rule changes in the C library, each checked by the replay contract on all filmed
  swims.
- **Rejected for now:** a trained model, such as a decision tree. It needs about 6–8 more
  labelled swims, as agreed on 29 Dec.

## Left to the builder

- The exact form of the relative threshold: which window, fraction and floor.
- How a rest's heading is judged when the stroke changes across it. Her freestyle → backstroke
  rests make the wrist orientation at firm cycles unreliable, so the head yaw or a stroke change
  may be used as the wall signal.

## Outcome (2027-01-01, as built)

- Change 1 (wall rest → full) is built: a rest is a wall when |yaw| > 100° or the stroke changes
  freestyle↔backstroke across it. A rest-bounded length must also look like a length: at least ½
  the cycles and at most 2× the time of the median of the last 3 full lengths.
- Change 2 (a relative firm threshold) was dropped and reverted. Her weak strokes and her arm
  movement at the wall overlap in height, so no threshold separates them.
- Instead, a lone firm peak (no other loose peak 0.5–4 s away on either side) is not a stroke.
  This finds one more of her wall rests, and removes false fulls on 26 Dec (462 → 422 m) and 28 Dec.
- Change 3: Ryan's merged lengths near 409 s are separate now.
- Change 4, the contract: the woman's 1 Jan checks are printed only (Ryan's decision). Her rests
  with arm movement, her weak first strokes and her first length after a long wait need more
  swims, not a fit to one swim: touches 5/7, full lengths 0/5. Ryan's touches block at 7/8 (8/8)
  and his full lengths at 4/5 (4/5). The miss is a length that ends 3.7 s after his last stroke,
  against a 3 s tolerance.
- The slowest turn to become final rose from 30.2 to 37.6 s (one 28 Dec turn; median 17.8 s,
  unchanged).
- Rate difference, printed only: at 52 Hz her length from 1817.9 merges back into 1710.1→1881.3
  (partial), while at 104 Hz it is full from 1817.9; her wall fiddling adds about 30 m of partial
  distance at 52 Hz. The man's checks agree at both rates, and no full length ends at one of his
  4 stops or starts at a resume after one (blocking).
- Known costs, to film for: a mid-pool stop with a turn-around before the first full length (no
  reference yet), or at 55–100 % of the pool, reads as a full length; a very slow stroke (a cycle
  of 4 s or more) would lose its firm cycles.
