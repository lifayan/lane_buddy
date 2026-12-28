#!/usr/bin/env python3
"""First-pass swim analysis for a recording folder (board CSVs + sync.json [+ labels.csv]).

    swim.py detect <folder>   stroke bouts and stroke type, then wall turns and mid-length stops
    swim.py plot   <folder>   labels.csv drawn over both boards' gyro -> <folder>/labels_overlay.png

<folder>/sync.json names the boards and where they were worn:
    {"pool_m": 50,
     "boards": {"XIAO-F89D": {"file": "recording/....csv", "position": "wrist"},
                "XIAO-7D74": {"file": "recording/....csv", "position": "back of head"}},
     "clips": {"IMG_0941.MOV": {"swimmer": "man", "offset_s": {"XIAO-F89D": 13.98, "XIAO-7D74": 15.99}}}}
board_time = clip_time + offset. The head board's offset to the wrist comes from any clip that lists both.

<folder>/labels.csv columns: clip,clip_s,wrist_s,head_s,swimmer,event,stroke,note
(event = push | touch | stop; stroke = free | back).

Needs numpy, scipy, matplotlib.
"""
import csv
import json
import os
import sys

import numpy as np
from scipy.signal import butter, filtfilt, find_peaks

FS = 104.0


def lowpass(x, fc, fs=FS):
    b, a = butter(2, fc / (fs / 2))
    return filtfilt(b, a, x, axis=0)


def load_csv(path):
    """Board CSV (comment header, then t_s,ax,ay,az,gx,gy,gz) -> array, rate."""
    rate, header = FS, 0
    with open(path) as f:
        for line in f:
            header += 1
            if line.startswith("# rate_hz"):
                rate = float(line.split()[2])
            if not line.startswith("#"):
                break  # the column-name row
    return np.loadtxt(path, delimiter=",", skiprows=header), rate


def load_folder(folder):
    sync = json.load(open(os.path.join(folder, "sync.json")))
    boards = {}
    for name, b in sync["boards"].items():
        role = "head" if "head" in b["position"] else "wrist"
        data, rate = load_csv(os.path.join(folder, b["file"]))
        boards[role] = dict(name=name, data=data, rate=rate)
    head_minus_wrist = 0.0
    if "head" in boards and "wrist" in boards:
        for c in sync.get("clips", {}).values():
            o = c.get("offset_s", {})
            if boards["head"]["name"] in o and boards["wrist"]["name"] in o:
                head_minus_wrist = o[boards["head"]["name"]] - o[boards["wrist"]["name"]]
                break
    labels = []
    lp = os.path.join(folder, "labels.csv")
    if os.path.exists(lp):
        labels = list(csv.DictReader(open(lp)))
    return sync, boards, head_minus_wrist, labels


def gyro_bias(data, win_s=10.0):
    """Mean gyro over the stillest window (lowest |gyro| std) of the recording."""
    t, g = data[:, 0], data[:, 4:7]
    n = int(win_s * FS)
    mag = np.linalg.norm(g, axis=1)
    best, bias = None, np.zeros(3)
    for i in range(0, len(t) - n, n // 2):
        s = mag[i:i + n].std()
        if best is None or s < best:
            best, bias = s, g[i:i + n].mean(axis=0)
    return bias


def stroke_peaks(wrist):
    """Times of arm-cycle peaks on the wrist board (|gyro| low-passed at 1 Hz)."""
    g = lowpass(np.linalg.norm(wrist[:, 4:7], axis=1), 1.0)
    pk, _ = find_peaks(g, distance=int(1.2 * FS), prominence=0.8, height=2.0)
    return wrist[pk, 0]


def split_bouts(pt, min_cycles=5):
    """Split peak times wherever a gap is > 2.8 s and > 1.5x the neighbouring periods."""
    d = np.diff(pt)
    cuts = []
    for i, g in enumerate(d):
        nb = np.r_[d[max(0, i - 4):i], d[i + 1:i + 5]]
        if len(nb) and g > max(2.8, 1.5 * np.median(nb)):
            cuts.append(i + 1)
    return [b for b in np.split(pt, cuts) if len(b) >= min_cycles]


def find_events(wrist, head, turn_deg=100, stop_s=5.0, rest_s=60.0):
    """Wall turns, mid-length stops and rests, in wrist seconds: list of (end, next, kind, yaw).

    - Swimming: at least 4 arm cycles in 10 s, none more than 4 s apart (loose peaks).
    - A pause is a gap between arm cycles with swimming on both sides. It is a turn when the
      head's heading 5 s after it differs from 5 s before it by more than turn_deg, a rest
      when it lasts rest_s or more, otherwise a stop. Stops use firm peaks only (arm movements
      while standing are weaker), so they must last stop_s.
    - A turn with no pause in the strokes (a quick open turn) is found by scanning the heading
      while swimming: 7..2 s before vs 2..7 s after, more than 120 degrees.
    Tested on 26 and 28 Dec 2026: 21 of 22 filmed wall turns and 3 of 3 mid-length stops. The
    miss was a change from front crawl to backstroke during a rest at the wall.
    """
    g = lowpass(np.linalg.norm(wrist[:, 4:7], axis=1), 1.0)
    loose, _ = find_peaks(g, distance=int(0.9 * FS), prominence=0.8, height=2.0)
    firm, _ = find_peaks(g, distance=int(0.9 * FS), prominence=2.0, height=4.0)
    pl, pf = wrist[loose, 0], wrist[firm, 0]

    def swimming(a, b):
        q = pl[(pl >= a) & (pl <= b)]
        return len(q) >= 4 and np.diff(q).max() < 4.0

    def turn_of(a, b, c, d):
        return ((head.median_yaw(c, d) - head.median_yaw(a, b) + 180) % 360) - 180

    out = []
    for e, n in zip(pl, pl[1:]):
        if n - e < 2.0 or not (swimming(e - 10, e) and swimming(n, n + 10)):
            continue
        dy = turn_of(e - 5, e, n, n + 5)
        if n - e >= rest_s:
            out.append((e, n, "rest", dy))
        elif abs(dy) > turn_deg:
            out.append((e, n, "turn", dy))
    for e, n in zip(pf, pf[1:]):
        if not (stop_s <= n - e < rest_s) or not (swimming(e - 10, e) and swimming(n, n + 10)):
            continue
        if any(a - 2 <= e <= b + 2 or a - 2 <= n <= b + 2 for a, b, *_ in out):
            continue
        dy = turn_of(e - 5, e, n, n + 5)
        out.append((e, n, "turn" if abs(dy) > turn_deg else "stop", dy))
    for t in np.arange(pl[0] + 8, pl[-1] - 8, 0.5):
        if any(a - 10 <= t <= b + 10 for a, b, *_ in out):
            continue
        dy = turn_of(t - 7, t - 2, t + 2, t + 7)
        if abs(dy) > 120 and swimming(t - 10, t - 2) and swimming(t + 2, t + 10):
            out.append((t, t, "turn", dy))
    # one turn often holds several short gaps: merge turns less than 10 s apart, then
    # measure the heading across the whole merged pause
    merged = []
    for e, n, k, dy in sorted(out):
        if merged and k == "turn" and merged[-1][2] == "turn" and e - merged[-1][1] < 10:
            e0 = merged[-1][0]
            merged[-1] = (e0, n, "turn", turn_of(e0 - 5, e0, n, n + 5))
        else:
            merged.append((e, n, k, dy))
    return [(float(e), float(n), k, int(round(dy))) for e, n, k, dy in merged]


class Head:
    """Head board in wrist time: yaw about gravity (bias removed) and breathing-spike level."""

    def __init__(self, data, offset):
        self.t = data[:, 0] - offset
        grav = lowpass(data[:, 1:4], 0.3)
        grav /= np.linalg.norm(grav, axis=1, keepdims=True)
        g = data[:, 4:7] - gyro_bias(data)
        self.yaw = np.cumsum(np.sum(g * grav, axis=1)) / FS * 180 / np.pi
        self.mag = np.linalg.norm(data[:, 4:7], axis=1)

    def median_yaw(self, a, b):
        m = (self.t >= a) & (self.t < b)
        return np.median(self.yaw[m]) if m.any() else np.nan

    def mean_yaw(self, a, b):
        m = (self.t >= a) & (self.t < b)
        return self.yaw[m].mean() if m.any() else np.nan

    def p95(self, a, b):
        m = (self.t >= a) & (self.t < b)
        return np.percentile(self.mag[m], 95) if m.any() else np.nan


def detect(folder):
    sync, boards, hoff, labels = load_folder(folder)
    bouts = split_bouts(stroke_peaks(boards["wrist"]["data"]))
    head = Head(boards["head"]["data"], hoff) if "head" in boards else None
    print(f"head = wrist + {hoff:.2f} s" if head else "no head board")
    print(f"{'start':>7} {'end':>7} {'dur':>4} {'cyc':>4} {'per':>5} {'stroke':6} | {'pause':>6} {'yaw':>5}  call")
    rows = []
    for i, b in enumerate(bouts):
        s, e = b[0], b[-1]
        stroke = "?"
        if head:
            stroke = "free" if head.p95(s, e) > 2.5 else "back"
        line = f"{s:7.1f} {e:7.1f} {e - s:4.0f} {len(b):4d} {np.median(np.diff(b)):5.2f} {stroke:6} | "
        row = dict(start=float(s), end=float(e), cycles=len(b), stroke=stroke)
        if i + 1 < len(bouts):
            n = bouts[i + 1][0]
            row["pause"] = float(n - e)
            if head:
                dy = head.mean_yaw(n, n + 6) - head.mean_yaw(e - 6, e)
                row["yaw"] = int(((dy + 180) % 360) - 180)
                call = "turn" if abs(row["yaw"]) > 90 and row["pause"] < 90 else (
                    "long rest" if row["pause"] >= 90 else "stop")
                line += f"{row['pause']:6.1f} {row['yaw']:+5d}  {call}"
            else:
                line += f"{row['pause']:6.1f}"
        print(line)
        rows.append(row)
    events = []
    if head:
        events = find_events(boards["wrist"]["data"], head)
        print(f"\nturns, stops and rests (wrist time; {sum(k == 'turn' for *_, k, _ in events)} turns):")
        for e, n, k, dy in events:
            print(f"  {e:7.1f} -> {n:7.1f}  {n - e:5.1f} s  yaw {dy:+4d}  {k}")
    if labels and events:
        print("\nlabels vs detected events (wrist time, within 8 s):")
        for l in labels:
            if l["event"] in ("touch", "stop"):
                x = float(l["wrist_s"])
                near = [ev for ev in events if ev[0] - 8 <= x <= ev[1] + 8]
                got = ", ".join(f"{k} yaw {dy:+d}" for *_, k, dy in near) or "nothing found"
                print(f"  {x:8.1f} {l['swimmer']:6} {l['event']:5} {l['stroke']:4} -> {got}")
    out = dict(bouts=rows, events=[dict(end=e, next=n, kind=k, yaw=dy) for e, n, k, dy in events])
    json.dump(out, open(os.path.join(folder, "bouts.json"), "w"), indent=1)
    print(f"\nwrote {os.path.join(folder, 'bouts.json')}")


def plot(folder):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.lines import Line2D
    from matplotlib.patches import Patch

    sync, boards, hoff, labels = load_folder(folder)
    if not labels:
        sys.exit("no labels.csv")
    col = {"free": "#2a78b8", "back": "#e08a1e"}
    evc = {"push": "#2b9348", "touch": "#c1121f", "stop": "#6a040f"}
    swims = []
    for who in dict.fromkeys(l["swimmer"] for l in labels):
        ev = [l for l in labels if l["swimmer"] == who]
        swims.append((who, ev[0]["clip"], ev))
    roles = [r for r in ("wrist", "head") if r in boards]
    fig, axs = plt.subplots(len(swims) * len(roles), 1, figsize=(14, 2.5 * len(swims) * len(roles)),
                            constrained_layout=True, squeeze=False)
    k = 0
    for who, clip, ev in swims:
        for role in roles:
            ax = axs[k, 0]
            k += 1
            d = boards[role]["data"]
            t, g = d[:, 0], lowpass(np.linalg.norm(d[:, 4:7], axis=1), 3.0)
            key = role + "_s"
            xs = [float(e[key]) for e in ev]
            lo, hi = min(xs) - 15, max(xs) + 15
            m = (t >= lo) & (t < hi)
            ax.plot(t[m], g[m], lw=0.8, color="#333")
            for p, q in zip(ev, ev[1:] + [None]):
                x = float(p[key])
                if p["event"] == "push" and q:
                    ax.axvspan(x, float(q[key]), color=col.get(p["stroke"], "#999"), alpha=0.15, lw=0)
                ax.axvline(x, color=evc.get(p["event"], "#000"), lw=1.2)
            ax.set_xlim(lo, hi)
            ax.set_ylabel(f"{role} |gyro| rad/s")
            ax.set_title(f"{who}, {clip}, {role} board ({role} board seconds)", loc="left", fontsize=10)
            ax.grid(alpha=0.25)
    axs[0, 0].legend(handles=[Patch(color=col["free"], alpha=0.3, label="front crawl"),
                              Patch(color=col["back"], alpha=0.3, label="backstroke")] +
                     [Line2D([], [], color=c, label=n) for n, c in
                      (("push off", evc["push"]), ("wall touch", evc["touch"]), ("stop", evc["stop"]))],
                     loc="upper right", fontsize=8, ncol=5)
    out = os.path.join(folder, "labels_overlay.png")
    fig.savefig(out, dpi=90)
    print(f"wrote {out}")


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("detect", "plot"):
        sys.exit(__doc__)
    {"detect": detect, "plot": plot}[sys.argv[1]](sys.argv[2])
