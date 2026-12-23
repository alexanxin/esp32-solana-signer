#!/usr/bin/env python3
"""Set up a new Sigly Mini (the ESP32-C3 board): shows the 24 recovery words once and checks that you wrote them down.

    pip install pyserial
    python3 scripts/c3_setup.py /dev/cu.usbmodem1101

Run it with only the C3 plugged in and nobody looking at your screen. The words go over the
USB cable only (no Wi-Fi, no Bluetooth). When it is done the screen is cleared.
"""
import getpass
import sys
import time

import serial  # pip install pyserial


def read_setup_lines(port, wait):
    """Yield the board's lines that start with 'SETUP> ' (the rest is normal log noise)."""
    end = time.time() + wait
    while time.time() < end:
        raw = port.readline()
        if not raw:
            continue
        line = raw.decode(errors="replace").strip()
        if line.startswith("SETUP> "):
            yield line[7:]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    one = getpass.getpass("Choose a passphrase for the board (8 to 64 characters, four random words work well): ")
    if len(one) < 8 or len(one) > 64 or one != getpass.getpass("Again: "):
        sys.exit("The passphrase must be 8 to 64 characters and typed the same twice. Nothing was changed.")
    port = serial.Serial(sys.argv[1], 115200, timeout=0.5)
    port.write(("\nSETUP " + one + "\n").encode())
    words, ask = {}, None
    for line in read_setup_lines(port, 8):
        print(line)
        if line.startswith("ERR"):
            sys.exit(1)
        if line.startswith("OK"):
            break
    else:
        sys.exit("The board did not answer. Is it a Sigly Mini with this firmware, and is the port right?")
    print("\n>>> Press the BOOT button on the board now.\n")

    for line in read_setup_lines(port, 70):
        parts = line.split(" ", 1)
        if parts[0].isdigit() and len(parts) == 2:
            words[int(parts[0])] = parts[1]
        elif line.startswith("END"):
            print("\nYour 24 recovery words (write them down, on paper, in this order):\n")
            for i in range(1, 25):
                print(f"{i:>2}. {words.get(i, '?')}")
            print("\nThey will not be shown again.")
        elif line.startswith("CHECK"):
            ask = [int(x) for x in line.split(":")[0].split()[1:4]]
            break
        elif line.startswith("FAILED"):
            sys.exit(line)
    if not ask:
        sys.exit("No words were shown (BOOT not pressed in time?). Run it again.")

    input("\nPress Enter when you have written ALL 24 words down...")
    for attempt in range(3):
        print("\033[2J\033[3J\033[H", end="")  # clear the screen and scrollback
        answer = input(f"Type your words number {ask[0]}, {ask[1]} and {ask[2]}, separated by spaces: ")
        port.write(f"CHECK {answer.strip()}\n".encode())
        for line in read_setup_lines(port, 15):
            print(line)
            if line.startswith("DONE"):
                print("Setup finished. The wallet is on the board.")
                return
            if line.startswith("FAILED"):
                sys.exit(1)
            if line.startswith("WRONG"):
                ask = None
            if line.startswith("CHECK") and ask is None:
                ask = [int(x) for x in line.split(":")[0].split()[1:4]]
                break
        if ask is None:
            sys.exit("Setup did not finish. Nothing was saved. Run it again.")


if __name__ == "__main__":
    main()
