# Circuit Playground Classic

The user sends prompts from a web page and uploads to the board from a different computer. The board is not connected here, so never try to upload.

## Hardware

* Adafruit Circuit Playground Classic: ATmega32u4, 8 MHz, 3.3 V, 32 KB flash, 2.5 KB SRAM
* Not CircuitPython or MakeCode. Arduino C++ with the `Adafruit Circuit Playground` library
* Use the `CircuitPlayground` object for onboard hardware
* Keep SRAM use low. Put constant strings in flash with `F()`

## Code

The program is `sketch/sketch.ino`. Extra source files go in `sketch/`.

## After every code change

Run these in PowerShell, one command per call, exactly as written:

1. `C:\Users\USERNAME\tools\arduino-cli\arduino-cli.exe compile --fqbn adafruit:avr:circuitplay32u4cat sketch`
2. `git add -A`
3. `git commit -m "short description"`
4. `git push origin main`

Only commit if the compile succeeds. Tell the user whether the push worked.
