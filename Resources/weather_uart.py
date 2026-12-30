#!/usr/bin/env python3
"""
weather_uart.py

Independent side channel that feeds local outdoor temperature to a third
Arduino wired to the Pi's GPIO UART pins (e.g. /dev/serial0), separate from
the USB-connected Display and Keyboard Arduinos handled by mikeDSKY.py.
Polls the OpenWeatherMap current-weather API on a fixed interval and writes
the Fahrenheit and Celsius readings to the Arduino as a single CSV line.
"""

import argparse
import json
import logging
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone
from typing import Optional, Tuple
from zoneinfo import ZoneInfo

import serial

logging.basicConfig(
    level=logging.INFO,
    format="[%(levelname)s] %(asctime)s - %(message)s",
    datefmt="%Y-%m-%d %H:%M:%S"
)

WEATHER_URL = "https://api.openweathermap.org/data/2.5/weather"

# The receiving Arduino has no RTC and no timezone awareness (see
# Weather_Receiver_Pro_Micro.ino's setTime() call) - whatever epoch it's given is what it
# reports back via hour()/minute()/etc. Central is hardcoded here since that's where the
# hardware lives; ZoneInfo (not a fixed UTC offset) is used so CST/CDT switch automatically.
DISPLAY_TZ = ZoneInfo("America/Chicago")


def central_wall_clock_epoch() -> int:
    """Returns a fake "UTC" epoch whose value decodes to the current Central wall-clock time.

    The Arduino's clock library has no timezone support, so instead of sending a true UTC
    epoch, this encodes the already-converted Central local time as if it were UTC - the
    Arduino ends up displaying the correct local time without knowing it's not really UTC.
    """
    central_now = datetime.now(timezone.utc).astimezone(DISPLAY_TZ)
    fake_utc = central_now.replace(tzinfo=timezone.utc)
    return int(fake_utc.timestamp())


def fetch_temperature(api_key: str, lat: float, lon: float, timeout: float) -> Optional[Tuple[float, float]]:
    """Queries OpenWeatherMap and returns (fahrenheit, celsius), or None on any failure."""
    params = urllib.parse.urlencode({
        "lat": lat, "lon": lon, "appid": api_key, "units": "metric"
    })
    url = f"{WEATHER_URL}?{params}"
    try:
        with urllib.request.urlopen(url, timeout=timeout) as resp:
            data = json.load(resp)
        celsius = float(data["main"]["temp"])
    except (urllib.error.URLError, urllib.error.HTTPError) as exc:
        logging.error("Weather API request failed: %s", exc)
        return None
    except (json.JSONDecodeError, KeyError, TypeError, ValueError) as exc:
        logging.error("Weather API response malformed: %s", exc)
        return None

    fahrenheit = celsius * 9 / 5 + 32
    return fahrenheit, celsius


def open_serial(port: str, baud: int) -> Optional[serial.Serial]:
    """Opens the GPIO UART port to the temperature Arduino."""
    try:
        return serial.Serial(port, baud, timeout=1.0)
    except serial.SerialException as exc:
        logging.error("Could not open %s: %s", port, exc)
        return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--api-key", required=True, help="OpenWeatherMap API key")
    parser.add_argument("--lat", required=True, type=float, help="Latitude for the weather lookup")
    parser.add_argument("--lon", required=True, type=float, help="Longitude for the weather lookup")
    parser.add_argument(
        "--port", default="/dev/serial0",
        help="GPIO UART device for the temperature Arduino (default: /dev/serial0)"
    )
    parser.add_argument(
        "--baud", type=int, default=9600,
        help="Serial baud rate (default: 9600, matching the receiving Arduino's SoftwareSerial link)"
    )
    parser.add_argument(
        "--interval", type=float, default=900.0,
        help="Seconds between weather polls (default: 900 = 15 minutes)"
    )
    parser.add_argument("--timeout", type=float, default=10.0, help="HTTP request timeout in seconds (default: 10.0)")
    parser.add_argument(
        "--dry-run", action="store_true",
        help="Skip opening the serial port and writing to it; just log what would be sent"
    )
    args = parser.parse_args()

    ser: Optional[serial.Serial] = None
    if not args.dry_run:
        ser = open_serial(args.port, args.baud)
        if not ser:
            return 1

    logging.info("Starting weather feed: polling every %.0fs, target %s", args.interval, "dry-run" if args.dry_run else args.port)

    try:
        while True:
            if not args.dry_run and not ser:
                ser = open_serial(args.port, args.baud)

            current_timestamp = central_wall_clock_epoch()

            result = fetch_temperature(args.api_key, args.lat, args.lon, args.timeout)
            if result:
                fahrenheit, celsius = result
                line = f"{fahrenheit:.1f},{celsius:.1f},{current_timestamp}\n"
                if args.dry_run:
                    logging.info("Dry run - would send: %s", line.strip())
                elif ser:
                    try:
                        ser.write(line.encode("ascii"))
                        logging.info("Sent: %s", line.strip())
                    except serial.SerialException as exc:
                        logging.error("Serial write failed (%s); will retry reopening port next cycle", exc)
                        ser.close()
                        ser = None

            time.sleep(args.interval)

    except KeyboardInterrupt:
        logging.info("Weather feed terminated via keyboard interrupt.")

    finally:
        if ser:
            ser.close()

    return 0


if __name__ == "__main__":
    sys.exit(main())
