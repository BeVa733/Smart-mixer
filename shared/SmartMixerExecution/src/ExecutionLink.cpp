#include "ExecutionLink.h"
#include <stdio.h>
#include <string.h>
#include <limits.h>

namespace smart_mixer { namespace protocol {
namespace {
bool integer(const char *text, const char *prefix, int64_t min, int64_t max, int64_t &out) {
  const size_t n = strlen(prefix);
  if (strncmp(text, prefix, n)) return false;
  text += n;
  bool negative = *text == '-';
  if (negative) ++text;
  if (*text < '0' || *text > '9' || (*text == '0' && text[1])) return false;
  int64_t value = 0;
  for (; *text; ++text) {
    if (*text < '0' || *text > '9' || value > (INT64_C(4294967295) - (*text - '0')) / 10) return false;
    value = value * 10 + *text - '0';
  }
  if (negative && value == 0) return false;
  out = negative ? -value : value;
  return out >= min && out <= max;
}
bool takeInteger(const char *&text, const char *prefix, int64_t min, int64_t max,
                 int64_t &out, bool last = false) {
  const char *end = strchr(text, ',');
  if (last) { if (end) return false; end = text + strlen(text); }
  else if (!end) return false;
  const size_t length = static_cast<size_t>(end - text);
  char field[40];
  if (length >= sizeof(field)) return false;
  memcpy(field, text, length); field[length] = 0;
  if (!integer(field, prefix, min, max, out)) return false;
  text = last ? end : end + 1; return true;
}
Packet replyTo(const Packet &request, Type type, const char *args) {
  Packet reply = request; reply.type = type;
  snprintf(reply.arguments, sizeof(reply.arguments), "%s", args); return reply;
}
void error(Packet &reply, const char *code) {
  reply.type = Type::Error;
  snprintf(reply.arguments, sizeof(reply.arguments), "code=%s", code);
}
bool same(const Packet &a, const Packet &b) {
  return a.session == b.session && a.id == b.id && a.type == b.type &&
         !strcmp(a.name, b.name) && !strcmp(a.arguments, b.arguments);
}
bool named(const Packet &p, const char *name) { return !strcmp(p.name, name); }
void copyText(char *out, size_t size, const char *text) { snprintf(out, size, "%s", text); }
}

void ExecutionServer::begin(uint32_t now, bool limit) {
  // Startup homing is local and bounded even before a UART session exists.
  if(busy() || maintenance_) return;
  motion_.startHome(now);
  motion_.tick(now,limit);
  kind_=motion_.busy() ? BootHome : Idle;
  result_=motion_.busy() ? "RUNNING" : "OK";
}
const char *ExecutionServer::prepareOperation(const Packet &request,uint32_t now,bool limit) {
  const bool mix=named(request,"MIX");
  const char *failure=mix ? startRecipe(request,now,true) : startPump(request,now,true);
  if(failure) return failure;
  motion_.startHome(now);
  if(!limit) { kind_=BeforeOperation; return nullptr; }
  // Anchor at the physical switch, including any drift while EN was disabled.
  motion_.tick(now,true);
  return mix ? startRecipe(request,now) : startPump(request,now);
}

bool ExecutionServer::setCalibration(const ExecutionCalibration &value) {
  if (busy() || value.count > 20) return false;
  for (unsigned i = 0; i < 3; ++i)
    if (value.rateUlPerSecond[i] && (value.rateUlPerSecond[i] < 100 || value.rateUlPerSecond[i] > 20000)) return false;
  for (unsigned i = 0; i < value.count; ++i)
    if (!value.heights[i].ml || value.heights[i].steps < -1000 || value.heights[i].steps > 0 ||
        (i && (value.heights[i].ml <= value.heights[i-1].ml || value.heights[i].steps < value.heights[i-1].steps))) return false;
  calibration_ = value; ++revision_; return true;
}
bool ExecutionServer::persist(const ExecutionCalibration &next) {
  if(!persist_ || !persist_(persistContext_,next)) return false;
  calibration_=next; ++revision_; return true;
}
bool ExecutionServer::encoderTurn(int8_t direction) {
  if(!session_ || !encoder_ || maintenance_ || busy() || heightMarkRequested_ || !motion_.homed() ||
     (direction!=1 && direction!=-1)) return false;
  int32_t target=motion_.position()+encoderPending_+direction*8;
  if(target>0) target=0;
  if(target < -1000) target=-1000;
  encoderPending_=static_cast<int16_t>(target-motion_.position());
  return true;
}
bool ExecutionServer::requestHeightMark() {
  if(!session_ || maintenance_ || !heightActive_ || busy() || heightMarkRequested_) return false;
  heightMarkRequested_=true; return true;
}
const char *ExecutionServer::markHeight() {
  if(!heightActive_ || kind_!=Idle) return "NOT_READY";
  auto next=calibration_;
  if(next.count>=20 || (next.count && (heightMl_<=next.heights[next.count-1].ml || motion_.position()<next.heights[next.count-1].steps))) return "OUT_OF_RANGE";
  next.heights[next.count].ml=heightMl_; next.heights[next.count].steps=motion_.position(); ++next.count;
  if(!persist(next)) return "SAVE_FAILED";
  encoderPending_=0;
  if(next.count==20) { heightActive_=false; encoder_=false; return nullptr; }
  heightMl_+=5; kind_=HeightPending; encoder_=false; return nullptr;
}
const char *ExecutionServer::service(const Packet &request,uint32_t now) {
  const char *text=request.arguments; int64_t pump=0,value=0;
  if(named(request,"ENCODER")) {
    if(!integer(text,"enabled=",0,1,value)) return "BAD_ARGUMENTS";
    if(value && !motion_.homed()) return "NOT_HOMED";
    encoder_=value!=0; encoderPending_=0; return nullptr;
  }
  if(named(request,"SAVE_RATE")) {
    if(!takeInteger(text,"pump=",1,3,pump) || !takeInteger(text,"mass_mg=",1,999990,value,true)) return "BAD_ARGUMENTS";
    const uint32_t rate=static_cast<uint32_t>((value+10)/20); // Water, 20-second measurement.
    if(rate<100 || rate>20000) return "OUT_OF_RANGE";
    auto next=calibration_; next.rateUlPerSecond[pump-1]=rate;
    return persist(next) ? nullptr : "SAVE_FAILED";
  }
  if(named(request,"HCAL_CLEAR")) {
    if(text[0]) return "BAD_ARGUMENTS";
    auto next=calibration_; next.count=0;
    return persist(next) ? nullptr : "SAVE_FAILED";
  }
  if(named(request,"HCAL_START")) {
    if(!integer(text,"pump=",1,3,pump)) return "BAD_ARGUMENTS";
    if(!calibration_.rateUlPerSecond[pump-1]) return "NOT_CALIBRATED";
    if(!persist_) return "SAVE_FAILED";
    heightActive_=true; heightPump_=static_cast<uint8_t>(pump); heightMl_=5;
    encoder_=false; motion_.startHome(now); kind_=HeightHome; return nullptr;
  }
  if(named(request,"HCAL_MARK")) {
    if(text[0]) return "BAD_ARGUMENTS";
    return markHeight();
  }
  return "UNSUPPORTED_COMMAND";
}
const char *ExecutionServer::operationPhase() const {
  if(maintenance_) return "MAINTENANCE";
  if(kind_==BootHome) return "BOOT_HOME";
  if(kind_==BeforeOperation) return "PRE_HOME";
  if(kind_==HeightHome) return "HCAL_HOME";
  if(kind_==HeightPending) return "HCAL_PENDING";
  if(kind_==HeightFill) return "HCAL_FILL";
  if(kind_==Idle && heightActive_) return "HCAL_WAIT";
  if (kind_ == AfterHome) return "HOMING_AFTER";
  if (kind_ == Motion) return motion_.homing() ? "HOMING" : "MOVING";
  if (kind_ == TimedPump) return pumpPhase_;
  if (kind_ == Drink) {
    switch (recipe_.phase()) {
    case DrinkPhase::Positioning: return "POSITIONING";
    case DrinkPhase::Lowering: return "LOWERING";
    case DrinkPhase::FirstLayer: return "FIRST";
    case DrinkPhase::SecondLayer: return "SECOND";
    case DrinkPhase::ThirdLayer: return "THIRD";
    case DrinkPhase::Returning: return "RETURNING";
    default: return "FINISHING";
    }
  }
  return "IDLE";
}
unsigned ExecutionServer::progress() const {
  if (kind_ == Drink) return static_cast<unsigned>(recipe_.percent());
  if (kind_ == TimedPump) {
    const uint32_t elapsed=now_-pumpAt_;
    return elapsed>=pumpDuration_ ? 100 : static_cast<unsigned>(static_cast<uint64_t>(elapsed)*100/pumpDuration_);
  }
  if (kind_ == AfterHome) return 100;
  return !strcmp(result_, "OK") ? 100 : 0;
}
void ExecutionServer::stop(const char *reason) {
  motion_.stop(reason);
  if (recipe_.active()) recipe_.cancel();
  kind_ = Idle; pump_ = 0; result_ = reason; heightActive_=false; encoder_=false;
  encoderPending_=0; heightMarkRequested_=false;
}
void ExecutionServer::expire(uint32_t now, Transport &transport) {
  if (!(session_ || challenged_) || now - heartbeatAt_ < kLinkTimeoutMs) return;
  if (busy() || heightActive_ || encoder_) stop("LINK_LOST");
  finish(transport); session_ = nonce_ = highId_ = 0; challenged_ = false;
  transport.clearPending();
  for (auto &record : history_) record.valid = false;
}
const char *ExecutionServer::startPump(const Packet &request, uint32_t now, bool validateOnly) {
  const char *text = request.arguments; int64_t pump, amount;
  const bool dose = named(request, "DOSE");
  if (!takeInteger(text, "pump=", 1, 3, pump) ||
      !takeInteger(text, dose ? "volume_ul=" : "duration_ms=", 1, dose ? 1000000 : 600000, amount, true)) return "BAD_ARGUMENTS";
  uint64_t duration = static_cast<uint64_t>(amount);
  if (dose) {
    const uint32_t rate = calibration_.rateUlPerSecond[pump-1];
    if (!rate) return "NOT_CALIBRATED";
    duration = (static_cast<uint64_t>(amount) * 1000 + rate - 1) / rate;
  }
  if (!duration || duration > 1800000) return "OUT_OF_RANGE";
  if(validateOnly) return nullptr;
  if(!motion_.homed()) return "NOT_HOMED";
  pump_ = static_cast<uint8_t>(pump); pumpAt_ = now; pumpDuration_ = static_cast<uint32_t>(duration);
  kind_ = TimedPump; pumpPhase_ = dose ? "DOSE" : "RUN_FOR";
  return nullptr;
}
const char *ExecutionServer::startRecipe(const Packet &request, uint32_t now, bool validateOnly) {
  const char *text = request.arguments; int64_t volumes[3], first, reverse, layered;
  if (!takeInteger(text, "v1_ul=", 0, 1000000, volumes[0]) ||
      !takeInteger(text, "v2_ul=", 0, 1000000, volumes[1]) ||
      !takeInteger(text, "v3_ul=", 0, 1000000, volumes[2]) ||
      !takeInteger(text, "first=", 1, 3, first) ||
      !takeInteger(text, "reverse=", 0, 1, reverse) ||
      !takeInteger(text, "layered=", 0, 1, layered, true) ||
      (!volumes[0] && !volumes[1] && !volumes[2]) || volumes[0] % 1000 || volumes[1] % 1000 || volumes[2] % 1000) return "BAD_ARGUMENTS";
  if (calibration_.count < 2) return "NOT_CALIBRATED";
  uint32_t durations[3] = {};
  for (unsigned i = 0; i < 3; ++i) {
    if (!volumes[i]) continue;
    const uint32_t rate = calibration_.rateUlPerSecond[i];
    if (!rate) return "NOT_CALIBRATED";
    const uint64_t duration = (static_cast<uint64_t>(volumes[i]) * 1000 + rate - 1) / rate;
    if (!duration || duration > 1800000) return "OUT_OF_RANGE";
    durations[i] = static_cast<uint32_t>(duration);
  }
  // Protocol history owns deduplication, including across session changes.
  RecipeExecution candidate;
  const uint16_t ml[3] = {static_cast<uint16_t>(volumes[0]/1000), static_cast<uint16_t>(volumes[1]/1000), static_cast<uint16_t>(volumes[2]/1000)};
  if (!candidate.start(request.id, ml, durations, calibration_.heights, calibration_.count, now,
                     static_cast<uint8_t>(first), reverse != 0, layered != 0)) return "OUT_OF_RANGE";
  if(validateOnly) return nullptr;
  if(!motion_.homed()) return "NOT_HOMED";
  recipe_=candidate; kind_ = Drink; stepAt_ = now; return nullptr;
}

void ExecutionServer::save(const Packet &request, const Packet &reply) {
  for (auto &record : history_) if (record.valid && record.request.id == request.id) {
    record.reply = reply; return;
  }
  auto &record = history_[slot_]; slot_ = (slot_ + 1) % 8;
  record.valid = true; record.request = request; record.reply = reply;
}
void ExecutionServer::finish(Transport &transport) {
  if (!active_.valid || busy()) return;
  active_.reply = replyTo(active_.request, Type::Done, "code=OK");
  if (strcmp(result_, "OK")) error(active_.reply, result_);
  save(active_.request, active_.reply);
  transport.enqueue(active_.reply); // A dropped terminal reply is recoverable by GET_OPERATION.
  active_.valid = false;
}
int8_t ExecutionServer::tick(uint32_t now, bool limit, Transport &transport) {
  now_=now;
  expire(now, transport);
  int8_t direction = 0;
  if (kind_ == BootHome || kind_ == BeforeOperation || kind_ == Motion || kind_ == AfterHome || kind_==HeightHome) {
    const bool homing=motion_.homing();
    direction = motion_.tick(now, limit);
    if (!motion_.busy()) {
      result_=motion_.result();
      if(homing && strcmp(result_,"OK")) {
        maintenance_=true; motion_.invalidate(); pump_=0; heightActive_=encoder_=false; kind_=Idle;
      } else if(kind_==BeforeOperation) {
        const char *failure=named(active_.request,"MIX") ? startRecipe(active_.request,now) : startPump(active_.request,now);
        if(failure) { result_=failure; kind_=Idle; }
      } else if(kind_==HeightHome && !strcmp(result_,"OK")) {
        auto next=calibration_; next.count=0;
        if(persist(next)) kind_=HeightPending;
        else { kind_=Idle; result_="SAVE_FAILED"; heightActive_=false; }
      } else { if(kind_==HeightHome) heightActive_=false; kind_=Idle; }
    }
  } else if(kind_==HeightPending) {
    const uint32_t rate=calibration_.rateUlPerSecond[heightPump_-1];
    pumpDuration_=(5000000UL+rate-1)/rate; pumpAt_=now; pump_=heightPump_; kind_=HeightFill;
  } else if (kind_ == TimedPump || kind_==HeightFill) {
    if (now - pumpAt_ >= pumpDuration_) {
      const bool height=kind_==HeightFill;
      pump_=0; result_="OK"; kind_=Idle; if(height) encoder_=true;
    }
  } else if (kind_ == Drink) {
    const int8_t wanted = static_cast<int8_t>(recipe_.step(now, motion_.position(), limit));
    pump_ = static_cast<uint8_t>(recipe_.pump());
    if (wanted && now - stepAt_ >= 1) {
      if (!motion_.trackStep(wanted)) { recipe_.fail("POSITION"); motion_.invalidate(); }
      else { direction = wanted; stepAt_ = now; }
    }
    if (!recipe_.active()) {
      pump_ = 0;
      if (recipe_.phase() == DrinkPhase::Done) {
        motion_.startHome(now); kind_ = AfterHome;
      } else {
        result_ = recipe_.error(); kind_ = Idle;
        if (!strcmp(result_, "UNEXPECTED_LIMIT") || !strcmp(result_, "POSITION")) motion_.invalidate();
      }
    }
  }
  if(kind_==Idle && encoder_ && encoderPending_ && now-stepAt_>=1) {
    const int8_t wanted=encoderPending_>0 ? 1 : -1;
    if((wanted>0 && limit) || !motion_.trackStep(wanted)) encoderPending_=0;
    else { encoderPending_-=wanted; direction=wanted; stepAt_=now; }
  }
  // Persist only after the last requested STEP was physically emitted by the caller.
  if(heightMarkRequested_ && !encoderPending_ && !direction && kind_==Idle) {
    heightMarkRequested_=false;
    const char *failure=markHeight();
    result_=failure ? failure : "OK";
    Packet event; event.session=session_; event.id=1; event.type=Type::Event;
    copyText(event.name,sizeof(event.name),"HCAL_MARK");
    snprintf(event.arguments,sizeof(event.arguments),"code=%s",result_);
    transport.enqueue(event); // Informational only: never retried as a physical command.
  }
  finish(transport); return direction;
}
void ExecutionServer::status(Packet &reply, bool limit) const {
  reply.type = Type::Status;
  snprintf(reply.arguments, sizeof(reply.arguments),
           "homed=%u,limit=%u,pos=%ld,busy=%u,op=%lu,pump=%u,phase=%s,pct=%u,hcal=%u,enc=%u,rev=%lu",
           motion_.homed() ? 1U : 0U, limit ? 1U : 0U,
           static_cast<long>(motion_.position()), busy() ? 1U : 0U,
           static_cast<unsigned long>(active_.valid ? active_.request.id : 0),
           pump_, operationPhase(), progress(),heightActive_ ? 1U : 0U,encoder_ ? 1U : 0U,static_cast<unsigned long>(revision_));
}
void ExecutionServer::handle(const Packet &request, uint32_t now, bool limit, Transport &transport) {
  if (request.type != Type::Command || !request.id) return;
  now_=now;
  expire(now, transport);
  Packet reply = replyTo(request, Type::Done, "");
  int64_t value = 0;
  if (named(request, "HELLO")) {
    if (request.session || !integer(request.arguments, "nonce=", 1, UINT32_MAX, value)) error(reply, "BAD_ARGUMENTS");
    else if (session_ && static_cast<uint32_t>(value) != session_) error(reply, "BUSY");
    else {
      nonce_ = static_cast<uint32_t>(value); challenged_ = true;
      // HELLO cannot keep an existing executable lease alive.
      if (!session_) heartbeatAt_ = now;
      snprintf(reply.arguments, sizeof(reply.arguments),
               "version=1,nonce=%lu,role=MOTION,features=EXEC6", static_cast<unsigned long>(nonce_));
    }
  } else if (named(request, "OPEN")) {
    if (!integer(request.arguments, "nonce=", 1, UINT32_MAX, value)) error(reply, "BAD_ARGUMENTS");
    else if (!challenged_ || request.session != nonce_ || static_cast<uint32_t>(value) != nonce_) error(reply, "WRONG_SESSION");
    else {
      if (!session_) {
        highId_ = 0;
        for (auto &record : history_) record.valid = false;
        heartbeatAt_ = now;
      }
      session_ = nonce_; strcpy(reply.arguments, "mode=EXEC6");
    }
  } else if (!session_ || request.session != session_) error(reply, "WRONG_SESSION");
  else if (named(request, "PING") || named(request, "GET_STATUS")) {
    if (request.arguments[0]) error(reply, "BAD_ARGUMENTS");
    else {
      heartbeatAt_ = now;
      if (recipe_.active()) recipe_.heartbeat(recipe_.id(), now);
      if (named(request, "PING")) strcpy(reply.arguments, "reply=PONG");
      else status(reply, limit);
    }
  } else if (named(request, "GET_CALIBRATION")) {
    if (request.arguments[0]) error(reply, "BAD_ARGUMENTS");
    else {
      reply.type = Type::Status;
      snprintf(reply.arguments, sizeof(reply.arguments), "r1_ul_s=%lu,r2_ul_s=%lu,r3_ul_s=%lu,points=%u,rev=%lu",
               static_cast<unsigned long>(calibration_.rateUlPerSecond[0]),
               static_cast<unsigned long>(calibration_.rateUlPerSecond[1]),
               static_cast<unsigned long>(calibration_.rateUlPerSecond[2]), calibration_.count,static_cast<unsigned long>(revision_));
    }
  } else if (named(request, "GET_HEIGHT")) {
    const char *text=request.arguments; int64_t revision;
    if(!takeInteger(text,"index=",0,19,value) || !takeInteger(text,"rev=",0,UINT32_MAX,revision,true)) error(reply,"BAD_ARGUMENTS");
    else if(static_cast<uint32_t>(revision)!=revision_) error(reply,"CAL_CHANGED");
    else if (value >= calibration_.count) error(reply, "OUT_OF_RANGE");
    else {
      reply.type = Type::Status; const auto &point = calibration_.heights[value];
      snprintf(reply.arguments, sizeof(reply.arguments), "index=%lu,volume_ul=%lu,pos=%ld,rev=%lu",
               static_cast<unsigned long>(value), static_cast<unsigned long>(point.ml)*1000,
               static_cast<long>(point.steps),static_cast<unsigned long>(revision_));
    }
  } else if (named(request, "GET_OPERATION")) {
    if (!integer(request.arguments, "id=", 1, UINT32_MAX, value)) error(reply, "BAD_ARGUMENTS");
    else {
      const Record *found = nullptr;
      if (active_.valid && active_.request.id == static_cast<uint32_t>(value)) found = &active_;
      else for (const auto &record : history_) if (record.valid && record.request.id == static_cast<uint32_t>(value)) found = &record;
      if (!found) error(reply, "UNKNOWN_OPERATION");
      else {
        reply.type = Type::Status;
        const char *state = found->reply.type == Type::Ack ? "RUNNING" : found->reply.type == Type::Done ? "DONE" : "ERROR";
        const char *code = found->reply.type == Type::Error ? found->reply.arguments + 5 : "OK";
        snprintf(reply.arguments, sizeof(reply.arguments), "op=%lu,state=%s,code=%s",
                 static_cast<unsigned long>(value), state, code);
      }
    }
  } else if (named(request, "HOME") || named(request, "MOVE") || named(request, "STOP") ||
             named(request, "DOSE") || named(request, "RUN_FOR") || named(request, "MIX") ||
             named(request,"SAVE_RATE") || named(request,"HCAL_CLEAR") || named(request,"HCAL_START") ||
             named(request,"HCAL_MARK") || named(request,"ENCODER")) {
    const Record *found = nullptr;
    if (active_.valid && active_.request.id == request.id) found = &active_;
    else for (const auto &record : history_) if (record.valid && record.request.id == request.id) found = &record;
    if (found) {
      if (same(found->request, request)) reply = found->reply;
      else error(reply, "ID_CONFLICT");
    } else if (request.id <= highId_) error(reply, "STALE_ID");
    else {
      highId_ = request.id;
      if ((named(request, "MOVE") && !integer(request.arguments, "steps=", -1000, 1000, value)) ||
          ((named(request, "HOME") || named(request, "STOP")) && request.arguments[0] != 0))
        error(reply, "BAD_ARGUMENTS");
      else if (named(request, "STOP")) {
        const uint32_t elapsed=(kind_==TimedPump || kind_==HeightFill) ? now-pumpAt_ : 0;
        const unsigned stoppedPump=pump_;
        stop("CANCELLED"); finish(transport);
        snprintf(reply.arguments,sizeof(reply.arguments),"code=OK,elapsed_ms=%lu,pump=%u",static_cast<unsigned long>(elapsed),stoppedPump);
      } else if (maintenance_) error(reply,"SERVICE_REQUIRED");
      else if (busy() || heightMarkRequested_ || (encoderPending_ && named(request,"HCAL_MARK"))) error(reply, "BUSY");
      else if(heightActive_ && !named(request,"MOVE") && !named(request,"HCAL_MARK") && !named(request,"ENCODER")) error(reply,"BUSY");
      else {
        const char *failure = nullptr;
        if (named(request, "HOME")) { motion_.startHome(now); kind_ = Motion; }
        else if (named(request, "MOVE")) {
          failure = motion_.startMove(static_cast<int32_t>(value), now);
          if (!failure) kind_ = Motion;
        } else if (named(request, "MIX") || named(request,"DOSE") || named(request,"RUN_FOR")) failure=prepareOperation(request,now,limit);
        else failure=service(request,now);
        if (failure) error(reply, failure);
        else {
          if(!named(request,"ENCODER")) { encoder_=false; encoderPending_=0; }
          if(busy()) {
            result_="RUNNING"; reply.type=Type::Ack; strcpy(reply.arguments,"state=RUNNING");
            active_.valid=true; active_.request=request; active_.reply=reply;
          } else { result_="OK"; strcpy(reply.arguments,"code=OK"); }
        }
      }
      save(request, reply);
    }
  } else error(reply, "UNSUPPORTED_COMMAND");
  if (named(request, "STOP")) transport.enqueuePriority(reply);
  else transport.enqueue(reply);
}

bool ExecutionClient::requestHome() {
  if (!ready() || maintenance_ || busy() || stopping_) return false;
  queued_ = Home; return true;
}
bool ExecutionClient::requestMove(int32_t steps) {
  if (!ready() || maintenance_ || busy() || stopping_ || !homed_ || !steps || steps < -1000 || steps > 1000) return false;
  queued_ = Move; move_ = steps; return true;
}
bool ExecutionClient::requestDose(uint8_t pump, uint32_t volumeUl) {
  if (!ready() || maintenance_ || busy() || !calibrationKnown_ || pump < 1 || pump > 3 || !volumeUl || volumeUl > 1000000) return false;
  snprintf(queuedArgs_, sizeof(queuedArgs_), "pump=%u,volume_ul=%lu", pump, static_cast<unsigned long>(volumeUl));
  queued_ = Dose; return true;
}
bool ExecutionClient::requestRunFor(uint8_t pump, uint32_t durationMs) {
  if (!ready() || maintenance_ || busy() || pump < 1 || pump > 3 || !durationMs || durationMs > 600000) return false;
  snprintf(queuedArgs_, sizeof(queuedArgs_), "pump=%u,duration_ms=%lu", pump, static_cast<unsigned long>(durationMs));
  queued_ = RunFor; return true;
}
bool ExecutionClient::requestMix(uint32_t volume1Ul, uint32_t volume2Ul, uint32_t volume3Ul,
                                 uint8_t firstPump, bool reverseOrder, bool layered) {
  if (!ready() || maintenance_ || busy() || !calibrationKnown_ || volume1Ul > 1000000 || volume2Ul > 1000000 || volume3Ul > 1000000 ||
      (!volume1Ul && !volume2Ul && !volume3Ul) || volume1Ul % 1000 || volume2Ul % 1000 || volume3Ul % 1000 || firstPump < 1 || firstPump > 3) return false;
  snprintf(queuedArgs_, sizeof(queuedArgs_), "v1_ul=%lu,v2_ul=%lu,v3_ul=%lu,first=%u,reverse=%u,layered=%u",
           static_cast<unsigned long>(volume1Ul), static_cast<unsigned long>(volume2Ul), static_cast<unsigned long>(volume3Ul),
           firstPump, reverseOrder ? 1U : 0U, layered ? 1U : 0U);
  queued_ = Mix; return true;
}
bool ExecutionClient::requestService(const char *name,const char *arguments) {
  if(!ready() || maintenance_ || busy() || strlen(name)>24 || strlen(arguments)>99) return false;
  if(strcmp(name,"SAVE_RATE") && strcmp(name,"HCAL_START") && strcmp(name,"HCAL_MARK") && strcmp(name,"HCAL_CLEAR") && strcmp(name,"ENCODER")) return false;
  copyText(queuedName_,sizeof(queuedName_),name); copyText(queuedArgs_,sizeof(queuedArgs_),arguments);
  queued_=Service; return true;
}
void ExecutionClient::requestStop() { queued_ = None; stopping_ = true; }
void ExecutionClient::disconnect(uint32_t now, Transport &transport, const char *reason) {
  phase_ = Offline; homed_ = false; operation_ = 0; queued_ = None;
  remoteBusy_ = false; refreshCalibration(); heightActive_=encoder_=false; pump_ = 0;
  strcpy(operationPhase_, "UNKNOWN");
  waiting_ = stopping_ = stopSent_ = false; reconnectAt_ = now + 1000;
  transport.clearPending(); copyText(message_, sizeof(message_), reason);
}
bool ExecutionClient::send(const char *name, const char *args, uint32_t now, Transport &transport) {
  if (waiting_ || !nextId_) return false;
  Packet request; request.session = phase_ == Hello ? 0 : session_;
  request.id = nextId_;
  copyText(request.name, sizeof(request.name), name);
  copyText(request.arguments, sizeof(request.arguments), args);
  if (!transport.enqueue(request)) return false;
  ++nextId_; service_ = request; waiting_ = true; serviceAt_ = now; return true;
}
void ExecutionClient::tick(uint32_t now, uint32_t freshToken, Transport &transport) {
  if (phase_ == Offline) {
    if (static_cast<int32_t>(now - reconnectAt_) < 0 || !freshToken) return;
    session_ = freshToken; nextId_ = 1; phase_ = Hello; lastReply_ = now;
  }
  if (now - lastReply_ >= kLinkTimeoutMs || !nextId_) {
    disconnect(now, transport, "LINK_LOST / result UNKNOWN"); return;
  }
  if (stopping_ && ready()) {
    if (!stopSent_) {
      // Remove unsent motion/heartbeat requests. @ resynchronizes any partial frame.
      transport.clearPending(); waiting_ = false;
      stopRequest_ = Packet(); stopRequest_.session = session_; stopRequest_.id = nextId_++;
      strcpy(stopRequest_.name, "STOP");
      if (transport.enqueuePriority(stopRequest_)) { stopSent_ = true; stopAt_ = now; }
    } else if (now - stopAt_ >= 500) {
      // Only STOP is retried; HOME and MOVE are never automatically reissued.
      transport.enqueuePriority(stopRequest_); stopAt_ = now;
    }
  }
  if (waiting_ && now - serviceAt_ >= 500) {
    waiting_ = false; // New read-only query; never resend a physical operation.
    if (phase_ != Ready) { disconnect(now, transport, "HANDSHAKE_TIMEOUT"); return; }
  }
  if (waiting_) return;
  char args[128];
  if (phase_ == Hello || phase_ == Open) {
    snprintf(args, sizeof(args), "nonce=%lu", static_cast<unsigned long>(session_));
    send(phase_ == Hello ? "HELLO" : "OPEN", args, now, transport); return;
  }
  if (phase_ == Sync) { send("GET_STATUS", "", now, transport); return; }
  if (now - heartbeatAt_ >= 400) {
    if (send("PING", "", now, transport)) heartbeatAt_ = now;
    return;
  }
  if (now - statusAt_ >= 1000) {
    if (send("GET_STATUS", "", now, transport)) statusAt_ = now;
    return;
  }
  if (operation_ && now - pollAt_ >= 250) {
    snprintf(args, sizeof(args), "id=%lu", static_cast<unsigned long>(operation_));
    if (send("GET_OPERATION", args, now, transport)) pollAt_ = now;
    return;
  }
  if(!metadataKnown_) { send("GET_CALIBRATION","",now,transport); return; }
  if(!calibrationKnown_) {
    snprintf(args,sizeof(args),"index=%u,rev=%lu",readPoint_,static_cast<unsigned long>(revision_));
    send("GET_HEIGHT",args,now,transport); return;
  }
  if (queued_ != None && !stopping_) {
    const char *name = queued_ == Home ? "HOME" : queued_ == Move ? "MOVE" :
                       queued_ == Dose ? "DOSE" : queued_ == RunFor ? "RUN_FOR" : queued_==Mix ? "MIX" : queuedName_;
    if (queued_ == Home) args[0] = 0;
    else if (queued_ == Move) snprintf(args, sizeof(args), "steps=%ld", static_cast<long>(move_));
    else copyText(args, sizeof(args), queuedArgs_);
    if (send(name, args, now, transport)) {
      operationRequest_ = service_; operation_ = service_.id; waiting_ = false;
      queued_ = None; pollAt_ = now;
      copyText(message_, sizeof(message_), "PENDING / result unconfirmed");
    }
    return;
  }
  if (now - pollAt_ >= 250) {
    if (send("GET_STATUS", "", now, transport)) pollAt_ = now;
  }
}
void ExecutionClient::handle(const Packet &reply, uint32_t now, Transport &transport) {
  if (reply.session != (phase_ == Hello ? 0 : session_) || phase_ == Offline) return;
  if(reply.type==Type::Event && reply.id==1 && named(reply,"HCAL_MARK")) {
    if(!strcmp(reply.arguments,"code=OK") || !strcmp(reply.arguments,"code=SAVE_FAILED") ||
       !strcmp(reply.arguments,"code=OUT_OF_RANGE") || !strcmp(reply.arguments,"code=NOT_READY")) {
      copyText(message_,sizeof(message_),!strcmp(reply.arguments,"code=OK") ? "POINT_SAVED" : reply.arguments); refreshCalibration();
      statusAt_=now-1000; // Read current phase/revision, including local HCAL_FILL.
    }
    return;
  }
  if (operation_ && reply.id == operationRequest_.id && !strcmp(reply.name, operationRequest_.name)) {
    if (reply.type == Type::Ack && !strcmp(reply.arguments, "state=RUNNING")) {
      lastReply_ = now; copyText(message_, sizeof(message_), "RUNNING");
    } else if ((reply.type == Type::Done && !strcmp(reply.arguments, "code=OK")) ||
               (reply.type == Type::Error && !strncmp(reply.arguments, "code=", 5))) {
      lastReply_ = now; operation_ = 0;
      if(reply.type==Type::Done && (named(reply,"SAVE_RATE") || named(reply,"HCAL_START") || named(reply,"HCAL_MARK") || named(reply,"HCAL_CLEAR"))) refreshCalibration();
      copyText(message_, sizeof(message_), reply.arguments);
    }
    return;
  }
  if (stopSent_ && reply.id == stopRequest_.id && named(reply, "STOP")) {
    const char *text=reply.arguments; int64_t elapsed,pump;
    if(reply.type==Type::Done && !strncmp(text,"code=OK,",8) &&
       (text+=8,takeInteger(text,"elapsed_ms=",0,UINT32_MAX,elapsed)) && takeInteger(text,"pump=",0,3,pump,true)) {
      stoppedElapsed_=static_cast<uint32_t>(elapsed); stoppedPump_=static_cast<uint8_t>(pump); ++stopSequence_;
      heightActive_=encoder_=false;
      lastReply_ = now; stopping_ = stopSent_ = false;
      copyText(message_, sizeof(message_), "STOP confirmed");
    } else if (reply.type == Type::Error) disconnect(now, transport, reply.arguments);
    return;
  }
  if (!waiting_ || reply.id != service_.id || strcmp(reply.name, service_.name)) return;
  if (reply.type == Type::Error) {
    if(named(reply,"GET_HEIGHT") && !strcmp(reply.arguments,"code=CAL_CHANGED")) {
      refreshCalibration(); waiting_=false; lastReply_=now; return;
    }
    if (named(reply, "GET_OPERATION") && !strcmp(reply.arguments, "code=UNKNOWN_OPERATION")) {
      // It may have been lost before ACK. Do not start anything else until STOP is confirmed.
      operation_ = 0; requestStop();
      copyText(message_, sizeof(message_), "UNKNOWN / stopping");
      waiting_ = false; lastReply_ = now; return;
    }
    disconnect(now, transport, reply.arguments); return;
  }
  bool valid = false;
  if (phase_ == Hello && reply.type == Type::Done) {
    char expected[110];
    snprintf(expected, sizeof(expected), "version=1,nonce=%lu,role=MOTION,features=EXEC6", static_cast<unsigned long>(session_));
    valid = !strcmp(reply.arguments, expected); if (valid) phase_ = Open;
  } else if (phase_ == Open && reply.type == Type::Done) {
    valid = !strcmp(reply.arguments, "mode=EXEC6"); if (valid) phase_ = Sync;
  } else if (named(reply, "PING") && reply.type == Type::Done) valid = !strcmp(reply.arguments, "reply=PONG");
  else if (named(reply, "GET_STATUS") && reply.type == Type::Status) {
    int64_t homed, limit, position, busy, op, pump, pct,hcal,enc,revision;
    const char *text = reply.arguments;
    valid = takeInteger(text, "homed=", 0, 1, homed) &&
      takeInteger(text, "limit=", 0, 1, limit) &&
      takeInteger(text, "pos=", -1000, 0, position) &&
      takeInteger(text, "busy=", 0, 1, busy) &&
      takeInteger(text, "op=", 0, UINT32_MAX, op) &&
      takeInteger(text, "pump=", 0, 3, pump);
    char phase[24] = {};
    if (valid) {
      const char *end = strchr(text, ',');
      const size_t length = end ? static_cast<size_t>(end-text) : 0;
      valid = length > 6 && length < sizeof(phase)+6 && !strncmp(text,"phase=",6);
      if (valid) {
        memcpy(phase,text+6,length-6); phase[length-6]=0; text=end+1;
        const char *phases[] = {"IDLE","HOMING","MOVING","DOSE","RUN_FOR","POSITIONING","LOWERING","FIRST","SECOND","THIRD","RETURNING","HOMING_AFTER","HCAL_HOME","HCAL_PENDING","HCAL_FILL","HCAL_WAIT","BOOT_HOME","PRE_HOME","MAINTENANCE"};
        bool known=false;
        for(const char *candidate:phases) if(!strcmp(phase,candidate)) known=true;
        valid=known && takeInteger(text,"pct=",0,100,pct) && takeInteger(text,"hcal=",0,1,hcal) && takeInteger(text,"enc=",0,1,enc) && takeInteger(text,"rev=",0,UINT32_MAX,revision,true) &&
              (busy ? (op != 0 || !strcmp(phase,"BOOT_HOME") || (hcal && (!strcmp(phase,"HCAL_PENDING") || !strcmp(phase,"HCAL_FILL")))) && strcmp(phase,"IDLE") != 0 : op == 0 && pump == 0 && (!strcmp(phase,"IDLE") || !strcmp(phase,"MAINTENANCE") || (hcal && !strcmp(phase,"HCAL_WAIT"))));
      }
    }
    if (valid) {
      maintenance_=!strcmp(phase,"MAINTENANCE");
      homed_ = homed != 0; limit_ = limit != 0; position_ = static_cast<int32_t>(position);
      if(metadataKnown_&&static_cast<uint32_t>(revision)!=revision_) refreshCalibration();
      heightActive_=hcal!=0; encoder_=enc!=0;
      remoteBusy_ = busy != 0; pump_ = static_cast<uint8_t>(pump);
      progress_ = static_cast<unsigned>(pct); copyText(operationPhase_,sizeof(operationPhase_),phase);
      if (phase_ == Sync && busy && strcmp(phase,"BOOT_HOME")) requestStop();
      phase_ = Ready;
    }
  } else if (named(reply, "GET_CALIBRATION") && reply.type == Type::Status) {
    const char *text=reply.arguments; int64_t rate1,rate2,rate3,count,revision;
    valid=takeInteger(text,"r1_ul_s=",0,20000,rate1) && takeInteger(text,"r2_ul_s=",0,20000,rate2) &&
          takeInteger(text,"r3_ul_s=",0,20000,rate3) && takeInteger(text,"points=",0,20,count) && takeInteger(text,"rev=",0,UINT32_MAX,revision,true) && (!rate1 || rate1>=100) && (!rate2 || rate2>=100) && (!rate3 || rate3>=100);
    if(valid) { rates_[0]=static_cast<uint32_t>(rate1); rates_[1]=static_cast<uint32_t>(rate2); rates_[2]=static_cast<uint32_t>(rate3);
                heightCount_=static_cast<unsigned>(count); revision_=static_cast<uint32_t>(revision); readPoint_=0; metadataKnown_=true; calibrationKnown_=count==0; }
  } else if(named(reply,"GET_HEIGHT") && reply.type==Type::Status) {
    const char *text=reply.arguments; int64_t index,volume,position,revision;
    valid=takeInteger(text,"index=",0,19,index) && takeInteger(text,"volume_ul=",1000,65535000,volume) &&
      takeInteger(text,"pos=",-1000,0,position) && takeInteger(text,"rev=",0,UINT32_MAX,revision,true) &&
      static_cast<unsigned>(index)==readPoint_ && static_cast<uint32_t>(revision)==revision_ && volume%1000==0;
    if(valid && readPoint_ && (volume/1000<=heights_[readPoint_-1].ml || position<heights_[readPoint_-1].steps)) valid=false;
    if(valid) { heights_[readPoint_].ml=static_cast<uint16_t>(volume/1000); heights_[readPoint_].steps=static_cast<int32_t>(position);
                ++readPoint_; calibrationKnown_=readPoint_==heightCount_; }
  } else if (named(reply, "GET_OPERATION") && reply.type == Type::Status) {
    int64_t op; const char *text = reply.arguments;
    if (takeInteger(text, "op=", 1, UINT32_MAX, op) && static_cast<uint32_t>(op) == operation_) {
      const char *code = nullptr;
      bool running = false;
      if (!strcmp(text, "state=RUNNING,code=OK")) { valid = true; running = true; code = "RUNNING"; }
      else if (!strcmp(text, "state=DONE,code=OK")) { valid = true; code = "OK"; }
      else if (!strncmp(text, "state=ERROR,code=", 17)) {
        code = text + 17; const size_t length = strlen(code);
        valid = length > 0 && length < 32;
        for (size_t i = 0; valid && i < length; ++i)
          valid = (code[i] >= 'A' && code[i] <= 'Z') || code[i] == '_';
      }
      if (valid) {
        if (!running) operation_ = 0;
        copyText(message_, sizeof(message_), code);
      }
    }
  }
  if (valid) { waiting_ = false; lastReply_ = now; }
}
} }
