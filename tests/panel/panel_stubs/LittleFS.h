#pragma once
#include <stdint.h>
#include <cstring>
#include <string>
#include <map>
struct TestFile {
  std::string *bytes=nullptr;
  explicit operator bool() const { return bytes!=nullptr; }
  size_t size() const { return bytes ? bytes->size() : 0; }
  size_t read(uint8_t *data,size_t size) { if(!bytes) return 0; std::memcpy(data,bytes->data(),size); return size; }
  size_t write(const uint8_t *data,size_t size) { if(!bytes) return 0; bytes->append(reinterpret_cast<const char *>(data),size); return size; }
  void flush() {} void close() {}
};
struct TestLittleFS {
  std::map<std::string,std::string> files;
  bool formatted=false;
  bool begin(bool) { return formatted; }
  bool exists(const char *name) { return files.count(name)!=0; }
  TestFile open(const char *name,const char *mode) {
    TestFile file; if(!formatted) return file;
    if(mode[0]=='w') files[name].clear();
    auto found=files.find(name); if(found!=files.end()) file.bytes=&found->second; return file;
  }
  void end() {} bool format() { files.clear(); formatted=true; return true; }
};
extern TestLittleFS LittleFS;
