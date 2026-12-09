#include <RgbFrameSync.h>
#include <cstdlib>
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
int main() {
  RgbFrameSync sync;
  CHECK(sync.poll(0)==RgbFrameSync::Idle);
  // A VSYNC just before submission was the old driver's false confirmation.
  sync.onFrameComplete();sync.onVsync();sync.submitted(1);
  CHECK(sync.poll(1)==RgbFrameSync::Waiting);
  sync.onVsync();CHECK(sync.poll(20)==RgbFrameSync::Waiting);
  // The framebuffer boundary switches the bounce reader. VSYNC alone did not.
  sync.onFrameComplete();CHECK(sync.poll(21)==RgbFrameSync::Waiting);
  sync.onVsync();CHECK(sync.poll(25)==RgbFrameSync::Complete);
  CHECK(sync.poll(26)==RgbFrameSync::Idle);
  // If the driver already switched before draw_bitmap returned, wait for the
  // next confirmed boundary rather than treating an old notification as new.
  sync.onFrameComplete();sync.submitted(30);sync.onVsync();
  CHECK(sync.poll(31)==RgbFrameSync::Waiting);
  sync.onFrameComplete();sync.onVsync();CHECK(sync.poll(55)==RgbFrameSync::Complete);
  // Neither timeout nor another unrelated VSYNC releases a possibly live FB.
  sync.submitted(60);sync.onVsync();CHECK(sync.poll(159)==RgbFrameSync::Waiting);
  CHECK(sync.poll(160)==RgbFrameSync::Timeout);CHECK(sync.poll(300)==RgbFrameSync::Waiting);
  sync.onVsync();CHECK(sync.poll(301)==RgbFrameSync::Waiting);
  // Late hardware recovery safely completes the same queued frame.
  sync.onFrameComplete();sync.onVsync();CHECK(sync.poll(310)==RgbFrameSync::Complete);
  // Millis wrap does not accidentally end a wait or suppress fault reporting.
  sync.submitted(UINT32_MAX-40);CHECK(sync.poll(58)==RgbFrameSync::Waiting);
  CHECK(sync.poll(59)==RgbFrameSync::Timeout);
  sync.onFrameComplete();sync.onVsync();CHECK(sync.poll(60)==RgbFrameSync::Complete);
  for(unsigned i=0;i<10000;++i) {
    sync.submitted(100+i);sync.onVsync();CHECK(sync.poll(100+i)==RgbFrameSync::Waiting);
    sync.onFrameComplete();sync.onVsync();CHECK(sync.poll(101+i)==RgbFrameSync::Complete);
  }
  std::cout<<"RGB buffer release: VSYNC race, bounce boundary, timeout and late recovery passed\n";
}
