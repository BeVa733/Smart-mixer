#include <Arduino.h>

#include "encoder.hpp"
#include "motion_pins.hpp"

namespace {
Encoder encoder;
unsigned long lastReport = 0;

void printPins() {
  Serial.print(F("CLK(D2)="));
  Serial.print(digitalRead(2));
  Serial.print(F(" DT(D3)="));
  Serial.print(digitalRead(3));
  Serial.print(F(" DIR(D"));
  Serial.print(motion_pins::DIR);
  Serial.print(F(")="));
  Serial.println(digitalRead(motion_pins::DIR) == HIGH ? F("HIGH") : F("LOW"));
}
}

void setup() {
  // Set safe output latches before enabling the output pins.
  digitalWrite(motion_pins::EN, HIGH);  // TMC2208 EN: disable motor outputs.
  pinMode(motion_pins::EN, OUTPUT);
  const uint8_t inactivePins[] = {motion_pins::STEP, 8, 10};
  for (uint8_t pin : inactivePins) {
    digitalWrite(pin, LOW);  // STEP and both pumps remain off.
    pinMode(pin, OUTPUT);
  }
  digitalWrite(motion_pins::DIR, LOW);
  pinMode(motion_pins::DIR, OUTPUT);
  encoder.begin();
  Serial.begin(115200);
}

void loop() {
  const int8_t direction = encoder.update();
  if (direction != 0) {
    // Match main.cpp's direction signal without generating STEP pulses.
    digitalWrite(motion_pins::DIR, direction > 0 ? HIGH : LOW);
    Serial.print(direction > 0 ? F("ENC +1 (UP) ") : F("ENC -1 (DOWN) "));
    printPins();
  }

  const unsigned long now = millis();
  if (now - lastReport >= 1000) {
    lastReport = now;
    Serial.println(F("encoder_diagnostics: EN=HIGH, STEP=LOW, pumps=OFF"));
    printPins();
  }
}
