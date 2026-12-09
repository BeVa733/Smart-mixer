#pragma once
#include <stdint.h>

// The ISR only records events. The UI releases LVGL's buffer after the RGB
// driver has completed a framebuffer boundary AND a subsequent VSYNC occurred.
// A timeout reports a fault; it never makes the scanned buffer writable.
// The hardware adapter protects every call with the same ISR-safe portMUX.
class RgbFrameSync {
public:
  enum Result { Idle, Waiting, Complete, Timeout };
  inline __attribute__((always_inline)) void onVsync() {
    ++vsync_;
  }
  inline __attribute__((always_inline)) void onFrameComplete() {
    completionVsync_=vsync_;++completed_;
  }
  // Call AFTER esp_lcd_panel_draw_bitmap returns. Both display IRQs are
  // allocated on the UI core; an earlier callback cannot straddle this call.
  void submitted(uint32_t now) {
    baseline_=completed_;
    started_=now;pending_=true;reported_=false;
  }
  Result poll(uint32_t now) {
    if(!pending_) return Idle;
    if(completed_!=baseline_&&vsync_!=completionVsync_) { pending_=false;return Complete; }
    if(!reported_&&static_cast<uint32_t>(now-started_)>=100) { reported_=true;return Timeout; }
    return Waiting;
  }
private:
  uint32_t vsync_=0,completed_=0,completionVsync_=0;
  uint32_t baseline_=0,started_=0;
  bool pending_=false,reported_=false;
};
