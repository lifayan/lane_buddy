# Several Recordings per Board Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Each board keeps as many recordings as fit in 60 blocks of 256 KB. They are listed,
downloaded and deleted one by one, and a recording that hasn't been downloaded is never
overwritten without a forced start. A recording stops by itself after 10 min lying still.

**Architecture:** The pure logic goes in host-tested C in `src/logic/`:
- the v2 header;
- turning 60 block headers into recordings;
- choosing blocks;
- mapping a recording's data to flash addresses;
- the new lines;
- the still detector.

`src/rec.c` keeps its sampler, ring and writer, and gains the block chain. The page, app and
script read `rec list` and act on a recording number.

**Tech Stack:**
- firmware: `code/firmware/recording/bringup`, built with `code/scripts/build.sh` (host tests,
  then the build);
- page: `code/bt-web`, tested with `npm test`;
- app: `code/apps/android`, built with
  `ANDROID_HOME=$HOME/Library/Android/sdk ./gradlew testDebugUnitTest assembleDebug`;
- script: `code/scripts/rec_download.py`.

**Spec:** `code/docs/2026-12-27-multi-recording-design.md` (approved by Ryan 2026-12-30).

## Global Constraints

- **Partition and blocks.** The `rec` partition is `0xf00000` bytes, split into 60 blocks of
  `0x40000`. Each block is a 64-byte header plus 21,840 samples of 12 bytes (exactly fills it).
  The `report` partition is untouched.
- **v2 header.** Magic `REC1`, version 2.
  - Bytes 0–19 keep their v1 meaning: magic, version, rate, samples (this part's), start_ms,
    stop_ms.
  - Bytes 20–23: recording number, u32.
  - Byte 24: part, u8 (0…59).
  - Bytes 25–28: CRC-32 of bytes 0..24.
  - Byte 32: the downloaded mark (0x00), outside the CRC, as today.
  - Written at start (before any sample): magic, version, rate, number, part. These are the
    "start bytes".
- **Block states, read from the header:**
  - free: erased (all 0xFF), or deleted (magic zeroed);
  - a part: start bytes valid; complete when the CRC is valid, otherwise in progress or cut off.
  - A format-1 header at block 0 is an old recording, shown as number 0. It covers
    ceil((64 + samples×12) / 0x40000) blocks from 0. A cut-off v1 recording covers blocks up to
    the first erased sample.
- **Delete** zeroes the magic (bytes 0–3) of every block of the recording. That is a program, not
  an erase, so it takes about 1 ms per block. A block is erased (sector by sector, as today's
  writer does) only when it is next used.
- **Choosing a block** (start and joins):
  1. the lowest free block;
  2. otherwise the oldest downloaded recording, deleted as a whole first;
  3. otherwise none. An undownloaded recording is taken only by `rec start … force`, which
     deletes the oldest recording.
- **Numbers.** A recording's number is 1 + the highest number seen in any block header, deleted
  ones included, so numbers aren't reused until their blocks are erased. With no headers at all,
  numbering starts at 1.
- **No block table in RAM.** Read the 60 headers when needed (about 2 ms). Only the running
  recording's chain is kept in RAM (≤ 60 block indexes, or rebuilt), within RAM ≤ 176 KiB
  (about 172.1 KiB now).
- **Lines.** Exact formats:
  - `rec info`: today's line, plus `, free <n> of 60 blocks` before `link` (n = free + reusable).
  - `rec list`: one line per recording, oldest first:
    `rec item <number>: <state>, <samples> samples, <rate> Hz, <s> s, downloaded yes|no, blocks <count>`,
    where `<state>` is `stored`, `stored (incomplete)` or `recording`.
    Then `rec list end <count>, free <n> of 60 blocks`.
  - `rec read <number> <offset> <len>`, `rec erase <number>|all`.
  - Errors: `rec: error, no recording <n>`, and `rec: error, storage full (rec start force)`.
  - Still-stop: `rec: stopped, still for <min> min`.
  - Old forms: `rec read <offset> <len>` and bare `rec erase` act on the newest recording.
- **Still-stop.** `CONFIG_BRINGUP_REC_STILL_STOP_MIN`, default 10, 0 = off. Still means
  |gyro| < 0.3 rad/s and ||a| − 9.81| < 0.5 m/s². Any non-still sample restarts the count.
- **104 Hz stays the default rate.** No change to the swim analysis or saved reports. The swim
  recompute (`rec_scan`) reads the newest recording.
- **Shared cases.** Page and app parse `rec item`, `rec list end` and the `free` field from the
  same cases in `code/bt-web/test/protocol-cases.json`.

## Review Focus

1. Power cut mid-recording, inside a later part. The recording lists as `stored (incomplete)`
   with all earlier parts readable, and the next start doesn't reuse its blocks while it is
   undownloaded.
2. The block join at 104 Hz drops no samples, including when the next block must first be taken
   from a downloaded recording.
3. Storage full mid-recording: the recording stops and is saved, as when the flash was full
   before.
4. A board upgraded with a v1 recording on it: it shows as recording 0 with the right length,
   downloads, and is freed after download.
5. Two shells (USB and BLE) running `rec list` or `rec read` while recording: no deadlock, and
   the lock order stays as documented in rec.c.

---

### Task 1: Firmware logic, host-tested

**Files:**
- Create: `src/logic/rec_blocks.{c,h}`.
- Modify: `src/logic/rec_format.{c,h}` (v2 header, `rec item` / `rec list end` / free field) and
  `tests/host/test_logic.c`.

**Interfaces, produced:**
- `rec_header_encode_v2` / `rec_header_decode_v2`, and a start-bytes encode/decode carrying the
  number and part.
- `struct rec_block_info { enum { RB_FREE, RB_PART, RB_V1 } kind; uint32_t number; uint8_t part; bool complete, downloaded; uint32_t samples; uint16_t rate_hz; ... }`,
  decoded from one header (plus a "first erased sample" count supplied by the caller for cut-off
  parts).
- `int rec_blocks_recordings(const struct rec_block_info b[60], struct rec_summary *out, int max)`:
  recordings, oldest first. Each has its number, ordered block list, total samples, state
  (stored / incomplete / recording), downloaded flag and block count. A missing part makes it
  incomplete, readable up to the gap.
- `int rec_blocks_choose(const struct rec_block_info b[60], bool force, uint32_t *delete_number)`:
  the block index, or -ENOSPC, following Global Constraints. It sets `*delete_number` when a whole
  recording must be deleted first.
- `uint32_t rec_blocks_free(const struct rec_block_info b[60])`: free + reusable.
- `uint32_t rec_blocks_next_number(...)`.
- `bool rec_blocks_addr(const struct rec_summary *r, uint32_t data_offset, uint32_t *flash_addr, uint32_t *contiguous)`:
  the logical data offset mapped to a flash address, and how many bytes follow before the block
  ends.
- The still detector: `struct rec_still`, `rec_still_reset`,
  `bool rec_still_feed(struct rec_still *s, const float a[3], const float g[3], uint16_t rate_hz, uint16_t minutes)`,
  returning true once still for `minutes`.
- Line formatters for `rec item`, `rec list end`, and the `free` suffix.

- [ ] Write the tests first:
  - header round trips, and the v1 header still decodes;
  - recordings from header sets: scattered blocks, a missing part, a cut-off last part, a v1
    recording;
  - choosing a block: free first, then the oldest downloaded as a whole, never undownloaded
    unless forced;
  - numbering, including deleted headers;
  - address mapping across a block edge;
  - exact line strings;
  - still detector: still for N min → true; one movement resets the count; 0 = never.

  Watch them fail.
- [ ] Implement.
- [ ] Run `code/scripts/build.sh`: tests pass, 0 warnings.
- [ ] Commit: "rec: v2 block headers, recordings from blocks, still detector (logic)".

### Task 2: Firmware recorder and shell

**Files:** `src/rec.{c,h}`, `src/rec_shell.c`, and whatever calls `rec_read`/`rec_scan`/
`rec_erase` (`swim_run.c`, the BLE download path). Add a `Kconfig` entry for still-stop.

**Interfaces, consumed:** Task 1's functions.

**Produced** (rec.h):
- `rec_start(rate, force)`: picks a block per Global Constraints.
- `rec_list(...)`.
- `rec_read_n(number, offset, buf, len)`, which marks every part downloaded at the end.
- `rec_scan` on the newest recording.
- `rec_erase_n(number)` and `rec_erase_all()`.
- `rec_get_status` for the newest recording, plus `free_blocks`.

The shell lines are in Global Constraints.

- [ ] Write host tests first for any new pure helper; the rest is checked on the board in Task 6.
- [ ] Writer join:
  - when the data offset is within a few seconds of the block's end, choose the next block and
    erase its first sector ahead of time (builder's call how far ahead, at most 4 KB of erase at
    a time per writer pass);
  - at the edge, split the ring write;
  - finish the old part's header (samples, CRC), then write the new block's start bytes with
    part + 1.
  - No block free or reusable: stop and save as when full.
- [ ] Still-stop: feed the detector in the sampler thread. When it trips, request a stop (as a
  full partition does) and print `rec: stopped, still for <min> min`.
- [ ] Power-cut recovery per block, the v1 upgrade path, and the lock order unchanged. Document
  any new lock in rec.c's header.
- [ ] Run `code/scripts/build.sh`: tests pass, 0 warnings, RAM ≤ 176 KiB.
- [ ] Commit: "rec: several recordings in 256 KB blocks, rec list/read/erase by number, still-stop".

### Task 3: Page — recording list

**Files:**
- `js/protocol.js`: parse `rec item`, `rec list end` and the `free` field.
- `js/board.js`: the card's recording area becomes a list.
- `style.css`.
- `test/protocol-cases.json`: new section `recList`, extend the `rec info` cases with `free`.
- Tests and `README.md`.

- [ ] Write the shared cases and page tests first, and watch them fail.
- [ ] The list, newest first:
  - number, length, rate, downloaded;
  - Download CSV (`rec read <n> …`, file name `<board>_<label>_r<n>_<time>.csv`) and Delete
    (asks first; `rec erase <n>`) on each row;
  - "Room for about <h m>" = free blocks × 21,840 samples at the board's rate;
  - "Storage full: download or delete a recording to record";
  - the start-force prompt names the recording it will delete;
  - Start all says "storage full" instead of "not downloaded".
  - Refresh after start, stop, download and delete.
- [ ] Older firmware without `rec list` (`command not found`): keep today's single-recording area.
- [ ] `npm test` passes. Take a screenshot of the card with 3 recordings from a fixture, light and
  dark.
- [ ] Commit: "page: recording list with download and delete per recording".

### Task 4: App — recording list

**Files:** `rec/Protocol.kt`, `rec/BoardSession.kt`, `rec/CardText.kt`, `ui/BoardCard.kt`, `rec/StartAll.kt`, tests.

- [ ] Write tests first against the shared cases.
- [ ] The same list on each board card without Download: room left, storage full, Delete asks
  first, and the force prompt names the recording. Older firmware keeps today's card.
- [ ] Gradle passes.
- [ ] Commit: "app: recording list with delete per recording".

### Task 5: Download script

**Files:** `code/scripts/rec_download.py` and its tests if any.

- [ ] Add `--recording N` (default: newest) and `--all` (one file per recording:
  `<output stem>_r<n><ext>`), over serial and BLE.
- [ ] Commit: "scripts: rec_download picks a recording or downloads all".

### Task 6: On the board, and Ryan's check

- [ ] Update XIAO-7D74 over BLE. Its old v1 recording shows as recording 0.
- [ ] Record three times; record one longer than 3.5 min (a join); check the samples are
  continuous at the join (no gap in the downloaded CSV).
- [ ] Delete the middle recording, then record into the gap.
- [ ] Simulate a power cut mid-recording with a cold reboot (`kernel reboot cold`) during the second part.
- [ ] Still-stop: shorten it with a temporary build option to 1 min, or leave the board on the
  table for 10 min.
- [ ] Download over BLE with the page and the script, and check they match.
