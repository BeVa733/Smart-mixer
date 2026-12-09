#pragma once
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <MixerUi.h>
#include <TouchKeyboard.h>
#include <PanelCatalog.h>
#include <ExecutionLink.h>
#include "PhoneServer.h"

class PanelFiles:public smart_mixer::CatalogFiles {
public:
  Read read(const char *path,std::string &bytes) override {
    if(!LittleFS.exists(path)) return Missing;
    auto file=LittleFS.open(path,"r"); if(!file||file.size()>16000) return Failed;
    bytes.resize(file.size());
    const size_t size=bytes.size(); if(!size) { file.close(); return Found; } const size_t got=file.read(reinterpret_cast<uint8_t *>(&bytes[0]),size);
    file.close(); return got==size ? Found : Failed;
  }
  bool write(const char *path,const std::string &bytes) override {
    auto file=LittleFS.open(path,"w"); if(!file) return false;
    const bool ok=file.write(reinterpret_cast<const uint8_t *>(bytes.data()),bytes.size())==bytes.size();
    file.flush(); file.close(); return ok;
  }
};
class PanelApp {
public:
  explicit PanelApp(smart_mixer::protocol::ExecutionClient &client):client_(client),catalog_(files_) {}
  void begin();
  void poll(uint32_t now,uint32_t vsync,const smart_mixer::protocol::Transport *transport=nullptr);
  void packet(const smart_mixer::protocol::Packet &reply);
  // Invoked on the UI thread, also exercised by host integration tests.
  smart_mixer::PhoneReply phoneRequest(const smart_mixer::PhoneRequest &);
private:
  smart_mixer::protocol::ExecutionClient &client_;
  smart_mixer::MixerUi ui_;
  smart_mixer::TouchKeyboard keyboard_;
  PanelFiles files_;
  smart_mixer::PanelCatalog catalog_;
  PhoneServer phone_;
  int phoneState_=-1;
  bool ingredientResetAttempted_=false;
  bool mounted_=false, cooking_=false, primeRunning_=false, primeSave_=false;
  bool formatPending_=false,wasActive_=false,uncertain_=false;
  uint8_t primePump_=0;
  uint32_t stopSequence_=0, formatAt_=0, formatStop_=0, updated_=0, session_=0;
  std::string message_="Ожидаю Arduino",log_,storageError_,previousWireMessage_="OFFLINE";
  std::string previousPhase_;
  const char *bootReason_="HOST";
  unsigned bootReasonCode_=0;
  void action(const smart_mixer::Command &command);
  void recipe(smart_mixer::RecipeAction action,const smart_mixer::Recipe &recipe);
  void refreshCatalog();
  bool storageIdle();
  std::string problem(const smart_mixer::Recipe &recipe) const;
  void note(const std::string &text);
  void appendLog(const std::string &text);
};
