#!/usr/bin/env python3
"""Tests for swim.py: python3 test_swim.py (or python3 -m pytest)."""
import numpy as np

from swim import build_lengths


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
    # two turns 6 s apart are one turn; a turn never merges into a rest
    ev2 = [(99.9, 101.0, "turn", 170), (104.0, 107.0, "turn", 10)]
    assert len([l for l in build_lengths(ev2, strokes()) if l["start"] > 100]) == 2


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


def test_no_strokes():
    assert build_lengths([], np.array([])) == []


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn()
    print("all tests passed")
