#include <Arduino.h>
#include <ExecutionLink.h>
#include "diagnostic_uart.hpp"
#include "limit_switch.hpp"
#include "stepper.hpp"
#include "calibration.hpp"
#include "encoder.hpp"
#include "encoder_press.hpp"

namespace {
using namespace smart_mixer::protocol;
Transport transport;
ExecutionServer server;
DiagnosticUart uart;
LimitSwitch upperLimit;
StepperMotor motor;
Encoder encoder;
EncoderPress encoderPress;
bool persistCalibration(void *,const ExecutionCalibration &next) {
  PumpCalibration stored; PumpCalibration::HeightPoint points[20];
  for(unsigned i=0;i<next.count;++i) { points[i].volumeMl=next.heights[i].ml; points[i].steps=next.heights[i].steps; }
  if(!stored.replace(next.rateUlPerSecond[0]/1000.0f,next.rateUlPerSecond[1]/1000.0f,next.rateUlPerSecond[2]/1000.0f,points,next.count)) return false;
  stored.begin();
  if(stored.heightPointCount()!=next.count) return false;
  const float rates[]={stored.pump1MlPerSecond,stored.pump2MlPerSecond,stored.pump3MlPerSecond};
  for(unsigned i=0;i<3;++i) if(static_cast<uint32_t>(rates[i]*1000+0.5f)!=next.rateUlPerSecond[i]) return false;
  for(unsigned i=0;i<next.count;++i) if(stored.heightPoints()[i].volumeMl!=next.heights[i].ml || stored.heightPoints()[i].steps!=next.heights[i].steps) return false;
  return true;
}
bool uartReady = false;
uint32_t reportAt = 0;
bool reportCounters = false;
}

void setup() {
  // All outputs start inactive; EEPROM is read without migration writes.
  const uint8_t pumps[] = {8, 10, 11};
  for (uint8_t pin : pumps) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); }
  motor.begin(false); // Driver off until the first movement pulse.
  upperLimit.begin(); encoder.begin(); encoderPress.begin();
  Serial.begin(115200);
  PumpCalibration stored; stored.begin();
  ExecutionCalibration calibration;
  const float rates[] = {stored.pump1MlPerSecond, stored.pump2MlPerSecond,stored.pump3MlPerSecond};
  for(unsigned i=0;i<3;++i)
    calibration.rateUlPerSecond[i] = rates[i]>=0.1f && rates[i]<=20.0f ? static_cast<uint32_t>(rates[i]*1000.0f+0.5f) : 0;
  calibration.count=stored.heightPointCount();
  for(unsigned i=0;i<calibration.count;++i) {
    calibration.heights[i].ml=stored.heightPoints()[i].volumeMl;
    calibration.heights[i].steps=stored.heightPoints()[i].steps;
  }
  server.setCalibration(calibration);
  server.setPersistence(persistCalibration,nullptr);
  uartReady = uart.begin(kLinkBaud);
  server.begin(millis(),upperLimit.isTriggered());
}

void loop() {
  const uint32_t now = millis();
  if (uartReady) {
    transport.receive(uart, now, [](const Packet &request, uint32_t at) {
      server.handle(request, at, upperLimit.isTriggered(), transport);
    });
  }
  {
    server.encoderTurn(encoder.update());
    if(encoderPress.update()) server.requestHeightMark();
    const bool wasHoming = server.motion().homing();
    int8_t direction = server.tick(millis(), upperLimit.isTriggered(), transport);
    if(direction) motor.stepOnDemand(direction,wasHoming);
    motor.releaseWhenIdle(!server.busy() && !server.encoderEnabled());
    digitalWrite(8,server.pump()==1 ? HIGH : LOW);
    digitalWrite(10,server.pump()==2 ? HIGH : LOW);
    digitalWrite(11,server.pump()==3 ? HIGH : LOW);
    if(uartReady) transport.transmit(uart);
  }
  // Bounded, optional USB reporting. There is no second motion command owner.
  if (now - reportAt >= 2000) {
    reportAt = now;
    char text[128];
    reportCounters = !reportCounters;
    const auto &rx=transport.received();
    const uint32_t parse=rx.invalidFormat+rx.unsupportedVersion+rx.invalidNumber+
                         rx.invalidField+rx.overflow+rx.timeout;
    const int count = reportCounters ? snprintf(text,sizeof(text),
      "EXEC6 uart=%u bytes=%lu rx=%lu tx=%lu crc=%lu parse=%lu drop=%lu err=%lu\n",
      uartReady ? 1U : 0U,static_cast<unsigned long>(transport.bytesRead()),
      static_cast<unsigned long>(rx.frames),static_cast<unsigned long>(transport.sent()),
      static_cast<unsigned long>(rx.invalidChecksum),static_cast<unsigned long>(parse),
      static_cast<unsigned long>(transport.dropped()),static_cast<unsigned long>(uart.errors())) :
      snprintf(text, sizeof(text),
      "EXEC6 session=%lu homed=%u pos=%ld busy=%u phase=%s pump=%u uart_err=%lu\n",
      static_cast<unsigned long>(server.session()), server.motion().homed() ? 1U : 0U,
      static_cast<long>(server.motion().position()), server.busy() ? 1U : 0U,
      server.operationPhase(),server.pump(), static_cast<unsigned long>(uart.errors()));
    if (count > 0 && count < static_cast<int>(sizeof(text)) && Serial && Serial.availableForWrite() >= count)
      Serial.write(reinterpret_cast<const uint8_t *>(text), static_cast<size_t>(count));
  }
}
