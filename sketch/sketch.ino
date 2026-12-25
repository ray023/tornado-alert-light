// Moonlight Sonata (Beethoven), opening of the first movement, simplified.
// Either button: start / stop. Slide switch: sound on/off.
#include <Adafruit_CircuitPlayground.h>

const uint16_t TICK_MS = 360;  // one triplet note; raise to play slower
const uint8_t BARS = 9;

// Triplet groups, four per bar (MIDI note numbers).
const uint8_t ARP[BARS * 4][3] PROGMEM = {
  {68,73,76}, {68,73,76}, {68,73,76}, {68,73,76},
  {68,73,76}, {68,73,76}, {68,73,76}, {68,73,76},
  {69,73,76}, {69,73,76}, {69,74,78}, {69,74,78},
  {68,72,78}, {68,73,76}, {68,73,75}, {66,72,75},
  {64,68,73}, {68,73,76}, {68,73,76}, {68,73,76},
  {68,75,78}, {68,75,78}, {68,75,78}, {68,75,78},
  {68,73,76}, {68,73,76}, {69,73,78}, {69,73,78},
  {68,71,76}, {68,71,76}, {69,71,75}, {69,71,75},
  {68,71,76}, {68,71,76}, {68,71,76}, {68,71,76}
};
// Melody: triplet number where each note starts, and the note.
const uint16_t MEL_AT[] PROGMEM = {57, 59, 60, 72, 78, 84, 90, 96};
const uint8_t MEL_NOTE[] PROGMEM = {80, 80, 80, 80, 81, 80, 78, 76};

uint8_t glow[10];
uint8_t bloom;

// True once per press of either button.
bool pressed() {
  static bool was = false;
  bool now = CircuitPlayground.leftButton() || CircuitPlayground.rightButton();
  bool hit = now && !was;
  was = now;
  delay(2);
  return hit;
}

// Drifting blue night sky, silver notes and a white swell for the melody.
void drawSky() {
  uint16_t t = millis() / 12;
  for (uint8_t i = 0; i < 10; i++) {
    uint8_t x = t + i * 26;
    uint8_t tide = x < 128 ? x : 255 - x;  // 0..127
    uint8_t g = glow[i];
    CircuitPlayground.setPixelColor(i,
      min(255, g / 2 + bloom / 2),
      min(255, g * 2 / 3 + bloom / 2 + tide / 12),
      min(255, g + bloom / 2 + 10 + tide / 3));
    glow[i] = g - (g + 7) / 8;
  }
  bloom -= (bloom + 15) / 16;
}

// Keeps the lights moving. Returns false if a button asked to stop.
bool hold(uint16_t ms) {
  static uint32_t lastDraw;
  uint32_t start = millis();
  while (millis() - start < ms) {
    if (millis() - lastDraw >= 35) {
      lastDraw = millis();
      drawSky();
    }
    if (pressed()) return false;
  }
  return true;
}

void perform() {
  uint8_t m = 0;
  for (uint16_t tick = 0; tick < BARS * 12; tick++) {
    uint8_t note = pgm_read_byte(&ARP[tick / 3][tick % 3]);
    glow[(note - 64) % 10] = 180;

    // A melody note takes the place of the triplet note.
    bool sings = m < sizeof(MEL_NOTE) && tick == pgm_read_word(&MEL_AT[m]);
    if (sings) {
      note = pgm_read_byte(&MEL_NOTE[m++]);
      bloom = 200;
    }
    CircuitPlayground.redLED(sings);

    if (CircuitPlayground.slideSwitch()) {
      uint16_t freq = 440.0 * pow(2.0, (note - 69) / 12.0);
      CircuitPlayground.playTone(freq, TICK_MS - 30, false);
    }
    if (!hold(TICK_MS)) break;
  }
  CircuitPlayground.redLED(false);
  CircuitPlayground.clearPixels();
  bloom = 0;
  for (uint8_t i = 0; i < 10; i++) glow[i] = 0;
}

void setup() {
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(90);
}

void loop() {
  if (pressed()) perform();
}
