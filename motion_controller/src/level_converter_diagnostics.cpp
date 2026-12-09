#include <Arduino.h>

#include "motion_pins.hpp"

// Disconnect the ESP UART signals before using this firmware: D0 is an
// output here, unlike normal UART RX. Keep HV=5V, LV=3.3V and a common GND.
void setup() {
  digitalWrite(motion_pins::EN, HIGH);
  pinMode(motion_pins::EN, OUTPUT);

  // No STEP pulses, pump activation or EEPROM access.
  // D11 is reserved for a future third pump; keep it inactive as well.
  const uint8_t inactivePins[] = {motion_pins::STEP, motion_pins::DIR, 8, 10, 11};
  for (uint8_t pin : inactivePins) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }

  // Do not initialize Serial1: both UART pins are static GPIO outputs.
  const uint8_t testPins[] = {0, 1};
  for (uint8_t pin : testPins) {
    digitalWrite(pin, HIGH);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
  }
  Serial.begin(115200);
}

void loop() {
  static unsigned long lastReport = 0;
  const unsigned long now = millis();
  if (now - lastReport >= 1000) {
    lastReport = now;
    Serial.println(F("level_converter_diagnostics: D0/D1=HIGH, EN=HIGH, STEP=LOW, pumps=OFF"));
  }
}
