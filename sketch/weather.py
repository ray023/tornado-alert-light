"""Watch National Weather Service tornado alerts and tell the Circuit Playground.

python3 weather.py          run (asks for a ZIP code the first time)
python3 weather.py --test   show watch, then warning, on the board
"""
import json
import sys
import time
import urllib.request
from datetime import datetime, timezone
from pathlib import Path

import serial  # sudo apt install python3-serial

PORT = "/dev/ttyACM0"
CONFIG = Path.home() / ".weatherpi.json"  # outside the repo, never committed
NWS = "https://api.weather.gov"


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "weatherpi-alert"})
    with urllib.request.urlopen(request, timeout=10) as response:
        return json.load(response)


def location():
    if CONFIG.exists():
        return json.loads(CONFIG.read_text())
    if not sys.stdin.isatty():
        sys.exit("No location yet. Run weather.py by hand once.")
    while True:
        zip_code = input("US ZIP code: ").strip()
        try:
            if len(zip_code) != 5 or not zip_code.isdigit():
                raise ValueError("enter 5 digits")
            place = get(f"https://api.zippopotam.us/us/{zip_code}")["places"][0]
            point = f"{float(place['latitude']):.4f},{float(place['longitude']):.4f}"
            station = get(get(f"{NWS}/points/{point}")["properties"]["observationStations"])
            config = {"point": point, "station": station["features"][0]["id"]}
        except Exception as error:
            print("Lookup failed:", error)
            continue
        CONFIG.write_text(json.dumps(config))
        print("Saved location:", place["place name"], place["state abbreviation"])
        return config


def tornado_alerts(point):
    """Return (letter, expiry time, warning ids) for the alerts at this point."""
    letter, until, warnings = "C", None, set()
    for feature in get(f"{NWS}/alerts/active?point={point}")["features"]:
        alert = feature["properties"]
        if alert["status"] != "Actual" or alert["messageType"] == "Cancel":
            continue
        if alert["event"] == "Tornado Warning":
            warnings.add(alert["id"])
            letter = "W"
        elif alert["event"] == "Tornado Watch" and letter != "W":
            letter = "A"
        else:
            continue
        end = datetime.fromisoformat(alert["ends"] or alert["expires"])
        until = max(until, end) if until else end
    return letter, until, warnings


def conditions(station):
    now = get(f"{station}/observations/latest")["properties"]
    celsius = now["temperature"]["value"]
    temp = "?" if celsius is None else f"{celsius * 9 / 5 + 32:.0f}F"
    return f"{temp} {now['textDescription']}"


class Board:
    port = None

    def send(self, text):
        try:
            if self.port is None:
                self.port = serial.Serial(PORT, 9600, write_timeout=2)
                time.sleep(2)
            self.port.write(text.encode())
        except (OSError, serial.SerialException) as error:
            print("Board not reachable:", error)
            self.port = None


def main():
    board = Board()
    if "--test" in sys.argv:
        for letter, name in (("A", "watch"), ("W", "warning"), ("C", "clear")):
            print("Testing", name)
            board.send(letter)
            time.sleep(8)
        return

    config = location()
    letter, until, seen = "E", None, set()
    next_alerts = next_conditions = 0
    while True:
        if time.monotonic() >= next_alerts:
            next_alerts = time.monotonic() + 60
            try:
                letter, until, warnings = tornado_alerts(config["point"])
                if warnings - seen:
                    board.send("N")
                seen = warnings
                print("Alert status:", {"C": "clear", "A": "WATCH", "W": "WARNING"}[letter])
            except Exception as error:
                print("Alert check failed:", error)
                # Keep an unexpired watch or warning; otherwise show the fault.
                if not (until and until > datetime.now(timezone.utc)):
                    letter = "E"
        if time.monotonic() >= next_conditions:
            next_conditions = time.monotonic() + 600
            try:
                print("Weather:", conditions(config["station"]))
            except Exception as error:
                print("Weather check failed:", error)
        board.send(letter)
        time.sleep(5)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
