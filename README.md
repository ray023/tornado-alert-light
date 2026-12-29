# tornado-alert-light

A Raspberry Pi watches National Weather Service tornado alerts and drives an Adafruit Circuit Playground Classic over USB. A web page on the Pi controls it. The board also serves as a night light, clock and gadget when the weather is quiet.

**Use this only as a secondary, extra tornado warning.** It does not replace official warnings such as phone emergency alerts, a NOAA weather radio or outdoor sirens. It can fail, for example when the power or internet goes out.

## Contents

- [Files and hardware](#files-and-hardware)
- [Set up from scratch](#set-up-from-scratch)
- [Alerts and lights](#alerts-and-lights)
- [Board controls](#board-controls)
- [Web app](#web-app)
- [Idle options](#idle-options)
- [Data and privacy](#data-and-privacy)
- [Maintenance](#maintenance)
- [Troubleshooting](#troubleshooting)
- [How the Pi and board talk](#how-the-pi-and-board-talk)
- [Known limits](#known-limits)

## Files and hardware

| File | What it is |
|---|---|
| `sketch/weather.py` | Pi program: alerts, weather, web app, databases |
| `sketch/sketch.ino` | Circuit Playground program |
| `sketch/weatherpi.service` | Starts `weather.py` at boot |

- Raspberry Pi 2 Model B, microSD card, 5 V power supply (2 A or more)
- Ethernet or a USB Wi-Fi adapter
- Adafruit Circuit Playground Classic (ATmega32u4) and a USB **data** cable

## Set up from scratch

1. Flash **Raspberry Pi OS Lite (32-bit)** with Raspberry Pi Imager. Set hostname `weatherpi`, user `admin`, network and SSH.
2. On the Pi, install the tools:
   ```
   sudo apt update && sudo apt install -y git curl python3-serial
   mkdir -p ~/.local/bin
   curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=$HOME/.local/bin sh
   export PATH="$HOME/.local/bin:$PATH"
   URL=https://adafruit.github.io/arduino-board-index/package_adafruit_index.json
   arduino-cli core update-index --additional-urls $URL
   arduino-cli core install arduino:avr adafruit:avr --additional-urls $URL
   arduino-cli lib install "Adafruit Circuit Playground"
   ```
3. Get this repository into `/home/admin/tornado-alert-light`. It is private, so the Pi needs a deploy key or another GitHub login.
4. Plug in the board and upload its program:
   ```
   cd ~/tornado-alert-light
   arduino-cli compile --upload -p /dev/ttyACM0 --fqbn adafruit:avr:circuitplay32u4cat sketch
   ```
5. Install the service:
   ```
   sudo cp sketch/weatherpi.service /etc/systemd/system/
   sudo systemctl daemon-reload
   sudo systemctl enable --now weatherpi
   ```
6. Open `http://<Pi address>:8080`, go to **Settings** and enter your ZIP code (US only). Reserve the Pi's IP address in your router.

On an iPhone, open the page in Safari, then **Share > Add to Home Screen**. Use the page's **Refresh** button to reload it.

## Alerts and lights

### Checking

- The Pi asks for alerts at the central point of your ZIP code every **60 seconds**.
- It checks every **30 seconds** when today's Storm Prediction Center tornado outlook is 2% or more, a watch or warning is active, or checks are failing.
- The outlook is refreshed every 30 minutes, outside temperature and conditions every 10.

### What takes priority

Highest first:

| Priority | Board shows | When |
|---|---|---|
| 1 | Flashing red and a siren | Tornado **warning**, day or night |
| 2 | Solid yellow and three beeps (blinking at bedtime) | Tornado **watch** |
| 3 | All lights blinking purple | Disconnected (see below) |
| 4 | Night light | Night light switched on |
| 5 | Nothing | Bedtime |
| 6 | The chosen idle option | Everything is clear |

A single blue light means the board is waiting to hear from the Pi.

### Disconnected

- The board counts as disconnected if the Pi is silent for **90 seconds**, or alert checks fail for **5 minutes** (for example, no internet).
- At bedtime the purple stays off if no tornado risk, watch or warning was seen in the last 12 hours. It starts at lights-on time if the problem remains.
- A warning already showing stays on if the Pi goes silent.
- The board is powered by the Pi. **If the Pi loses power, the board goes dark.**

## Board controls

| Action | During a tornado warning | Otherwise |
|---|---|---|
| Either button | Mutes the siren until the alert is clear | Turns the night light on or off |
| Wave a hand over the board | Mutes the siren (needs some room light) | Nothing |

The red keeps flashing when muted. Muting does not carry over from a watch to a warning.

## Web app

The top of the page has a **Refresh** button, the **Night light** switch, collapsible **brightness and color** sliders, the board's connection status and the current alert, weather and outlook.

| Tab | What it does |
|---|---|
| Test | Test clear, watch and warning (30 seconds, real sounds). "How This Works" |
| Settings | Lights on and off times (same time for both = always on), ZIP code, room temperature adjustment. Saves by itself |
| Idle | Choose what the lights show when all is clear. Saves by itself |
| Fun | 10 tunes and 10 game effects, each under 10 seconds |
| Feedback | When a button was pressed or a hand waved (latest 100) |
| Room | Room temperature every 15 minutes (latest 500) |

A real watch or warning overrides tests, tunes and effects.

**Tunes:** Ode to Joy, Für Elise, Beethoven's 5th, Korobeiniki, Happy Birthday, Twinkle Twinkle, Jingle Bells, William Tell, Mountain King, Can-Can (all public domain).

**Effects:** Coin, Jump, Laser, Power-up, Game over, Extra life, Level complete, Teleport, Explosion, Treasure (all original).

The page has no password. Anyone on your network can use it, so **do not forward port 8080 to the internet**. Its styling loads from a CDN, so it looks plain without internet.

## Idle options

| Option | What the lights do |
|---|---|
| Green light | One green light means all clear |
| Binary clock | See below |
| Outside temperature | Orange lights count tens, then white lights count ones. Blue means below zero |
| Off | No lights |
| Rainbow | Colors rotate around the ring |
| Breathing | Blue fades in and out |
| Comet | A dot with a fading tail circles the board |
| Twinkle | Random sparkles |
| Christmas | Alternating red and green |
| Weather mood | Yellow clear, cyan cloudy, blue rain, white snow or fog, purple thunder |
| Temperature color | Outside: blue 32°F or less, cyan to 50, green to 70, orange to 85, red above |
| Tornado risk meter | 1 green below 2%, 3 yellow at 2%, 5 at 5%, 7 red at 10%, all 10 at 15% or more |
| Sound meter | More lights for louder noise |
| Tilt ball | A light rolls to the low side |
| Room temperature | The board's reading: orange tens, then white ones |
| Seconds sweep | A dot goes around once a minute |

### Reading the binary clock

Hold the board with the USB port at the top and add up the lights that are on. Blue is the hour, green is the minutes. It is a 12-hour clock.

- **Left side, top to bottom:** hour 8, 4, 2, 1, then minute 32
- **Right side, bottom to top:** minute 16, 8, 4, 2, 1

For 7:25, the 2nd, 3rd and 4th lights on the left are blue (4+2+1). On the right, the bottom two and the top one are green (16+8+1).

## Data and privacy

These stay on the Pi and are **not** in this repository:

- `~/.weatherpi.json`: location and settings
- `~/.weatherpi.db`: feedback and room temperature history (SQLite)

The ZIP code is sent to zippopotam.us to get coordinates. The coordinates go to the National Weather Service.

### Temperature adjustment

The board's sensor is warmed by its own electronics. The **Room temperature adjustment** on the Settings tab is added to each reading (default -7°F). Compare with a thermostat and change it if needed. It stays approximate.

## Maintenance

```
systemctl status weatherpi          # is it running?
journalctl -u weatherpi -f          # live log
sudo systemctl restart weatherpi    # restart after changing weather.py
```

To upload a changed sketch:

```
sudo systemctl stop weatherpi
cd ~/tornado-alert-light
arduino-cli compile --upload -p /dev/ttyACM0 --fqbn adafruit:avr:circuitplay32u4cat sketch
sudo systemctl start weatherpi
```

Back up `~/.weatherpi.json` and `~/.weatherpi.db` separately if you want to keep them.

To change the time zone or bedtime defaults, edit `TIMEZONE` and `settings` near the top of `weather.py`. The default is US Central.

## Troubleshooting

| Problem | Try |
|---|---|
| Page does not load | Join the home Wi-Fi; check the Pi's IP address and `systemctl status weatherpi` |
| "Circuit Playground not responding" | Check the USB data cable; restart the service |
| Upload fails | Stop the service first; check `ls /dev/ttyACM*` for the port number |
| Pi drops off the network | Run `vcgencmd get_throttled`. Anything but `0x0` suggests a weak power supply or cable |
| Purple blinking | Check the Pi's internet connection and the log |
| Board completely dark in daytime | Check the Pi has power and the idle option is not Off |

## How the Pi and board talk

USB serial. Each second the Pi sends the current state.

| Pi sends | Meaning |
|---|---|
| `O` + 2 digits | Temperature adjustment, plus 50 |
| `Y` / `N` | Night light on / off |
| `H` + 6 digits | Night light color (3) and brightness % (3) |
| `D` / `Q` | Day / bedtime |
| `K` / `T` | No tornado expected / possible |
| `M` + 4 digits | Minutes until lights-on |
| `C` `A` `W` `E` | Clear, watch, warning, cannot check |
| `I` + 1 digit | Animation run on the board (0 = none) |
| `P` + 10 digits | Color of each pixel |
| `a` to `t` | Play a tune or effect |
| `F` | Send the room temperature |

| Board sends | Meaning |
|---|---|
| `.` | Status received |
| `l` `r` `h` | Left button, right button, wave (capital = it muted the siren) |
| `y` / `n` | A button switched the night light on / off |
| `=69;` | Room temperature in °F |

## Known limits

- Only the central point of the ZIP code is checked, not surrounding areas.
- US only (National Weather Service).
- "No tornado expected" comes from the last forecast received. If the Pi fails and the forecast worsens overnight, the board will not know.
- A shadow passing over the board can be mistaken for a wave and mute a warning siren.
- The alert path has test buttons, but they do not exercise reading real National Weather Service data.
