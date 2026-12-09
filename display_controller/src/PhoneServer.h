#pragma once
#include <PhoneCatalog.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#endif

class PhoneServer {
public:
  enum State { Off, Starting, Ready, Failed };
  typedef smart_mixer::PhoneReply (*Handler)(void *,const smart_mixer::PhoneRequest &);
#if defined(ARDUINO_ARCH_ESP32)
  void enable(bool);
  void poll(Handler,void *);
  State state() const { return state_.load(); }
  const char *ssid() const { return ssid_; }
  const char *password() const { return password_; }
private:
  struct Job { smart_mixer::PhoneRequest request;smart_mixer::PhoneReply reply; };
  std::atomic<bool> enabled_{false};
  std::atomic<State> state_{Off};
  QueueHandle_t jobs_=nullptr;
  SemaphoreHandle_t done_=nullptr;
  bool launched_=false;
  char ssid_[32]={},password_[20]={},key_[40]={};
  void run();
#else
  // Host tests replace only the radio, preserving the real catalog/UI path.
  void enable(bool on) { state_=on ? Ready : Off; }
  void poll(Handler,void *) {}
  State state() const { return state_; }
  const char *ssid() const { return "SmartMixer-Test"; }
  const char *password() const { return "test12345678"; }
private:
  State state_=Off;
#endif
};
