#!/usr/bin/env python3
"""Lock, unlock and check a Sigly Mini (the C3 board) over the USB cable.

    pip install pyserial
    python3 scripts/c3_lock.py /dev/cu.usbmodem1101 status
    python3 scripts/c3_lock.py /dev/cu.usbmodem1101 setpass   # first time: choose a passphrase
    python3 scripts/c3_lock.py /dev/cu.usbmodem1101 unlock
    python3 scripts/c3_lock.py /dev/cu.usbmodem1101 lock
    python3 scripts/c3_lock.py /dev/cu.usbmodem1101 autolock       # show how long it stays unlocked
    python3 scripts/c3_lock.py /dev/cu.usbmodem1101 autolock 2     # choose 1, 2, 5 or 10 minutes (while unlocked)

The passphrase is typed at a hidden prompt, never as an argument, so it stays out of your
shell history. Choose 8 to 64 characters; four random words work well. Five wrong tries
erase the board (your 24 recovery words bring the wallet back). Unlocking takes a few seconds.
"""
import getpass
import sys
import time

import serial  # pip install pyserial


def ask(port, line, wait):
    """Send one line and print the board's 'LOCK> ' replies until one arrives or `wait` ends."""
    port.reset_input_buffer()
    port.write(b"\n" + line.encode() + b"\n")
    end = time.time() + wait
    while time.time() < end:
        raw = port.readline()
        text = raw.decode(errors="replace").strip()
        if text.startswith("LOCK> "):
            print(text[6:])
            return text[6:]
    sys.exit("no answer from the board (is it the C3, and is the port right?)")


def main():
    cmds = ("status", "setpass", "unlock", "lock", "autolock")
    if len(sys.argv) not in (3, 4) or sys.argv[2] not in cmds or (len(sys.argv) == 4 and sys.argv[2] != "autolock"):
        sys.exit(__doc__)
    port = serial.Serial(sys.argv[1], 115200, timeout=0.5)
    cmd = sys.argv[2]
    if cmd in ("status", "lock"):
        ask(port, cmd.upper(), 5)
    elif cmd == "autolock":
        ask(port, "AUTOLOCK" + (" " + sys.argv[3] if len(sys.argv) == 4 else ""), 5)
    elif cmd == "unlock":
        ask(port, "UNLOCK " + getpass.getpass("Passphrase: "), 30)
    else:
        one = getpass.getpass("New passphrase (8 to 64 characters): ")
        if one != getpass.getpass("Again: "):
            sys.exit("they differ, nothing was changed")
        ask(port, "SETPASS " + one, 30)


if __name__ == "__main__":
    main()
