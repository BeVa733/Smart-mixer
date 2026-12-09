#pragma once
#include <stdint.h>

namespace smart_mixer {
inline bool parseRecipeValues(const char *text, uint32_t *values, const uint32_t *limits, unsigned count) {
  for(unsigned i = 0; i < count; ++i) {
    if(*text < '0' || *text > '9') return false;
    uint32_t v = 0;
    while(*text >= '0' && *text <= '9') {
      uint32_t digit = *text++ - '0';
      if(digit > limits[i] || v > (limits[i] - digit) / 10) return false;
      v = v * 10 + digit;
    }
    values[i] = v;
    if(i + 1 < count) { if(*text != ' ') return false; ++text; }
  }
  return *text == 0;
}
struct HeightSample { uint16_t ml; int32_t steps; };
enum class DrinkPhase { Idle, Positioning, Lowering, FirstLayer, SecondLayer, ThirdLayer, Returning, Done, Cancelled, Error };
class RecipeExecution {
public:
  // Same lower travel limit as MAX_DOWNWARD_MICROSTEPS in motion_controller/include/calibration.hpp.
  static constexpr int32_t MAX_DOWNWARD_STEPS = 1000;
  // Layered mode: the shaft stays this many microsteps above the calculated liquid level
  // (requirement: lead the layer by no more than 10 microsteps). The level is rounded
  // down and the shaft only lags behind a rising level, so the lead never exceeds this.
  static constexpr int32_t LEVEL_LEAD_STEPS = 10;
  bool start(uint32_t id, uint16_t ml1, uint16_t ml2, uint32_t ms1, uint32_t ms2,
             const HeightSample *curve, unsigned count, uint32_t now, uint8_t firstPump = 1,
             bool layered = true) {
    const uint16_t volumes[3] = {ml1, ml2, 0};
    const uint32_t durations[3] = {ms1, ms2, 0};
    return start(id, volumes, durations, curve, count, now, firstPump, false, layered);
  }
  bool start(uint32_t id, const uint16_t volumes[3], const uint32_t durations[3],
             const HeightSample *curve, unsigned count, uint32_t now, uint8_t firstPump,
             bool reverseOrder, bool layered) {
    if(active() || id == 0 || id == lastId_ || !curve || count < 2 || count > 20) return false;
    if(firstPump < 1 || firstPump > 3) return false;
    uint8_t order[3] = {firstPump, 0, 0};
    unsigned next = 1;
    for(uint8_t p = 1; p <= 3; ++p) if(p != firstPump) order[next++] = p;
    if(reverseOrder) { uint8_t p = order[1]; order[1] = order[2]; order[2] = p; }
    uint16_t total = 0; unsigned layers = 0;
    for(unsigned i = 0; i < 3; ++i) {
      if(volumes[i] > 1000 || (volumes[i] && (!durations[i] || durations[i] > 1800000))) return false;
      total += volumes[i];
    }
    for(unsigned i = 0; i < 3; ++i) if(volumes[order[i]-1]) {
      pumps_[layers] = order[i]; ml_[layers] = volumes[order[i]-1];
      ms_[layers++] = durations[order[i]-1];
    }
    // Layered mode lowers the shaft to the first layer, so that layer must be on the curve.
    // Mixed mode pours everything at the rim; the curve still defines the rim and capacity.
    if(!total || (layered && layers > 1 && ml_[0] < curve[0].ml) ||
       total > curve[count-1].ml) return false;
    for(unsigned i = 0; i < count; ++i) {
      if(curve[i].ml == 0 || curve[i].steps < -MAX_DOWNWARD_STEPS || curve[i].steps > 0 ||
         (i && (curve[i].ml <= curve[i-1].ml || curve[i].steps < curve[i-1].steps))) return false;
    }
    for(unsigned i = 0; i < count; ++i) curve_[i] = curve[i];
    count_ = count; total_ = total; layers_ = layers; layer_ = 0; poured_ = 0;
    layered_ = layered;
    id_ = lastId_ = id; stageAt_ = heartbeatAt_ = now;
    error_ = "NONE"; phase_ = DrinkPhase::Positioning; percent_ = 0;
    return true;
  }
  bool active() const { return phase_ == DrinkPhase::Positioning || phase_ == DrinkPhase::Lowering || phase_ == DrinkPhase::FirstLayer ||
    phase_ == DrinkPhase::SecondLayer || phase_ == DrinkPhase::ThirdLayer || phase_ == DrinkPhase::Returning; }
  void heartbeat(uint32_t id, uint32_t now) { if(active() && id == id_) heartbeatAt_ = now; }
  void cancel() { if(active()) phase_ = DrinkPhase::Cancelled; }
  void fail(const char *error) { error_ = error; phase_ = DrinkPhase::Error; }
  int pump() const { return pouring() ? pumps_[layer_] : 0; }
  uint32_t id() const { return id_; }
  bool layered() const { return layered_; }
  DrinkPhase phase() const { return phase_; }
  int percent() const { return percent_; }
  const char *error() const { return error_; }
  // The caller emits at most ONE physical microstep per UI/serial polling loop.
  int step(uint32_t now, int32_t position, bool upperLimit) {
    if(!active()) return 0;
    if(now - heartbeatAt_ >= 2000) { fail("LINK_TIMEOUT"); return 0; }
    if(position < -MAX_DOWNWARD_STEPS || position > 0) { fail("POSITION"); return 0; }
    const int32_t rim = curve_[count_-1].steps;
    int32_t target = rim;
    if(phase_ == DrinkPhase::Positioning) {
      if(now - stageAt_ >= 30000) { fail("MOVE_TIMEOUT"); return 0; }
      if(position == target) { phase_ = DrinkPhase::FirstLayer; stageAt_ = now; }
    }
    if(phase_ == DrinkPhase::Lowering) {
      if(now - stageAt_ >= 30000) { fail("MOVE_TIMEOUT"); return 0; }
      target = aboveLevel(poured_ * 1000U);
      if(position == target) { phase_ = layer_ == 1 ? DrinkPhase::SecondLayer : DrinkPhase::ThirdLayer; stageAt_ = now; }
    }
    if(pouring()) {
      uint32_t elapsed = now - stageAt_;
      if(elapsed >= ms_[layer_]) {
        poured_ += ml_[layer_]; ++layer_;
        percent_ = poured_ * 100U / total_;
        phase_ = layer_ == layers_ ? DrinkPhase::Returning :
          layered_ && layer_ == 1 ? DrinkPhase::Lowering :
          layer_ == 1 ? DrinkPhase::SecondLayer : DrinkPhase::ThirdLayer;
        stageAt_ = now;
        // Keep the shaft at the current level between later layers.
        if(layered_ && layer_ > 1 && layer_ < layers_) target = aboveLevel(poured_ * 1000U);
      } else {
        uint32_t volume1000 = poured_ * 1000U + static_cast<uint64_t>(ml_[layer_]) * elapsed * 1000U / ms_[layer_];
        percent_ = static_cast<int>(volume1000 / (10U * total_));
        target = layer_ && layered_ ? aboveLevel(volume1000) : rim;
      }
    }
    if(phase_ == DrinkPhase::Returning) {
      percent_ = 100;
      if(position == rim) {
        if(rim == 0 && !upperLimit) fail("UPPER_LIMIT"); else phase_ = DrinkPhase::Done;
        return 0;
      }
      if(now - stageAt_ >= 30000) { fail("MOVE_TIMEOUT"); return 0; }
      target = rim;
    }
    // Downward movement leaves the upper switch; its release distance is mechanical.
    if(target > position && upperLimit) { fail("UNEXPECTED_LIMIT"); return 0; }
    return target > position ? 1 : target < position ? -1 : 0;
  }
private:
  bool pouring() const { return phase_ == DrinkPhase::FirstLayer || phase_ == DrinkPhase::SecondLayer || phase_ == DrinkPhase::ThirdLayer; }
  int32_t aboveLevel(uint32_t volume1000) const {
    int32_t target = height(volume1000) + LEVEL_LEAD_STEPS;
    const int32_t rim = curve_[count_-1].steps;
    return target > rim ? rim : target;
  }
  int32_t height(uint32_t volume1000) const {
    if(volume1000 <= curve_[0].ml * 1000U) return curve_[0].steps;
    for(unsigned i = 1; i < count_; ++i) {
      if(volume1000 <= curve_[i].ml * 1000U) {
        uint32_t offset = volume1000 - curve_[i-1].ml * 1000U;
        return curve_[i-1].steps + static_cast<int64_t>(curve_[i].steps - curve_[i-1].steps) * offset /
          ((curve_[i].ml - curve_[i-1].ml) * 1000U);
      }
    }
    return curve_[count_-1].steps;
  }
  HeightSample curve_[20]{};
  unsigned count_ = 0;
  uint8_t pumps_[3] = {};
  unsigned layers_ = 0, layer_ = 0;
  uint16_t ml_[3] = {}, total_ = 0, poured_ = 0;
  uint32_t ms_[3] = {};
  bool layered_ = true;
  uint32_t id_ = 0, lastId_ = 0, stageAt_ = 0, heartbeatAt_ = 0;
  DrinkPhase phase_ = DrinkPhase::Idle;
  int percent_ = 0;
  const char *error_ = "NONE";
};
}
