"""Download a lapbuddy board's motion recording (the raw 12-byte samples) to a file.

usage: python rec_download.py (--serial PORT | --ble NAME) -o FILE.bin [--recording N | --all]
       e.g. python rec_download.py --serial /dev/cu.usbmodem7017B4AB3 -o a.bin
            python rec_download.py --ble XIAO-F89D -o a.bin --recording 3
            python rec_download.py --ble XIAO-F89D -o a.bin --all     (a_r3.bin, a_r4.bin, ...)

The board keeps several numbered recordings; `rec list` names them. With no option the newest
is downloaded to FILE. --recording N downloads recording N to FILE. --all downloads each one
to its own file, <FILE without extension>_r<N><extension>; at the first failure it stops and
says which recording failed, which files are saved and which were not attempted. Firmware without `rec list` holds
one recording: it is downloaded as before, and both options are refused.

Sends `rec read <N> <offset> 4096` for each block. Checks every
`rec data <offset> <base64> <crc32>` line's offset and CRC and the closing
`rec end <offset> <len>`, asks again for a block that fails (3 tries), and writes a file only
when every byte of it arrived and checked. The same over BLE, through the board's shell on the
Nordic UART Service. Needs `pip install pyserial` for --serial, `pip install bleak` for --ble.
"""
import argparse
import asyncio
import base64
import collections
import os
import re
import sys
import threading
import time
import zlib

BLOCK = 4096
TRIES = 3
REPLY_S = 5.0  # longest wait for the next line of a reply

ANSI = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")
STATUS = re.compile(r"rec: (.*)")
SAMPLES = re.compile(r"^(stored|stored \(incomplete\)), (\d+) samples")
DATA = re.compile(r"rec data (\d+) ([A-Za-z0-9+/=]+) ([0-9a-f]{8})$")
END = re.compile(r"rec end (\d+) (\d+)$")
ERROR = re.compile(r"rec: error, (.*)")
ITEM = re.compile(r"rec item (\d+): (stored|stored \(incomplete\)|recording), (\d+) samples, "
                  r"\d+ Hz, \d+\.\d s, downloaded (?:yes|no), blocks \d+$")
LIST_END = re.compile(r"rec list end (\d+), free (\d+) of \d+ blocks$")
NO_LIST = re.compile(r"wrong parameter count|command not found")  # firmware without `rec list`
SAMPLE_SIZE = 12
NUS_RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  # Mac -> board (write)
NUS_TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  # board -> Mac (notify)
SCAN_S = 10.0


def clean(line):
    return ANSI.sub("", line.decode(errors="replace")).strip()


class SerialShell:
    """The board's shell on a serial port, one command at a time, read back line by line."""

    def __init__(self, port):
        import serial

        self.s = serial.Serial(port, 115200, timeout=0.05)
        self.buf = b""

    def send(self, cmd):
        self.s.reset_input_buffer()
        self.buf = b""
        self.s.write((cmd + "\r\n").encode())

    def readline(self, timeout):
        """Next line without escapes or prompt noise, or None after timeout seconds."""
        deadline = time.monotonic() + timeout
        while b"\n" not in self.buf:
            if time.monotonic() > deadline:
                return None
            self.buf += self.s.read(4096)
        line, self.buf = self.buf.split(b"\n", 1)
        return clean(line)


class BleShell:
    """The board's shell over NUS, with the same send / readline as SerialShell.

    bleak runs on its own event loop in a background thread; notifications land in a buffer
    that readline waits on.
    """

    def __init__(self, name):
        from bleak import BleakClient, BleakScanner

        self.loop = asyncio.new_event_loop()
        threading.Thread(target=self.loop.run_forever, daemon=True).start()
        self.buf = b""
        self.cond = threading.Condition()

        async def connect():
            dev = await BleakScanner.find_device_by_name(name, timeout=SCAN_S)
            if dev is None:
                return None
            client = BleakClient(dev)
            await client.connect()
            await client.start_notify(NUS_TX, self._on_tx)
            await asyncio.sleep(0.5)  # the board enables its shell once notifications are on
            return client

        self.client = self._run(connect())
        if self.client is None:
            raise SystemExit(f"{name} not found within {SCAN_S:.0f} s")

    def _run(self, coro):
        return asyncio.run_coroutine_threadsafe(coro, self.loop).result()

    def _on_tx(self, _, data: bytearray):
        with self.cond:
            self.buf += bytes(data)
            self.cond.notify()

    def send(self, cmd):
        with self.cond:
            self.buf = b""
        payload = (cmd + "\r\n").encode()
        chunk = max(20, self.client.mtu_size - 3)

        async def write():
            for i in range(0, len(payload), chunk):
                await self.client.write_gatt_char(NUS_RX, payload[i : i + chunk], response=False)

        self._run(write())

    def readline(self, timeout):
        """Next line without escapes or prompt noise, or None after timeout seconds."""
        deadline = time.monotonic() + timeout
        with self.cond:
            while b"\n" not in self.buf:
                left = deadline - time.monotonic()
                if left <= 0:
                    return None
                self.cond.wait(left)
            line, self.buf = self.buf.split(b"\n", 1)
        return clean(line)

    def close(self):
        self._run(self.client.disconnect())


class BlockError(Exception):
    pass


Item = collections.namedtuple("Item", "number state samples")


def parse_item(line):
    """The recording on a `rec item` line, or None for any other line."""
    m = ITEM.search(line)
    return Item(int(m.group(1)), m.group(2), int(m.group(3))) if m else None


def parse_list_end(line):
    """(recordings, free blocks) from a `rec list end` line, or None for any other line."""
    m = LIST_END.search(line)
    return (int(m.group(1)), int(m.group(2))) if m else None


def no_rec_list(line):
    """True for the reply of firmware that has no `rec list`."""
    return NO_LIST.search(line) is not None


def output_path(output, number):
    """The file for recording `number` under --all: <stem>_r<number><ext>."""
    stem, ext = os.path.splitext(output)
    return f"{stem}_r{number}{ext}"


def pick(items, number=None, every=False):
    """The recordings to download from `rec list`'s (oldest first), or SystemExit."""
    if not items:
        raise SystemExit("nothing to download: no recordings")
    if any(i.state == "recording" for i in items):
        raise SystemExit("the board is recording; stop it first (`rec stop`)")
    if every:
        for i in items:
            if not i.samples:
                print(f"# recording {i.number} has no samples, skipped", file=sys.stderr)
        chosen = [i for i in items if i.samples]
        if not chosen:
            raise SystemExit("nothing to download: no recording has samples")
        return chosen
    if number is None:
        chosen = items[-1]
    else:
        chosen = next((i for i in items if i.number == number), None)
        if chosen is None:
            have = ", ".join(str(i.number) for i in items)
            raise SystemExit(f"no recording {number}; the board has: {have}")
    if not chosen.samples:
        raise SystemExit(f"nothing to download: recording {chosen.number} has no samples")
    return [chosen]


def list_recordings(shell):
    """The board's recordings, oldest first, or None for firmware without `rec list`.

    Asks again when the end line is missing or its count differs from the lines received, so
    a lost line can't pass an older recording off as the newest.
    """
    for attempt in range(1, TRIES + 1):
        shell.send("rec list")
        items = []
        problem = "timed out"
        while (line := shell.readline(REPLY_S)) is not None:
            if item := parse_item(line):
                print(f"# {line[line.index('rec item'):]}", file=sys.stderr)
                items.append(item)
            elif end := parse_list_end(line):
                if end[0] == len(items):
                    return items
                problem = f"{len(items)} of {end[0]} recordings received"
                break
            elif m := ERROR.search(line):
                raise SystemExit(f"rec list: {m.group(1)}")
            elif no_rec_list(line):
                return None
        print(f"# rec list, try {attempt}: {problem}", file=sys.stderr)
    raise SystemExit("`rec list` failed")


def status(shell):
    shell.send("rec info")
    while (line := shell.readline(REPLY_S)) is not None:
        if m := STATUS.search(line):
            return m.group(1)
    raise SystemExit("no reply to `rec info`")


def read_block(shell, number, offset, want):
    """The `want` bytes at offset of recording `number`, checked, or BlockError.

    number None: the form without a number, for firmware that keeps one recording.
    """
    which = "" if number is None else f"{number} "
    shell.send(f"rec read {which}{offset} {want}")
    got = bytearray()
    while True:
        line = shell.readline(REPLY_S)
        if line is None:
            raise BlockError("timed out")
        if m := ERROR.search(line):
            raise BlockError(m.group(1))
        if m := DATA.search(line):
            at, data, crc = int(m.group(1)), base64.b64decode(m.group(2)), m.group(3)
            if at != offset + len(got):
                raise BlockError(f"line at {at}, expected {offset + len(got)}")
            if f"{zlib.crc32(data):08x}" != crc:
                raise BlockError(f"CRC mismatch in line at {at}")
            got += data
        elif m := END.search(line):
            if int(m.group(1)) != offset or int(m.group(2)) != len(got) or len(got) != want:
                raise BlockError(f"end line '{line}' after {len(got)} of {want} bytes")
            return bytes(got)


def download(shell, number, total):
    """(the `total` bytes of recording `number`, seconds taken)."""
    out = bytearray()
    t0 = time.monotonic()
    while len(out) < total:
        offset = len(out)
        want = min(BLOCK, total - offset)
        for attempt in range(1, TRIES + 1):
            try:
                out += read_block(shell, number, offset, want)
                break
            except BlockError as e:
                print(f"# block at {offset}, try {attempt}: {e}", file=sys.stderr)
        else:
            raise SystemExit(f"download failed at offset {offset}")
        print(f"\r# {len(out)}/{total} bytes", end="", file=sys.stderr, flush=True)
    print(file=sys.stderr)
    return bytes(out), time.monotonic() - t0


def single_size(shell):
    """The byte count of the one recording of firmware without `rec list`, from `rec info`."""
    st = status(shell)
    print(f"# rec: {st}", file=sys.stderr)
    m = SAMPLES.match(st)
    if not m:
        raise SystemExit(f"nothing to download: rec: {st}")
    if "damaged" in st.split(", "):
        raise SystemExit(f"recording damaged, erase needed: rec: {st}")
    return int(m.group(2)) * SAMPLE_SIZE


def save(path, data, secs):
    with open(path, "wb") as f:
        f.write(data)
    rate = len(data) / 1000 / max(secs, 1e-9)
    print(f"downloaded {len(data)} bytes to {path} in {secs:.1f} s ({rate:.1f} kB/s)")


def run(shell, output, number=None, every=False):
    """Download what was asked for; each file is written as soon as its recording is in."""
    items = list_recordings(shell)
    if items is None:
        if number is not None or every:
            raise SystemExit("this firmware has no `rec list`: it keeps one recording, "
                             "download it without --recording/--all")
        save(output, *download(shell, None, single_size(shell)))
        return
    chosen = pick(items, number, every)
    saved = []
    for k, item in enumerate(chosen):
        print(f"# recording {item.number}: {item.state}, {item.samples} samples", file=sys.stderr)
        path = output_path(output, item.number) if every else output
        try:
            save(path, *download(shell, item.number, item.samples * SAMPLE_SIZE))
        except (Exception, SystemExit) as e:  # a disconnect raises serial's or bleak's own
            if not every:
                raise
            left = ", ".join(str(i.number) for i in chosen[k + 1 :])
            raise SystemExit(f"\nrecording {item.number} failed: {str(e) or type(e).__name__}\n"
                             f"saved: {', '.join(saved) or 'none'}\n"
                             f"not attempted: {left or 'none'}") from e
        saved.append(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    via = ap.add_mutually_exclusive_group(required=True)
    via.add_argument("--serial", metavar="PORT", help="the board's serial console")
    via.add_argument("--ble", metavar="NAME", help="the board's BLE name, e.g. XIAO-F89D")
    ap.add_argument("-o", "--output", metavar="FILE", required=True, help="where to write the samples")
    which = ap.add_mutually_exclusive_group()
    which.add_argument("--recording", metavar="N", type=int, help="recording number (default: newest)")
    which.add_argument("--all", action="store_true", help="every recording, to FILE's <stem>_r<N><ext>")
    args = ap.parse_args()

    if args.serial:
        run(SerialShell(args.serial), args.output, args.recording, args.all)
    else:
        shell = BleShell(args.ble)
        try:
            run(shell, args.output, args.recording, args.all)
        finally:
            try:
                shell.close()
            except Exception as e:  # must not replace the download's own message
                print(f"# disconnect: {e}", file=sys.stderr)


if __name__ == "__main__":
    main()
