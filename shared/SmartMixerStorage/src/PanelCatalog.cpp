#include "PanelCatalog.h"
#include <stdio.h>
#include <string.h>
#include <limits.h>

namespace smart_mixer { namespace {
const char *paths[]={"/catalog-a.txt","/catalog-b.txt"};
uint32_t crc(const std::string &bytes) {
  uint32_t value=UINT32_MAX;
  for(unsigned char byte:bytes) {
    value^=byte;
    for(unsigned i=0;i<8;++i) value=(value>>1)^((value&1) ? 0xEDB88320UL : 0);
  }
  return value^UINT32_MAX;
}
std::string number(uint32_t value) { char text[16]; snprintf(text,sizeof(text),"%lu",static_cast<unsigned long>(value)); return text; }
bool unsignedValue(const std::string &text,uint32_t &value) {
  if(text.empty() || text.size()>10) return false;
  value=0;
  for(char c:text) { if(c<'0'||c>'9'||value>(UINT32_MAX-static_cast<unsigned>(c-'0'))/10) return false; value=value*10+c-'0'; }
  return true;
}
bool validText(const std::string &name,size_t max,bool empty) {
  if(name.size()>max || (!empty&&name.empty())) return false;
  // Validate complete UTF-8 sequences, rejecting overlong/surrogate encodings.
  for(size_t i=0;i<name.size();) {
    const unsigned char c=name[i++];
    if(c<32||c==127) return false;
    if(c<128) continue;
    unsigned extra; uint32_t value,min;
    if(c>=0xC2&&c<=0xDF) { extra=1; value=c&31; min=0x80; }
    else if(c>=0xE0&&c<=0xEF) { extra=2; value=c&15; min=0x800; }
    else if(c>=0xF0&&c<=0xF4) { extra=3; value=c&7; min=0x10000; }
    else return false;
    if(i+extra>name.size()) return false;
    while(extra--) { const unsigned char next=name[i++]; if((next&0xC0)!=0x80) return false; value=(value<<6)|(next&63); }
    if(value<min||value>0x10FFFF||(value>=0xD800&&value<=0xDFFF)) return false;
  }
  return true;
}
bool line(const std::string &bytes,size_t &offset,std::string &out) {
  auto end=bytes.find('\n',offset); if(end==std::string::npos) return false;
  out=bytes.substr(offset,end-offset); offset=end+1; return out.size()<=160;
}
bool field(std::string &row,uint32_t &out) {
  auto end=row.find(' '); if(end==std::string::npos||!unsignedValue(row.substr(0,end),out)) return false;
  row.erase(0,end+1); return true;
}
std::string encode(const PanelData &data,uint32_t generation) {
  std::string body=number(generation)+"\nSMART_MIXER_RECIPES 3\n";
  for(const auto &r:data.recipes) body+=number(r.id)+" "+number(r.ml1)+" "+number(r.ml2)+" "+number(r.firstPump)+" "+number(r.layered ? 1 : 0)+" "+r.name+"\n";
  body+="SMART_MIXER_CHANNELS 2\n";
  for(unsigned i=0;i<2;++i) {
    const uint32_t centiseconds=(data.primeMs[i]+5)/10;
    char time[24]; snprintf(time,sizeof(time),"%lu.%02lu",static_cast<unsigned long>(centiseconds/100),static_cast<unsigned long>(centiseconds%100));
    body+=number(i+1)+" "+time+" "+data.channels[i]+"\n";
  }
  char header[64]; snprintf(header,sizeof(header),"SMART_MIXER_PANEL 1 %08lX\n",static_cast<unsigned long>(crc(body)));
  return header+body;
}
bool decode(const std::string &bytes,PanelData &data,uint32_t &generation) {
  if(bytes.size()>16000) return false;
  size_t at=0; std::string row;
  if(!line(bytes,at,row)||row.size()!=28||row.compare(0,20,"SMART_MIXER_PANEL 1 ")) return false;
  uint32_t expected=0;
  for(size_t i=20;i<28;++i) {
    char c=row[i]; unsigned digit;
    if(c>='0'&&c<='9') digit=c-'0'; else if(c>='A'&&c<='F') digit=c-'A'+10; else return false;
    expected=(expected<<4)|digit;
  }
  if(crc(bytes.substr(at))!=expected || !line(bytes,at,row) || !unsignedValue(row,generation) || !generation) return false;
  if(!line(bytes,at,row)||row!="SMART_MIXER_RECIPES 3") return false;
  data=PanelData();
  while(line(bytes,at,row)&&row!="SMART_MIXER_CHANNELS 2") {
    uint32_t id,a,b,first,layered;
    if(data.recipes.size()>=32 || !field(row,id)||!field(row,a)||!field(row,b)||!field(row,first)||!field(row,layered)||
       !id||id==UINT32_MAX||a>1000||b>1000||first<1||first>2||layered>1||!validText(row,64,false)) return false;
    Recipe r; r.id=id; r.ml1=a; r.ml2=b; r.firstPump=first; r.layered=layered!=0; r.name=row;
    if(!validRecipe(r)) return false;
    for(const auto &old:data.recipes) if(old.id==r.id||old.name==r.name) return false;
    data.recipes.push_back(r);
  }
  if(row!="SMART_MIXER_CHANNELS 2") return false;
  bool seen[2]={};
  for(unsigned i=0;i<2;++i) {
    uint32_t pump;
    if(!line(bytes,at,row)||!field(row,pump)||pump<1||pump>2||seen[pump-1]) return false;
    seen[pump-1]=true;
    auto end=row.find(' '); if(end==std::string::npos) return false;
    std::string time=row.substr(0,end); auto point=time.find('.'); uint32_t whole,fraction;
    if(point==std::string::npos||time.size()-point!=3||!unsignedValue(time.substr(0,point),whole)||
       !unsignedValue(time.substr(point+1),fraction)||whole>300||fraction>99||whole*100+fraction>30000) return false;
    data.primeMs[pump-1]=(whole*100+fraction)*10;
    data.channels[pump-1]=row.substr(end+1);
    if(!validText(data.channels[pump-1],48,true)) return false;
  }
  return at==bytes.size();
}
} // namespace
bool PanelCatalog::load(std::string &error) {
  writable_=false; bool found=false,damaged=false; uint32_t best=0; PanelData selected;
  for(unsigned i=0;i<2;++i) {
    std::string bytes; const auto result=files_.read(paths[i],bytes);
    if(result==CatalogFiles::Missing) continue;
    PanelData candidate; uint32_t generation;
    if(result!=CatalogFiles::Found||!decode(bytes,candidate,generation)) { damaged=true; continue; }
    if(!found||generation>best) { found=true; best=generation; selected=candidate; slot_=i; }
  }
  if(!found&&damaged) { error="Хранилище повреждено. Автоматическая перезапись запрещена"; return false; }
  data_=found ? selected : PanelData(); generation_=best; writable_=true; error.clear(); return true;
}
bool PanelCatalog::commit(const PanelData &next,std::string &error) {
  if(!writable_||generation_==UINT32_MAX) { error="Хранилище недоступно для записи"; return false; }
  const auto bytes=encode(next,generation_+1); const unsigned slot=1-slot_;
  std::string check;
  if(!files_.write(paths[slot],bytes)||files_.read(paths[slot],check)!=CatalogFiles::Found||check!=bytes) {
    error="Не сохранено. Предыдущая версия оставлена"; return false;
  }
  data_=next; ++generation_; slot_=slot; error.clear(); return true;
}
bool PanelCatalog::saveRecipe(Recipe recipe,std::string &error) {
  if(!validRecipe(recipe)||!validText(recipe.name,64,false)) { error="Проверьте название и объёмы"; return false; }
  PanelData next=data_; bool updated=false;
  for(auto &old:next.recipes) {
    if(old.id!=recipe.id&&old.name==recipe.name) { error="Название уже существует"; return false; }
    if(recipe.id&&old.id==recipe.id) { old=recipe; updated=true; }
  }
  if(recipe.id&&!updated) { error="Рецепт не найден"; return false; }
  if(!recipe.id) {
    if(next.recipes.size()>=32) { error="Можно сохранить до 32 рецептов"; return false; }
    recipe.id=1;
    for(const auto &old:next.recipes) if(old.id>=recipe.id) recipe.id=old.id+1;
    if(recipe.id==UINT32_MAX) { error="Исчерпаны ID"; return false; }
    next.recipes.push_back(recipe);
  }
  return commit(next,error);
}
bool PanelCatalog::removeRecipe(uint32_t id,std::string &error) {
  PanelData next=data_;
  for(auto i=next.recipes.begin();i!=next.recipes.end();++i) if(i->id==id) { next.recipes.erase(i); return commit(next,error); }
  error="Рецепт не найден"; return false;
}
bool PanelCatalog::saveChannel(unsigned pump,const std::string &name,std::string &error) {
  if(pump<1||pump>2||!validText(name,48,true)) { error="Проверьте имя канала"; return false; }
  PanelData next=data_; next.channels[pump-1]=name; return commit(next,error);
}
bool PanelCatalog::savePrime(unsigned pump,uint32_t ms,std::string &error) {
  if(pump<1||pump>2||ms<500||ms>300000) { error="Время трассы: 0.5–300 с"; return false; }
  PanelData next=data_; next.primeMs[pump-1]=((ms+5)/10)*10; return commit(next,error);
}
} // namespace smart_mixer
