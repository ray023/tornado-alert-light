// Tornado alert light. sketch/weather.py on the Raspberry Pi sends one letter
// over USB: C = clear, A = watch, W = warning,
// E = Pi can't get alerts, Q = bedtime, D = day. A button or a hand wave mutes a
// warning siren until the alert is clear.
#include <Adafruit_CircuitPlayground.h>

const uint32_t LINK_TIMEOUT_MS = 90000;
const uint32_t OFF = 0, RED = 0xFF0000, GREEN = 0x00FF00, BLUE = 0x0000FF;
const uint32_t YELLOW = 0xFFB000, PURPLE = 0x8000FF;

char state = '?';  // '?' until the Pi is heard
bool muted = false;
bool night = false;
bool covered = false;    // light sensor is shaded
uint32_t coveredAt = 0;
int light = -1;          // usual light level, -1 = not measured yet
int8_t phase = -1;       // half of the warning flash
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

// The idle display is "P" followed by one color digit for each pixel.
const uint32_t COLORS[] = {OFF, GREEN, BLUE, 0xFF4000, 0x606060, PURPLE};
uint8_t incoming[10], frame[10];
uint8_t received = 10;  // 10 = not reading a frame
bool hasFrame = false;

void showFrame() {
  for (uint8_t i = 0; i < 10; i++) CircuitPlayground.strip.setPixelColor(i, COLORS[frame[i]]);
  CircuitPlayground.strip.show();
}

void readPi() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'P') { received = 0; continue; }
    if (c >= '0' && c <= '5') {
      if (received < 10) {
        incoming[received++] = c - '0';
        if (received == 10) {
          memcpy(frame, incoming, sizeof(frame));
          hasFrame = true;
        }
      }
      continue;
    }
    if (c == 'Q' || c == 'D') { night = c == 'Q'; continue; }
    if (c != 'C' && c != 'A' && c != 'W' && c != 'E') continue;
    heard = millis();
    Serial.write('.');  // reply so the web page knows the board is listening
    if (c == state) continue;
    state = c;
    if (c == 'C') muted = false;
    if (c == 'A') {
      fill(YELLOW);
      for (uint8_t i = 0; i < 3; i++) {
        CircuitPlayground.playTone(880, 200);
        delay(150);
      }
    }
  }
}

// A wave is a shadow that goes away again within 2 seconds, so switching the
// room light off does not mute. It cannot work in a dark room.
bool waved() {
  int now = CircuitPlayground.lightSensor();
  if (light < 0) light = now;
  if (!covered) {
    if (light > 20 && now < light / 2) { covered = true; coveredAt = millis(); }
    else light = (light * 7 + now) / 8;
  } else if (now > light * 3 / 4) {
    covered = false;
    return millis() - coveredAt < 2000;
  } else if (millis() - coveredAt >= 2000) {
    covered = false;
    light = now;
  }
  return false;
}

// Flash and siren. The sensor is read only while our own lights are off.
void warning() {
  uint32_t t = millis();
  int8_t p = (t / 250) & 1;
  if (p != phase) {
    phase = p;
    fill(p ? OFF : RED);
    if (!muted) CircuitPlayground.playTone(p ? 700 : 1100, 240, false);
  }
  if (p && t % 250 > 20 && waved()) muted = true;
  delay(10);
}

void setup() {
  Serial.begin(9600);
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(40);
}

void loop() {
  readPi();
  // A warning stays on even if the Pi goes quiet.
  if (state != '?' && state != 'W' && millis() - heard > LINK_TIMEOUT_MS) state = 'E';

  if (state == 'W') {
    if (CircuitPlayground.leftButton() || CircuitPlayground.rightButton()) muted = true;
    warning();
    return;
  }
  phase = -1;
  light = -1;
  covered = false;

  if (state == 'A') {
    fill(night && millis() % 2000 >= 200 ? OFF : YELLOW);  // blink at bedtime
  } else if (night) {
    fill(OFF);
  } else if (state == 'C') {
    if (hasFrame) showFrame();
    else one(GREEN);
    delay(20);
  } else if (state == 'E') {
    one(PURPLE);
  } else {
    one(BLUE);
  }
}
