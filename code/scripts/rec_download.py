"""Download a lapbuddy board's motion recording (the raw 12-byte samples) to a file.

usage: python rec_download.py (--serial PORT | --ble NAME) -o FILE.bin
       e.g. python rec_download.py --serial /dev/cu.usbmodem7017B4AB3 -o a.bin
            python rec_download.py --ble XIAO-F89D -o a.bin

Sends `rec info` for the sample count, then `rec read <offset> 4096` for each block. Checks
every `rec data <offset> <base64> <crc32>` line's offset and CRC and the closing
`rec end <offset> <len>`, asks again for a block that fails (3 tries), and writes the file only
when every byte arrived and checked. The same over BLE, through the board's shell on the Nordic
UART Service. Needs `pip install pyserial` for --serial, `pip install bleak` for --ble.
"""
import argparse
import asyncio
import base64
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
    print(f"# rec: {st}", file=sys.stderr)
    m = SAMPLES.match(st)
    if not m:
        raise SystemExit(f"nothing to download: rec: {st}")
    if "damaged" in st.split(", "):
        raise SystemExit(f"recording damaged, erase needed: rec: {st}")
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
    via = ap.add_mutually_exclusive_group(required=True)
    via.add_argument("--serial", metavar="PORT", help="the board's serial console")
    via.add_argument("--ble", metavar="NAME", help="the board's BLE name, e.g. XIAO-F89D")
    ap.add_argument("-o", "--output", metavar="FILE", required=True, help="where to write the samples")
    args = ap.parse_args()

    if args.serial:
        data, secs = download(SerialShell(args.serial))
    else:
        shell = BleShell(args.ble)
        try:
            data, secs = download(shell)
        finally:
            shell.close()
    with open(args.output, "wb") as f:
        f.write(data)
    print(f"downloaded {len(data)} bytes in {secs:.1f} s ({len(data) / 1000 / max(secs, 1e-9):.1f} kB/s)")


if __name__ == "__main__":
    main()
