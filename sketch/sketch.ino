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

char sound = 0;  // tune or effect waiting to play, 'a' to 'j'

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
    if (c >= 'a' && c <= 'j') { sound = c; continue; }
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

// Public domain tunes as {Hz, ms} pairs. 0 Hz is a rest.
const uint16_t ODE[] PROGMEM = {  // Ode to Joy
  330,300, 330,300, 349,300, 392,300, 392,300, 349,300, 330,300, 294,300,
  262,300, 262,300, 294,300, 330,300, 330,450, 294,150, 294,600};
const uint16_t ELISE[] PROGMEM = {  // Fur Elise
  659,180, 622,180, 659,180, 622,180, 659,180, 494,180, 587,180, 523,180, 440,500,
  0,100, 262,180, 330,180, 440,180, 494,500, 0,100, 330,180, 415,180, 494,180, 523,500};
const uint16_t FIFTH[] PROGMEM = {  // Beethoven's Fifth
  392,160, 392,160, 392,160, 311,900, 0,250, 349,160, 349,160, 349,160, 294,1200};
const uint16_t KOROB[] PROGMEM = {  // Korobeiniki
  659,400, 494,200, 523,200, 587,400, 523,200, 494,200, 440,400, 440,200, 523,200,
  659,400, 587,200, 523,200, 494,600, 523,200, 587,400, 659,400, 523,400, 440,400, 440,400};
const uint16_t BIRTHDAY[] PROGMEM = {  // Happy Birthday
  392,230, 392,120, 440,350, 392,350, 523,350, 494,700,
  392,230, 392,120, 440,350, 392,350, 587,350, 523,700};

// Original arcade-style effects.
const uint16_t COIN[] PROGMEM = {1047,70, 1568,350};
const uint16_t OVER[] PROGMEM = {523,250, 415,250, 330,250, 262,700};

// Plays one note. Returns false to stop because a watch or warning arrived.
bool note(uint16_t freq, uint16_t ms) {
  readPi();
  if (state == 'A' || state == 'W') return false;
  if (freq) CircuitPlayground.playTone(freq, ms);
  else delay(ms);
  return true;
}

void tune(const uint16_t *notes, uint8_t values) {
  for (uint8_t i = 0; i < values; i += 2) {
    if (!note(pgm_read_word(notes + i), pgm_read_word(notes + i + 1))) return;
    delay(20);
  }
}

void sweep(uint16_t from, uint16_t to, int16_t step, uint8_t ms) {
  for (int16_t f = from; step > 0 ? f <= (int16_t)to : f >= (int16_t)to; f += step)
    if (!note(f, ms)) return;
}

#define TUNE(name) tune(name, sizeof(name) / sizeof(name[0]))

void playSound(char which) {
  if (which == 'a') TUNE(ODE);
  else if (which == 'b') TUNE(ELISE);
  else if (which == 'c') TUNE(FIFTH);
  else if (which == 'd') TUNE(KOROB);
  else if (which == 'e') TUNE(BIRTHDAY);
  else if (which == 'f') TUNE(COIN);
  else if (which == 'g') sweep(250, 900, 50, 15);    // jump
  else if (which == 'h') sweep(2000, 300, -100, 12);  // laser
  else if (which == 'i') {                            // power-up
    for (uint16_t base = 300; base <= 800; base += 100) sweep(base, base + 400, 100, 25);
  } else if (which == 'j') TUNE(OVER);
}

void setup() {
  Serial.begin(9600);
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(40);
}

void loop() {
  readPi();
  if (sound) {
    char which = sound;
    sound = 0;
    if (state != 'A' && state != 'W') playSound(which);
  }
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
