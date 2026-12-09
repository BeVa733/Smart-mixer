#ifdef SMART_MIXER_FULL_UI
#include "PanelApp.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_log.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#endif
using namespace smart_mixer;
using namespace smart_mixer::protocol;
namespace {
#if defined(ARDUINO_ARCH_ESP32)
const char *resetName(esp_reset_reason_t reset) {
  switch(reset) {
  case ESP_RST_POWERON: return "POWERON";
  case ESP_RST_EXT: return "EXT";
  case ESP_RST_SW: return "SW";
  case ESP_RST_PANIC: return "PANIC";
  case ESP_RST_INT_WDT: return "INT_WDT";
  case ESP_RST_TASK_WDT: return "TASK_WDT";
  case ESP_RST_WDT: return "WDT";
  case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
  case ESP_RST_BROWNOUT: return "BROWNOUT";
  case ESP_RST_SDIO: return "SDIO";
  case ESP_RST_USB: return "USB";
  case ESP_RST_JTAG: return "JTAG";
  case ESP_RST_EFUSE: return "EFUSE";
  case ESP_RST_PWR_GLITCH: return "PWR_GLITCH";
  case ESP_RST_CPU_LOCKUP: return "CPU_LOCKUP";
  default: return "UNKNOWN";
  }
}
#endif
const char *reason(const char *text) {
  if(strstr(text,"SERVICE_REQUIRED")||strstr(text,"HOME_TIMEOUT")) return "Необходимо сервисное обслуживание";
  if(strstr(text,"NOT_HOMED")) return "Сначала выполните поиск верхнего нуля";
  if(strstr(text,"NOT_CALIBRATED")) return "Нужна калибровка насоса и общая таблица уровней";
  if(strstr(text,"LIMIT_ACTIVE")) return "Концевик нажат: отойдите вниз до его освобождения";
  if(strstr(text,"OUT_OF_RANGE")) return "Значение вне пределов: проверьте объёмы, ход и таблицу";
  if(strstr(text,"SAVE_FAILED")) return "EEPROM не сохранена: проверьте данные и повторите явно";
  if(strstr(text,"CANCELLED")) return "Операция отменена. Двигатель отключён";
  if(strstr(text,"UNKNOWN")||strstr(text,"TIMEOUT")||strstr(text,"LINK_LOST")) return "Связь или результат потеряны. Автоматического повтора нет";
  if(strstr(text,"BUSY")) return "Arduino занята другой операцией";
  if(strstr(text,"LIMIT")||strstr(text,"POSITION")) return "Проверьте концевик и положение. Выполните поиск нуля";
  if(!strcmp(text,"OK")||!strcmp(text,"code=OK")) return "Операция завершена";
  if(!strcmp(text,"POINT_SAVED")) return "Точка сохранена";
  if(!strcmp(text,"STOP confirmed")) return "Остановка подтверждена Arduino";
  if(!strcmp(text,"RUNNING")) return "Arduino выполняет операцию";
  if(strstr(text,"PENDING")) return "Запрос отправлен. Ожидаю подтверждения Arduino";
  return text;
}
const char *phaseName(const char *phase) {
  if(!strcmp(phase,"BOOT_HOME")) return "Подготовка: поиск верхнего положения";
  if(!strcmp(phase,"PRE_HOME")) return "Проверка положения перед запуском";
  if(!strcmp(phase,"MAINTENANCE")) return "Необходимо сервисное обслуживание";
  if(!strcmp(phase,"HOMING")||!strcmp(phase,"HCAL_HOME")) return "Поиск верхнего нуля";
  if(!strcmp(phase,"HOMING_AFTER")) return "Налив завершён, возврат к верхнему нулю";
  if(!strcmp(phase,"POSITIONING")) return "Выставляю шток у края";
  if(!strcmp(phase,"FIRST")) return "Первый компонент";
  if(!strcmp(phase,"LOWERING")) return "Опускаю шток к первому слою";
  if(!strcmp(phase,"THIRD")) return "Третий компонент";
  if(!strcmp(phase,"SECOND")) return "Второй компонент";
  if(!strcmp(phase,"RETURNING")) return "Возвращаю шток к краю";
  if(!strcmp(phase,"HCAL_WAIT")) return "Порция готова: выставьте шток и нажмите энкодер или «Точка и ещё 5 мл»";
  if(!strcmp(phase,"HCAL_FILL")||!strcmp(phase,"HCAL_PENDING")) return "Калибровка уровня: порция 5 мл";
  if(!strcmp(phase,"MOVING")) return "Перемещение штока";
  if(!strcmp(phase,"DOSE")) return "Дозирование";
  if(!strcmp(phase,"RUN_FOR")) return "Насос работает по времени";
  return "Простой";
}
}
void PanelApp::note(const std::string &text) {
  message_=text; appendLog(text);
}
void PanelApp::appendLog(const std::string &text) {
  log_+="< "+text+"\n";
  if(log_.size()>2800) { auto at=log_.find('\n',log_.size()-2000); if(at!=std::string::npos) log_.erase(0,at+1); }
}
void PanelApp::refreshCatalog() {
  const auto &data=catalog_.data(); ui_.setIngredients(data.ingredients,data.channelIngredient);ui_.setRecipes(data.recipes);
  ui_.setChannelNames(data.channels[0],data.channels[1],data.channels[2]); ui_.setPrimeTimes(data.primeMs[0]/1000.0f,data.primeMs[1]/1000.0f,data.primeMs[2]/1000.0f);
}
void PanelApp::begin() {
#if defined(ARDUINO_ARCH_ESP32)
  const auto reset=esp_reset_reason();
  bootReason_=resetName(reset);bootReasonCode_=static_cast<unsigned>(reset);
#endif
  ui_.create([](void *context,const Command &command){static_cast<PanelApp *>(context)->action(command);},this);
  ui_.setRecipeHandler([](void *context,RecipeAction action,const Recipe &r){static_cast<PanelApp *>(context)->recipe(action,r);},this);
  ui_.setChannelHandler([](void *context,int pump,uint32_t ingredientId){
    auto *self=static_cast<PanelApp *>(context); std::string error;
    if(!self->storageIdle()) { self->ui_.setChannelMessage(self->message_.c_str()); return; }
    if(self->catalog_.assignIngredient(pump,ingredientId,error)) self->refreshCatalog();
    else self->ui_.setChannelMessage(error.c_str());
  },this);
  ui_.setIngredientHandler([](void *context,IngredientAction action,const Ingredient &item){
    auto *self=static_cast<PanelApp *>(context);std::string error;
    if(!self->storageIdle()) { self->ui_.setRecipeMessage(self->message_.c_str());return; }
    const bool saved=action==IngredientAction::Save ? self->catalog_.saveIngredient(item,error) : self->catalog_.removeIngredient(item.id,error);
    if(saved) { self->refreshCatalog();self->ui_.ingredientSaved(); }
    else self->ui_.setRecipeMessage(error.c_str());
  },this);
  keyboard_.attach(lv_screen_active(),[](void *context){static_cast<PanelApp *>(context)->action({Action::Stop,0,0});},this);
  mounted_=LittleFS.begin(false);
  if(!mounted_) storageError_="Память не подготовлена. Сервис  /  Связь / Журнал  /  Подготовить память";
  else catalog_.load(storageError_);
  refreshCatalog();
  if(!storageError_.empty()) { note(storageError_); ui_.setRecipeMessage(storageError_.c_str()); }
}
bool PanelApp::storageIdle() {
  if(uncertain_||client_.maintenanceRequired()||client_.busy()||client_.heightActive()||client_.encoderEnabled()) { note("Сначала остановите операцию и отключите энкодер"); return false; }
  if(!mounted_||!catalog_.writable()) { note(storageError_.empty() ? "Память недоступна" : storageError_); return false; }
  return true;
}
PhoneReply PanelApp::phoneRequest(const PhoneRequest &request) {
  std::string blocked;
  if(formatPending_) blocked="Подготовка памяти. Дождитесь завершения";
  else if(uncertain_||client_.maintenanceRequired()||client_.busy()||client_.heightActive()||client_.encoderEnabled()) blocked="Сначала завершите операцию и отключите энкодер на дисплее";
  else if(!mounted_||!catalog_.writable()) blocked=storageError_.empty() ? "Память панели недоступна" : storageError_;
  else if(ui_.catalogEditing()) blocked="На дисплее открыт редактор. Вернитесь на главную или на экран подключения телефона";
  auto reply=phoneCatalog(catalog_,request,blocked.empty(),blocked);
  if(reply.changed) { ui_.dismissDialogs();refreshCatalog();note("Каталог сохранён с телефона"); }
  return reply;
}
std::string PanelApp::problem(const Recipe &r) const {
  if(!client_.ready()) return "Нет подтверждённой связи с Arduino";
  if(client_.busy()||client_.heightActive()) return "Сначала завершите или остановите текущую операцию";
  if(client_.maintenanceRequired()) return "Необходимо сервисное обслуживание";
  if(!client_.calibrationKnown()) return "Дождитесь чтения калибровки Arduino";
  if((r.ml1&&!client_.rateUlPerSecond(1))||(r.ml2&&!client_.rateUlPerSecond(2))||(r.ml3&&!client_.rateUlPerSecond(3))) return "Откалибруйте используемые насосы";
  if(client_.heightCount()<2) return "В общей таблице нужны минимум две точки";
  const auto *points=client_.heights();
  if(r.ml1+r.ml2+r.ml3>points[client_.heightCount()-1].ml) return "Суммарный объём больше откалиброванной ёмкости";
  const uint16_t volumes[3] = {r.ml1,r.ml2,r.ml3};
  unsigned order[3] = {r.firstPump,0,0}, at=1;
  for(unsigned p=1;p<=3;++p) if(p!=r.firstPump) order[at++]=p;
  if(r.reverseOrder) { unsigned p=order[1]; order[1]=order[2]; order[2]=p; }
  unsigned first=0, components=0;
  for(unsigned p:order) if(volumes[p-1]) { if(!components) first=volumes[p-1]; ++components; }
  if(r.layered&&components>1&&first<points[0].ml) return "Первый слой меньше первой точки таблицы. Измените рецепт или выберите смешивание";
  return "";
}
void PanelApp::recipe(RecipeAction action,const Recipe &r) {
  if(action==RecipeAction::Check||action==RecipeAction::Prepare) {
    Recipe physical;std::string error;
    if(resolveRecipe(catalog_.data(),r,physical,error)) error=problem(physical);
    if(!error.empty()) { ui_.rejectRecipe(error.c_str()); return; }
    if(action==RecipeAction::Prepare) {
      if(client_.requestMix(physical.ml1*1000UL,physical.ml2*1000UL,physical.ml3*1000UL,physical.firstPump,physical.reverseOrder,physical.layered)) { cooking_=true; note("Приготовление: запрос отправлен"); }
      else note("Запуск отклонён: проверьте состояние Arduino");
    }
    return;
  }
  if(!storageIdle()) { ui_.setRecipeMessage(message_.c_str()); return; }
  std::string error;
  const bool saved=action==RecipeAction::Save ? catalog_.saveRecipe(r,error) : catalog_.removeRecipe(r.id,error);
  if(saved) { refreshCatalog(); ui_.showRecipes(); note(action==RecipeAction::Save ? "Рецепт сохранён на панели" : "Рецепт удалён"); }
  else { note(error);ui_.setRecipeMessage(error.c_str()); }
}
void PanelApp::action(const Command &c) {
  if(c.action==Action::PhoneOpen||c.action==Action::PhoneOn||c.action==Action::PhoneOff) {
    phone_.enable(c.action!=Action::PhoneOff);return;
  }
  if(client_.maintenanceRequired() && c.action!=Action::Stop) { note("Необходимо сервисное обслуживание"); return; }
  if(!isfinite(c.value)) { note("Неверное число"); return; }
  if(c.action==Action::StorageFormat) {
    if(client_.busy()||client_.heightActive()) { note("Перед подготовкой памяти остановите операцию"); return; }
    formatPending_=true; formatAt_=millis(); formatStop_=client_.stopSequence(); client_.requestStop();
    note("Ожидаю подтверждённой остановки перед подготовкой памяти"); return;
  }
  if(c.action==Action::Status||c.action==Action::Connect) { client_.refreshCalibration(); note("Перечитываю состояние и калибровку Arduino"); return; }
  if(c.action==Action::Stop||c.action==Action::PumpOff||c.action==Action::HeightStop||c.action==Action::Disconnect) {
    primeRunning_=primeSave_=false; client_.requestStop(); note("Остановка запрошена"); return;
  }
  if(c.action==Action::PrimeMeasured) {
    const bool measuring=primeRunning_&&primePump_==c.pump;
    primeSave_=measuring; stopSequence_=client_.stopSequence(); client_.requestStop();
    if(!measuring) { primeRunning_=false; note("Остановка запрошена. Замер трассы не был запущен"); }
    return;
  }
  if(!client_.ready()) { note("Нет связи с Arduino");ui_.setChannelMessage(message_.c_str());return; }
  char args[80]; bool accepted=false;
  switch(c.action) {
  case Action::Home: accepted=client_.requestHome(); break;
  case Action::Move:
    if(c.value!=floorf(c.value)||fabsf(c.value)>1000) break;
    accepted=client_.requestMove(static_cast<int32_t>(c.value)); break;
  case Action::Dose: case Action::CheckDose:
    if(c.pump<1||c.pump>3||!client_.rateUlPerSecond(c.pump)) { note("Сначала откалибруйте этот насос");ui_.setRecipeMessage(message_.c_str());return; }
    if(c.action==Action::Dose&&(c.value<=0||c.value>1000)) break;
    accepted=client_.requestDose(c.pump,c.action==Action::CheckDose ? 50000 : static_cast<uint32_t>(c.value*1000+0.5f)); break;
  case Action::RunFor:
    if(c.value<0.1f||c.value>600) break;
    accepted=client_.requestRunFor(c.pump,static_cast<uint32_t>(c.value*1000+0.5f)); break;
  case Action::PumpOn: case Action::Prime:
    accepted=client_.requestRunFor(c.pump,300000);
    if(accepted&&c.action==Action::Prime) { primeRunning_=true; primePump_=c.pump; }
    break;
  case Action::Measure: accepted=client_.requestRunFor(c.pump,20000); break;
  case Action::Encoder: case Action::EncoderOff:
    snprintf(args,sizeof(args),"enabled=%u",c.action==Action::Encoder ? 1U : 0U);
    accepted=client_.requestService("ENCODER",args); break;
  case Action::SaveRate:
    if(c.value<=0||c.value>999.99f||c.pump<1||c.pump>3) break;
    snprintf(args,sizeof(args),"pump=%d,mass_mg=%lu",c.pump,static_cast<unsigned long>(c.value*1000+0.5f));
    accepted=client_.requestService("SAVE_RATE",args); break;
  case Action::HeightStart:
    snprintf(args,sizeof(args),"pump=%d",c.pump); accepted=client_.requestService("HCAL_START",args); break;
  case Action::HeightMark: accepted=client_.requestService("HCAL_MARK",""); break;
  case Action::HeightClear: accepted=client_.requestService("HCAL_CLEAR",""); break;
  case Action::HeightShow: {
    if(!client_.calibrationKnown()) { note("Дождитесь чтения таблицы"); return; }
    std::string rows;
    for(unsigned i=0;i<client_.heightCount();++i) { snprintf(args,sizeof(args),"%u мл  /  %ld микрошагов\n",client_.heights()[i].ml,static_cast<long>(client_.heights()[i].steps)); rows+=args; }
    ui_.showHeightTable(rows.empty() ? "Пока нет точек" : rows.c_str()); return;
  }
  default: return;
  }
  if(accepted) note("Запрос принят в очередь. Ожидаю Arduino");
  else { note("Действие недоступно: проверьте занятость и параметры");ui_.setChannelMessage(message_.c_str()); }
}
void PanelApp::packet(const Packet &reply) {
  if(reply.type==Type::Error||reply.type==Type::Done||reply.type==Type::Ack||(reply.type==Type::Event&&!strcmp(reply.name,"HCAL_MARK"))) {
    if(!strcmp(reply.name,"PING")||!strcmp(reply.name,"HELLO")||!strcmp(reply.name,"OPEN")) return;
    const bool userOperation=strncmp(reply.name,"GET_",4)!=0;
    if(reply.type==Type::Error && userOperation && strcmp(reply.arguments,"code=CANCELLED") && strcmp(reply.arguments,"code=LINK_LOST")) ui_.setRecipeMessage(reason(reply.arguments));
    std::string row=std::string(reply.name)+": "+reason(reply.type==Type::Event&&!strcmp(reply.arguments,"code=OK") ? "POINT_SAVED" : reply.arguments);
    log_+="< "+row+"\n";
    if(log_.size()>2800) { const auto at=log_.find('\n',log_.size()-2000); if(at!=std::string::npos) log_.erase(0,at+1); }
  }
}
void PanelApp::poll(uint32_t now,uint32_t vsync,const Transport *transport) {
  if(client_.ready() && previousPhase_!=client_.operationPhase()) {
    previousPhase_=client_.operationPhase();
    char row[100];snprintf(row,sizeof(row),"%lu ms: Arduino phase=%s",static_cast<unsigned long>(now),previousPhase_.c_str());
    appendLog(row);
  }
  if(previousWireMessage_!=client_.message()) {
    previousWireMessage_=client_.message(); note(reason(client_.message()));
  }
  const bool hardwareActive=client_.busy()||client_.heightActive()||client_.encoderEnabled();
  if(!client_.ready()&&wasActive_) uncertain_=true;
  if(client_.ready()&&!hardwareActive) uncertain_=false;
  wasActive_=client_.ready()&&hardwareActive;
  if(mounted_&&catalog_.ingredientResetPending()&&!ingredientResetAttempted_&&!hardwareActive&&!uncertain_&&!formatPending_&&!client_.maintenanceRequired()) {
    ingredientResetAttempted_=true;
    if(!catalog_.resetLegacyIngredients(storageError_)) note(storageError_);
    refreshCatalog();
  }
  if(session_!=client_.session()) {
    ui_.dismissDialogs();
    session_=client_.session(); primeRunning_=primeSave_=false;
    if(cooking_) { cooking_=false; note("Сессия изменена. Результат неизвестен; повтор запрещён"); }
  }
  if(primeSave_&&client_.stopSequence()!=stopSequence_&&!client_.busy()) {
    primeSave_=primeRunning_=false;
    std::string error;
    if(client_.stoppedPump()!=primePump_) note("Измерение трассы не подтверждено");
    else if(storageIdle()&&catalog_.savePrime(primePump_,client_.stoppedElapsedMs(),error)) { refreshCatalog(); note("Время трассы сохранено на панели"); }
    else if(!error.empty()) note(error);
    if(!error.empty()) ui_.setChannelMessage(error.c_str());
  }
  if(primeRunning_&&!client_.busy()&&!client_.pump()) primeRunning_=false;
  if(formatPending_ && ((client_.ready()&&!client_.busy()&&client_.stopSequence()!=formatStop_) || (!client_.ready()&&now-formatAt_>=4500))) {
    formatPending_=false; LittleFS.end();
    const bool formatted=LittleFS.format();
#if defined(ARDUINO_ARCH_ESP32)
    // LittleFS.format() restores CONFIG_LOG_DEFAULT_LEVEL internally.
    // UART0 remains a protocol-only channel after preparing the filesystem.
    esp_log_level_set("*",ESP_LOG_NONE);
#endif
    mounted_=formatted&&LittleFS.begin(false);
    storageError_.clear();
    if(mounted_) catalog_.load(storageError_); else storageError_="Не удалось подготовить память";
    refreshCatalog(); note(storageError_.empty() ? "Память панели подготовлена" : storageError_);
  }
  phone_.poll([](void *self,const PhoneRequest &request){return static_cast<PanelApp *>(self)->phoneRequest(request);},this);
  const auto phoneState=phone_.state();
  if(phoneState_!=static_cast<int>(phoneState)) {
    phoneState_=phoneState;
    ui_.setPhoneState(phoneState==PhoneServer::Starting||phoneState==PhoneServer::Ready,phoneState==PhoneServer::Ready ? phone_.ssid() : "",phoneState==PhoneServer::Ready ? phone_.password() : "");
    if(phoneState==PhoneServer::Failed) { phone_.enable(false);ui_.setRecipeMessage("Не удалось включить Wi-Fi. Попробуйте ещё раз"); }
  }
  if(now-updated_<200) return;
  updated_=now;
  const bool ready=client_.ready();
  char text[420];
  snprintf(text,sizeof(text),"%s · UART · сессия %lu",ready ? "Arduino подключена" : "Ожидаю Arduino",static_cast<unsigned long>(client_.session()));
  ui_.setConnection(ready,ready,text);
  char position[32]="неизвестно",pumpState[32]="неизвестно";
  if(ready&&client_.homed()) snprintf(position,sizeof(position),"%ld",static_cast<long>(client_.position()));
  if(ready) snprintf(pumpState,sizeof(pumpState),client_.pump() ? "насос %u" : "выключены",client_.pump());
  snprintf(text,sizeof(text),"Ноль: %s\nКонцевик: %s\nПоложение: %s\nНасос: %s\nЭнкодер: %s\n%s\nVSYNC: %lu",
    ready&&client_.homed() ? "найден" : "неизвестен",ready ? (client_.limit() ? "нажат" : "свободен") : "неизвестен",
    position,pumpState,client_.encoderEnabled() ? "включён" : "выключен",
    phaseName(client_.operationPhase()),static_cast<unsigned long>(vsync)); ui_.setStatus(text);
  if(ready&&client_.calibrationKnown()) snprintf(text,sizeof(text),"P1 %.3f  P2 %.3f\nP3 %.3f мл/с / точек: %u",client_.rateUlPerSecond(1)/1000.0,client_.rateUlPerSecond(2)/1000.0,client_.rateUlPerSecond(3)/1000.0,client_.heightCount());
  else snprintf(text,sizeof(text),"EEPROM: ожидаю подтверждённые данные Arduino");
  ui_.setEepromInfo(text);
  bool recipeBusy=cooking_&&client_.busy();
  if(cooking_&&!client_.busy()) { cooking_=false; note(reason(client_.message())); }
  if(recipeBusy) snprintf(text,sizeof(text),"%s / %u%%",phaseName(client_.operationPhase()),client_.progress());
  else snprintf(text,sizeof(text),"%s",client_.busy() ? phaseName(client_.operationPhase()) : message_.c_str());
  if(!storageError_.empty()&&!recipeBusy) snprintf(text,sizeof(text),"%s",storageError_.c_str());
  ui_.setCooking(ready&&!client_.maintenanceRequired()&&client_.calibrationKnown()&&!client_.heightActive(),recipeBusy,text,client_.progress());
  const bool active=hardwareActive||uncertain_;
  ui_.setCalibrating(active&&!recipeBusy); keyboard_.setBusy(active);
  // Keep the boot diagnosis outside the bounded event history: it must remain
  // visible after reconnects and history trimming, without writing Flash.
  char diagnostics[420];
  snprintf(diagnostics,sizeof(diagnostics),"ESP32 reset=%s (%u)\nПосле запуска: %lu с\n",
    bootReason_,bootReasonCode_,static_cast<unsigned long>(now/1000));
  std::string diagnosticLog=diagnostics;
#if defined(ARDUINO_ARCH_ESP32)
  snprintf(diagnostics,sizeof(diagnostics),"Internal heap: %lu B / min %lu B\n",
    static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
    static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)));
  diagnosticLog+=diagnostics;
#endif
  if(transport) {
    const auto &rx=transport->received();
    const uint32_t parse=rx.invalidFormat+rx.unsupportedVersion+rx.invalidNumber+rx.invalidField+rx.overflow;
    snprintf(diagnostics,sizeof(diagnostics),"UART RX=%lu TX=%lu CRC=%lu parse=%lu timeout=%lu drop=%lu\n",
      static_cast<unsigned long>(rx.frames),static_cast<unsigned long>(transport->sent()),
      static_cast<unsigned long>(rx.invalidChecksum),static_cast<unsigned long>(parse),
      static_cast<unsigned long>(rx.timeout),static_cast<unsigned long>(transport->dropped()));
    diagnosticLog+=diagnostics;
  }
  diagnosticLog+='\n';diagnosticLog+=log_;
  ui_.setLog(diagnosticLog.c_str());
  ui_.setMaintenanceRequired(client_.maintenanceRequired());
}

#endif
