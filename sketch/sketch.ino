// Moonlight Sonata (Beethoven), opening of the first movement, simplified.
// Three-voice synthesizer: bass, rolling triplets and melody.
// Either button: start / stop. Slide switch: sound on/off.
#include <Adafruit_CircuitPlayground.h>

const uint16_t SAMPLE_RATE = 15625;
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
// Bass, two per bar. 0 = keep holding.
const uint8_t BASS[BARS * 2] PROGMEM = {
  61,0, 59,0, 57,54, 56,56, 61,0, 60,0, 61,54, 59,59, 52,0
};
// Melody: triplet number where each note starts, and the note.
const uint16_t MEL_AT[] PROGMEM = {57, 59, 60, 72, 78, 84, 90, 96};
const uint8_t MEL_NOTE[] PROGMEM = {80, 80, 80, 80, 81, 80, 78, 76};

// Voices: 0 = bass, 1 = triplets, 2 = melody
volatile uint16_t inc[3];
volatile uint8_t vol[3];
int8_t wave[64];
uint8_t glow[10];
uint8_t bloom;

ISR(TIMER1_COMPA_vect) {
  static uint16_t phase[3];
  int16_t mix = 0;
  for (uint8_t v = 0; v < 3; v++) {
    phase[v] += inc[v];
    mix += (wave[phase[v] >> 10] * (int16_t)vol[v]) >> 8;
  }
  OCR4A = 128 + mix;
}

void playNote(uint8_t voice, uint8_t note, uint8_t level) {
  uint16_t step = 440.0 * pow(2.0, (note - 69) / 12.0) * 65536.0 / SAMPLE_RATE;
  noInterrupts();
  inc[voice] = step;
  vol[voice] = level;
  interrupts();
}

void soundOn() {
  TC4H = 0;
  OCR4C = 255;
  OCR4A = 128;
  TCCR4C = 0;
  TCCR4D = 0;
  TCCR4A = _BV(COM4A1) | _BV(PWM4A);  // speaker PWM on pin 5
  TCCR4B = _BV(CS40);
  TCCR1A = 0;
  TCCR1B = _BV(WGM12) | _BV(CS10);    // sample clock
  OCR1A = F_CPU / SAMPLE_RATE - 1;
  TIMSK1 = _BV(OCIE1A);
}

void soundOff() {
  TIMSK1 = 0;
  TCCR4A = 0;
  digitalWrite(5, LOW);
  for (uint8_t v = 0; v < 3; v++) vol[v] = 0;
}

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

// Fade the voices and draw the lights on a steady clock.
void animate() {
  static uint32_t lastFade, lastDraw;
  uint32_t now = millis();
  if (now - lastFade >= 12) {
    lastFade = now;
    if (vol[0]) vol[0] -= (vol[0] + 127) / 128;
    if (vol[1]) vol[1] -= (vol[1] + 31) / 32;
    if (vol[2]) vol[2] -= (vol[2] + 127) / 128;
  }
  if (now - lastDraw >= 35) {
    lastDraw = now;
    drawSky();
  }
}

// Keeps everything moving. Returns false if a button asked to stop.
bool hold(uint16_t ms) {
  uint32_t start = millis();
  while (millis() - start < ms) {
    animate();
    if (pressed()) return false;
  }
  return true;
}

void perform() {
  uint8_t m = 0;
  soundOn();
  for (uint16_t tick = 0; tick < BARS * 12; tick++) {
    bool loud = CircuitPlayground.slideSwitch();
    if (tick % 6 == 0) {
      uint8_t bass = pgm_read_byte(&BASS[tick / 6]);
      if (bass) playNote(0, bass, loud ? 70 : 0);
    }
    uint8_t note = pgm_read_byte(&ARP[tick / 3][tick % 3]);
    playNote(1, note, loud ? 70 : 0);
    glow[(note - 64) % 10] = 180;

    bool sings = m < sizeof(MEL_NOTE) && tick == pgm_read_word(&MEL_AT[m]);
    if (sings) {
      playNote(2, pgm_read_byte(&MEL_NOTE[m++]), loud ? 100 : 0);
      bloom = 200;
    }
    CircuitPlayground.redLED(sings);
    if (!hold(TICK_MS)) break;
    if (tick == BARS * 12 - 1) hold(2500);  // let the last chord ring
  }
  soundOff();
  CircuitPlayground.redLED(false);
  CircuitPlayground.clearPixels();
  bloom = 0;
  for (uint8_t i = 0; i < 10; i++) glow[i] = 0;
}

void setup() {
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(90);
  pinMode(5, OUTPUT);
  // A sine with a little second harmonic, for a warmer tone.
  for (uint8_t i = 0; i < 64; i++) {
    float a = i * TWO_PI / 64;
    wave[i] = 100 * sin(a) + 30 * sin(2 * a);
  }
}

void loop() {
  if (pressed()) perform();
}
