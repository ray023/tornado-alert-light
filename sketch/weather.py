"""Watch National Weather Service tornado alerts and tell the Circuit Playground.

python3 weather.py          run, then set it up at http://<this Pi>:8080
python3 weather.py --test   show watch, then warning, on the board
"""
import html
import json
import re
import sqlite3
import struct
import subprocess
import sys
import threading
import time
import traceback
import urllib.request
import zlib
from contextlib import closing
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs
from zoneinfo import ZoneInfo

import serial  # sudo apt install python3-serial

PORT = "/dev/serial/by-id/usb-Adafruit_Circuit_Playground-if00"  # ttyACM number can change
WEB_PORT = 8080
CONFIG = Path.home() / ".weatherpi.json"  # outside the repo, never committed
NWS = "https://api.weather.gov"
TIMEZONE = ZoneInfo("America/Chicago")
# key: (name, description)
IDLE_INFO = {
    "status": ("Green light", "One green light means all clear."),
    "clock": ("Binary clock",
              "Add up the numbers of the lights that are on. Blue is the hour, green is the minutes. "
              "Hold the board with the USB port at the top.<br><br>"
              "<b>Left side, top to bottom:</b> hour 8, 4, 2, 1, then minute 32.<br>"
              "<b>Right side, bottom to top:</b> minute 16, 8, 4, 2, 1.<br><br>"
              "<b>Example, 7:25:</b> the 2nd, 3rd and 4th lights on the left are blue (4+2+1 = 7). "
              "On the right, the bottom two and the top one are green (16+8+1 = 25).<br><br>"
              "12-hour clock. A light that is off counts as zero."),
    "temp": ("Outside temperature", "In F: count orange for tens, then white for ones. Blue means below zero."),
    "off": ("Off", "No lights."),
    "rainbow": ("Rainbow", "Colors rotate around the ring."),
    "breathe": ("Breathing", "Blue fades gently in and out."),
    "comet": ("Comet", "A dot with a fading tail circles the board."),
    "twinkle": ("Twinkle", "Random soft sparkles."),
    "christmas": ("Christmas", "Alternating red and green."),
    "mood": ("Weather mood", "Yellow clear, cyan cloudy, blue rain, white snow or fog, "
                             "purple thunder. One white light if unknown."),
    "tempcolor": ("Temperature color", "Outside: blue 32F or less, cyan to 50, green to 70, "
                                       "orange to 85, red above."),
    "risk": ("Tornado risk meter", "Today's outlook: 1 green below 2%, 3 yellow at 2%, "
                                   "5 at 5%, 7 red at 10%, all 10 at 15% or more."),
    "sound": ("Sound meter", "More lights for louder noise in the room."),
    "tilt": ("Tilt ball", "A light rolls to the low side. All dim when flat."),
    "room": ("Room temperature", "The board's own sensor in F (approximate): orange tens, white ones."),
    "seconds": ("Seconds sweep", "One dot goes around the ring once a minute."),
}
IDLE_MODES = {key: name for key, (name, _) in IDLE_INFO.items()}
# Animations that run on the board, by the digit it expects after "I".
BOARD_MODES = {"rainbow": "1", "breathe": "2", "comet": "3", "twinkle": "4",
               "christmas": "5", "sound": "6", "tilt": "7", "room": "8"}

# Equal on and off times mean the lights are always on.
settings = {"zip": "", "place": "", "point": "", "station": "",
            "on": "07:00", "off": "21:30", "idle": "status",
            "adjust": "-7",  # degrees F added to the board's temperature
            "nightlight": "0", "hue": "23", "level": "70"}
NIGHT_RANGES = {"hue": (0, 255), "level": (10, 100)}  # night light sliders
status = {"alert": "E", "temp": None, "weather": "not checked yet"}
lock = threading.Lock()
moved = threading.Event()  # set when the ZIP code changes


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "weatherpi-alert"})
    with urllib.request.urlopen(request, timeout=10) as response:
        return json.load(response)


def lookup(zip_code):
    if len(zip_code) != 5 or not zip_code.isdigit():
        raise ValueError("enter a 5 digit ZIP code")
    place = get(f"https://api.zippopotam.us/us/{zip_code}")["places"][0]
    point = f"{float(place['latitude']):.4f},{float(place['longitude']):.4f}"
    station = get(get(f"{NWS}/points/{point}")["properties"]["observationStations"])
    return {"zip": zip_code, "place": f"{place['place name']} {place['state abbreviation']}",
            "point": point, "station": station["features"][0]["id"]}


OUTLOOK = "https://www.spc.noaa.gov/products/outlook/day1otlk_torn.lyr.geojson"
NORMAL_SECONDS, FAST_SECONDS = 60, 30  # NWS advises no faster than every 30


def inside(lon, lat, rings):
    """Ray casting over a polygon's rings, so that holes count as outside."""
    hit = False
    for ring in rings:
        for (x1, y1), (x2, y2) in zip(ring, ring[1:]):
            if (y1 > lat) != (y2 > lat) and lon < x1 + (lat - y1) * (x2 - x1) / (y2 - y1):
                hit = not hit
    return hit


def tornado_risk(point):
    """Today's SPC tornado probability here, in percent (0 if below 2)."""
    lat, lon = map(float, point.split(","))
    risk = 0
    for feature in get(OUTLOOK)["features"]:
        shape = feature.get("geometry") or {}
        try:
            percent = round(float(feature["properties"]["LABEL"]) * 100)
        except (KeyError, ValueError):
            continue  # hatched areas and "no risk" entries
        polygons = shape.get("coordinates", [])
        if shape.get("type") == "Polygon":
            polygons = [polygons]
        if any(inside(lon, lat, rings) for rings in polygons):
            risk = max(risk, percent)
    return risk


RISK_HOLD_SECONDS = 12 * 3600  # an evening forecast still counts overnight
risky_until = 0


def fallback(on, now):
    """What the board needs if the Pi goes silent: "K" or "T", then "M" and
    the minutes until the lights come on."""
    global risky_until
    if status.get("risk") or status["alert"] in ("A", "W"):
        risky_until = time.monotonic() + RISK_HOLD_SECONDS
    calm = status.get("risk") == 0 and time.monotonic() >= risky_until
    hour, minute = map(int, on.split(":"))
    wait = (hour * 60 + minute - now.hour * 60 - now.minute) % 1440
    return f"{'K' if calm else 'T'}M{wait:04d}"


def tornado_alerts(point):
    """Return (letter, expiry time) for the alerts at this point."""
    letter, until = "C", None
    for feature in get(f"{NWS}/alerts/active?point={point}")["features"]:
        alert = feature["properties"]
        if alert["status"] != "Actual" or alert["messageType"] == "Cancel":
            continue
        if alert["event"] == "Tornado Warning":
            letter = "W"
        elif alert["event"] == "Tornado Watch" and letter != "W":
            letter = "A"
        else:
            continue
        end = datetime.fromisoformat(alert["ends"] or alert["expires"])
        until = max(until, end) if until else end
    return letter, until


def conditions(station):
    """Return (temperature in F or None, description)."""
    now = get(f"{station}/observations/latest")["properties"]
    celsius = now["temperature"]["value"]
    temp = None if celsius is None else round(celsius * 9 / 5 + 32)
    return temp, now["textDescription"]


def lights_on(on, off, now):
    """Times are "HH:MM" strings. The on period may run past midnight."""
    if on == off:
        return True
    if on < off:
        return on <= now < off
    return now >= on or now < off


def frame(idle, now, temp, sky="", risk=None):
    """Colors for the 10 pixels: 0 off, 1 green, 2 blue, 3 orange, 4 white, 5 purple,
    6 red, 7 yellow, 8 warm glow, 9 cyan."""
    if idle == "off" or idle in BOARD_MODES:
        return "0" * 10
    if idle == "mood":
        sky = sky.lower()
        for words, color in ((("thunder",), "5"), (("snow", "ice", "sleet"), "4"),
                             (("rain", "drizzle", "shower"), "2"), (("fog", "mist", "haze"), "4"),
                             (("cloud", "overcast"), "9"), (("clear", "sunny", "fair"), "7")):
            if any(word in sky for word in words):
                return color * 10
        return "4000000000"
    if idle == "tempcolor":
        if temp is None:
            return "4000000000"
        color = ("2" if temp <= 32 else "9" if temp <= 50 else "1" if temp <= 70
                 else "3" if temp <= 85 else "6")
        return color * 10
    if idle == "risk":
        if risk is None:
            return "4000000000"
        count, color = ((10, "6") if risk >= 15 else (7, "6") if risk >= 10 else
                        (5, "7") if risk >= 5 else (3, "7") if risk >= 2 else (1, "1"))
        return (color * count).ljust(10, "0")
    if idle == "seconds":
        dot = now.second // 6
        return "0" * dot + "9" + "0" * (9 - dot)
    if idle == "clock":  # pixels 0-3 hour (8 4 2 1), 4-9 minute (32 16 8 4 2 1)
        hour = f"{now.hour % 12 or 12:04b}".replace("1", "2")
        return hour + f"{now.minute:06b}"
    if idle == "temp":  # tens for 2 seconds, ones for 2 seconds, 1 second gap
        if temp is None:
            return "5000000000"
        tens, ones = divmod(min(abs(temp), 109), 10)
        phase = now.second % 5
        if phase == 4:
            return "0" * 10
        count, color = (tens, "3") if phase < 2 else (ones, "4")
        if temp < 0:
            color = "2"
        return (color * count).ljust(10, "0")
    return "1000000000"


PAGE = """<!doctype html>
<html lang="en" data-bs-theme="dark">
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>weatherpi</title>
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
<meta name="apple-mobile-web-app-title" content="weatherpi">
<link rel="stylesheet" href="https://cdn.jsdelivr.net/npm/bootstrap@5.3.3/dist/css/bootstrap.min.css"
 integrity="sha384-QWTKZyjpPEjISv5WaRU9OFeRpok6YctnYmDr5pNlyT2bRjXh0JMhjY6hW+ALEwIH" crossorigin="anonymous">
<body>
<nav class="navbar bg-body-tertiary mb-4"><div class="container" style="max-width:34rem">
<span class="navbar-brand">&#127786;&#65039; weatherpi <small class="text-body-secondary">{time}</small></span>
<button type="button" class="btn btn-outline-secondary btn-sm ms-auto me-3"
 onclick="location.replace('/')">&#8635; Refresh</button>
<form method="post" action="/nightlight" class="form-check form-switch mb-0">
<input class="form-check-input" type="checkbox" role="switch" id="nightlight" name="on"
 onchange="this.form.submit()" {checked}>
<label class="form-check-label" for="nightlight">Night light</label>
</form>
</div></nav>
<main class="container pb-4" style="max-width:34rem">
<details class="card mb-3"><summary class="card-header">Night light options</summary>
<form class="card-body" onchange="fetch('/nightcolor',
 {{method: 'POST', body: new URLSearchParams(new FormData(this))}})" onsubmit="return false">
<label class="form-label" for="level">Brightness</label>
<input type="range" class="form-range mb-3" id="level" name="level" min="10" max="100" value="{level}">
<label class="form-label" for="hue">Color</label>
<div class="rounded" style="height:.6rem;background:linear-gradient(to right,red,#ff0,lime,#0ff,blue,#f0f,red)"></div>
<input type="range" class="form-range" id="hue" name="hue" min="0" max="255" value="{hue}">
</form></details>
<p class="text-info" role="status">{message}</p>
<p class="text-center"><span id="link" class="badge text-bg-secondary">Checking board...</span></p>
<script>
async function link() {{
  let text = "Cannot reach the Pi", color = "secondary";
  try {{
    const ok = await (await fetch("/link", {{signal: AbortSignal.timeout(4000)}})).json();
    text = ok ? "Circuit Playground connected" : "Circuit Playground not responding";
    color = ok ? "success" : "danger";
  }} catch (e) {{}}
  const badge = document.getElementById("link");
  badge.textContent = text;
  badge.className = "badge text-bg-" + color;
}}
link();
setInterval(link, 5000);
</script>
<div class="alert alert-{color} text-center">
<div class="small">{place}</div>
<div class="fs-3 fw-bold">Alert: {alert}</div>
<div>{weather}</div>
</div>
<ul class="nav nav-tabs nav-fill mb-3">
<li class="nav-item"><button type="button" class="nav-link" data-tab="test">Test</button></li>
<li class="nav-item"><button type="button" class="nav-link" data-tab="settings">Settings</button></li>
<li class="nav-item"><button type="button" class="nav-link" data-tab="idle">Idle</button></li>
<li class="nav-item"><button type="button" class="nav-link" data-tab="fun">Fun</button></li>
<li class="nav-item"><button type="button" class="nav-link px-1" data-tab="feedback">Feedback</button></li>
<li class="nav-item"><button type="button" class="nav-link px-1" data-tab="room">Room</button></li>
<li class="nav-item"><button type="button" class="nav-link" data-tab="log">Log</button></li>
</ul>
<section id="tab-log" hidden>
<div class="card"><div class="card-body">
<p class="form-text">Restarts and problems, newest first (Central time). Reload to update.</p>
<table class="table table-striped table-sm small mb-0">
<thead><tr><th>When</th><th>What happened</th></tr></thead>
<tbody>{events}</tbody>
</table>
</div></div>
</section>
<style>.nav-tabs {{ font-size: .85rem }} .nav-tabs .nav-link {{ padding-left: 2px; padding-right: 2px }}</style>
<section id="tab-room" hidden>
<div class="card"><div class="card-body">
<p class="form-text">Room temperature from the board's sensor (approximate), every 15 minutes,
newest first (Central time). Reload to update.</p>
<table class="table table-striped table-sm mb-0">
<thead><tr><th>When</th><th>Temperature</th></tr></thead>
<tbody>{room}</tbody>
</table>
</div></div>
</section>
<section id="tab-feedback" hidden>
<div class="card"><div class="card-body">
<p class="form-text">Button presses and waves, newest first (Central time). Reload to update.</p>
<table class="table table-striped table-sm mb-0">
<thead><tr><th>When</th><th>Feedback</th></tr></thead>
<tbody>{feedback}</tbody>
</table>
</div></div>
</section>
<section id="tab-settings" hidden>
<form id="settings" class="card" onchange="save(this, event)" onsubmit="return false"><div class="card-body">
<h2 class="card-title h5 mb-3">Settings</h2>
<p id="saved" class="small text-info" role="status">Changes save by themselves.</p>
<div class="row g-3">
<div class="col-6"><label class="form-label" for="on">Lights on at</label>
<input class="form-control" type="time" id="on" name="on" value="{on}" required></div>
<div class="col-6"><label class="form-label" for="off">Lights off at</label>
<input class="form-control" type="time" id="off" name="off" value="{off}" required></div>
<div class="col-12 form-text mt-1">Central time. Same time for both = always on.
Tornado watches and warnings still show.</div>
<div class="col-12"><label class="form-label" for="zip">Alert ZIP code</label>
<input class="form-control" id="zip" name="zip" value="{zip}" pattern="[0-9]{{5}}" inputmode="numeric"></div>
<div class="col-12"><label class="form-label" for="adjust">Room temperature adjustment (&deg;F)</label>
<input class="form-control" type="number" id="adjust" name="adjust" value="{adjust}" min="-30" max="30" required>
<div class="form-text">Added to the board's reading. If it shows 76 and your thermostat shows 69, use -7.</div></div>
</div></div></form>
</section>
<section id="tab-idle" hidden>
<div class="card"><div class="card-body">
<h2 class="card-title h5">When idle</h2>
<form method="post" action="/">
<select class="form-select mb-3" id="idle" name="idle" aria-label="When idle"
 onchange="this.form.submit()">{options}</select>
</form>
<p>{selected}</p>
<details class="small text-body-secondary">
<summary>Other options</summary>
<dl class="mt-2 mb-0">{descriptions}</dl>
</details>
</div></div>
</section>
<section id="tab-test" hidden>
<form method="post" action="/test" class="card"><div class="card-body">
<h2 class="card-title h5">Test the board</h2>
<p class="form-text">Each test lasts 30 seconds and makes real sounds.
A real watch or warning overrides it.</p>
<div class="btn-group w-100">
<button class="btn btn-outline-success" name="test" value="C">Clear</button>
<button class="btn btn-outline-warning" name="test" value="A">Watch</button>
<button class="btn btn-outline-danger" name="test" value="W">Warning</button>
</div></div></form>
<details class="card mt-3"><summary class="card-header">How This Works</summary>
<div class="card-body small">
<h3 class="h6">Checking for tornadoes</h3>
<ul>
<li>The Pi asks the National Weather Service about your ZIP code's central point every 60 seconds.</li>
<li>It checks every 30 seconds if today's tornado outlook is 2% or more, a watch or warning is active,
or checks are failing. The outlook is updated every 30 minutes.</li>
</ul>
<h3 class="h6">What the board does</h3>
<ul>
<li><b>Watch</b> (tornadoes possible): solid yellow and three beeps. At bedtime the yellow blinks.</li>
<li><b>Warning</b> (take shelter now): flashing red and a siren, day or night.</li>
<li><b>Mute:</b> press a button or wave over the board (waving needs some light). The siren stays off
until the alert is clear; the red keeps flashing. Muting a watch does not mute a warning.</li>
<li><b>Bedtime</b> (set on the Settings tab): idle lights are off.</li>
<li>A real watch or warning overrides tests and tunes.</li>
<li><b>Night light</b> (switch at the top, or either board button): stays on day or night. A watch,
a warning or the purple fault blinking overrides it. During a warning a button only mutes.</li>
</ul>
<h3 class="h6">When something is wrong</h3>
<ul>
<li><b>All lights blink purple</b> if the Pi is silent for 90 seconds, or alert checks fail for 5 minutes.</li>
<li>At bedtime it stays dark instead, if no tornado risk, watch or warning was seen in the last 12 hours.
It starts blinking at lights-on time if the problem remains.</li>
<li>A warning already showing stays on if the Pi goes silent.</li>
<li><b>A completely dark board in the daytime may mean the Pi has lost power</b>, unless the idle
option is Off.</li>
</ul>
<p class="mb-0"><b>Use this only as a secondary, extra tornado warning.</b> It does not replace official warnings
such as phone emergency alerts, a NOAA weather radio or outdoor sirens. It can fail, for example when
the power or internet goes out.</p>
</div></details>
</section>
<section id="tab-fun" hidden>
<form method="post" action="/sound" class="card"><div class="card-body">
<h2 class="card-title h5">Just for fun</h2>
<div class="nav nav-pills nav-fill mb-3">
<button type="button" class="nav-link" data-sub="tunes">Tunes</button>
<button type="button" class="nav-link" data-sub="effects">Game Effects</button>
</div>
<div id="sub-tunes"><div class="d-grid gap-2">{tunes}</div></div>
<div id="sub-effects" hidden><div class="d-grid gap-2">{effects}</div></div>
</div></form>
</section>
<script>
function show(name) {{
  for (const b of document.querySelectorAll("[data-tab]")) {{
    const on = b.dataset.tab === name;
    b.classList.toggle("active", on);
    document.getElementById("tab-" + b.dataset.tab).hidden = !on;
  }}
  sessionStorage.setItem("tab", name);
}}
for (const b of document.querySelectorAll("[data-tab]")) b.onclick = () => show(b.dataset.tab);
document.addEventListener("invalid", () => show("settings"), true);
show(sessionStorage.getItem("tab") || "test");
async function save(form, event) {{
  const note = document.getElementById("saved");
  if (!form.checkValidity()) {{ note.textContent = "Not saved: check the values."; return; }}
  try {{
    const reply = await fetch("/", {{method: "POST", body: new URLSearchParams(new FormData(form))}});
    if (!reply.ok) throw new Error();
    const page = new DOMParser().parseFromString(await reply.text(), "text/html");
    note.textContent = page.querySelector("main p[role=status]").textContent;
    // A new ZIP code changes the banner, so load the page again.
    if (event.target.name === "zip" && note.textContent === "Saved.") location.replace("/");
  }} catch (e) {{ note.textContent = "Not saved: cannot reach the Pi."; }}
}}
function showSub(name) {{
  for (const b of document.querySelectorAll("[data-sub]")) {{
    const on = b.dataset.sub === name;
    b.classList.toggle("active", on);
    document.getElementById("sub-" + b.dataset.sub).hidden = !on;
  }}
  sessionStorage.setItem("sub", name);
}}
for (const b of document.querySelectorAll("[data-sub]")) b.onclick = () => showSub(b.dataset.sub);
showSub(sessionStorage.getItem("sub") || "tunes");
</script>
</main>
</body></html>
"""


TESTS = {"C": "Clear", "A": "Watch", "W": "Warning"}
TEST_SECONDS = 30
test = {"letter": "", "until": 0, "restart": False, "sound": ""}
TUNES = {"a": "Ode to Joy", "b": "F&uuml;r Elise", "c": "Beethoven's 5th",
         "d": "Korobeiniki (Tetris)", "e": "Happy Birthday",
         "k": "Twinkle Twinkle", "l": "Jingle Bells", "m": "William Tell",
         "n": "Mountain King", "o": "Can-Can"}
EFFECTS = {"f": "Coin", "g": "Jump", "h": "Laser", "i": "Power-up", "j": "Game over",
           "p": "Extra life", "q": "Level complete", "r": "Teleport",
           "s": "Explosion", "t": "Treasure"}


def take_sound():
    """The requested sound, once. Dropped during a real watch or warning."""
    with lock:
        sound, test["sound"] = test["sound"], ""
        return "" if status["alert"] in ("A", "W") else sound


def buttons(sounds):
    return "".join(f'<button class="btn btn-outline-info" name="sound" value="{key}">{name}</button>'
                   for key, name in sounds.items())


def board_letter():
    """What the board should show. A real watch or warning always ends a test."""
    with lock:
        real = status["alert"]
        if test["letter"] and (real in ("A", "W") or time.monotonic() > test["until"]):
            test.update(letter="", restart=True)
        # A clear first resets the board, so no mute carries over into what follows.
        prefix = "C" if test["restart"] else ""
        test["restart"] = False
        return prefix + (test["letter"] or real)


def linked():
    """True if the board has replied in the last 10 seconds."""
    return time.monotonic() - status.get("heard", float("-inf")) < 10


def icon(size=180):
    """The home screen icon, a white tornado on blue, built as a PNG."""
    # Funnel bands as (center x, top y, width), drawn as rounded bars.
    bands = ((90, 32, 132), (98, 55, 108), (88, 78, 84), (80, 101, 62),
             (90, 124, 40), (100, 147, 20))
    rows = bytearray()
    for y in range(size):
        rows.append(0)  # PNG filter type for this row: none
        for x in range(size):
            color = (20, 52 + y // 3, 110 + y // 2)
            for cx, top, width in bands:
                nearest = max(cx - width / 2 + 8, min(x, cx + width / 2 - 8))
                if (x - nearest) ** 2 + (y - top - 8) ** 2 <= 64:
                    color = (255, 255, 255)
            rows.extend(color)

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(rows)))
            + chunk(b"IEND", b""))


ICON = icon()


class Web(BaseHTTPRequestHandler):
    def page(self, message=""):
        with lock:
            values = {key: html.escape(value) for key, value in settings.items()}
            alert = {"C": "clear", "A": "TORNADO WATCH", "W": "TORNADO WARNING",
                     "E": "unknown"}[status["alert"]]
            weather = status["weather"]
            risk = status.get("risk")
            outlook = ("not available" if risk is None else
                       f"{risk}%" if risk else "below 2%")
            fast = bool(risk) or status["alert"] != "C"
            outlook += f" (checking alerts every {FAST_SECONDS if fast else NORMAL_SECONDS} s)"
            weather_line = f"{weather} · Tornado outlook today: {outlook}"
            values["color"] = {"C": "success", "A": "warning", "W": "danger",
                               "E": "secondary"}[status["alert"]]
        values["options"] = "".join(
            f'<option value="{key}"{" selected" if key == values["idle"] else ""}>{name}</option>'
            for key, name in IDLE_MODES.items())
        if not message and test["letter"]:
            message = (f"Testing {TESTS[test['letter']]}. It ends by itself "
                       f"within {TEST_SECONDS} seconds.")
        values["checked"] = "checked" if values["nightlight"] == "1" else ""
        values["place"] = values["place"] or "Location: enter a ZIP code and save"
        body = PAGE.format(message=html.escape(message), alert=alert,
                           tunes=buttons(TUNES), effects=buttons(EFFECTS),
                           feedback=feedback_rows(), room=room_rows(), events=event_rows(),
                           selected=IDLE_INFO.get(values["idle"], ("", ""))[1],
                           descriptions="".join(f"<dt>{name}</dt><dd>{text}</dd>"
                                                for key, (name, text) in IDLE_INFO.items()
                                                if key != values["idle"]),
                           weather=html.escape(weather_line),
                           time=datetime.now(TIMEZONE).strftime("%H:%M"), **values).encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path.startswith("/apple-touch-icon"):
            self.send_response(200)
            self.send_header("Content-Type", "image/png")
            self.send_header("Content-Length", str(len(ICON)))
            self.end_headers()
            self.wfile.write(ICON)
            return
        if self.path != "/link":
            return self.page()
        body = json.dumps(linked()).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        length = min(int(self.headers.get("Content-Length", 0)), 1000)
        form = {k: v[0] for k, v in parse_qs(self.rfile.read(length).decode()).items()}
        if self.path == "/test":
            letter = form.get("test")
            with lock:
                if letter in TESTS and status["alert"] not in ("A", "W"):
                    test.update(letter=letter, restart=True,
                                until=time.monotonic() + TEST_SECONDS)
            self.send_response(303)  # so that refreshing does not repeat the test
            self.send_header("Location", "/")
            self.end_headers()
            return
        if self.path == "/nightlight":
            with lock:
                settings["nightlight"] = "1" if "on" in form else "0"
                CONFIG.write_text(json.dumps(settings))
            self.send_response(303)
            self.send_header("Location", "/")
            self.end_headers()
            return
        if self.path == "/nightcolor":
            with lock:
                for key, (low, high) in NIGHT_RANGES.items():
                    if form.get(key, "").isdigit():
                        settings[key] = str(max(low, min(high, int(form[key]))))
                CONFIG.write_text(json.dumps(settings))
            self.send_response(204)  # the sliders save without reloading
            self.end_headers()
            return
        if self.path == "/sound":
            sound = form.get("sound")
            with lock:
                if sound in TUNES | EFFECTS and status["alert"] not in ("A", "W"):
                    # A sound ends any running test.
                    test.update(sound=sound, letter="", restart=True)
            self.send_response(303)
            self.send_header("Location", "/")
            self.end_headers()
            return
        new, message = {}, "Saved."
        for key in ("on", "off"):
            if key not in form:
                continue  # the Idle tab sends only its own choice
            try:
                new[key] = datetime.strptime(form.get(key, ""), "%H:%M").strftime("%H:%M")
            except ValueError:
                message = "Saved, except an invalid time."
        if "adjust" in form:
            try:
                new["adjust"] = str(max(-30, min(30, int(form["adjust"]))))
            except ValueError:
                message = "Saved, except an invalid temperature adjustment."
        if form.get("idle") in IDLE_MODES:
            new["idle"] = form["idle"]
        zip_code = form.get("zip", "").strip()
        # An older config has no ZIP, so a blank box keeps the current location.
        if zip_code and zip_code != settings["zip"]:
            try:
                new.update(lookup(zip_code))
            except Exception as error:
                message = f"Saved, but the ZIP lookup failed: {error}"
        with lock:
            changed = new.get("point", settings["point"]) != settings["point"]
            settings.update(new)
            CONFIG.write_text(json.dumps(settings))
            if changed:
                moved.set()
        self.page(message)


DATABASE = Path.home() / ".weatherpi.db"  # outside the repo
INPUTS = {"l": "Left button", "r": "Right button", "h": "Hand wave"}


def query(sql, values=()):
    with closing(sqlite3.connect(DATABASE, timeout=5)) as db, db:
        db.execute("CREATE TABLE IF NOT EXISTS feedback (at TEXT, what TEXT)")
        db.execute("CREATE TABLE IF NOT EXISTS room (at TEXT, temp INTEGER)")
        db.execute("CREATE TABLE IF NOT EXISTS events (at TEXT, what TEXT)")
        return db.execute(sql, values).fetchall()


def record(reply):
    """Save each button press or wave in the board's reply."""
    for char in reply:
        if char in "yn":  # a button switched the night light
            with lock:
                settings["nightlight"] = "1" if char == "y" else "0"
                CONFIG.write_text(json.dumps(settings))
        what = INPUTS.get(char.lower())
        if not what:
            continue
        if char.isupper():
            what += " (muted the siren)"
        try:
            at = datetime.now(TIMEZONE).strftime("%Y-%m-%d %H:%M:%S")
            query("INSERT INTO feedback VALUES (?, ?)", (at, what))
        except sqlite3.Error as error:  # never let this stop the alerts
            print("Could not save feedback:", error)


def feedback_rows():
    """Table rows for the newest 100 entries."""
    try:
        rows = query("SELECT at, what FROM feedback ORDER BY rowid DESC LIMIT 100")
    except sqlite3.Error:
        return '<tr><td colspan="2">Could not read the database.</td></tr>'
    return "".join(f"<tr><td>{html.escape(at)}</td><td>{html.escape(what)}</td></tr>"
                   for at, what in rows) or '<tr><td colspan="2">Nothing yet.</td></tr>'


ROOM_SECONDS = 15 * 60
room_due = 0  # when to ask the board for the temperature
unread = ""   # tail of the board's replies, in case a reading arrives in pieces


def record_room(reply):
    """Save a room temperature, which the board sends as "=72;"."""
    global room_due, unread
    unread += reply
    for temp in re.findall(r"=(-?\d+);", unread):
        try:
            at = datetime.now(TIMEZONE).strftime("%Y-%m-%d %H:%M:%S")
            query("INSERT INTO room VALUES (?, ?)", (at, int(temp)))
            room_due = time.monotonic() + ROOM_SECONDS
        except sqlite3.Error as error:  # never let this stop the alerts
            print("Could not save temperature:", error)
    start = unread.rfind("=")
    unread = unread[start:][:8] if start > unread.rfind(";") else ""


def room_request():
    """ "F" when a reading is due. Asks again in a minute if none arrives."""
    global room_due
    if time.monotonic() < room_due:
        return ""
    room_due = time.monotonic() + 60
    return "F"


def room_rows():
    """Table rows for the newest 500 readings."""
    try:
        rows = query("SELECT at, temp FROM room ORDER BY at DESC LIMIT 500")
    except sqlite3.Error:
        return '<tr><td colspan="2">Could not read the database.</td></tr>'
    return "".join(f"<tr><td>{html.escape(at)}</td><td>{temp}&deg;F</td></tr>"
                   for at, temp in rows) or '<tr><td colspan="2">Nothing yet.</td></tr>'


# Troubleshooting log, kept across restarts and power cuts.
ALIVE = Path.home() / ".weatherpi.alive"  # time the main loop last ran
diag = {"tick": None, "started": 0, "next": 0, "linked": None,
        "checks_ok": True, "power": "throttled=0x0"}


def stamp():
    return datetime.now(TIMEZONE).strftime("%Y-%m-%d %H:%M:%S")


def log_event(what):
    print("Event:", what)
    try:
        query("INSERT INTO events VALUES (?, ?)", (stamp(), what))
    except sqlite3.Error as error:  # never let this stop the alerts
        print("Could not save event:", error)


def network():
    """For example "eth0 down, wlan0 up"."""
    try:
        return ", ".join(f"{p.name} {(p / 'operstate').read_text().strip()}"
                         for p in sorted(Path("/sys/class/net").iterdir()) if p.name != "lo")
    except OSError:
        return "unknown"


def watchdog(main_thread):
    """Record where the main loop is stuck, if it ever stops."""
    reported = None
    while True:
        time.sleep(30)
        tick = diag["tick"]
        if tick and tick != reported and time.monotonic() - tick > 120:
            stack = traceback.extract_stack(sys._current_frames()[main_thread])[-4:]
            log_event("Program stuck in " + " < ".join(f"{f.name}:{f.lineno}" for f in reversed(stack)))
            reported = tick


def start_diagnostics():
    try:
        last = ALIVE.read_text().strip() or "unknown"
    except OSError:  # first run
        last = "unknown"
    try:
        up = int(float(Path("/proc/uptime").read_text().split()[0]) // 60)
    except (OSError, ValueError):
        up = "?"
    log_event(f"Program started. Pi up {up} min. Last running before this: {last}")
    diag["started"] = time.monotonic()
    threading.Thread(target=watchdog, args=(threading.get_ident(),), daemon=True).start()


def diagnose():
    """Called on every pass of the main loop. Logs changes only."""
    now = time.monotonic()
    if diag["tick"] and now - diag["tick"] > 30:
        log_event(f"Program paused for {now - diag['tick']:.0f} seconds")
    diag["tick"] = now
    if now - diag["started"] > 20 and linked() != diag["linked"]:
        diag["linked"] = linked()
        log_event("Board is replying" if diag["linked"]
                  else "Board stopped replying (check USB cable and power)")
    if now >= diag["next"]:
        diag["next"] = now + 60
        try:
            ALIVE.write_text(stamp())
            power = subprocess.run(["vcgencmd", "get_throttled"], capture_output=True,
                                   text=True, timeout=5).stdout.strip()
            if power and power != diag["power"]:
                diag["power"] = power
                log_event(f"Power problem flags changed: {power}")
        except (OSError, subprocess.SubprocessError) as error:
            print("Health check failed:", error)


def event_rows():
    """Table rows for the newest 200 events."""
    try:
        rows = query("SELECT at, what FROM events ORDER BY rowid DESC LIMIT 200")
    except sqlite3.Error:
        return '<tr><td colspan="2">Could not read the database.</td></tr>'
    return "".join(f"<tr><td>{html.escape(at)}</td><td>{html.escape(what)}</td></tr>"
                   for at, what in rows) or '<tr><td colspan="2">Nothing yet.</td></tr>'


class Board:
    port = None

    def send(self, text):
        try:
            if self.port is None:
                self.port = serial.Serial(PORT, 9600, write_timeout=2)
                time.sleep(2)
            self.port.write(text.encode())
            if self.port.in_waiting:
                reply = self.port.read(self.port.in_waiting).decode("ascii", "ignore")
                if "." in reply:
                    status["heard"] = time.monotonic()
                record(reply)
                record_room(reply)
        except (OSError, serial.SerialException) as error:
            print("Board not reachable:", error)
            if diag["linked"]:
                log_event(f"USB error: {error}")
            self.port = None


def main():
    board = Board()
    if "--test" in sys.argv:
        for letter, name in (("A", "watch"), ("W", "warning"), ("C", "clear")):
            print("Testing", name)
            board.send(letter)
            time.sleep(20)
        return

    if CONFIG.exists():
        settings.update(json.loads(CONFIG.read_text()))
    if settings["idle"] == "night":  # now a switch instead of an idle option
        settings.update(idle="status", nightlight="1")
    server = ThreadingHTTPServer(("", WEB_PORT), Web)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print("Web page on port", WEB_PORT)
    start_diagnostics()

    until = None
    last_ok = float("-inf")  # when alerts were last fetched
    next_alerts = next_conditions = next_risk = 0
    while True:
        diagnose()
        with lock:
            if moved.is_set():  # forget everything about the old location
                moved.clear()
                until = None
                last_ok = float("-inf")
                next_alerts = next_conditions = next_risk = 0
                status.update(alert="E", temp=None, weather="not checked yet", risk=None)
            current = dict(settings)
        if current["point"] and time.monotonic() >= next_risk:
            next_risk = time.monotonic() + 1800
            try:
                status["risk"] = tornado_risk(current["point"])
            except Exception as error:
                print("Outlook check failed:", error)
                next_risk = time.monotonic() + 300  # keep the last value meanwhile
        fast = bool(status.get("risk")) or status["alert"] != "C"
        interval = FAST_SECONDS if fast else NORMAL_SECONDS
        # Never wait longer than the current interval, even if just sped up.
        next_alerts = min(next_alerts, time.monotonic() + interval)
        if current["point"] and time.monotonic() >= next_alerts:
            next_alerts = time.monotonic() + interval
            try:
                status["alert"], until = tornado_alerts(current["point"])
                last_ok = time.monotonic()
                if not diag["checks_ok"]:
                    diag["checks_ok"] = True
                    log_event("Alert checks working again")
            except Exception as error:
                print("Alert check failed:", error)
                if diag["checks_ok"]:
                    diag["checks_ok"] = False
                    log_event(f"Alert check failed: {error}. Network: {network()}")
                # Keep an unexpired watch or warning; otherwise show the fault.
                # One failed check is not a fault; five minutes of them is.
                if (not (until and until > datetime.now(timezone.utc))
                        and time.monotonic() - last_ok > 300):
                    if status["alert"] != "E":
                        log_event("No alert data for 5 minutes: board told to show purple")
                    status["alert"] = "E"
        if current["station"] and time.monotonic() >= next_conditions:
            next_conditions = time.monotonic() + 600
            try:
                temp, text = conditions(current["station"])
                shown = "?" if temp is None else f"{temp}F"
                status.update(temp=temp, weather=f"{shown} {text}")
            except Exception as error:
                print("Weather check failed:", error)
                status.update(temp=None, weather="unavailable")
        now = datetime.now(TIMEZONE)
        day = lights_on(current["on"], current["off"], now.strftime("%H:%M"))
        board.send(f"O{int(current['adjust']) + 50:02d}"
                   + ("Y" if current["nightlight"] == "1" else "N")
                   + f"H{int(current['hue']):03d}{int(current['level']):03d}"
                   + ("D" if day else "Q") + fallback(current["on"], now) + board_letter()
                   + "I" + BOARD_MODES.get(current["idle"], "0")
                   + "P" + frame(current["idle"], now, status["temp"],
                                 status["weather"], status.get("risk")) + take_sound()
                   + room_request())
        time.sleep(1)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
