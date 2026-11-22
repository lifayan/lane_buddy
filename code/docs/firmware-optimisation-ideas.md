# Firmware optimisation ideas (reminder)

Written 2026-11-22 while designing the motion recorder (`2026-11-22-motion-recorder-design.md`).
Status column: what happened to each idea.

## 1. Faster downloads

| Idea | Expected gain | Cost | Status |
|---|---|---|---|
| BLE link tuning: 2M PHY, data length extension (251-byte packets), MTU 247, short connection interval (7.5–15 ms) | 2–4× | Config only; the gain depends on what the Mac or phone accepts, so measure | In the recorder design (approved 2026-11-22) |
| Send `rec data` lines straight to NUS instead of through the shell's print path | 10–30% more | Small special case in the firmware | In the recorder design (approved 2026-11-22) |
| Separate binary GATT service for bulk transfer (approach B in the recorder design) | 3–5× over the text shell | More firmware, a second link to test | Later, for SWIM's 8 MB flash |

## 2. Longer recordings

| Idea | Expected gain | Cost | Status |
|---|---|---|---|
| Use more RRAM: no MCUboot, so shrink the code partition (712 KB, 166 KB used) to 256 KB and give the rest to recordings | 712 KB → about 1.2 MB, about 16 min at 104 Hz | A custom partition layout for the XIAO; must be revisited if MCUboot or DFU is ever added | In the recorder design (approved 2026-11-22) |
| Optional 52 Hz rate | 2× time | Blurs fast movement | In the recorder design (`rec start 52`) |
| Compression: delta between neighbouring samples, then variable-length integers | About 2× time and 2× faster download | More complex; a recording cut short by a reset is harder to recover | Later, for SWIM |

## 3. Reliability and battery

| Idea | Expected gain | Cost | Status |
|---|---|---|---|
| Use the LSM6DS3TR-C's FIFO (about 0.3 s of samples) instead of one interrupt per sample | Board wakes about 3×/s instead of 104×/s, which saves power; no samples lost while flash is being written | Zephyr's `st,lsm6dsl` driver has no FIFO support, so it needs direct register access | Later, matters most on SWIM's battery |
