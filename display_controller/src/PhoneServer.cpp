#if defined(SMART_MIXER_FULL_UI) && defined(ARDUINO_ARCH_ESP32)
#include "PhoneServer.h"
#include "PhoneHttp.h"
#include "PhonePage.h"
#include <WiFi.h>
#include <NetworkServer.h>
#include <esp_random.h>
#include <esp_log.h>
#include <stdio.h>
#include <string.h>
#include <lwip/sockets.h>
#include <errno.h>
using namespace smart_mixer;
namespace {
bool writeBounded(NetworkClient &peer,const char *data,size_t size,uint32_t started,const std::atomic<bool> &enabled) {
  size_t at=0;
  while(enabled&&millis()-started<3000&&at<size) {
    const size_t count=size-at<1024 ? size-at : 1024;
    const int sent=send(peer.fd(),data+at,count,MSG_DONTWAIT);
    if(sent>0) at+=sent;
    else if(!sent||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)) return false;
    vTaskDelay(1);
  }
  return at==size;
}
void sendReply(NetworkClient &peer,unsigned code,const char *type,const char *data,size_t length,const std::atomic<bool> &enabled) {
  char header[600];
  snprintf(header,sizeof(header),"HTTP/1.1 %u %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; form-action 'self'; base-uri 'none'\r\n\r\n",code,code==200 ? "OK" : "Error",type,static_cast<unsigned>(length));
  const uint32_t started=millis();
  if(writeBounded(peer,header,strlen(header),started,enabled)) writeBounded(peer,data,length,started,enabled);
}
}
void PhoneServer::enable(bool on) {
  if(!on&&!launched_) { enabled_=false;state_=Off;return; }
  if(on&&!launched_) {
    jobs_=xQueueCreate(1,sizeof(Job *));done_=xSemaphoreCreateBinary();
    if(!jobs_||!done_) {
      if(jobs_) vQueueDelete(jobs_);
      if(done_) vSemaphoreDelete(done_);
      jobs_=nullptr;done_=nullptr;state_=Failed;return;
    }
    enabled_=true;state_=Starting;
    if(xTaskCreatePinnedToCore([](void *self){static_cast<PhoneServer *>(self)->run();},"phone-editor",8192,this,1,nullptr,0)!=pdPASS) {
      vQueueDelete(jobs_);vSemaphoreDelete(done_);jobs_=nullptr;done_=nullptr;enabled_=false;state_=Failed;return;
    }
    launched_=true;return;
  }
  enabled_=on;
}
void PhoneServer::poll(Handler handler,void *context) {
  Job *job=nullptr;
  if(jobs_&&xQueueReceive(jobs_,&job,0)==pdTRUE) {
    job->reply=enabled_ ? handler(context,job->request) : PhoneReply(423,"{\"error\":\"Подключение телефона выключено\"}");
    xSemaphoreGive(done_);
  }
}
void PhoneServer::run() {
  NetworkServer server(80,2);
  bool running=false;
  WiFi.persistent(false);WiFi.useStaticBuffers(false);
  for(;;) {
    if(enabled_&&!running&&state_!=Failed) {
      state_=Starting;
      bool ok=WiFi.mode(WIFI_AP);
      if(ok&&!ssid_[0]) {
        snprintf(ssid_,sizeof(ssid_),"SmartMixer-%04X",static_cast<unsigned>(esp_random()&0xFFFF));
        snprintf(password_,sizeof(password_),"%08lX%04lX",static_cast<unsigned long>(esp_random()),static_cast<unsigned long>(esp_random()&0xFFFF));
        snprintf(key_,sizeof(key_),"%08lX%08lX%08lX%08lX",static_cast<unsigned long>(esp_random()),static_cast<unsigned long>(esp_random()),static_cast<unsigned long>(esp_random()),static_cast<unsigned long>(esp_random()));
      }
      ok=ok&&WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0))&&WiFi.softAP(ssid_,password_,1,0,2);
      // The protocol remains the only owner of UART0, including Wi-Fi startup.
      esp_log_level_set("*",ESP_LOG_NONE);
      if(ok) { server.begin();running=static_cast<bool>(server); }
      state_=running ? Ready : Failed;
      if(!running) { server.end();WiFi.mode(WIFI_OFF); }
    }
    if(!enabled_&&state_!=Off) {
      server.end();if(running) WiFi.softAPdisconnect(true);WiFi.mode(WIFI_OFF);running=false;state_=Off;
    }
    if(!running) { vTaskDelay(pdMS_TO_TICKS(20));continue; }
    auto peer=server.accept();
    if(!peer) { vTaskDelay(pdMS_TO_TICKS(10));continue; }
    peer.setTimeout(2);
    std::string head;head.reserve(512);
    const uint32_t started=millis();
    while(enabled_&&peer.connected()&&millis()-started<2000&&head.size()<2048&&head.compare(head.size()>=4 ? head.size()-4 : 0,4,"\r\n\r\n")) {
      if(peer.available()) head+=static_cast<char>(peer.read());else vTaskDelay(1);
    }
    PhoneHttp http;
    unsigned code=head.size()>=4&&head.compare(head.size()-4,4,"\r\n\r\n")==0 ? http.parse(head) : head.size()>=2048 ? 431 : 408;
    if(code==200&&http.request.method=="POST"&&http.key!=key_) code=403;
    while(code==200&&enabled_&&http.request.body.size()<http.length&&peer.connected()&&millis()-started<3000) {
      if(peer.available()) http.request.body+=static_cast<char>(peer.read());else vTaskDelay(1);
    }
    if(code==200&&http.request.body.size()!=http.length) code=408;
    if(!enabled_) code=423;
    if(code==200&&http.request.method=="GET"&&http.request.path=="/") sendReply(peer,200,"text/html; charset=utf-8",phonePage,sizeof(phonePage)-1,enabled_);
    else if(code==200) {
      Job job;job.request=std::move(http.request);Job *ptr=&job;
      if(xQueueSend(jobs_,&ptr,0)==pdTRUE) {
        // The worker owns this stack job until the UI has consumed it. A socket
        // timeout/disconnect never frees a job still referenced by the UI.
        xSemaphoreTake(done_,portMAX_DELAY);
        if(job.request.method=="GET"&&job.request.path=="/api/catalog"&&job.reply.status==200) job.reply.body.insert(1,std::string("\"key\":\"")+key_+"\",");
        sendReply(peer,job.reply.status,"application/json; charset=utf-8",job.reply.body.data(),job.reply.body.size(),enabled_);
      } else code=503;
    }
    if(code!=200) {
      const char *error="{\"error\":\"Запрос отклонён. Откройте страницу заново\"}";
      sendReply(peer,code,"application/json; charset=utf-8",error,strlen(error),enabled_);
    }
    peer.stop();vTaskDelay(1);
  }
}
#endif
