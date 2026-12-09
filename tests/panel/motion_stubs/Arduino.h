#pragma once
#include <stdint.h>
#include <vector>
constexpr int LOW=0,HIGH=1,OUTPUT=1,INPUT_PULLUP=2;
struct PinEvent { int pin,value; uint64_t us; };
extern std::vector<PinEvent> pinEvents;
extern uint64_t motionTestUs;
extern int motionTestInputs[32];
inline int digitalRead(int pin) { return motionTestInputs[pin]; }
inline uint32_t millis() { return motionTestUs/1000; }
inline void pinMode(int,int) {}
inline void digitalWrite(int pin,int value) { pinEvents.push_back({pin,value,motionTestUs}); }
inline void delayMicroseconds(unsigned us) { motionTestUs+=us; }
