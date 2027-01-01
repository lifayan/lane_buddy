# Bring-up firmware (XIAO nRF54L15)

Build and host tests: `code/scripts/build.sh`.

## Motion recorder shell (`rec`)

The board keeps several recordings in 60 blocks of 256 KB (`src/rec.c`, `src/logic/rec_blocks.h`).
Every reply is one line, the same over serial and BLE.

| Command | Reply |
|---|---|
| `rec` / `rec info` | The running or newest recording, then `, free <n> of 60 blocks` |
| `rec list` | `rec item <number>: <state>, <samples> samples, <rate> Hz, <s> s, downloaded yes\|no, blocks <count>` per recording, oldest first, then `rec list end <count>, free <n> of 60 blocks` |
| `rec start [104\|52] [force]` | `rec: recording, <rate> Hz`, or `rec: error, storage full (rec start force)`. `force` takes the oldest downloaded recording, else the oldest, and so again at each join of the recording it starts (never itself) |
| `rec stop` | The status line |
| `rec read [<number>] <offset> <len>` | `rec data ...` lines, then `rec end <offset> <len>`. No number: the newest. Busy while recording. Reading to the end marks the recording downloaded |
| `rec erase [<number>\|all]` | The status line. No number: the newest. A recording can be deleted while another records, but not the running one, and `rec erase all` is refused while recording (`rec: error, busy: recording`) |
| `rec live <from>` | The newest samples while recording |

Errors: `rec: error, no recording <n>`, `rec: error, busy: recording`.

A recording stops by itself when storage is full (at the end of its last block) or after the
board has lain still for `CONFIG_BRINGUP_REC_STILL_STOP_MIN` minutes (default 10, 0 = never):
`rec: stopped, still for <min> min`.
