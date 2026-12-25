#include <Adafruit_CircuitPlayground.h>

void setup() {
  CircuitPlayground.begin();
}

void loop() {
  for (uint8_t i = 0; i < 2; i++) {
    CircuitPlayground.redLED(true);
    delay(100);
    CircuitPlayground.redLED(false);
    delay(100);
  }
  delay(900);  // plus the last 100 ms off = 1 second pause
}
