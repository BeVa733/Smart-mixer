#pragma once
#include <stdint.h>

namespace smart_mixer {
// Pure motion state machine. Caller services UART before tick(), then emits
// at most one STEP pulse for its return value. No catch-up bursts.
class AsyncMotion {
public:
  bool busy() const { return mode_ != Idle; }
  bool homed() const { return homed_; }
  bool homing() const { return mode_ == Home; }
  int32_t position() const { return position_; }
  const char *result() const { return result_; }
  // Shared coordinate for a recipe which emits one bounded step per tick.
  bool trackStep(int8_t direction) {
    if (busy() || !homed_ || direction < -1 || direction > 1 ||
        position_ + direction < -1000 || position_ + direction > 0) return false;
    position_ += direction; return true;
  }
  void invalidate() { homed_ = false; }
  bool startHome(uint32_t now) {
    if (busy()) return false;
    homed_ = false; mode_ = Home; started_ = stepped_ = now;
    result_ = "RUNNING"; return true;
  }
  const char *startMove(int32_t delta, uint32_t now) {
    if (busy()) return "BUSY";
    if (!homed_) return "NOT_HOMED";
    if (!delta || delta < -1000 || delta > 1000 ||
        position_ + delta < -1000 || position_ + delta > 0) return "OUT_OF_RANGE";
    target_ = position_ + delta; mode_ = Move;
    moveLimitChecked_ = false;
    started_ = stepped_ = now; result_ = "RUNNING"; return nullptr;
  }
  void stop(const char *reason) {
    if (!busy()) return;
    // A cancelled homing never establishes a coordinate system.
    if (mode_ == Home) homed_ = false;
    mode_ = Idle; result_ = reason;
  }
  int8_t tick(uint32_t now, bool limit) {
    if (!busy()) return 0;
    if (mode_ == Home && limit) {
      position_ = 0; homed_ = true; mode_ = Idle; result_ = "OK"; return 0;
    }
    if (mode_ == Move && position_ == target_) {
      mode_ = Idle; result_ = "OK"; return 0;
    }
    if (now - started_ >= 30000) {
      stop(mode_ == Home ? "HOME_TIMEOUT" : "MOVE_TIMEOUT"); return 0;
    }
    const int8_t direction = mode_ == Home || target_ > position_ ? 1 : -1;
    if (mode_ == Move && !moveLimitChecked_) {
      startedOnLimit_ = limit;
      moveLimitChecked_ = true;
    }
    // Moving away from an engaged upper switch is allowed throughout the
    // bounded downward travel: its release distance has not been calibrated.
    if (mode_ == Move && limit && direction > 0) {
      if (startedOnLimit_) {
        // Do not invent a new zero or invalidate the existing coordinate.
        // The operator can continue down until the switch releases.
        stop("LIMIT_ACTIVE");
      } else if (target_ == 0) {
        // Returning to the upper reference can engage the switch before the
        // counted target due to switch hysteresis. Stop and anchor at it.
        position_ = 0;
        stop("OK");
      } else {
        homed_ = false;
        stop("LIMIT_REACHED");
      }
      return 0;
    }
    const uint32_t interval = mode_ == Home ? 2 : 1;
    if (now - stepped_ < interval) return 0;
    stepped_ = now;
    if (mode_ == Move) position_ += direction;
    return direction;
  }
private:
  enum Mode { Idle, Home, Move } mode_ = Idle;
  bool homed_ = false;
  bool moveLimitChecked_ = false, startedOnLimit_ = false;
  int32_t position_ = 0, target_ = 0;
  uint32_t started_ = 0, stepped_ = 0;
  const char *result_ = "NONE";
};
}
