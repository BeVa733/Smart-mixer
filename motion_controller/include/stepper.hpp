#pragma once

#include <Arduino.h>

#include "motion_pins.hpp"

class StepperMotor {
private:
  // BIGTREETECH TMC2208 V3.0 in standalone STEP/DIR mode.
  static constexpr uint8_t STEP_PIN = motion_pins::STEP;
  static constexpr uint8_t DIR_PIN = motion_pins::DIR;
  static constexpr uint8_t ENABLE_PIN = motion_pins::EN;
  static constexpr unsigned int STEP_DELAY_US = 500;
  static constexpr unsigned int SLOW_STEP_DELAY_US = 1000;

  bool enabled_ = false;
  uint32_t lastStepAt_ = 0;

public:
  void begin(bool hold = true) {
    digitalWrite(ENABLE_PIN, HIGH);
    pinMode(STEP_PIN, OUTPUT);
    pinMode(DIR_PIN, OUTPUT);
    pinMode(ENABLE_PIN, OUTPUT);

    digitalWrite(STEP_PIN, LOW);
    digitalWrite(DIR_PIN, LOW);
    setEnabled(hold);
  }

  // For the TMC2208 itself, MS1=GND and MS2=GND means 1/8 microstepping.
  // Each STEP pulse below is therefore one 1/8 microstep.
  static constexpr uint8_t MICROSTEPS = 8;

  void setEnabled(bool enabled) {
    // TMC2208 EN is active-low: LOW enables the motor outputs.
    digitalWrite(ENABLE_PIN, enabled ? LOW : HIGH);
    enabled_ = enabled;
  }

  void step(int8_t direction) { step(direction, STEP_DELAY_US); }

  void stepSlow(int8_t direction) { step(direction, SLOW_STEP_DELAY_US); }

  // Panel policy: current only around movement, with a short gap tolerance.
  void stepOnDemand(int8_t direction, bool slow) {
    if(!enabled_) { setEnabled(true); delayMicroseconds(1000); }
    if(slow) stepSlow(direction); else step(direction);
    lastStepAt_ = millis();
  }
  void releaseWhenIdle(bool stopped) {
    if(enabled_ && (stopped || millis()-lastStepAt_ >= 50)) setEnabled(false);
  }

private:
  void step(int8_t direction, unsigned int pulseDelayMicros) {
    digitalWrite(DIR_PIN, direction > 0 ? HIGH : LOW);
    delayMicroseconds(10);

    digitalWrite(STEP_PIN, HIGH);
    delayMicroseconds(pulseDelayMicros);
    digitalWrite(STEP_PIN, LOW);
    delayMicroseconds(pulseDelayMicros);
  }
};
