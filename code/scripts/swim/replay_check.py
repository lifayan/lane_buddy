#!/usr/bin/env python3
"""The acceptance contract of the on-board swim analysis: replays the filmed swims through the C
library (code/firmware/reporting, via tools/swim_replay.c) and checks what it finds against the
video labels.

    replay_check.py [--records <dir>]     default: <main checkout>/records/records

Builds the replay tool with cc, runs every recording at 104 Hz and again at 52 Hz (every second
row), prints a table per recording and the contract side by side for both rates, then
CONTRACT PASS or CONTRACT FAIL: <reasons> (exit code 1).

Each board's recordings run in date order, each seeded with the previous one's final gyro bias,
as the board stores it (F89D: 20 Dec from 0, 26 Dec, 28 Dec, 1 Jan; 7D74: 26 Dec from 0, 28 Dec,
1 Jan).

What blocks (wrist only, freestyle only for now; both rates):
  - position: `wrist` on every wrist recording (20, 26, 28 Dec, 28 Dec mirrored and 1 Jan);
  - short lengths: the 28 Dec wrist small-pool part cut from 1640, 1665 and 1690 s to 1850 s
    (cuts made in a temp dir, seeded like 28 Dec) settles `wrist` whatever the 10 s block grid;
  - touches: a labelled touch is found when a final wrist turn or rest has it in
    [end - 8, next + 8]: at least 21 of the 22 on 26 + 28 Dec;
  - stops: a labelled mid-length stop is found likewise by a final stop: at least 2 of 3;
  - mirror: 28 Dec mirrored gives the same wrist events (kinds equal, times within 0.1 s);
  - full lengths: each of the 8 labelled 28 Dec big-pool full lengths has a full wrist length
    starting within 3 s of the push, ending within 3 s of the next touch, with cycles within 2 of
    swim.py's firm peaks between them;
  - stroke: every labelled freestyle push -> touch on 26 and 28 Dec is `freestyle` in the wrist
    length that overlaps it most;
  - 1 Jan (two swimmers, 50 m pool; the labels' `swimmer` column): touches found as above, at least
    7 of the man's 8; at least 4 of his 5 labelled full lengths have a full wrist length starting
    within 3 s of the push and ending within 3 s of his next touch (cycles printed, not checked).
    No full wrist length ends at any of his 4 labelled stops, or starts at his 3 resumes after
    one (within 3 s).
    The woman's touches (6 of 7) and full lengths (5 of 5) are printed only, for now. 1 Jan labels
    never enter the 26/28 Dec counts.
Printed only: the head board (position, touches >= 20 of 22, stops 3 of 3, its lengths, stroke
type), wrist backstroke, the 1 Jan stops and
stroke types, the 1 Jan head board, the set numbers, and how long after the next push a turn became final.

Needs numpy and scipy (swim.py).
"""
import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
from glob import glob

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import swim  # noqa: E402

LIB = os.path.normpath(os.path.join(HERE, "..", "..", "firmware", "reporting"))
WIN = 8.0            # a label is found within [end - WIN, next + WIN] of an event
LEN_TOL_S = 3.0      # full lengths: start and end within this of the labels
LEN_TOL_CYC = 2      # and cycles within this of swim.py's firm peaks
MIRROR_TOL_S = 0.1
RATES = (104, 52)
SMALL_POOL_CUTS = (1640.0, 1665.0, 1690.0)  # 28 Dec wrist, small pool: start offsets (CSV t_s)
SMALL_POOL_END = 1850.0
JAN1 = "01012027"
# swimmer: (found at least, labelled, blocks). The woman is printed only (Ryan, 2027-01-01): her
# wall rests with arm movement and weak first strokes need more swims before tuning, not one fit.
JAN1_TOUCHES = {"man": (7, 8, True), "woman": (6, 7, False)}
# swimmer: (full at least, labelled, blocks). Man 4 of 5: his 937.2 length ends on the turn's arm
# movement 3.7 s after his last stroke (tolerance 3 s), the library's usual end for his lengths.
JAN1_FULL = {"man": (4, 5, True), "woman": (5, 5, False)}


def default_records():
    """records/records of the main checkout (a worktree has none of its own)."""
    try:
        common = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"],
                                cwd=HERE, capture_output=True, text=True, check=True).stdout.strip()
        main = os.path.dirname(common)
        if os.path.isdir(os.path.join(main, "records", "records")):
            return os.path.join(main, "records", "records")
    except (OSError, subprocess.CalledProcessError):
        pass
    return os.path.normpath(os.path.join(HERE, "..", "..", "..", "records", "records"))


def build(out_dir):
    exe = os.path.join(out_dir, "swim_replay")
    cmd = ["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", os.path.join(LIB, "src"),
           os.path.join(LIB, "tools", "swim_replay.c")] + sorted(glob(os.path.join(LIB, "src", "*.c")))
    cmd += ["-lm", "-o", exe]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.stdout.write(r.stdout + r.stderr)
        return None
    return exe


def replay(exe, csv, rate, mirror=False, bias=(0.0, 0.0, 0.0)):
    cmd = [exe, "--rate", str(rate), "--bias", ",".join(f"{b:.6f}" for b in bias)]
    if mirror:
        cmd.append("--mirror")
    out = subprocess.run(cmd + [csv], capture_output=True, text=True, check=True).stdout
    res = dict(events=[], lengths=[], report=[])
    for line in out.splitlines():
        o = json.loads(line)
        if "event" in o:
            res["events"].append(o)
        elif "length" in o:
            res["lengths"].append(o)
        elif "report" in o:
            res["report"].append(o["report"])
        else:
            res.update(o)
    return res


def cut_csv(src, a, b, out_dir):
    """A copy of the board CSV src with only the rows a <= t_s < b, in out_dir; its header's
    samples and duration_s keep the real rate."""
    head, rows = [], []
    with open(src) as f:
        for line in f:
            if line.startswith("#") or line.startswith("t_s"):
                head.append(line)
                continue
            t = float(line[:line.index(",")])
            if t >= b:
                break
            if t >= a:
                rows.append(line)
    meta = dict(l[2:].split(None, 1) for l in head if l.startswith("# "))
    per = float(meta["duration_s"]) / float(meta["samples"])
    out = []
    for l in head:
        if l.startswith("# samples "):
            l = f"# samples {len(rows)}\n"
        elif l.startswith("# duration_s "):
            l = f"# duration_s {len(rows) * per:.4f}\n"
        out.append(l)
    path = os.path.join(out_dir, f"cut_{a:.0f}_{b:.0f}.csv")
    with open(path, "w") as f:
        f.writelines(out + rows)
    return path


def shift(res, dt):
    """The events and lengths of res with every time moved by -dt (head clock -> wrist clock)."""
    ev = [dict(e, end=e["end"] - dt, next=e["next"] - dt, final_at=e["final_at"] - dt)
          for e in res["events"]]
    ln = [dict(l, start=l["start"] - dt, end=l["end"] - dt, final_at=l["final_at"] - dt)
          for l in res["lengths"]]
    return ev, ln


# ---- labels ----

def label_sets(labels):
    """Touches, mid-length stops, push -> touch spans (with stroke), and the big-pool full
    lengths (push, next touch, note), in wrist seconds."""
    lab = sorted(labels, key=lambda l: float(l["wrist_s"]))
    touches = [float(l["wrist_s"]) for l in lab if l["event"] == "touch"]
    stops = [float(l["wrist_s"]) for l in lab if l["event"] == "stop" and "mid-length stop" in l["note"]]
    pushes = [l for l in lab if l["event"] == "push"]
    spans = [(float(a["wrist_s"]), float(b["wrist_s"]), a["stroke"])
             for a, b in zip(lab, lab[1:]) if a["event"] == "push" and b["event"] == "touch"
             and a["swimmer"] == b["swimmer"]]
    full = []
    for p in pushes:
        if "big pool" in p["note"] and "(full" in p["note"]:
            t = float(p["wrist_s"])
            nxt = [x for x in touches if x > t]
            m = re.search(r"set (\d+)", p["note"])
            full.append((t, nxt[0] if nxt else None, int(m.group(1)) if m else None))
    push_t = [float(p["wrist_s"]) for p in pushes]
    return touches, stops, spans, full, push_t


def covered(t, events, kinds):
    return [e for e in events if e["event"] in kinds and e["end"] - WIN <= t <= e["next"] + WIN]


def overlap(a, b, c, d):
    return max(0.0, min(b, d) - max(a, c))


def best_length(lengths, a, b):
    best = max(lengths, key=lambda l: overlap(l["start"], l["end"], a, b), default=None)
    return best if best and overlap(best["start"], best["end"], a, b) > 0 else None


STROKE = {"free": "freestyle", "back": "backstroke"}


# ---- the run ----

def recordings(root):
    """(key, csv, role, folder or None, mirror, seed key) in the order they must run."""
    def board_csv(folder, role):
        sync = json.load(open(os.path.join(root, folder, "sync.json")))
        for b in sync["boards"].values():
            if ("head" in b["position"]) == (role == "head"):
                return os.path.join(root, folder, b["file"])
        raise FileNotFoundError(f"{folder}: no {role} board")

    d20 = sorted(glob(os.path.join(root, "20_dec", "XIAO-F89D_*.csv")))
    return [
        ("20 Dec wrist", d20[0], "wrist", None, False, None),
        ("26 Dec wrist", board_csv("26_dec_video", "wrist"), "wrist", "26_dec_video", False, "20 Dec wrist"),
        ("28 Dec wrist", board_csv("28_dec", "wrist"), "wrist", "28_dec", False, "26 Dec wrist"),
        ("28 Dec wrist mirrored", board_csv("28_dec", "wrist"), "wrist", "28_dec", True, "26 Dec wrist"),
        ("1 Jan wrist", board_csv(JAN1, "wrist"), "wrist", JAN1, False, "28 Dec wrist"),
        ("26 Dec head", board_csv("26_dec_video", "head"), "head", "26_dec_video", False, None),
        ("28 Dec head", board_csv("28_dec", "head"), "head", "28_dec", False, "26 Dec head"),
        ("1 Jan head", board_csv(JAN1, "head"), "head", JAN1, False, "28 Dec head"),
    ]


def run_rate(exe, recs, rate, cuts):
    out = {}
    for key, csv, role, folder, mirror, seed in recs:
        bias = out[seed]["bias"] if seed else (0.0, 0.0, 0.0)
        out[key] = replay(exe, csv, rate, mirror, bias)
    seed = out["26 Dec wrist"]["bias"]  # as 28 Dec wrist
    out["cuts"] = {a: replay(exe, path, rate, False, seed)["position"] for a, path in cuts.items()}
    return out


def evaluate(res, recs, folders):
    """The checks of one rate: {name: (passed, text, blocks)} plus the latencies and set lines."""
    checks, notes = {}, []

    def check(name, ok, text, blocks):
        checks[name] = (bool(ok), text, blocks)

    # position
    for key, _, role, *_ in recs:
        pos = res[key]["position"]
        if role == "wrist":
            check(f"position {key}", pos == "wrist", pos, True)
        else:
            check(f"position {key}", pos == "head", pos, False)
    for a, pos in res["cuts"].items():
        check(f"position 28 Dec small pool {a:.0f}-{SMALL_POOL_END:.0f} s", pos == "wrist", pos, True)

    for role in ("wrist", "head"):
        blocks = role == "wrist"
        n_touch = n_touch_ok = n_stop = n_stop_ok = 0
        len_ok, len_txt, free_bad, free_n, back_txt = [], [], [], 0, []
        latency, sets = [], []
        for day, folder in (("26 Dec", "26_dec_video"), ("28 Dec", "28_dec")):
            _, boards, hoff, labels = folders[folder]
            r = res[f"{day} {role}"]
            ev, ln = shift(r, hoff if role == "head" else 0.0)
            ev = [e for e in ev if e["method"] == role]
            ln = [l for l in ln if l["method"] == role]
            touches, stops, spans, full, push_t = label_sets(labels)
            for t in touches:
                n_touch += 1
                hit = covered(t, ev, ("turn", "rest"))
                n_touch_ok += bool(hit)
                if hit and role == "wrist":
                    nxt = [p for p in push_t if p > t]
                    if nxt:
                        latency.append(hit[0]["final_at"] - nxt[0])
                if not hit:
                    notes.append(f"{role}: touch at {t:.1f} ({day}) not found")
            for t in stops:
                n_stop += 1
                ok = bool(covered(t, ev, ("stop",)))
                n_stop_ok += ok
                if not ok:
                    notes.append(f"{role}: mid-length stop at {t:.1f} ({day}) not found")
            w = boards["wrist"]["data"]
            firm = w[swim.firm_peaks(swim.lowpass(np.linalg.norm(w[:, 4:7], axis=1), 1.0)), 0]
            for push, touch, lset in full:
                want = int(((firm >= push - 0.5) & (firm <= touch + 0.5)).sum())
                cand = [l for l in ln if l["full"] and abs(l["start"] - push) <= LEN_TOL_S
                        and abs(l["end"] - touch) <= LEN_TOL_S]
                good = [l for l in cand if abs(l["cycles"] - want) <= LEN_TOL_CYC]
                len_ok.append(bool(good))
                l = (good or cand or [best_length(ln, push, touch)])[0]
                got = "-" if l is None else (f"{l['start']:.1f}->{l['end']:.1f} {l['cycles']} cyc "
                                             f"{'full' if l['full'] else 'part'}")
                len_txt.append(f"{push:7.1f}->{touch:7.1f} {want:2d} cyc | {got}"
                               f"{'' if good else '  MISS'}")
                if l is not None:
                    sets.append(f"label set {lset} at {push:.1f}: detected set {l['set']}")
            for a, b, stroke in spans:
                l = best_length(ln, a, b)
                got = l["stroke"] if l else "-"
                if stroke == "free":
                    free_n += 1
                    if got != "freestyle":
                        free_bad.append(f"{a:.1f}->{b:.1f} ({day}): {got}")
                else:
                    back_txt.append(f"{a:.1f}->{b:.1f} ({day}) {STROKE.get(stroke, stroke)}: {got}")
        need_t, need_s = (21, 2) if role == "wrist" else (20, 3)
        check(f"{role} touches", n_touch_ok >= need_t and n_touch == 22,
              f"{n_touch_ok}/{n_touch} (>= {need_t})", blocks)
        check(f"{role} mid-length stops", n_stop_ok >= need_s and n_stop == 3,
              f"{n_stop_ok}/{n_stop} (>= {need_s})", blocks)
        check(f"{role} 28 Dec full lengths", all(len_ok) and len(len_ok) == 8,
              f"{sum(len_ok)}/{len(len_ok)}", blocks)
        check(f"{role} freestyle stroke", not free_bad,
              f"{free_n - len(free_bad)}/{free_n}" + (f" wrong: {'; '.join(free_bad)}" if free_bad else ""),
              blocks)
        back_ok = sum(t.endswith(": backstroke") for t in back_txt)
        check(f"{role} backstroke stroke", back_ok == len(back_txt), f"{back_ok}/{len(back_txt)}", False)
        notes += [f"{role} backstroke {t}" for t in back_txt]
        notes += [f"{role} full length {t}" for t in len_txt]
        notes += [f"{role} {s}" for s in sets]
        if role == "wrist":
            lat = (f"{statistics.median(latency):.1f} s median, {max(latency):.1f} s max over "
                   f"{len(latency)} turns" if latency else "no turns")
            notes.append(f"latency (final_at - next labelled push, wrist turns): {lat}")

    # 1 Jan: two swimmers, checked per swimmer
    _, boards, hoff, labels = folders[JAN1]
    lab = sorted(labels, key=lambda l: float(l["wrist_s"]))
    w = boards["wrist"]["data"]
    firm = w[swim.firm_peaks(swim.lowpass(np.linalg.norm(w[:, 4:7], axis=1), 1.0)), 0]
    for role in ("wrist", "head"):
        blocks = role == "wrist"
        r = res[f"1 Jan {role}"]
        ev, ln = shift(r, hoff if role == "head" else 0.0)
        ev = [e for e in ev if e["method"] == role]
        ln = [l for l in ln if l["method"] == role]
        for who, (need, n_lab, who_blocks) in JAN1_TOUCHES.items():
            touches = [float(l["wrist_s"]) for l in lab if l["swimmer"] == who and l["event"] == "touch"]
            found = [t for t in touches if covered(t, ev, ("turn", "rest"))]
            notes += [f"{role} 1 Jan: {who} touch at {t:.1f} not found" for t in touches if t not in found]
            check(f"{role} 1 Jan touches ({who})", len(found) >= need and len(touches) == n_lab,
                  f"{len(found)}/{len(touches)} (>= {need})", blocks and who_blocks)
        for l in lab:
            if l["event"] == "stop":
                t = float(l["wrist_s"])
                hit = covered(t, ev, ("stop", "rest"))
                got = f"{hit[0]['event']} {hit[0]['end']:.1f}->{hit[0]['next']:.1f}" if hit else "not found"
                notes.append(f"{role} 1 Jan: {l['swimmer']} stop at {t:.1f}: {got}")
        len_ok = {who: [] for who in JAN1_FULL}
        for i, p in enumerate(lab):
            if not (p["event"] == "push" and "big pool" in p["note"] and "(full" in p["note"]):
                continue
            push = float(p["wrist_s"])
            nxt = [float(q["wrist_s"]) for q in lab[i + 1:] if q["swimmer"] == p["swimmer"]
                   and q["event"] == "touch"]
            touch = nxt[0] if nxt else float("inf")
            want = int(((firm >= push - 0.5) & (firm <= touch + 0.5)).sum())
            good = [x for x in ln if x["full"] and abs(x["start"] - push) <= LEN_TOL_S
                    and abs(x["end"] - touch) <= LEN_TOL_S]
            len_ok[p["swimmer"]].append(bool(good))
            x = (good or [best_length(ln, push, touch)])[0]
            got = "-" if x is None else (f"{x['start']:.1f}->{x['end']:.1f} {x['cycles']} cyc "
                                         f"{'full' if x['full'] else 'part'} {x['stroke']}")
            notes.append(f"{role} 1 Jan full length ({p['swimmer']}, {STROKE.get(p['stroke'], p['stroke'])}) "
                         f"{push:7.1f}->{touch:7.1f} {want:2d} firm cyc | {got}{'' if good else '  MISS'}")
        for who, (need, n_lab, who_blocks) in JAN1_FULL.items():
            ok = len_ok[who]
            check(f"{role} 1 Jan full lengths ({who})", sum(ok) >= need and len(ok) == n_lab,
                  f"{sum(ok)}/{len(ok)} (>= {need})", blocks and who_blocks)
        # No full length may end at a labelled stop of the man's, or start where he resumes after
        # one: a mid-pool or side-wall stop is never a wall. A stop inside a full length (he stood,
        # then swam on to the wall) is fine. The real-data pin on false fulls for the blocking swimmer.
        man = [l for l in lab if l["swimmer"] == "man"]
        stops = [float(l["wrist_s"]) for l in man if l["event"] == "stop"]
        resumes = [float(man[i + 1]["wrist_s"]) for i, l in enumerate(man[:-1])
                   if l["event"] == "stop" and man[i + 1]["event"] == "push"]
        fulls = [x for x in ln if x["full"]]
        bad = [f"end {t:.1f}" for t in stops if any(abs(x["end"] - t) <= LEN_TOL_S for x in fulls)]
        bad += [f"start {t:.1f}" for t in resumes if any(abs(x["start"] - t) <= LEN_TOL_S for x in fulls)]
        notes += [f"{role} 1 Jan: a full length at the man's stop ({b})" for b in bad]
        check(f"{role} 1 Jan no full at stops (man)", not bad and len(stops) == 4 and len(resumes) == 3,
              f"{len(stops) + len(resumes) - len(bad)}/{len(stops) + len(resumes)} clear", blocks)

    # mirror
    a = [e for e in res["28 Dec wrist"]["events"] if e["method"] == "wrist"]
    b = [e for e in res["28 Dec wrist mirrored"]["events"] if e["method"] == "wrist"]
    same = len(a) == len(b) and all(x["event"] == y["event"] and abs(x["end"] - y["end"]) <= MIRROR_TOL_S
                                    and abs(x["next"] - y["next"]) <= MIRROR_TOL_S for x, y in zip(a, b))
    check("wrist mirror = unmirrored (28 Dec)", same, f"{len(b)} vs {len(a)} events", True)
    return checks, notes


def summary_line(r, method):
    ev = [e for e in r["events"] if e["method"] == method]
    ln = [l for l in r["lengths"] if l["method"] == method]
    kinds = {k: sum(e["event"] == k for e in ev) for k in ("turn", "stop", "rest")}
    return (f"{kinds['turn']:3d} turns {kinds['stop']:3d} stops {kinds['rest']:3d} rests "
            f"{len(ln):3d} lengths {sum(l['full'] for l in ln):3d} full"
            f"{' TRUNCATED' if r['truncated'][method] else ''}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--records", default=default_records())
    args = ap.parse_args()

    tmp = tempfile.mkdtemp(prefix="swim_replay_")
    try:
        exe = build(tmp)
        if not exe:
            print("CONTRACT FAIL: build error")
            return 1
        try:
            recs = recordings(args.records)
        except (OSError, IndexError) as e:
            print(f"CONTRACT FAIL: recordings not found under {args.records}: {e}")
            return 1
        folders = {f: swim.load_folder(os.path.join(args.records, f)) for f in ("26_dec_video", "28_dec", JAN1)}
        wrist28 = next(r[1] for r in recs if r[0] == "28 Dec wrist")
        cuts = {a: cut_csv(wrist28, a, SMALL_POOL_END, tmp) for a in SMALL_POOL_CUTS}
        results = {rate: run_rate(exe, recs, rate, cuts) for rate in RATES}
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    for key, *_ in recs:
        print(f"\n== {key}")
        for rate in RATES:
            r = results[rate][key]
            print(f"  {rate:3d} Hz  position {r['position']:5}  wrist method: {summary_line(r, 'wrist')}")
            print(f"  {'':12s}{'':15s}head method:  {summary_line(r, 'head')}")
            print(f"  {'':12s}bias {', '.join(f'{b:+.4f}' for b in r['bias'])}")

    evals = {rate: evaluate(results[rate], recs, folders) for rate in RATES}
    names = list(evals[RATES[0]][0])
    print(f"\n{'check':40s} {'blocks':6s} " + " ".join(f"{str(r) + ' Hz':34s}" for r in RATES))
    reasons = []
    for name in names:
        cells = []
        for rate in RATES:
            ok, text, blocks = evals[rate][0][name]
            cells.append(f"{'ok  ' if ok else 'FAIL'} {text}"[:34].ljust(34))
            if blocks and not ok:
                reasons.append(f"{name} at {rate} Hz: {text}")
        print(f"{name:40s} {'yes' if evals[RATES[0]][0][name][2] else 'no':6s} " + " ".join(cells))
    for rate in RATES:
        print(f"\n-- notes at {rate} Hz")
        for n in evals[rate][1]:
            print(f"  {n}")
    if reasons:
        print("\nCONTRACT FAIL: " + "; ".join(reasons))
        return 1
    print("\nCONTRACT PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
