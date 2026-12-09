#include "encoder.hpp"
#include "encoder_press.hpp"
#include <cstdlib>
#include <iostream>
std::vector<PinEvent> pinEvents;
uint64_t motionTestUs=0;
int motionTestInputs[32]={};
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
int main() {
  Encoder encoder; encoder.begin();
  const unsigned down[]={1,3,2,0}, up[]={2,3,1,0};
  for(unsigned state:down) {
    motionTestInputs[2]=(state>>1)&1; motionTestInputs[3]=state&1;
    CHECK(encoder.update()==(state==0 ? -1 : 0));
  }
  for(unsigned state:up) {
    motionTestInputs[2]=(state>>1)&1; motionTestInputs[3]=state&1;
    CHECK(encoder.update()==(state==0 ? 1 : 0));
  }
  motionTestInputs[4]=HIGH; EncoderPress sw; sw.begin();
  auto poll=[&](int level,unsigned ms) { motionTestInputs[4]=level;motionTestUs+=ms*1000;return sw.update(); };
  CHECK(!poll(LOW,0)); CHECK(!poll(HIGH,5)); CHECK(!poll(LOW,5));
  CHECK(!poll(LOW,29)); CHECK(poll(LOW,1));
  for(unsigned i=0;i<20;++i) CHECK(!poll(LOW,500)); // held across several possible fills
  CHECK(!poll(HIGH,0)); CHECK(!poll(HIGH,30));
  CHECK(!poll(LOW,0)); CHECK(poll(LOW,30));
  // A button held at boot must first be released before it can create an event.
  EncoderPress bootHeld; bootHeld.begin(); motionTestUs+=100000; CHECK(!bootHeld.update());
  motionTestInputs[4]=HIGH; CHECK(!bootHeld.update()); motionTestUs+=30000; CHECK(!bootHeld.update());
  motionTestInputs[4]=LOW; CHECK(!bootHeld.update()); motionTestUs+=30000; CHECK(bootHeld.update());
  // Debounce deadline also works through millis() rollover.
  motionTestInputs[4]=HIGH; EncoderPress wrap; wrap.begin();
  motionTestUs=(static_cast<uint64_t>(UINT32_MAX)-10)*1000;
  motionTestInputs[4]=LOW; CHECK(!wrap.update()); motionTestUs+=29000; CHECK(!wrap.update());
  motionTestUs+=1000; CHECK(wrap.update());
  std::cout<<"Quadrature, SW debounce, hold, startup and rollover passed\n";
}
