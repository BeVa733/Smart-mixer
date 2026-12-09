#pragma once
#include <stdint.h>
#include <cmath>
using std::isfinite;
extern uint32_t panelTestNow;
inline uint32_t millis() { return panelTestNow; }
