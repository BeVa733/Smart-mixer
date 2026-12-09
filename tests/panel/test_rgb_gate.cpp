#include <RgbRefreshGate.h>
#include <RgbFrameSync.h>
#include <cstdlib>
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
namespace {
uint32_t now=0;
RgbRefreshGate gate;
RgbFrameSync sync;
unsigned flushes=0,inputs=0;
alignas(64) uint8_t buffers[2][16*16*2]={};
uint8_t *queued=nullptr;
}
int main() {
  lv_init();lv_tick_set_cb([](){return now;});
  auto *display=lv_display_create(16,16);gate.attach(display);
  lv_display_set_color_format(display,LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(display,buffers[1],buffers[0],sizeof(buffers[0]),LV_DISPLAY_RENDER_MODE_FULL);
  lv_display_add_event_cb(display,[](lv_event_t *){CHECK(!gate.pending());},LV_EVENT_RENDER_START,nullptr);
  lv_display_set_flush_cb(display,[](lv_display_t *d,const lv_area_t *,uint8_t *pixels){
    CHECK(gate.queued(d));queued=pixels;sync.submitted(now);++flushes;
  });
  auto *input=lv_timer_create([](lv_timer_t *){
    ++inputs;
    // A real UI invalidation causes LVGL's own REFR_REQUEST handler to resume
    // rendering. The production gate must keep suppressing it during a flush.
    lv_obj_invalidate(lv_screen_active());
  },5,nullptr);
  now=1;lv_timer_handler();CHECK(flushes==1&&gate.pending()&&queued==buffers[1]);
  // Even after the timeout, input/STOP timers keep running without a second
  // render touching the old framebuffer and without LVGL's flushing spinlock.
  for(unsigned i=0;i<30;++i) { now+=5;lv_timer_handler(); }
  CHECK(flushes==1&&inputs>=29&&gate.pending());CHECK(sync.poll(now)==RgbFrameSync::Timeout);
  sync.onFrameComplete();sync.onVsync();CHECK(sync.poll(now)==RgbFrameSync::Complete);gate.complete();
  now+=35;lv_timer_handler();CHECK(flushes==2&&gate.pending()&&queued==buffers[0]);
  for(unsigned i=0;i<10;++i) { now+=5;lv_timer_handler(); }
  CHECK(flushes==2&&inputs>=39);
  sync.onFrameComplete();sync.onVsync();CHECK(sync.poll(now)==RgbFrameSync::Complete);gate.complete();
  // A hard submit failure also keeps invalidation from resuming the renderer.
  gate.fail();now+=35;lv_obj_invalidate(lv_screen_active());lv_timer_handler();CHECK(flushes==2);
  lv_timer_delete(input);lv_display_delete(display);lv_deinit();
  std::cout<<"LVGL FULL: invalidation gate, alternating buffers and input during delayed flush passed\n";
}
