#pragma once
#include <PhoneCatalog.h>
#include <map>

namespace smart_mixer {
// Small, bounded HTTP/1.x subset: one request per connection, no uploads/chunks.
struct PhoneHttp {
  PhoneRequest request;
  size_t length=0;
  std::string key;
  unsigned parse(const std::string &head) {
    if(head.size()>2048) return 431;
    if(head.size()<4||head.compare(head.size()-4,4,"\r\n\r\n")) return 400;
    auto end=head.find("\r\n");
    if(end==std::string::npos) return 400;
    auto line=head.substr(0,end);const auto a=line.find(' '),b=line.find(' ',a==std::string::npos ? 0 : a+1);
    if(a==std::string::npos||b==std::string::npos||(line.substr(b+1)!="HTTP/1.1"&&line.substr(b+1)!="HTTP/1.0")) return 400;
    request.method=line.substr(0,a);request.path=line.substr(a+1,b-a-1);
    std::map<std::string,std::string> headers;
    size_t at=end+2;
    while(at<head.size()) {
      end=head.find("\r\n",at);if(end==std::string::npos) return 400;
      if(end==at) { if(end+2!=head.size()) return 400;break; }
      line=head.substr(at,end-at);const auto colon=line.find(':');
      if(colon==std::string::npos||colon==0) return 400;
      std::string name=line.substr(0,colon),value=line.substr(colon+1);
      for(char &c:name) { if(c>='A'&&c<='Z') c+='a'-'A';if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-')) return 400; }
      const auto first=value.find_first_not_of(" \t"),last=value.find_last_not_of(" \t");
      value=first==std::string::npos ? "" : value.substr(first,last-first+1);
      for(unsigned char c:value) if(c<32&&c!='\t') return 400;
      if(!headers.emplace(name,value).second) return 400;
      at=end+2;
    }
    if(headers["host"]!="192.168.4.1"&&headers["host"]!="192.168.4.1:80") return 403;
    if(headers.count("transfer-encoding")) return 400;
    if(headers.count("content-length")) {
      const auto &s=headers["content-length"];
      if(s.empty()||s.size()>4) return 413;
      for(char c:s) { if(c<'0'||c>'9') return 400;length=length*10+c-'0'; }
      if(length>2048) return 413;
    }
    if(request.method=="GET") return length ? 400 : 200;
    if(request.method!="POST") return 405;
    if(!length) return 400;
    const auto &type=headers["content-type"];
    if(type.substr(0,type.find(';'))!="application/x-www-form-urlencoded") return 415;
    if(headers.count("origin")&&headers["origin"]!="http://192.168.4.1"&&headers["origin"]!="http://192.168.4.1:80") return 403;
    key=headers["x-mixer-key"];
    return 200;
  }
};
}
