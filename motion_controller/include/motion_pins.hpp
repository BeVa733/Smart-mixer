#pragma once

#include <stdint.h>

// Shared by every UNO firmware environment. EN is active-low.
namespace motion_pins {
constexpr uint8_t EN = 5;
constexpr uint8_t STEP = 6;
constexpr uint8_t DIR = 7;
static_assert(EN != STEP && EN != DIR && STEP != DIR,
              "Stepper control pins must be distinct");
} // namespace motion_pins
