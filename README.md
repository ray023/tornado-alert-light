# weatherpi: tornado alert light

A Raspberry Pi watches National Weather Service tornado alerts and drives an Adafruit Circuit Playground Classic over USB. A web page on the Pi controls it.

**Use this only as a secondary, extra tornado warning.** It does not replace official warnings such as phone emergency alerts, a NOAA weather radio or outdoor sirens. It can fail, for example when the power or internet goes out.

## Files

| File | What it is |
|---|---|
| `sketch/weather.py` | Pi program: alerts, weather, web app, databases |
| `sketch/sketch.ino` | Circuit Playground program |
| `sketch/weatherpi.service` | Starts `weather.py` at boot |
| `projects/hot_hands/` | Hot Hands two-player game |

## Hardware

- Raspberry Pi 2 Model B, microSD card, 5 V power supply (2 A or more)
- Ethernet or a USB Wi-Fi adapter
- Adafruit Circuit Playground Classic (ATmega32u4) and a USB data cable

## Set up from scratch

1. Flash **Raspberry Pi OS Lite (32-bit)** with Raspberry Pi Imager. Set hostname `weatherpi`, user `admin`, network and SSH.
2. On the Pi:
   ```
   sudo apt update && sudo apt install -y git python3-serial
   curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=$HOME/.local/bin sh
   export PATH="$HOME/.local/bin:$PATH"
   URL=https://adafruit.github.io/arduino-board-index/package_adafruit_index.json
   arduino-cli core update-index --additional-urls $URL
   arduino-cli core install arduino:avr adafruit:avr --additional-urls $URL
   arduino-cli lib install "Adafruit Circuit Playground"
   ```
3. Get this repository into `/home/admin/circuit-playground`. It is private, so the Pi needs a deploy key or another GitHub login.
4. Upload the board program:
   ```
   cd ~/circuit-playground
   arduino-cli compile --upload -p /dev/ttyACM0 --fqbn adafruit:avr:circuitplay32u4cat sketch
   ```
5. Install the service:
   ```
   sudo cp sketch/weatherpi.service /etc/systemd/system/
   sudo systemctl daemon-reload
   sudo systemctl enable --now weatherpi
   ```
6. Open `http://<Pi address>:8080`, enter your ZIP code on the **Settings** tab and save. Reserve the Pi's IP address in your router.

On an iPhone, open the page in Safari, then **Share > Add to Home Screen**.

## Everyday commands

```
systemctl status weatherpi
journalctl -u weatherpi -f
sudo systemctl restart weatherpi
```

To upload to the board, stop the service first (`sudo systemctl stop weatherpi`), then start it again.

## Web app

| Tab | What it does |
|---|---|
| Test | Test clear, watch and warning; "How This Works" |
| Settings | Lights on and off times, ZIP code (US only) |
| Idle | What the lights show when all is clear |
| Fun | Tunes and game effects |
| Feedback | Button presses and waves |
| Room | Room temperature every 15 minutes (approximate, can read high) |

The page has no password. Anyone on your network can use it, so do not forward port 8080 to the internet. Its styling loads from a CDN, so it looks plain without internet.

## Alert behavior

- Checks the ZIP code's central point every 60 seconds, or every 30 when the SPC tornado outlook is 2% or more, a watch or warning is active, or checks are failing.
- **Watch:** solid yellow and three beeps (blinks at bedtime).
- **Warning:** flashing red and siren, day or night. A button or hand wave mutes the siren until the alert clears. Waving needs some light.
- **All purple blinking:** the Pi has been silent for 90 seconds, or checks have failed for 5 minutes.
- On a bedtime night with no tornado risk, watch or warning in the last 12 hours, the purple stays off until lights-on time.
- A warning already showing stays on if the Pi goes silent.
- The board is powered by the Pi, so it goes dark if the Pi loses power.
- Bedtime and displayed times use US Central time (`TIMEZONE` in `weather.py`).

## Data

These stay on the Pi and are **not** in this repository:

- `~/.weatherpi.json`: location and settings
- `~/.weatherpi.db`: feedback and room temperature history (SQLite)

The ZIP code is sent to zippopotam.us to get coordinates. Coordinates go to the National Weather Service.
