// "Two Little Lights" - an original love waltz with a red and white light show.
// Left button: play. Slide switch: sound on/off.
#include <Adafruit_CircuitPlayground.h>

// Frequency in Hz and length in beats. 0 Hz is a rest.
const uint16_t SONG[][2] PROGMEM = {
  {440, 2}, {523, 1}, {698, 3}, {659, 2}, {587, 1}, {523, 3},
  {466, 2}, {587, 1}, {698, 3}, {659, 1}, {587, 1}, {659, 1}, {523, 3},
  {0, 1},
  {440, 2}, {523, 1}, {880, 3}, {784, 2}, {698, 1}, {587, 3},
  {466, 1}, {587, 1}, {784, 1}, {698, 2}, {659, 1}, {698, 6}
};
const uint16_t BEAT_MS = 330;
const uint32_t RED = 0xFF0000;
const uint32_t WHITE = 0xFFFFFF;

// Alternating red and white that rotates one step per note.
void swirl(uint8_t step) {
  for (uint8_t i = 0; i < 10; i++) {
    CircuitPlayground.setPixelColor(i, ((i + step) % 2) ? RED : WHITE);
  }
}

// All red, with two white sparkles, for the long notes.
void sparkle() {
  for (uint8_t i = 0; i < 10; i++) CircuitPlayground.setPixelColor(i, RED);
  CircuitPlayground.setPixelColor(random(5), WHITE);
  CircuitPlayground.setPixelColor(5 + random(5), WHITE);
}

void heartbeat() {
  for (uint8_t beat = 0; beat < 2; beat++) {
    for (uint8_t i = 0; i < 10; i++) CircuitPlayground.setPixelColor(i, RED);
    delay(150);
    CircuitPlayground.clearPixels();
    delay(150);
  }
  delay(300);
}

void playSong() {
  for (uint8_t n = 0; n < sizeof(SONG) / sizeof(SONG[0]); n++) {
    uint16_t freq = pgm_read_word(&SONG[n][0]);
    uint16_t beats = pgm_read_word(&SONG[n][1]);
    uint16_t ms = beats * BEAT_MS;

    if (beats >= 3) sparkle();
    else swirl(n);

    if (freq && CircuitPlayground.slideSwitch()) CircuitPlayground.playTone(freq, ms);
    else delay(ms);
    delay(40);
  }
  for (uint8_t i = 0; i < 3; i++) heartbeat();
}

void setup() {
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(30);
}

void loop() {
  if (CircuitPlayground.leftButton()) playSong();
}
