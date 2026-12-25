#include <Adafruit_CircuitPlayground.h>

void setup() {
  CircuitPlayground.begin();
}

void loop() {
  CircuitPlayground.redLED(true);
  delay(500);
  CircuitPlayground.redLED(false);
  delay(500);
}
