#include "stepper.hpp"
#include <cstdlib>
#include <iostream>
std::vector<PinEvent> pinEvents;
uint64_t motionTestUs=0;
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
int last(int pin) { for(auto i=pinEvents.rbegin();i!=pinEvents.rend();++i) if(i->pin==pin) return i->value; return -1; }
int main() {
  StepperMotor motor; motor.begin(false);
  CHECK(last(5)==HIGH && last(6)==LOW);
  for(const auto &event:pinEvents) CHECK(event.pin!=6 || event.value==LOW);
  pinEvents.clear(); motor.stepOnDemand(-1,true);
  CHECK(pinEvents[0].pin==5 && pinEvents[0].value==LOW);
  uint32_t firstPulse=0;
  for(const auto &event:pinEvents) if(event.pin==6 && event.value==HIGH) firstPulse=event.us;
  CHECK(firstPulse>=1000 && last(6)==LOW && last(5)==LOW);
  auto events=pinEvents.size(); motionTestUs+=49000; motor.releaseWhenIdle(false);
  CHECK(pinEvents.size()==events);
  motionTestUs+=1000; motor.releaseWhenIdle(false); CHECK(last(5)==HIGH);
  // Every encoder burst must re-enable before STEP, but continuous movement stays on.
  pinEvents.clear(); motor.stepOnDemand(1,false); CHECK(pinEvents[0].pin==5 && pinEvents[0].value==LOW);
  pinEvents.clear(); motor.stepOnDemand(1,false);
  for(const auto &event:pinEvents) CHECK(event.pin!=5);
  motor.releaseWhenIdle(true); CHECK(last(5)==HIGH && last(6)==LOW);
  // Idle timer remains correct across the millis() rollover.
  motionTestUs=(static_cast<uint64_t>(UINT32_MAX)-10)*1000; motor.stepOnDemand(1,false);
  motionTestUs+=49000; motor.releaseWhenIdle(false); CHECK(last(5)==LOW);
  motionTestUs+=1000; motor.releaseWhenIdle(false); CHECK(last(5)==HIGH);
  std::cout<<"Motor EN, wake-up, continuous pulses and idle release passed\n";
}
