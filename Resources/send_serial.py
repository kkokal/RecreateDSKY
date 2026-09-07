#!/usr/bin/env python3
"""
send_serial.py

Standalone debug utility for the DSKY Arduinos. Sends a single message over
serial to the Display or Keyboard Arduino and prints back whatever it replies
with, without needing mikeDSKY.py running or an Arduino IDE attached. Useful
for exercising handlers like the Display Arduino's 't' self-test or the
shared 'w'/'W' WHOAMI handshake directly from the Pi's command line.
"""

import argparse
import sys
import time

import serial

from mikeDSKY import find_arduino

IDENTITIES = {
    "display": "DSKY_DISPLAY",
    "keyboard": "DSKY_KEYBOARD",
}

BAUD_RATE = 115200


def read_reply(ser: serial.Serial, timeout: float) -> str:
    """Collects whatever text the Arduino sends back within the timeout window."""
    deadline = time.monotonic() + timeout
    chunks = []
    while time.monotonic() < deadline:
        waiting = ser.in_waiting
        if waiting:
            chunks.append(ser.read(waiting))
        else:
            time.sleep(0.05)
    return b"".join(chunks).decode("ascii", errors="ignore")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("message", help="Text to send to the Arduino (e.g. 't', 'w')")
    parser.add_argument(
        "--target", choices=sorted(IDENTITIES), default="display",
        help="Which Arduino to auto-discover and talk to (default: display)"
    )
    parser.add_argument(
        "--port",
        help="Skip auto-discovery and open this device path directly (e.g. /dev/ttyACM0)"
    )
    parser.add_argument(
        "--no-newline", action="store_true",
        help="Send the message as-is without appending a trailing newline"
    )
    parser.add_argument(
        "--timeout", type=float, default=1.5,
        help="Seconds to wait for a reply after sending (default: 1.5)"
    )
    args = parser.parse_args()

    if args.port:
        try:
            ser = serial.Serial(args.port, BAUD_RATE, timeout=1.0)
        except serial.SerialException as exc:
            print(f"ERROR: could not open {args.port}: {exc}", file=sys.stderr)
            return 1
    else:
        identity = IDENTITIES[args.target]
        ser = find_arduino(identity, args.target)
        if not ser:
            print(f"ERROR: no Arduino identifying as {identity} found", file=sys.stderr)
            return 1

    try:
        payload = args.message.encode("ascii")
        if not args.no_newline:
            payload += b"\n"
        ser.write(payload)
        reply = read_reply(ser, args.timeout)
    finally:
        ser.close()

    if reply:
        print(reply, end="" if reply.endswith("\n") else "\n")
    else:
        print("(no reply within timeout)", file=sys.stderr)

    return 0


if __name__ == "__main__":
    sys.exit(main())
