"""Download a lapbuddy board's motion recording (the raw 12-byte samples) to a file.

usage: python rec_download.py --serial PORT -o FILE.bin
       e.g. python rec_download.py --serial /dev/cu.usbmodem7017B4AB3 -o a.bin

Sends `rec info` for the sample count, then `rec read <offset> 4096` for each block. Checks
every `rec data <offset> <base64> <crc32>` line's offset and CRC and the closing
`rec end <offset> <len>`, asks again for a block that fails (3 tries), and writes the file only
when every byte arrived and checked. Needs `pip install pyserial`.
"""
import argparse
import base64
import re
import sys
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
SAMPLE_SIZE = 12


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
        return ANSI.sub("", line.decode(errors="replace")).strip()


class BlockError(Exception):
    pass


def status(shell):
    shell.send("rec info")
    while (line := shell.readline(REPLY_S)) is not None:
        if m := STATUS.search(line):
            return m.group(1)
    raise SystemExit("no reply to `rec info`")


def read_block(shell, offset, want):
    """The `want` bytes at offset, checked, or BlockError."""
    shell.send(f"rec read {offset} {want}")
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


def download(shell):
    st = status(shell)
    m = SAMPLES.match(st)
    if not m:
        raise SystemExit(f"nothing to download: rec: {st}")
    total = int(m.group(2)) * SAMPLE_SIZE
    out = bytearray()
    t0 = time.monotonic()
    while len(out) < total:
        offset = len(out)
        want = min(BLOCK, total - offset)
        for attempt in range(1, TRIES + 1):
            try:
                out += read_block(shell, offset, want)
                break
            except BlockError as e:
                print(f"# block at {offset}, try {attempt}: {e}", file=sys.stderr)
        else:
            raise SystemExit(f"download failed at offset {offset}")
        print(f"\r# {len(out)}/{total} bytes", end="", file=sys.stderr, flush=True)
    print(file=sys.stderr)
    return bytes(out), time.monotonic() - t0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--serial", metavar="PORT", required=True, help="the board's serial console")
    ap.add_argument("-o", "--output", metavar="FILE", required=True, help="where to write the samples")
    args = ap.parse_args()

    data, secs = download(SerialShell(args.serial))
    with open(args.output, "wb") as f:
        f.write(data)
    print(f"downloaded {len(data)} bytes in {secs:.1f} s ({len(data) / 1000 / max(secs, 1e-9):.1f} kB/s)")


if __name__ == "__main__":
    main()
