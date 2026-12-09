#pragma once
#include "PanelCatalog.h"

namespace smart_mixer {
struct PhoneRequest {
  std::string method, path, body;
};
struct PhoneReply {
  unsigned status;
  std::string body;
  bool changed;
  PhoneReply(unsigned code=200,const std::string &text="",bool saved=false):status(code),body(text),changed(saved) {}
};
// Called only by the UI owner of PanelCatalog. No hardware commands are exposed.
PhoneReply phoneCatalog(PanelCatalog &,const PhoneRequest &,bool editable,const std::string &reason);
std::string phoneJsonString(const std::string &);
}
