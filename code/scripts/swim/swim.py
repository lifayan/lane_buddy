#!/usr/bin/env python3
"""First-pass swim analysis for a recording folder (board CSVs + sync.json [+ labels.csv]).

    swim.py detect <folder>   stroke bouts and stroke type, then wall turns and mid-length stops
                              (from the head board, and from the wrist board alone), then
                              lengths and sets from the wrist board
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
import math
import os
import sys

import numpy as np
from scipy.signal import butter, filtfilt, find_peaks

FS = 104.0
# backstroke from the wrist alone: the feature is below the threshold (README; one backstroke length so far)
WRIST_BACK_FEATURE = "wrist_stroke_feature"
WRIST_BACK_THRESHOLD = -0.185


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
    miss was a change from freestyle to backstroke during a rest at the wall.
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


def madgwick(acc, gyr, beta=0.03, dt=1 / FS):
    """6-axis Madgwick filter: one quaternion (w, x, y, z), sensor to world, per sample.
    acc in any unit (only its direction is used), gyr in rad/s with the bias removed."""
    q0, q1, q2, q3 = 1.0, 0.0, 0.0, 0.0
    out = np.empty((len(acc), 4))
    for i, ((ax, ay, az), (gx, gy, gz)) in enumerate(zip(acc, gyr)):
        qd0 = 0.5 * (-q1 * gx - q2 * gy - q3 * gz)
        qd1 = 0.5 * (q0 * gx + q2 * gz - q3 * gy)
        qd2 = 0.5 * (q0 * gy - q1 * gz + q3 * gx)
        qd3 = 0.5 * (q0 * gz + q1 * gy - q2 * gx)
        n = math.sqrt(ax * ax + ay * ay + az * az)
        if n > 0:  # gradient step pulling the estimated gravity towards the measured one
            ax, ay, az = ax / n, ay / n, az / n
            s0 = 4 * q0 * q2 * q2 + 2 * q2 * ax + 4 * q0 * q1 * q1 - 2 * q1 * ay
            s1 = (4 * q1 * q3 * q3 - 2 * q3 * ax + 4 * q0 * q0 * q1 - 2 * q0 * ay - 4 * q1
                  + 8 * q1 * q1 * q1 + 8 * q1 * q2 * q2 + 4 * q1 * az)
            s2 = (4 * q0 * q0 * q2 + 2 * q0 * ax + 4 * q2 * q3 * q3 - 2 * q3 * ay - 4 * q2
                  + 8 * q2 * q1 * q1 + 8 * q2 * q2 * q2 + 4 * q2 * az)
            s3 = 4 * q1 * q1 * q3 - 2 * q1 * ax + 4 * q2 * q2 * q3 - 2 * q2 * ay
            sn = math.sqrt(s0 * s0 + s1 * s1 + s2 * s2 + s3 * s3)
            if sn > 0:
                qd0 -= beta * s0 / sn
                qd1 -= beta * s1 / sn
                qd2 -= beta * s2 / sn
                qd3 -= beta * s3 / sn
        q0, q1, q2, q3 = q0 + qd0 * dt, q1 + qd1 * dt, q2 + qd2 * dt, q3 + qd3 * dt
        n = math.sqrt(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3)
        q0, q1, q2, q3 = q0 / n, q1 / n, q2 / n, q3 / n
        out[i] = (q0, q1, q2, q3)
    return out


def twist_deg(qa, qb):
    """Rotation about the world vertical that takes orientation qa to qb, in degrees."""
    w1, x1, y1, z1 = qb
    w2, x2, y2, z2 = qa[0], -qa[1], -qa[2], -qa[3]
    w = w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2
    z = w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2
    if w < 0:
        w, z = -w, -z
    return math.degrees(2 * math.atan2(z, w))


def firm_peaks(g):
    """Sample indices of the firm arm cycles in the 1 Hz low-passed wrist |gyro|.

    Since 2027-01-01 the board (code/firmware/reporting, swim_stream.c) also drops a lone firm
    peak, one with no other loose peak 0.5-4 s away on either side (arm movement at the wall).
    This prototype does not; replay_check.py, not swim.py, is the contract.
    """
    return find_peaks(g, distance=int(0.9 * FS), prominence=2.0, height=4.0)[0]


def wrist_stroke_feature(wrist, a, b):
    """Tilt of the wrist board's face at the stroke peaks in [a, b] (wrist seconds): the median,
    over the firm peaks, of gravity's z share (accel low-passed at 0.3 Hz, z / norm). A mirror
    across the board's x axis (the other arm) leaves it unchanged. NaN without a firm peak.
    Below WRIST_BACK_THRESHOLD is backstroke (26 and 28 Dec 2026, table in the README).
    """
    i = firm_peaks(lowpass(np.linalg.norm(wrist[:, 4:7], axis=1), 1.0))
    i = i[(wrist[i, 0] >= a) & (wrist[i, 0] <= b)]
    if not len(i):
        return float("nan")
    grav = lowpass(wrist[:, 1:4], 0.3)[i]
    return float(np.median(grav[:, 2] / np.linalg.norm(grav, axis=1)))


TURN_REST_S = 15.0  # a wall turn whose pause lasts this long is a rest (a new set)
FIRM_REST_S = 25.0  # firm cycles this far apart are a rest (as in build_lengths)


def pause_kind(gap, dy, firm_gap, around, turn_deg=100, stop_s=5.0, rest_s=60.0,
               turn_rest_s=TURN_REST_S):
    """The kind of a wrist pause, or None: gap = its length (s), dy = the twist (degrees),
    firm_gap = the longest gap between firm cycles inside it, around = how far apart the firm
    cycles either side of it are.

    A rest when it lasts rest_s or more, when the firm cycles around it are FIRM_REST_S or more
    apart, or when it is a turn (more than turn_deg) lasting turn_rest_s or more, like a
    watch's auto rest (filmed wall turns took 1.6 to 9.7 s, wall rests 27.5 and 34 s). Else a
    turn above turn_deg, else a stop when a firm gap is stop_s or more.
    """
    turn = abs(dy) > turn_deg
    if gap >= rest_s or around >= FIRM_REST_S or (turn and gap >= turn_rest_s):
        return "rest"
    if turn:
        return "turn"
    return "stop" if firm_gap >= stop_s else None


def find_events_wrist(wrist, turn_deg=100, stop_s=5.0, rest_s=60.0, k=3, turn_rest_s=TURN_REST_S):
    """Wall turns, stops and rests from the wrist board alone: list of (end, next, kind, yaw).

    The arm swings through a large arc every stroke, so a heading averaged over time means
    nothing. Instead the wrist's full orientation (6-axis Madgwick) is sampled at the same
    point of the stroke, the peak of each firm arm cycle: the last k cycles before a pause
    against the first k after it, as a rotation about the vertical (circular mean). More than
    turn_deg is a turn; pause_kind says when a pause is a rest or a stop instead.
    Tested on 26 and 28 Dec 2026 (rest rule then 60 s only): 21 of 22 filmed wall turns and 2 of
    3 mid-length stops (the head board: 21 and 3). Misses: a change from backstroke to
    freestyle at the wall (a rest of 34 s, a rest by the firm-gap rule now), and a stand-up 7 s
    before a turn, merged into it.
    """
    t = wrist[:, 0]
    q = madgwick(wrist[:, 1:4].tolist(), (wrist[:, 4:7] - gyro_bias(wrist)).tolist())
    g = lowpass(np.linalg.norm(wrist[:, 4:7], axis=1), 1.0)
    il, _ = find_peaks(g, distance=int(0.9 * FS), prominence=0.8, height=2.0)
    jf = firm_peaks(g)
    pl, pf = t[il], t[jf]

    def swimming(a, b):
        p = pl[(pl >= a) & (pl <= b)]
        return len(p) >= 4 and np.diff(p).max() < 4.0

    cand = [(e, n) for e, n in zip(pl, pl[1:]) if n - e >= 2.0 and swimming(e - 10, e) and swimming(n, n + 10)]
    cand += [(e, n) for e, n in zip(pf, pf[1:]) if n - e >= stop_s and swimming(e - 10, e) and swimming(n, n + 10)]
    pauses = []
    for e, n in sorted(cand):  # a turn holds several short gaps; never merge into a long pause
        if pauses and e - pauses[-1][1] < 10 and max(n, pauses[-1][1]) - pauses[-1][0] < 30 and n - e < 30:
            pauses[-1] = (pauses[-1][0], max(n, pauses[-1][1]))
        else:
            pauses.append((e, n))
    out = []
    for e, n in pauses:
        # the pause proper is the longest gap between cycles inside the merged span
        gaps = [(b - a, a, b) for a, b in zip(pl, pl[1:]) if a >= e - 0.01 and b <= n + 0.01]
        gaps += [(b - a, a, b) for a, b in zip(pf, pf[1:]) if a >= e - 0.01 and b <= n + 0.01]
        if gaps:
            _, e, n = max(gaps)
        before, after = jf[pf <= e + 0.01][-k:], jf[pf >= n - 0.01][:k]
        if len(before) < 2 or len(after) < 2:
            continue
        z = np.mean([np.exp(1j * math.radians(twist_deg(q[i], q[j]))) for i in before for j in after])
        dy = math.degrees(np.angle(z))
        firm_gap = max([b - a for a, b in zip(pf, pf[1:]) if a >= e - 0.01 and b <= n + 0.01] or [0])
        around = t[after[0]] - t[before[-1]]
        kind = pause_kind(n - e, dy, firm_gap, around, turn_deg, stop_s, rest_s, turn_rest_s)
        if kind:
            out.append((float(e), float(n), kind, int(round(dy))))
    return out


def merge_close(spans, gap=10):
    """Union of (start, end) spans that overlap or are less than gap seconds apart."""
    out = []
    for e, n in sorted(spans):
        if out and e - out[-1][1] < gap:
            out[-1] = (out[-1][0], max(out[-1][1], n))
        else:
            out.append((e, n))
    return out


def build_lengths(events, firm, pool_m=None):
    """Lengths and sets from the events of find_events_wrist and the firm-peak times.

    Rests are the rest events and every gap of 25 s or more between firm cycles; rests that
    overlap or are less than 10 s apart are one. A turn or stop whose [end, next] overlaps a
    rest is part of it: the rest widens to cover it (and may then reach further events). The
    turns left over, less than 10 s apart, are one turn; a turn never merges into a rest.
    Boundaries are these turns and rests, at the event times; cycles count the firm peaks from
    one boundary's next to the following boundary's end (+-0.01 s). A length is full when both
    boundaries are turns (so never next to a rest), and is dropped if it holds no firm cycle.
    A rest starts a new set. Partial metres come from the full lengths' cycles per metre.
    Returns dicts: set, start, end, cycles, full, stops, metres (None if unknown).
    """
    firm = np.asarray(firm, dtype=float)
    if not len(firm):
        return []
    rests = [(e, n) for e, n, k, _ in events if k == "rest"]
    rests += [(a, b) for a, b in zip(firm, firm[1:]) if b - a >= 25]
    rests = merge_close(rests)
    loose = [(e, n, k) for e, n, k, _ in events if k in ("turn", "stop")]
    while True:  # until no rest reaches another turn or stop
        inside = [x for x in loose if any(x[0] <= n and x[1] >= e for e, n in rests)]
        if not inside:
            break
        loose = [x for x in loose if x not in inside]
        rests = merge_close(rests + [(e, n) for e, n, _ in inside])
    turns = merge_close([(e, n) for e, n, k in loose if k == "turn"])
    bounds = sorted([(e, n, "turn") for e, n in turns] + [(e, n, "rest") for e, n in rests])
    bounds = [(firm[0], firm[0], "start")] + bounds + [(firm[-1], firm[-1], "end")]

    out, sets, rested = [], 1, False
    for (_, a, k0), (b, _, k1) in zip(bounds, bounds[1:]):
        rested |= k0 == "rest"
        cycles = int(((firm >= a - 0.01) & (firm <= b + 0.01)).sum())
        if not cycles:
            continue
        if rested and out:
            sets += 1
        rested = False
        stops = sum(k == "stop" and a < e and n < b for e, n, k, _ in events)
        out.append(dict(set=sets, start=float(a), end=float(b), cycles=cycles,
                        full=k0 == "turn" and k1 == "turn", stops=stops, metres=None))

    if pool_m is not None:
        full = [l["cycles"] for l in out if l["full"]]
        for l in out:
            if l["full"]:
                l["metres"] = pool_m
            elif full:
                # round() takes halves to even: a C port must use rint/lrint, not round/lround
                l["metres"] = round(l["cycles"] * pool_m * len(full) / sum(full))
    return out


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
    wevents = find_events_wrist(boards["wrist"]["data"])
    print(f"\nturns, stops and rests from the wrist alone ({sum(k == 'turn' for *_, k, _ in wevents)} turns):")
    for e, n, k, dy in wevents:
        print(f"  {e:7.1f} -> {n:7.1f}  {n - e:5.1f} s  yaw {dy:+4d}  {k}")
    w = boards["wrist"]["data"]
    firm = w[firm_peaks(lowpass(np.linalg.norm(w[:, 4:7], axis=1), 1.0)), 0]
    print("\nlengths from the wrist alone:")
    print(f"{'set':>3} {'start':>7} {'end':>7} {'time':>5} {'cyc':>4} {'kind':4} {'stops':>5} {'m':>4}")
    for l in build_lengths(wevents, firm, sync.get("pool_m")):
        m = "-" if l["metres"] is None else l["metres"]
        print(f"{l['set']:3d} {l['start']:7.1f} {l['end']:7.1f} {l['end'] - l['start']:5.1f} {l['cycles']:4d} "
              f"{'full' if l['full'] else 'part':4} {l['stops']:5d} {m:>4}")
    if labels:
        print("\nlabels vs detected events (wrist time, within 8 s): head | wrist alone")
        near = lambda evs, x: ", ".join(f"{k} {dy:+d}" for e, n, k, dy in evs if e - 8 <= x <= n + 8) or "-"
        for l in labels:
            if l["event"] in ("touch", "stop"):
                x = float(l["wrist_s"])
                print(f"  {x:8.1f} {l['swimmer']:6} {l['event']:5} {l['stroke']:4} -> {near(events, x):24} | {near(wevents, x)}")
    asdict = lambda evs: [dict(end=e, next=n, kind=k, yaw=dy) for e, n, k, dy in evs]
    out = dict(bouts=rows, events=asdict(events), events_wrist=asdict(wevents))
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
    axs[0, 0].legend(handles=[Patch(color=col["free"], alpha=0.3, label="freestyle"),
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
