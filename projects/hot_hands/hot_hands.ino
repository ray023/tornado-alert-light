// Hot Hands / Chicken: a two-player game.
// After a win, press either button to play again.
// Player A = left button and pixels 0-4. Player B = right button and pixels 5-9.
#include <Adafruit_CircuitPlayground.h>

const uint16_t DOUBLE_MS = 1000;   // first release to second press
const uint16_t EXTRA_MS = 250;     // watch for a third press
const uint16_t TIE_MS = 50;        // "simultaneous"
const uint16_t IDLE_TURN_MS = 15000;
const uint8_t DEBOUNCE_MS = 15;
const uint8_t MAX_FAKES = 3;       // the next one gives away a point
const uint8_t WIN_SCORE = 3;

const uint32_t GREEN = 0x00FF00, RED = 0xFF0000, BLUE = 0x0000FF;
const uint32_t WHITE = 0x808080, YELLOW = 0xFFB000;

struct Button {
  bool held;
  bool pressed;   // true for one update() after a press
  bool released;  // true for one update() after a release
  uint32_t changed;
};

Button btn[2];
uint8_t score[2];
int8_t turn = -1;  // -1 until the first turn is decided

void update() {
  for (uint8_t p = 0; p < 2; p++) {
    Button &b = btn[p];
    b.pressed = b.released = false;
    bool raw = p == 0 ? CircuitPlayground.leftButton() : CircuitPlayground.rightButton();
    if (raw != b.held && millis() - b.changed >= DEBOUNCE_MS) {
      b.held = raw;
      b.changed = millis();
      b.pressed = raw;
      b.released = !raw;
    }
  }
}

// Green score lights and the blue turn light. While getting ready,
// a holding player's other pixels are white.
void draw(bool showWhite) {
  for (uint8_t i = 0; i < 10; i++) {
    uint8_t p = i / 5;
    uint32_t color = 0;
    // Scores: A fills pixels 4, 3, 2 and B fills 5, 6, 7.
    // Turn light: pixel 0 for A, pixel 9 for B.
    uint8_t k = p == 0 ? 4 - i : i - 5;  // 0 = bottom of that side
    if (k < 3 && k < score[p]) color = GREEN;
    else if (k == 4 && turn == p) color = BLUE;
    else if (showWhite && btn[p].held) color = WHITE;
    CircuitPlayground.strip.setPixelColor(i, color);
  }
  CircuitPlayground.strip.show();
}

void fill(uint32_t a, uint32_t b) {
  for (uint8_t i = 0; i < 10; i++) CircuitPlayground.strip.setPixelColor(i, i < 5 ? a : b);
  CircuitPlayground.strip.show();
}

void tone_(uint16_t freq, uint16_t ms) {
  CircuitPlayground.playTone(freq, ms);
  delay(20);
}

void readyTune()  { tone_(523, 90); tone_(659, 90); tone_(784, 140); }
void startTone()  { tone_(784, 100); tone_(1047, 220); }
void pointTone()  { tone_(988, 80); tone_(1319, 250); }
void badTone()    { tone_(330, 150); tone_(220, 300); }
void timeoutTone(){ tone_(440, 150); tone_(370, 150); tone_(294, 350); }

void victoryJingle() {
  const uint16_t notes[] = {523, 659, 784, 1047, 880, 1047, 988, 784, 1175, 1319};
  const uint16_t times[] = {120, 120, 120, 300, 150, 150, 150, 150, 200, 600};
  for (uint8_t i = 0; i < 10; i++) tone_(notes[i], times[i]);
}

// Waits until both players let go (if still holding) and then both hold.
// Returns whoever has been holding the longest.
uint8_t waitForReady() {
  bool armed[2] = {false, false};
  while (true) {
    update();
    for (uint8_t p = 0; p < 2; p++) if (!btn[p].held) armed[p] = true;
    draw(true);
    if (armed[0] && armed[1] && btn[0].held && btn[1].held) {
      if (btn[0].changed == btn[1].changed) return millis() & 1;
      return btn[0].changed < btn[1].changed ? 0 : 1;
    }
    delay(2);
  }
}

// Waits for a new press, then starts a fresh match.
void newGame() {
  update();  // ignore anything already held down
  delay(20);
  do { update(); delay(2); } while (!btn[0].pressed && !btn[1].pressed);
  score[0] = score[1] = 0;
  turn = -1;
  fill(0, 0);
  readyTune();
}

void givePoint(uint8_t p) {
  score[p]++;
  draw(false);
  pointTone();
  if (score[p] < WIN_SCORE) return;

  fill(p == 0 ? GREEN : RED, p == 1 ? GREEN : RED);
  victoryJingle();
  newGame();  // the winner's lights stay on until a press
}

void loseTurn() {
  turn = 1 - turn;
  draw(false);
}

void conflict() {
  for (uint8_t i = 0; i < 4; i++) {
    fill(YELLOW, YELLOW);
    if (i < 2) tone_(200, 120); else delay(140);
    fill(0, 0);
    delay(120);
  }
}

// One attempt, from "both holding" to a result.
void playAttempt() {
  uint8_t me = turn, them = 1 - turn;
  uint32_t start = millis();
  uint32_t releasedAt = 0, myPressAt = 0, theirPressAt = 0, stealAt = 0;
  bool released = false;
  uint8_t presses = 0, fakes = 0;
  draw(false);

  while (true) {
    update();
    uint32_t now = millis();

    if (btn[me].released && !released) {
      released = true;
      releasedAt = now;
    }

    if (btn[me].pressed) {
      myPressAt = now;
      presses++;
      if (theirPressAt && now - theirPressAt <= TIE_MS) { conflict(); return; }
      if (presses > 2) { badTone(); loseTurn(); return; }
    }

    if (btn[them].pressed) {
      theirPressAt = now;
      if (myPressAt && now - myPressAt <= TIE_MS) { conflict(); return; }
      if (presses == 1) {
        if (!stealAt) stealAt = now;
      } else if (presses == 0) {
        if (++fakes > MAX_FAKES) { givePoint(me); return; }
      }
    }

    // Wait out the tie window before granting a steal.
    if (stealAt) {
      if (now - stealAt > TIE_MS) { badTone(); loseTurn(); return; }
    } else if (presses == 2) {
      if (now - myPressAt > EXTRA_MS) { givePoint(me); return; }
    } else if (released) {
      if (now - releasedAt > DOUBLE_MS) { badTone(); loseTurn(); return; }
    } else if (now - start > IDLE_TURN_MS) {
      timeoutTone();
      loseTurn();
      return;
    }
    delay(1);
  }
}

void setup() {
  CircuitPlayground.begin();
  CircuitPlayground.setBrightness(30);
  fill(0, 0);
  newGame();  // idle until the first press
}

void loop() {
  uint8_t first = waitForReady();
  if (turn < 0) {
    turn = first;
    draw(false);
    startTone();
    update();
    if (!btn[0].held || !btn[1].held) return;  // someone let go early
  }
  playAttempt();
}
