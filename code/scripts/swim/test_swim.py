#!/usr/bin/env python3
"""Tests for swim.py: python3 test_swim.py (or python3 -m pytest)."""
import numpy as np

from swim import build_lengths, pause_kind, wrist_stroke_feature


def strokes():
    firm = np.arange(0, 300, 1.4)                     # steady strokes
    firm = firm[(firm < 100) | (firm > 104)]          # a 4 s gap at 100-104 (turn)
    return firm[(firm < 150) | (firm > 190)]          # a 40 s gap (rest, from the 25 s rule)


def test_partial_lengths_sets_and_stops():
    ev = [(99.9, 104.1, "turn", 175), (120.0, 126.0, "stop", 2)]
    L = build_lengths(ev, strokes(), pool_m=50)
    assert [l["full"] for l in L] == [False, False, False]   # start->turn, turn->rest, rest->end
    assert [l["set"] for l in L] == [1, 1, 2]
    assert L[1]["stops"] == 1 and L[0]["stops"] == 0
    assert abs(L[1]["start"] - 104.1) < 0.2
    assert [l["metres"] for l in L] == [None, None, None]    # no full length to scale from


def test_close_turns_are_one_turn():
    # two turns 6 s apart are one turn, although there are strokes between them
    ev = [(99.9, 101.0, "turn", 170), (107.0, 110.0, "turn", 10)]
    after = [l for l in build_lengths(ev, strokes()) if l["start"] > 100]
    assert len(after) == 2
    assert after[0]["start"] == 110.0


def test_turn_close_to_a_rest_is_not_merged_into_it():
    firm = strokes()
    last = firm[firm < 150][-1]                              # the rest starts here
    L = build_lengths([(140.0, 143.0, "turn", 180)], firm)
    assert [(l["start"], l["end"]) for l in L][1] == (143.0, last)   # 5 s long, kept
    assert [l["set"] for l in L] == [1, 1, 2]


def test_full_lengths_and_metres():
    # full lengths: turn -> turn
    ev3 = [(50.0, 53.0, "turn", 170), (99.9, 104.1, "turn", -170)]
    L3 = build_lengths(ev3, strokes(), pool_m=50)
    assert L3[1]["full"] and L3[1]["metres"] == 50
    assert L3[0]["metres"] == round(L3[0]["cycles"] * 50 / L3[1]["cycles"])
    assert all(l["metres"] is None for l in build_lengths(ev3, strokes()))


def test_turn_during_a_long_wall_rest_adds_no_empty_length():
    # the same pause is both a turn event and, being 25 s or more, a rest
    firm = strokes()
    a, b = firm[firm < 150][-1], firm[firm > 190][0]
    L = build_lengths([(a, b, "turn", 180)], firm, pool_m=50)
    assert [l["set"] for l in L] == [1, 2]
    assert all(l["cycles"] > 0 and l["end"] >= l["start"] for l in L)


def test_turn_inside_a_rest_is_part_of_the_rest():
    firm = np.arange(0, 300, 1.4)
    firm = firm[(firm < 150) | (firm > 180)]                 # a 30 s gap
    a, b = firm[firm < 150][-1], firm[firm > 180][0]
    sides = [(50.0, 53.0, "turn", 180), (250.0, 254.0, "turn", 180)]
    # inside the gap, and starting just before / just after it does
    for start in (a + 10, a - 0.02, a + 0.02):
        L = build_lengths(sides + [(start, start + 5, "turn", 180)], firm, pool_m=50)
        assert [l["full"] for l in L] == [False] * 4         # partial on both sides of the rest
        assert [l["set"] for l in L] == [1, 1, 2, 2]         # one rest
        assert abs(L[1]["end"] - a) < 0.03 and L[2]["start"] == b


def test_turn_or_stop_overlapping_a_rest_widens_it():
    firm = strokes()                                         # rest gap about 149.8 -> 190.4
    for kind in ("turn", "stop"):
        L = build_lengths([(185.0, 196.0, kind, 180)], firm)
        assert [l["start"] for l in L][-1] == 196.0
        assert all(l["stops"] == 0 for l in L)


def test_overlapping_rests_are_one_whatever_sorts_between_them():
    firm = strokes()
    ev = [(120.0, 200.0, "rest", 0), (130.0, 133.0, "turn", 180)]   # turn sorts between the two
    L = build_lengths(ev, firm)
    assert [l["set"] for l in L] == [1, 2]
    assert L[0]["end"] <= 120.01 and L[1]["start"] == 200.0


def test_wrist_stroke_feature_is_the_same_on_either_arm():
    t = np.arange(0, 20, 1 / 104)
    stroke = 3 + 3 * np.cos(2 * np.pi * t / 1.5)              # one firm peak every 1.5 s
    w = np.column_stack([t, 0.3 * np.sin(t), 0.2 * np.cos(t), np.full_like(t, 0.8),
                         stroke, 0.5 * stroke, 0.2 * stroke])
    mirrored = w * [1, -1, 1, 1, 1, -1, -1]                   # ax, gy, gz flip
    f = wrist_stroke_feature(w, 2, 18)
    assert 0.8 < f <= 1.0
    assert abs(wrist_stroke_feature(mirrored, 2, 18) - f) < 1e-9
    assert np.isnan(wrist_stroke_feature(w, 30, 40))          # no strokes


def test_pause_kinds():
    assert pause_kind(4.0, 175, 4.0, 5.4) == "turn"
    assert pause_kind(14.9, -170, 14.9, 16.3) == "turn"
    assert pause_kind(15.0, 170, 15.0, 16.4) == "rest"       # a wall turn of 15 s: a rest
    assert pause_kind(20.0, 30, 20.0, 21.4) == "stop"        # no turn: a stop under 25 s
    assert pause_kind(23.0, 30, 23.0, 25.0) == "rest"        # firm cycles 25 s apart
    assert pause_kind(60.0, 0, 0.0, 0.0) == "rest"
    assert pause_kind(3.0, 30, 3.0, 4.4) is None
    assert pause_kind(20.0, 170, 20.0, 21.4, turn_rest_s=30) == "turn"


def test_no_strokes():
    assert build_lengths([], np.array([])) == []


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn()
    print("all tests passed")
