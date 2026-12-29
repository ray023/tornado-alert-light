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
// "I" followed by a digit picks an animation run here; 0 shows the Pi's pixels.
const uint32_t COLORS[] = {OFF, GREEN, BLUE, 0xFF4000, 0x606060, PURPLE,
                           RED, 0xFFC000, 0x803000, 0x00FFFF};
char idleMode = '0';
bool wantMode = false;
bool nightLight = false;    // "Y" on, "N" off; only watches and warnings override it
// "H" + 6 digits: night light color wheel position (3), then brightness % (3).
uint8_t nightHue = 23, nightLevel = 70;
uint32_t nightRead = 0;
uint8_t nightDigits = 0;
uint32_t toggledAt = 0;     // last time a button switched the night light
bool toggled = false;
// Sent by the Pi so the board can decide what to do if the Pi goes silent.
bool calm = false;          // "K" no tornado expected, "T" possible
uint16_t wakeMinutes = 0;   // "M" + 4 digits: minutes until the lights come on
uint16_t wakeRead = 0;
uint8_t wakeDigits = 0;
uint32_t wakeSet = 0;
int8_t tempAdjust = 0;      // "O" + 2 digits: degrees F to add, plus 50
uint8_t adjustDigits = 0;
uint8_t adjustRead = 0;

int roomF() {
  return (int)(CircuitPlayground.temperature() * 1.8 + 32.5) + tempAdjust;
}
uint8_t incoming[10], frame[10];
uint8_t received = 10;  // 10 = not reading a frame
bool hasFrame = false;

void showFrame() {
  for (uint8_t i = 0; i < 10; i++) CircuitPlayground.strip.setPixelColor(i, COLORS[frame[i]]);
  CircuitPlayground.strip.show();
}

char sound = 0;  // tune or effect waiting to play, 'a' to 't'

// Reports each new button press to the Pi: "l" or "r", in capitals if it
// muted the siren. A wave is reported the same way with "h".
void pollButtons() {
  static bool was[2];
  static uint32_t at[2];
  for (uint8_t i = 0; i < 2; i++) {
    bool down = i ? CircuitPlayground.rightButton() : CircuitPlayground.leftButton();
    if (down && !was[i] && millis() - at[i] > 200) {
      at[i] = millis();
      bool mutes = state == 'W' && !muted;
      if (mutes) muted = true;
      char c = i ? 'r' : 'l';
      Serial.write(mutes ? c - 32 : c);
      if (state != 'W') {  // outside a warning a button switches the night light
        nightLight = !nightLight;
        toggled = true;
        toggledAt = millis();
        Serial.write(nightLight ? 'y' : 'n');
      }
    }
    was[i] = down;
  }
}

void readPi() {
  while (Serial.available()) {
    char c = Serial.read();
    if (wantMode) { idleMode = c; wantMode = false; continue; }
    if (c == 'I') { wantMode = true; continue; }
    if (c == 'Y' || c == 'N') {
      // Just after a button press the Pi may still be sending the old setting.
      if (!toggled || millis() - toggledAt > 3000) nightLight = c == 'Y';
      continue;
    }
    if (c == 'H') { nightDigits = 6; nightRead = 0; continue; }
    if (nightDigits) {
      nightRead = nightRead * 10 + (c - '0');
      if (--nightDigits == 0) {
        nightHue = nightRead / 1000;
        nightLevel = nightRead % 1000;
      }
      continue;
    }
    if (c == 'F') {  // the Pi wants the room temperature, sent as "=72;"
      Serial.print('=');
      Serial.print(roomF());
      Serial.print(';');
      continue;
    }
    if (c == 'O') { adjustDigits = 2; adjustRead = 0; continue; }
    if (adjustDigits) {
      adjustRead = adjustRead * 10 + (c - '0');
      if (--adjustDigits == 0) tempAdjust = adjustRead - 50;
      continue;
    }
    if (c == 'K' || c == 'T') { calm = c == 'K'; continue; }
    if (c == 'M') { wakeDigits = 4; wakeRead = 0; continue; }
    if (wakeDigits) {
      wakeRead = wakeRead * 10 + (c - '0');
      if (--wakeDigits == 0) { wakeMinutes = wakeRead; wakeSet = millis(); }
      continue;
    }
    if (c == 'P') { received = 0; continue; }
    if (c >= '0' && c <= '9') {
      if (received < 10) {
        incoming[received++] = c - '0';
        if (received == 10) {
          memcpy(frame, incoming, sizeof(frame));
          hasFrame = true;
        }
      }
      continue;
    }
    if (c >= 'a' && c <= 't') { sound = c; continue; }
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
  if (p && t % 250 > 20 && waved()) {
    Serial.write(muted ? 'h' : 'H');
    muted = true;
  }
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

const uint16_t TWINKLE[] PROGMEM = {  // Twinkle Twinkle Little Star
  262,300, 262,300, 392,300, 392,300, 440,300, 440,300, 392,600,
  349,300, 349,300, 330,300, 330,300, 294,300, 294,300, 262,600};
const uint16_t JINGLE[] PROGMEM = {  // Jingle Bells
  330,200, 330,200, 330,400, 330,200, 330,200, 330,400,
  330,200, 392,200, 262,300, 294,100, 330,800};
const uint16_t TELL[] PROGMEM = {  // William Tell
  392,110, 392,110, 392,220, 392,110, 392,110, 392,220, 392,110, 392,110,
  523,220, 587,220, 659,220, 392,110, 392,110, 392,220, 392,110, 392,110,
  523,220, 659,110, 659,110, 587,220, 494,220, 392,400};
const uint16_t KING[] PROGMEM = {  // In the Hall of the Mountain King
  247,180, 277,180, 294,180, 330,180, 370,180, 294,180, 370,360,
  349,180, 277,180, 349,360, 330,180, 262,180, 330,360,
  247,180, 277,180, 294,180, 330,180, 370,180, 294,180, 370,180, 494,180,
  440,180, 370,180, 294,180, 370,180, 440,600};
const uint16_t CANCAN[] PROGMEM = {  // Can-Can
  294,300, 330,150, 392,150, 370,150, 330,150, 440,300, 440,300,
  440,150, 494,150, 370,150, 392,150, 330,300, 330,300,
  330,150, 392,150, 370,150, 330,150, 294,150, 587,150, 554,150, 494,150,
  440,150, 392,150, 370,150, 330,150, 294,400};

const uint16_t LIFE[] PROGMEM = {659,100, 784,100, 1319,100, 1047,100, 1175,100, 1568,250};
const uint16_t LEVEL[] PROGMEM = {
  523,100, 659,100, 784,100, 1047,250, 0,80, 932,120, 1047,500};
const uint16_t TREASURE[] PROGMEM = {
  784,120, 740,120, 622,120, 440,120, 415,120, 659,120, 831,120, 1047,500};

// Plays one note. Returns false to stop because a watch or warning arrived.
bool note(uint16_t freq, uint16_t ms) {
  readPi();
  pollButtons();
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
  else if (which == 'k') TUNE(TWINKLE);
  else if (which == 'l') TUNE(JINGLE);
  else if (which == 'm') TUNE(TELL);
  else if (which == 'n') TUNE(KING);
  else if (which == 'o') TUNE(CANCAN);
  else if (which == 'p') TUNE(LIFE);
  else if (which == 'q') TUNE(LEVEL);
  else if (which == 'r') {                            // teleport
    for (uint8_t i = 0; i < 3; i++) { sweep(300, 1500, 150, 15); sweep(1500, 300, -150, 15); }
  } else if (which == 's') {                          // explosion
    for (uint8_t i = 0; i < 40; i++)
      if (!note(random(60, 400 - i * 7), 20)) return;
  } else if (which == 't') TUNE(TREASURE);
}

uint32_t dim(uint32_t color, uint8_t level) {  // level 0-255
  uint32_t r = ((color >> 16) & 255) * level / 255;
  uint32_t g = ((color >> 8) & 255) * level / 255;
  uint32_t b = (color & 255) * level / 255;
  return r << 16 | g << 8 | b;
}

// Direction of each pixel from the middle of the board (x right, y to USB).
const int8_t PIXEL_X[] = {-5, -9, -10, -9, -5, 5, 9, 10, 9, 5};
const int8_t PIXEL_Y[] = {9, 5, 0, -5, -9, -9, -5, 0, 5, 9};

void animate() {
  static uint32_t stepped = 0;
  static uint8_t spark[10];
  uint32_t t = millis();

  if (idleMode == '6') {  // sound meter
    int lit = constrain(map(CircuitPlayground.mic.soundPressureLevel(10), 55, 90, 0, 10), 0, 10);
    for (uint8_t i = 0; i < 10; i++)
      CircuitPlayground.strip.setPixelColor(i, i >= lit ? OFF : i < 6 ? GREEN : i < 8 ? COLORS[7] : RED);
  } else if (idleMode == '7') {  // tilt ball
    float x = CircuitPlayground.motionX(), y = CircuitPlayground.motionY();
    uint8_t low = 0;
    float most = -1000;
    for (uint8_t i = 0; i < 10; i++) {
      float down = -(x * PIXEL_X[i] + y * PIXEL_Y[i]);
      if (down > most) { most = down; low = i; }
    }
    CircuitPlayground.strip.clear();
    if (x * x + y * y > 2) CircuitPlayground.strip.setPixelColor(low, COLORS[9]);
    else for (uint8_t i = 0; i < 10; i++) CircuitPlayground.strip.setPixelColor(i, 0x101010);
  } else if (idleMode == '8') {  // board temperature: orange tens, then white ones
    int f = constrain(roomF(), 0, 109);
    uint8_t part = (t / 1000) % 5;
    uint8_t count = part == 4 ? 0 : part < 2 ? f / 10 : f % 10;
    for (uint8_t i = 0; i < 10; i++)
      CircuitPlayground.strip.setPixelColor(i, i < count ? COLORS[part < 2 ? 3 : 4] : OFF);
  } else {
    if (idleMode == '4' && t - stepped >= 100) {  // twinkle
      stepped = t;
      for (uint8_t i = 0; i < 10; i++) spark[i] = spark[i] * 3 / 4;
      if (random(3) == 0) spark[random(10)] = 255;
    }
    uint16_t wave = t % 4000;
    uint8_t breath = 15 + (wave < 2000 ? wave : 4000 - wave) * 3L / 25;
    uint8_t head = (t / 100) % 10;
    for (uint8_t i = 0; i < 10; i++) {
      uint32_t color = OFF;
      if (idleMode == '1') color = CircuitPlayground.colorWheel(i * 256 / 10 + t / 20);
      else if (idleMode == '2') color = dim(BLUE, breath);
      else if (idleMode == '3') {
        uint8_t behind = (head + 10 - i) % 10;
        if (behind < 4) color = dim(COLORS[9], 255 >> (behind * 2));
      } else if (idleMode == '4') color = dim(0xFFFFFF, spark[i]);
      else if (idleMode == '5') color = (i + t / 700) % 2 ? RED : GREEN;
      CircuitPlayground.strip.setPixelColor(i, color);
    }
  }
  CircuitPlayground.strip.show();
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
  // Has the Pi checked in? Also true if it never has since power-up.
  // A warning stays on even if the Pi goes quiet.
  if (state != 'W' && millis() - heard > LINK_TIMEOUT_MS) state = 'E';
  // The board keeps count, so morning arrives even if the Pi stays silent.
  if (night && millis() - wakeSet >= wakeMinutes * 60000UL) night = false;

  pollButtons();
  if (state == 'W') {
    warning();
    return;
  }
  phase = -1;
  light = -1;
  covered = false;

  // No purple on a calm night; it blinks by day, or if a tornado was possible.
  bool fault = state == 'E' && !(night && calm);
  if (state == 'A') {
    fill(night && millis() % 2000 >= 200 ? OFF : YELLOW);  // blink at bedtime
  } else if (fault) {
    fill(millis() % 1000 < 500 ? PURPLE : OFF);
  } else if (nightLight) {
    fill(dim(CircuitPlayground.colorWheel(nightHue), nightLevel * 255 / 100));
    delay(20);
  } else if (state == 'E') {
    fill(OFF);
  } else if (night) {
    fill(OFF);
  } else if (state == 'C') {
    if (idleMode != '0') animate();
    else if (hasFrame) showFrame();
    else one(GREEN);
    delay(20);
  } else {
    one(BLUE);
  }
}
