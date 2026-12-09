#pragma once
#include <Arduino.h>

// Active-low SW on D4. One event per debounced press, no repeat while held.
class EncoderPress {
public:
  void begin() {
    pinMode(4,INPUT_PULLUP);
    raw_=stable_=digitalRead(4)==LOW;
    released_=!stable_; changedAt_=millis();
  }
  bool update() {
    const uint32_t now=millis();
    const bool pressed=digitalRead(4)==LOW;
    if(pressed!=raw_) { raw_=pressed; changedAt_=now; }
    if(raw_==stable_ || now-changedAt_<30) return false;
    stable_=raw_;
    if(!stable_) { released_=true; return false; }
    const bool event=released_; released_=false; return event;
  }
private:
  bool raw_=false,stable_=false,released_=false;
  uint32_t changedAt_=0;
};
