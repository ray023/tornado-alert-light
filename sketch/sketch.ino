// Sound demo for the Circuit Playground Classic.
// Left button: play the sound show.
// Right button: switch between touch piano and sound meter.
// Slide switch: sound on/off.
#include <Adafruit_CircuitPlayground.h>

const uint8_t PADS[8] = {0, 1, 2, 3, 6, 9, 10, 12};
const uint16_t NOTES[8] PROGMEM = {523, 587, 659, 698, 784, 880, 988, 1047};
const uint16_t TOUCH_MARGIN = 200;  // raise if notes play by themselves

uint16_t baseline[8];
bool meterMode = false;

// Plays a tone, or stays quiet for the same time if the switch is off.
void beep(uint16_t freq, uint16_t ms) {
  if (CircuitPlayground.slideSwitch()) CircuitPlayground.playTone(freq, ms);
  else delay(ms);
}

void light(uint8_t i) {
  CircuitPlayground.clearPixels();
  CircuitPlayground.setPixelColor(i % 10, CircuitPlayground.colorWheel((i % 10) * 25));
}

void scale() {
  for (uint8_t i = 0; i < 8; i++) {
    light(i);
    beep(pgm_read_word(&NOTES[i]), 200);
  }
}

void sweep(int from, int to, int step, uint8_t ms) {
  uint8_t n = 0;
  for (int f = from; step > 0 ? f <= to : f >= to; f += step) {
    light(n++);
    beep(f, ms);
  }
}

void effects() {
  // Siren
  for (uint8_t i = 0; i < 2; i++) {
    sweep(500, 1200, 25, 12);
    sweep(1200, 500, -25, 12);
  }
  delay(400);
  // Lasers
  for (uint8_t i = 0; i < 3; i++) {
    sweep(2500, 300, -100, 6);
    delay(100);
  }
  delay(400);
  // Coin
  beep(988, 80);
  beep(1319, 350);
  delay(400);
  // Power up
  for (int base = 300; base <= 900; base += 100) sweep(base, base + 400, 100, 15);
  delay(400);
  // Robot chatter
  for (uint8_t i = 0; i < 30; i++) {
    light(random(10));
    beep(random(200, 3000), 40);
  }
}

// Twinkle Twinkle Little Star (traditional)
void melody() {
  static const uint8_t tune[] PROGMEM = {0, 0, 4, 4, 5, 5, 4, 3, 3, 2, 2, 1, 1, 0};
  for (uint8_t i = 0; i < sizeof(tune); i++) {
    uint8_t note = pgm_read_byte(&tune[i]);
    light(note);
    beep(pgm_read_word(&NOTES[note]), (i % 7 == 6) ? 700 : 350);
    delay(50);
  }
}

void show() {
  scale();    delay(700);
  effects();  delay(700);
  melody();
  CircuitPlayground.clearPixels();
}

void piano() {
  for (uint8_t i = 0; i < 8; i++) {
    if (CircuitPlayground.readCap(PADS[i]) > baseline[i] + TOUCH_MARGIN) {
      light(i);
      beep(pgm_read_word(&NOTES[i]), 100);
      return;
    }
  }
  CircuitPlayground.clearPixels();
}

void meter() {
  float level = CircuitPlayground.mic.soundPressureLevel(20);
  int count = constrain(map((long)level, 55, 95, 0, 10), 0, 10);
  for (uint8_t i = 0; i < 10; i++) {
    uint32_t color = 0;
    if (i < count) color = i < 6 ? 0x00FF00 : (i < 8 ? 0xFFA000 : 0xFF0000);
    CircuitPlayground.setPixelColor(i, color);
  }
}

void setup() {
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(20);
  for (uint8_t i = 0; i < 8; i++) baseline[i] = CircuitPlayground.readCap(PADS[i]);
}

void loop() {
  if (CircuitPlayground.leftButton()) show();

  if (CircuitPlayground.rightButton()) {
    meterMode = !meterMode;
    CircuitPlayground.clearPixels();
    beep(meterMode ? 1500 : 800, 100);
    while (CircuitPlayground.rightButton()) delay(10);
  }

  if (meterMode) meter();
  else piano();
}
