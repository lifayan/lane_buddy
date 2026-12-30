# Several recordings per board (bring-up firmware, web page, app)

Design, 2026-12-27. Rewritten 2026-12-30 for the 15 MB recording area and 256 KB blocks:
- Ryan: "update the design for 15mb, 104 hz for now".
- Ryan: "how about have smaller blocks for recording?"
- Then 256 KB was chosen over 512 KB.

Status: approved by Ryan 2026-12-30 ("yes").

## Why

Each board keeps one recording. Forget to download it, and the next Start has to overwrite it
(`force`) or the next swim isn't recorded. That happened on 29 Dec: the swim behind saved report 10
was replaced by a 3.7 s recording. Ryan wants each board to keep several recordings, so a session at
the pool never depends on what happened to the last one.

Since saved reports (29 Dec) keep each swim's lengths and temperatures in their own 1 MB area,
recordings are now for debugging and the stroke-pattern work. They are still the only raw data, so
losing one before it is downloaded is what this design must prevent.

A recording that is never stopped runs for hours, draining the battery and filling the storage, so
recordings also stop by themselves when the board has been lying still.

Recordings start only on command (the app, the web page, `rec start`); auto-start on wake stays off.

## Goals

- The 15 MB recording area holds as many recordings as fit, at 104 Hz for now. Each one can be
  downloaded and deleted on its own.
- A short recording wastes little space: at most one 3.5-minute block.
- A recording is never overwritten before it is downloaded, unless Start is forced after a prompt.
- A recording stops by itself after 10 minutes of lying still; the board then powers off when idle,
  as it does today.
- The web page lists each board's recordings, with Download and Delete per recording. The app lists
  them with Delete.
- No new way to lose a swim: after a power cut mid-recording, what reached the flash is kept, as
  today.

## Non-goals

- Downloading recordings in the app. The app can save files now, so this is possible later.
- Dates on recordings. The board gets its clock set at connect, for saved reports, so this is a
  possible later step.
- Renaming recordings; choosing the block size at runtime.

## Anti-goals

- A recording silently overwritten before it was downloaded.
- Samples dropped at the join between two blocks.

## Approaches considered

| Approach | Trade-off | Verdict |
|---|---|---|
| Queue: commands always act on the oldest undownloaded recording | Page and app barely change, but there is no list and no choosing | Rejected: Ryan wants a real list |
| Circular log (like Zephyr's FCB): append records, reuse the oldest erase block | No waste and simple, but only the oldest recording can be deleted | Rejected: Ryan wants to delete any recording |
| File system (LittleFS) | Power-cut safe and deletes anything, but it costs code and RAM (about 4 KB is free) and erases when it chooses, so samples could be dropped | Rejected for now; reconsider after the RAM-saving work |
| 4 fixed slots of about 52 min, continuing into the next free slot | Each slot is today's code, but a short test recording wastes up to 52 min | Replaced by the next row |
| **Small fixed blocks of 256 KB, a recording taking as many as it needs** | At most 3.5 min wasted per recording; any recording can be deleted; each block is today's tested code. Costs: 60 headers to scan, and 18 block joins per swim hour | **Chosen** |

Block size: 256 KB was chosen over 512 KB (30 blocks, up to 7 min wasted) because Ryan makes many
short test recordings. Blocks smaller than 256 KB (hundreds of blocks, a join every minute or less)
stop paying off.

## How it works

### Blocks

- **Size:** the `rec` partition (`0xf00000` bytes) is split into **60 blocks of 256 KB**
  (`0x40000`, a whole number of 4 KB erase sectors). The last 1 MB of the flash is the separate
  `report` partition, which this design doesn't touch.
- **Header:** each block starts with a 64-byte header, which is today's header in format version 2.
  Version 2 adds:
  - **recording number** (u32): one more than the highest number on the flash, starting at 1. It is
    shown as "Recording 7". Numbers are never reused while any recording is on the flash. After
    "delete all", numbering starts again at 1 (builder's call: a counter kept in RRAM would avoid
    that, but test boards don't need it).
  - **part** (u8): 0 for the block a recording starts in, then 1, 2, … for each block after it, up to
    59.
- **The rest of the header is unchanged:** magic, rate, sample count (this block's), start and stop
  uptimes, the CRC of the written fields, and the **downloaded mark** (byte 32, outside the CRC). A
  download marks every part's header.
- **Capacity:** each block holds 21,840 samples of 12 bytes, about **3 min 30 s at 104 Hz**. All 60
  together hold about 3 h 30 min, the same as today. A typical one-hour swim uses 18 blocks, so about
  three such swims fit before storage is full.
- **No list in RAM:** the board doesn't keep a block table. When it needs one (start, a join, a
  list, read, erase), it reads the 60 headers from flash: 60 × 64 bytes, about 2 ms. Only the
  running recording's current block is held in RAM, as today.

### Which blocks are free

- A block is **free** when its header is erased.
- A block is **reusable** when its recording has been downloaded, or has no readable samples (cut
  off before its first samples reached the flash, or its part 0 lost): it can never be read, so
  never marked downloaded.
- A new recording takes free blocks first, lowest address first.
- When no block is free, it takes a downloaded recording, oldest first, and **deletes that whole
  recording** (the first sector of each of its blocks is erased) before using any of its blocks. So
  a half-overwritten recording never shows in the list.
- A recording that hasn't been downloaded is never taken, except by `rec start … force`, at the
  start or at any join of the recording it started.

### Recording

- **Start:** take a block as above, erase its first sector, and write the header start (as today)
  with the next recording number and part 0. Fail with `storage full (rec start force)` if no block
  is free or reusable.
- **Joining blocks:** a few seconds before a block is full, the writer picks the next block and
  erases it ahead of time, so the switch costs no samples. At the end it finishes the current
  part's header (its sample count and CRC) and goes on in the new block with part + 1. The
  recording's blocks don't need to be next to each other.
- **Storage full mid-recording:** if no block is free or reusable when one is needed (with force:
  no other recording is left), the recording stops and is saved, as it does today when the flash is full.
- **Power cut mid-recording:** the last part is found as incomplete by scanning its block for the
  first erased sample, exactly as today. Earlier parts are complete. A part whose header was never
  finished is the last part.
- **Damaged chains:** a missing part number (for example 0, 1 and 3 present) makes the recording
  readable only up to the gap. It is listed as `stored (incomplete)`.

### Auto-stop

- **Still-stop:** `CONFIG_BRINGUP_REC_STILL_STOP_MIN` (default 10, 0 = never).
- While recording, the board counts how long it has been still: gyro magnitude under about
  0.3 rad/s, and |a| within about 0.5 m/s² of 1 g. If it stays still for that many minutes without a
  break, the recording stops and is saved, printing `rec: stopped, still for 10 min`.
- The 10-minute idle power-off then follows, unless a phone is connected.
- The thresholds are builder's calls, tuned so that a board on a table or in a still bag trips it,
  and a swimmer resting at the wall doesn't.

### Shell commands

Old clients keep working; the new forms add a recording number.

| Command | Reply |
|---|---|
| `rec info` | As today, describing the newest recording, plus `, free <n> of 60 blocks` before `link`. Parsers skip unknown fields. |
| `rec list` | One line per recording, oldest first: `rec item <number>: stored, <samples> samples, <rate> Hz, <s> s, downloaded yes\|no, blocks <count>` (`stored (incomplete)` and `recording` as in `rec info`). Then `rec list end <count>, free <n> of 60 blocks`. |
| `rec read <number> <offset> <len>` | As today's `rec read`, over the recording's parts joined in order. `rec read <offset> <len>` keeps meaning the newest recording. |
| `rec erase <number>` / `rec erase all` | Deletes one recording, or all of them. `rec erase` alone keeps deleting the newest. |
| `rec start [104\|52] [force]` | Error `storage full (rec start force)` when no block is free or reusable. `force` deletes the oldest downloaded recording, else the oldest, and the recording keeps forcing at its joins (never deleting itself), so the swim is recorded even if it outgrows that room. |
| `rec stop`, `rec live <from>` | Unchanged; they act on the running recording. |

### Web page (`code/bt-web`)

The card's single recording area becomes a list, newest first:

```
Recording 9   recording  12:40
Recording 8   37:26  104 Hz  downloaded      [Download CSV] [Delete]
Recording 7   4:12   104 Hz                  [Download CSV] [Delete]
Room for about 2 h 41 min
```

- **Room left:** the "room" line is the free and reusable blocks × 3.5 min at the board's rate.
- **Download per row:** uses `rec read <number> ...`. The CSV name gains the number:
  `XIAO-7D74_head_r8_<time>.csv`.
- **Delete per row:** asks first, as today.
- **Storage full:** the card says "Storage full: download or delete a recording to record". Start
  then asks before forcing, naming the recording it will delete: "Start anyway deletes recording N
  (not downloaded), and older recordings too if this one runs out of room."
- **Start all:** keeps its behaviour, with "storage full" in place of "not downloaded".

### App (`code/apps/android`)

Each board card shows the same list, without Download: number, length, rate, downloaded, and Delete
(it asks first). It also shows the room left and the storage-full message, and the force-start
prompt names the recording it will delete, and says older recordings go too if the new one runs
out of room.

The shared protocol cases in `bt-web/test/protocol-cases.json` gain `rec item`, `rec list end` and
the `free` field, so both parsers are tested against the same lines.

### Download script

`code/scripts/rec_download.py` gains `--recording N` (default: newest) and `--all` (one file per
recording, named with its number).

### Upgrading a board

The old single recording is not kept (Ryan, 2026-12-30: "no need to keep the old record, it is still
debugging"). Any block whose header is not a valid version-2 part is free and gets erased when it is
used, the same as a deleted block.

## Known limits

- A recording wastes up to 3.5 min of space in its last block.
- About three one-hour swims fit before storage is full; downloaded ones are then reused, oldest
  first.

## Tests

- **Host tests** (`tests/host`):
  - choosing blocks: free first, then the oldest downloaded recording as a whole, never an
    undownloaded one;
  - the free and reusable count;
  - joining parts into recordings from a set of headers, including scattered blocks and a missing
    part;
  - format-1 detection;
  - the `rec item` / `rec list end` lines;
  - the still-detector state machine.
- **Shared protocol cases:** web (`npm test`) and app unit tests.
- **On a board:**
  - three recordings back to back;
  - one longer than a block (3.5 min, so no special test build is needed);
  - delete from the middle, then a new recording filling the gap and continuing elsewhere;
  - a power cut mid-recording;
  - storage full, then force;
  - still-stop on a table;
  - download over serial and over BLE, checked to match.

## Left to the builder

- The still-detector's exact thresholds and window handling.
- How far ahead of a block's end to erase the next block, and in what erase sizes.
- Whether "room left" counts reusable blocks as room, or shows them separately.
