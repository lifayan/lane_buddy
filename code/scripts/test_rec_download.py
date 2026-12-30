"""Tests for rec_download.py against sample board lines (no board needed).

Run from the repo root: python -m unittest discover -s code/scripts -p 'test_*.py'
"""
import base64
import contextlib
import io
import json
import os
import tempfile
import unittest
import zlib

import rec_download as rd

CASES = os.path.join(os.path.dirname(__file__), "..", "bt-web", "test", "protocol-cases.json")


def item_line(number, samples, state="stored"):
    return (f"rec item {number}: {state}, {samples} samples, 104 Hz, {samples / 104:.1f} s, "
            "downloaded no, blocks 1")


class FakeShell:
    """A board with recordings {number: bytes}; old=True answers like firmware without rec list."""

    def __init__(self, recs, old=False, state="stored", drop_item_once=False):
        self.recs, self.old, self.state = recs, old, state
        self.drop_item_once = drop_item_once
        self.sent, self.lines = [], []

    def send(self, cmd):
        self.sent.append(cmd)
        args = cmd.split()[1:]
        if args == ["list"]:
            if self.old:
                self.lines = ["rec: wrong parameter count"]
                return
            self.lines = [item_line(n, len(d) // 12, self.state) for n, d in self.recs.items()]
            if self.drop_item_once:
                self.lines.pop()
                self.drop_item_once = False
            self.lines.append(f"rec list end {len(self.recs)}, free 50 of 60 blocks")
        elif args == ["info"]:
            data = list(self.recs.values())[-1]
            self.lines = [f"rec: stored, {len(data) // 12} samples, 104 Hz, 1.0 s, downloaded no"]
        else:
            *num, offset, want = map(int, args[1:])
            data = self.recs[num[0]] if num else list(self.recs.values())[-1]
            part = data[offset:offset + want]
            self.lines = [
                f"rec data {offset} {base64.b64encode(part).decode()} {zlib.crc32(part):08x}",
                f"rec end {offset} {len(part)}",
            ]

    def readline(self, timeout):
        return self.lines.pop(0) if self.lines else None


class Parsing(unittest.TestCase):
    def test_shared_cases(self):
        with open(CASES) as f:
            cases = json.load(f)["recList"]
        for case in cases:
            line, want = case["line"], case["want"]
            with self.subTest(line=line):
                item, end = rd.parse_item(line), rd.parse_list_end(line)
                if want is None:
                    self.assertIsNone(item)
                    self.assertIsNone(end)
                elif want["kind"] == "end":
                    self.assertIsNone(item)
                    self.assertEqual(end, (want["count"], want["free"]))
                else:
                    self.assertIsNone(end)
                    state = "stored (incomplete)" if want["state"] == "incomplete" else want["state"]
                    self.assertEqual(item, rd.Item(want["number"], state, want["samples"]))

    def test_prompt_noise_before_the_line(self):
        self.assertEqual(rd.parse_item("uart:~$ " + item_line(3, 5)), rd.Item(3, "stored", 5))

    def test_old_firmware_replies(self):
        self.assertTrue(rd.no_rec_list("rec: wrong parameter count"))
        self.assertTrue(rd.no_rec_list("list: command not found"))
        self.assertFalse(rd.no_rec_list("rec: error, not on this board"))
        self.assertFalse(rd.no_rec_list(item_line(1, 1)))


class Naming(unittest.TestCase):
    def test_output_path(self):
        self.assertEqual(rd.output_path("a.bin", 3), "a_r3.bin")
        self.assertEqual(rd.output_path("d.x/swim", 12), "d.x/swim_r12")
        self.assertEqual(rd.output_path("d/s.2026.bin", 1), "d/s.2026_r1.bin")


class Picking(unittest.TestCase):
    ITEMS = [rd.Item(3, "stored", 10), rd.Item(4, "stored (incomplete)", 20)]

    def test_newest_by_default(self):
        self.assertEqual(rd.pick(self.ITEMS), [self.ITEMS[1]])

    def test_by_number(self):
        self.assertEqual(rd.pick(self.ITEMS, number=3), [self.ITEMS[0]])

    def test_all(self):
        self.assertEqual(rd.pick(self.ITEMS, every=True), self.ITEMS)

    def test_unknown_number(self):
        with self.assertRaisesRegex(SystemExit, "no recording 9.*3, 4"):
            rd.pick(self.ITEMS, number=9)

    def test_nothing_stored(self):
        with self.assertRaisesRegex(SystemExit, "nothing to download"):
            rd.pick([])

    def test_recording_in_progress(self):
        items = self.ITEMS + [rd.Item(5, "recording", 7)]
        for kw in ({}, {"number": 3}, {"every": True}):
            with self.subTest(**kw), self.assertRaisesRegex(SystemExit, "rec stop"):
                rd.pick(items, **kw)

    def test_empty_recording(self):
        empty = rd.Item(5, "stored (incomplete)", 0)
        with self.assertRaisesRegex(SystemExit, "no samples"):
            rd.pick(self.ITEMS + [empty])
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(rd.pick(self.ITEMS + [empty], every=True), self.ITEMS)


class FailingShell(FakeShell):
    """Reads of recording `bad` fail: a wrong CRC `times` times, or `exc` raised on send."""

    def __init__(self, recs, bad, times=rd.TRIES, exc=None):
        super().__init__(recs)
        self.bad, self.times, self.exc = bad, times, exc

    def send(self, cmd):
        super().send(cmd)
        if not cmd.startswith(f"rec read {self.bad} ") or not self.times:
            return
        if self.exc:
            raise self.exc
        self.times -= 1
        head, crc = self.lines[0].rsplit(" ", 1)
        self.lines[0] = f"{head} {int(crc, 16) ^ 1:08x}"


class Failing(unittest.TestCase):
    RECS = {3: b"\x03" * 24, 4: b"\x04" * 24, 5: b"\x05" * 24, 6: b"\x06" * 24}

    def run_it(self, shell, **kw):
        """(files written, the SystemExit message or None, the directory)."""
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stderr(io.StringIO()), \
                contextlib.redirect_stdout(io.StringIO()):
            message = None
            try:
                rd.run(shell, os.path.join(d, "a.bin"), **kw)
            except SystemExit as e:
                message = str(e)
            out = {}
            for name in os.listdir(d):
                with open(os.path.join(d, name), "rb") as f:
                    out[name] = f.read()
            return out, message, d

    def test_bad_crc_then_good_retry(self):
        shell = FailingShell(self.RECS, bad=6, times=1)
        out, message, _ = self.run_it(shell)
        self.assertIsNone(message)
        self.assertEqual(out, {"a.bin": self.RECS[6]})
        self.assertEqual(shell.sent.count("rec read 6 0 24"), 2)

    def test_all_tries_fail_writes_no_file(self):
        shell = FailingShell(self.RECS, bad=6)
        out, message, _ = self.run_it(shell)
        self.assertEqual(out, {})
        self.assertIn("download failed at offset 0", message)
        self.assertEqual(shell.sent.count("rec read 6 0 24"), rd.TRIES)

    def test_all_says_what_failed_and_what_was_saved(self):
        for exc, reason in ((None, "download failed at offset 0"),
                            (OSError("device disconnected"), "device disconnected"),
                            (TimeoutError(), "TimeoutError")):
            with self.subTest(reason=reason):
                out, message, d = self.run_it(FailingShell(self.RECS, bad=4, exc=exc), every=True)
                self.assertEqual(out, {"a_r3.bin": self.RECS[3]})
                self.assertIn(f"recording 4 failed: {reason}", message)
                self.assertIn(f"saved: {os.path.join(d, 'a_r3.bin')}", message)
                self.assertIn("not attempted: 5, 6", message)

    def test_all_first_and_last_failures(self):
        _, message, _ = self.run_it(FailingShell(self.RECS, bad=3), every=True)
        self.assertIn("saved: none", message)
        self.assertIn("not attempted: 4, 5, 6", message)
        _, message, _ = self.run_it(FailingShell(self.RECS, bad=6), every=True)
        self.assertIn("not attempted: none", message)


class Downloading(unittest.TestCase):
    RECS = {3: bytes(range(12)) * 400, 4: b"\x07" * 24}

    def run_it(self, shell, **kw):
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stderr(io.StringIO()), \
                contextlib.redirect_stdout(io.StringIO()):
            rd.run(shell, os.path.join(d, "a.bin"), **kw)
            out = {}
            for name in os.listdir(d):
                with open(os.path.join(d, name), "rb") as f:
                    out[name] = f.read()
            return out

    def test_newest(self):
        shell = FakeShell(self.RECS)
        self.assertEqual(self.run_it(shell), {"a.bin": self.RECS[4]})
        self.assertIn("rec read 4 0 24", shell.sent)

    def test_number(self):
        self.assertEqual(self.run_it(FakeShell(self.RECS), number=3), {"a.bin": self.RECS[3]})

    def test_all(self):
        self.assertEqual(self.run_it(FakeShell(self.RECS), every=True),
                         {"a_r3.bin": self.RECS[3], "a_r4.bin": self.RECS[4]})

    def test_list_with_a_lost_line_is_asked_again(self):
        shell = FakeShell(self.RECS, drop_item_once=True)
        self.assertEqual(self.run_it(shell), {"a.bin": self.RECS[4]})
        self.assertEqual(shell.sent.count("rec list"), 2)

    def test_old_firmware(self):
        shell = FakeShell({1: b"\x01" * 24}, old=True)
        self.assertEqual(self.run_it(shell), {"a.bin": b"\x01" * 24})
        self.assertIn("rec read 0 24", shell.sent)

    def test_old_firmware_cannot_pick(self):
        for kw in ({"number": 1}, {"every": True}):
            with self.subTest(**kw), self.assertRaisesRegex(SystemExit, "no `rec list`"):
                self.run_it(FakeShell({1: b"\x01" * 24}, old=True), **kw)


if __name__ == "__main__":
    unittest.main()
