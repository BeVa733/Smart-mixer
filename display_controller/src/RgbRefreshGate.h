#pragma once
#include <lvgl.h>

// Keep input/animation timers running while a framebuffer awaits the LCD.
// LVGL automatically resumes its refresh timer on invalidation, so pausing
// once in flush_cb is insufficient: suppress those wakeups until completion.
class RgbRefreshGate {
public:
  void attach(lv_display_t *display) {
    lv_display_add_event_cb(display,[](lv_event_t *event){
      auto *self=static_cast<RgbRefreshGate *>(lv_event_get_user_data(event));
      if(self->pending_||self->failed_) lv_timer_pause(lv_display_get_refr_timer(static_cast<lv_display_t *>(lv_event_get_target(event))));
    },LV_EVENT_REFR_REQUEST,this);
  }
  bool queued(lv_display_t *display) {
    if(pending_||failed_) return false;
    pending_=display;lv_timer_pause(lv_display_get_refr_timer(display));return true;
  }
  void fail() { failed_=true; }
  bool pending() const { return pending_!=nullptr; }
  bool failed() const { return failed_; }
  void complete() {
    if(!pending_||failed_) return;
    auto *display=pending_;pending_=nullptr;
    lv_display_flush_ready(display);lv_timer_resume(lv_display_get_refr_timer(display));
  }
private:
  lv_display_t *pending_=nullptr;
  bool failed_=false;
};
