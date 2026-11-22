"""Run bring-up shell commands on a lapbuddy board over BLE (Nordic UART Service) from a Mac.

usage: python ble_shell.py NAME CMD [CMD ...]
       e.g. python ble_shell.py XIAO-7D74 "test all" "test imu"

Scans for the board advertising NAME, connects, sends each command followed by CR LF, and
prints everything the board sends back. A command is considered finished when a summary line
("N passed, ...") arrives or after 5 s without data. Needs `pip install bleak`; macOS asks
once for Bluetooth permission for the terminal app.
"""
import asyncio
import re
import sys
import time

from bleak import BleakClient, BleakScanner

NUS_RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  # phone -> board (write)
NUS_TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  # board -> phone (notify)
SUMMARY = re.compile(r"\d+ passed, \d+ failed")
QUIET_S = 5.0
SCAN_S = 10.0


async def main(name, cmds):
    t0 = time.monotonic()
    dev = await BleakScanner.find_device_by_name(name, timeout=SCAN_S)
    if dev is None:
        print(f"# {name} not found within {SCAN_S:.0f} s")
        return 1
    print(f"# found {name} after {time.monotonic() - t0:.1f} s")

    text = []
    last_rx = [time.monotonic()]

    def on_tx(_, data: bytearray):
        s = data.decode("utf-8", "replace")
        text.append(s)
        last_rx[0] = time.monotonic()
        sys.stdout.write(s.replace("\r", ""))
        sys.stdout.flush()

    async with BleakClient(dev) as client:
        await client.start_notify(NUS_TX, on_tx)
        await asyncio.sleep(0.5)
        for cmd in cmds:
            text.clear()
            last_rx[0] = time.monotonic()
            payload = (cmd + "\r\n").encode()
            chunk = max(20, client.mtu_size - 3)
            for i in range(0, len(payload), chunk):
                await client.write_gatt_char(NUS_RX, payload[i : i + chunk], response=False)
            while time.monotonic() - last_rx[0] < QUIET_S:
                if SUMMARY.search("".join(text)) and time.monotonic() - last_rx[0] > 0.3:
                    break
                await asyncio.sleep(0.05)
        await client.stop_notify(NUS_TX)
    print("\n# disconnected")
    return 0


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(asyncio.run(main(sys.argv[1], sys.argv[2:])))
