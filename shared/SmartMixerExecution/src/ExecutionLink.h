#pragma once
#include "ProtocolTransport.h"
#include <AsyncMotion.h>
#include <RecipeExecution.h>

namespace smart_mixer { namespace protocol {
struct ExecutionCalibration {
  uint32_t rateUlPerSecond[3] = {};
  HeightSample heights[20] = {};
  uint8_t count = 0;
};
// EXEC6 is deliberately separate from DIAG and the earlier motion-only EXEC1.
class ExecutionServer {
public:
  void handle(const Packet &, uint32_t now, bool limit, Transport &);
  void begin(uint32_t now, bool limit);
  bool maintenanceRequired() const { return maintenance_; }
  int8_t tick(uint32_t now, bool limit, Transport &);
  bool setCalibration(const ExecutionCalibration &value);
  typedef bool (*PersistCalibration)(void *, const ExecutionCalibration &);
  void setPersistence(PersistCalibration callback, void *context) { persist_=callback; persistContext_=context; }
  // One quadrature cycle requests eight microsteps; tick emits them individually.
  bool encoderTurn(int8_t direction);
  bool requestHeightMark();
  bool heightActive() const { return heightActive_; }
  bool encoderEnabled() const { return encoder_; }
  const ExecutionCalibration &calibration() const { return calibration_; }
  bool busy() const { return kind_ != Idle; }
  uint8_t pump() const { return pump_; }
  const char *operationPhase() const;
  unsigned progress() const;
  uint32_t session() const { return session_; }
  const AsyncMotion &motion() const { return motion_; }
private:
  struct Record { bool valid = false; Packet request, reply; };
  Record history_[8], active_;
  unsigned slot_ = 0;
  uint32_t session_ = 0, nonce_ = 0, heartbeatAt_ = 0, highId_ = 0;
  bool challenged_ = false;
  AsyncMotion motion_;
  RecipeExecution recipe_;
  ExecutionCalibration calibration_;
  enum Kind { Idle, BootHome, BeforeOperation, Motion, TimedPump, Drink, AfterHome, HeightHome, HeightPending, HeightFill } kind_ = Idle;
  uint8_t pump_ = 0;
  uint32_t pumpAt_ = 0, pumpDuration_ = 0, stepAt_ = 0, now_ = 0;
  PersistCalibration persist_=nullptr;
  void *persistContext_=nullptr;
  uint32_t revision_=0;
  bool heightActive_=false, encoder_=false, maintenance_=false;
  uint8_t heightPump_=0;
  int16_t encoderPending_=0;
  bool heightMarkRequested_=false;
  uint16_t heightMl_=5;
  bool persist(const ExecutionCalibration &next);
  const char *markHeight();
  const char *service(const Packet &, uint32_t now);
  const char *result_ = "NONE";
  const char *pumpPhase_ = "IDLE";
  void stop(const char *reason);
  const char *startPump(const Packet &, uint32_t now, bool validateOnly=false);
  const char *startRecipe(const Packet &, uint32_t now, bool validateOnly=false);
  const char *prepareOperation(const Packet &, uint32_t now, bool limit);
  void expire(uint32_t now, Transport &);
  void finish(Transport &);
  void save(const Packet &, const Packet &);
  void status(Packet &, bool limit) const;
};

class ExecutionClient {
public:
  void tick(uint32_t now, uint32_t freshToken, Transport &);
  void handle(const Packet &, uint32_t now, Transport &);
  bool requestHome();
  bool requestMove(int32_t steps);
  bool requestDose(uint8_t pump, uint32_t volumeUl);
  bool requestRunFor(uint8_t pump, uint32_t durationMs);
  bool requestMix(uint32_t volume1Ul, uint32_t volume2Ul, uint8_t firstPump, bool layered) {
    return requestMix(volume1Ul, volume2Ul, 0, firstPump, false, layered);
  }
  bool requestMix(uint32_t volume1Ul, uint32_t volume2Ul, uint32_t volume3Ul,
                  uint8_t firstPump, bool reverseOrder, bool layered);
  bool requestService(const char *name, const char *arguments);
  void refreshCalibration() { calibrationKnown_=false; metadataKnown_=false; readPoint_=0; }
  bool heightActive() const { return heightActive_; }
  bool encoderEnabled() const { return encoder_; }
  const HeightSample *heights() const { return heights_; }
  uint32_t operationId() const { return operation_; }
  uint32_t stopSequence() const { return stopSequence_; }
  uint32_t stoppedElapsedMs() const { return stoppedElapsed_; }
  uint8_t stoppedPump() const { return stoppedPump_; }
  void requestStop();
  bool ready() const { return phase_ == Ready; }
  bool busy() const { return operation_ != 0 || queued_ != None || remoteBusy_ || stopping_; }
  bool homed() const { return homed_; }
  bool maintenanceRequired() const { return maintenance_; }
  bool limit() const { return limit_; }
  int32_t position() const { return position_; }
  uint32_t session() const { return session_; }
  const char *message() const { return message_; }
  const char *operationPhase() const { return operationPhase_; }
  unsigned progress() const { return progress_; }
  uint8_t pump() const { return pump_; }
  bool calibrationKnown() const { return calibrationKnown_; }
  uint32_t rateUlPerSecond(unsigned pump) const { return pump >= 1 && pump <= 3 ? rates_[pump-1] : 0; }
  unsigned heightCount() const { return heightCount_; }
private:
  enum Phase { Offline, Hello, Open, Sync, Ready } phase_ = Offline;
  enum Action { None, Home, Move, Dose, RunFor, Mix, Service } queued_ = None;
  Packet service_, operationRequest_, stopRequest_;
  bool waiting_ = false, stopping_ = false, stopSent_ = false;
  bool homed_ = false, limit_ = false, remoteBusy_ = false, maintenance_=false;
  int32_t position_ = 0, move_ = 0;
  char queuedArgs_[100] = {}, queuedName_[25] = {};
  bool calibrationKnown_ = false, metadataKnown_=false, heightActive_=false, encoder_=false;
  HeightSample heights_[20] = {};
  unsigned readPoint_=0;
  uint32_t revision_=0, stopSequence_=0, stoppedElapsed_=0;
  uint8_t stoppedPump_=0;
  uint32_t rates_[3] = {};
  unsigned heightCount_ = 0, progress_ = 0;
  uint8_t pump_ = 0;
  char operationPhase_[24] = "IDLE";
  uint32_t session_ = 0, nextId_ = 1, serviceAt_ = 0, lastReply_ = 0;
  uint32_t heartbeatAt_ = 0, pollAt_ = 0, operation_ = 0, stopAt_ = 0;
  uint32_t statusAt_ = 0;
  uint32_t reconnectAt_ = 0;
  char message_[48] = "OFFLINE";
  bool send(const char *name, const char *args, uint32_t now, Transport &);
  void disconnect(uint32_t now, Transport &, const char *reason);
};
} }
