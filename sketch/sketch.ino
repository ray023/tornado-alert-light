// Tornado alert light. sketch/weather.py on the Raspberry Pi sends one letter
// over USB: C = clear, A = watch, W = warning, N = new warning (un-mute),
// E = Pi can't get alerts. Either button silences a warning siren.
#include <Adafruit_CircuitPlayground.h>

const uint32_t LINK_TIMEOUT_MS = 90000;
const uint32_t OFF = 0, RED = 0xFF0000, GREEN = 0x00FF00, BLUE = 0x0000FF;
const uint32_t YELLOW = 0xFFB000, PURPLE = 0x8000FF;

char state = '?';  // '?' until the Pi is heard
bool muted = false;
uint32_t heard = 0;

void fill(uint32_t color) {
  for (uint8_t i = 0; i < 10; i++) CircuitPlayground.strip.setPixelColor(i, color);
  CircuitPlayground.strip.show();
}

void one(uint32_t color) {
  CircuitPlayground.strip.clear();
  CircuitPlayground.strip.setPixelColor(0, color);
  CircuitPlayground.strip.show();
}

void readPi() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'N') { muted = false; continue; }
    if (c != 'C' && c != 'A' && c != 'W' && c != 'E') continue;
    heard = millis();
    if (c == state) continue;
    state = c;
    muted = false;
    if (c == 'A') {
      fill(YELLOW);
      for (uint8_t i = 0; i < 3; i++) {
        CircuitPlayground.playTone(880, 200);
        delay(150);
      }
    }
  }
}

void setup() {
  Serial.begin(9600);
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(40);
}

void loop() {
  readPi();
  if (CircuitPlayground.leftButton() || CircuitPlayground.rightButton()) muted = true;

  // A warning stays on even if the Pi goes quiet.
  if (state != '?' && state != 'W' && millis() - heard > LINK_TIMEOUT_MS) state = 'E';

  if (state == 'W') {
    for (uint8_t i = 0; i < 2; i++) {
      fill(i ? OFF : RED);
      if (muted) delay(250);
      else CircuitPlayground.playTone(i ? 700 : 1100, 250);
    }
  } else if (state == 'A') {
    fill(YELLOW);
  } else if (state == 'C') {
    one(GREEN);
  } else if (state == 'E') {
    one(PURPLE);
  } else {
    one(BLUE);
  }
}
